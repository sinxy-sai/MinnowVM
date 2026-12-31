#include "control.hpp"
#include "options.hpp"
#include "vm.hpp"
#include <algorithm>
#include <charconv>
#include <chrono>
#include <csignal>
#include <fstream>
#include <iostream>
#include <sys/prctl.h>
#include <thread>
#include <unistd.h>

using namespace minnow;

static Options parse(int argc, char **argv) {
    Options o;
    for (int i = 1; i < argc; i++) {
        std::string k = argv[i];
        if (k == "--version") {
            std::cout << "MinnowVM 0.3.0 rv32ima + optional x86_64\n";
            std::exit(0);
        }
        if (k == "--help") {
            std::cout
                << "minnowvm --kernel FILE [--memory MiB] [--disk FILE] [--dtb FILE]\n"
                   "         [--bootargs TEXT] [--max-steps N] [--net-fd FD] [--managed]\n"
                   "         [--control-fd FD] [--data-disk FILE]\n         [--arch x86_64 "
                   "--cpus N --accel auto|tcg|kvm --initrd FILE --qemu PATH]\n"
                   "x86 profile: [--machine NAME --cpu-model MODEL --sandbox]\n"
                   "             [--pin-cpus LIST --disk-iops N --numa-nodes N --hugepages DIR]\n"
                   "             [--vfio BDF --tpm SOCKET --tap-fds FD:FD]\n"
                   "x86 boot: --disk FILE [--disk-format raw|qcow2] [--iso FILE]\n"
                   "          [--uefi CODE --uefi-vars VARS] [--seed ISO] [--vnc SOCKET] "
                   "[--guest-agent SOCKET]\n";
            std::exit(0);
        }
        if (k == "--sandbox") {
            o.sandbox = true;
            continue;
        }
        if (k == "--managed") {
            o.managed = true;
            continue;
        }
        if (k == "--incoming") {
            o.incoming = true;
            continue;
        }
        if (++i == argc)
            throw std::runtime_error("missing value for " + k);
        std::string v = argv[i];
        auto number = [&](auto &dst) {
            auto end = v.data() + v.size();
            auto [p, e] = std::from_chars(v.data(), end, dst);
            if (e != std::errc{} || p != end)
                throw std::runtime_error("invalid number for " + k);
        };
        if (k == "--kernel")
            o.kernel = v;
        else if (k == "--data-disk")
            o.data_disk = v;
        else if (k == "--arch")
            o.arch = v;
        else if (k == "--cpus")
            number(o.cpus);
        else if (k == "--accel")
            o.accel = v;
        else if (k == "--initrd")
            o.initrd = v;
        else if (k == "--machine")
            o.machine = v;
        else if (k == "--cpu-model")
            o.cpu_model = v;
        else if (k == "--pin-cpus")
            o.affinity = v;
        else if (k == "--disk-iops")
            number(o.iops);
        else if (k == "--numa-nodes")
            number(o.nodes);
        else if (k == "--hugepages")
            o.hugepages = v;
        else if (k == "--tpm")
            o.tpm = v;
        else if (k == "--vfio")
            o.vfio = v;
        else if (k == "--tap-fds")
            o.tap = v;
        else if (k == "--mac")
            o.mac = v;
        else if (k == "--qemu")
            o.qemu = v;
        else if (k == "--disk-format")
            o.format = v;
        else if (k == "--iso")
            o.iso = v;
        else if (k == "--uefi")
            o.firmware = v;
        else if (k == "--uefi-vars")
            o.variables = v;
        else if (k == "--seed")
            o.seed = v;
        else if (k == "--vnc")
            o.vnc = v;
        else if (k == "--guest-agent")
            o.agent = v;
        else if (k == "--disk")
            o.disk = v;
        else if (k == "--dtb")
            o.dtb = v;
        else if (k == "--bootargs")
            o.args = v;
        else if (k == "--memory")
            number(o.memory);
        else if (k == "--max-steps")
            number(o.limit);
        else if (k == "--net-fd")
            number(o.network);
        else if (k == "--control-fd") {
            number(o.control);
            if (o.control < 3)
                throw std::runtime_error("expected a supervisor descriptor >= 3");
        } else
            throw std::runtime_error("unknown argument " + k);
    }
    if (o.args.size() > 4096 || (o.arch != "rv32" && o.arch != "x86_64"))
        throw std::runtime_error("expected valid arguments and --arch rv32 or x86_64");
    if (o.iops > 10000000)
        throw std::runtime_error("excessive disk IOPS limit");
    if (o.arch == "rv32") {
        if (o.sandbox || o.cpu_model != "qemu64" || o.machine != "pc" || !o.affinity.empty() ||
            o.iops || o.nodes != 1 || !o.hugepages.empty() || !o.vfio.empty() || !o.tpm.empty() ||
            !o.tap.empty())
            throw std::runtime_error("x86 hardware options require --arch x86_64");
        if (o.kernel.empty() || o.format != "raw" || !o.iso.empty() || !o.firmware.empty() ||
            !o.variables.empty() || !o.seed.empty() || !o.vnc.empty() || !o.agent.empty())
            throw std::runtime_error(
                "RV32 requires --kernel and raw disks without x86 peripherals");
        if (o.memory < 2 || o.memory > 512 || o.cpus != 1 || o.incoming || !o.initrd.empty())
            throw std::runtime_error("RV32 requires a flat image, one CPU and 2..512 MiB");
        if (o.args.empty())
            o.args = "console=ttyS0 earlycon=uart8250,mmio,0x10000000";
    }
    if (o.control >= 0 && o.control == o.network)
        throw std::runtime_error("control and network must be separate");
    return o;
}

static std::vector<u8> load(const std::string &path, size_t limit) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f || f.tellg() <= 0 || size_t(f.tellg()) > limit)
        throw std::runtime_error("missing, empty or oversized image: " + path);
    std::vector<u8> data(size_t(f.tellg()));
    f.seekg(0);
    if (!f.read(reinterpret_cast<char *>(data.data()), data.size()))
        throw std::runtime_error("cannot read " + path);
    return data;
}

int main(int argc, char **argv) try {
    auto o = parse(argc, argv);
    if (o.arch == "x86_64")
        runX86(o);
    // A connected control socket is a process-level lifeline even when the
    // monitor is PID 1 or the individual thread that forked us exits.
    if (o.managed && o.control < 0) {
        if (prctl(PR_SET_PDEATHSIG, SIGKILL) || getppid() == 1)
            throw std::runtime_error("missing supervisor");
    }
    Board board(o.memory << 20);
    if (!o.disk.empty())
        board.attach(o.disk);
    if (!o.data_disk.empty())
        board.volume.attach(o.data_disk);
    board.network = o.network;
    Cpu cpu(board);
    auto tree = o.dtb.empty() ? make_dtb(board.ram.size(), o.args) : load(o.dtb, 65536);
    auto dtpos = (board.ram.size() - tree.size()) & ~size_t(4095);
    std::copy(tree.begin(), tree.end(), board.ram.begin() + dtpos);
    cpu.x[11] = base + dtpos;
    {
        // Read directly into guest memory. Avoid a second image-sized allocation.
        std::ifstream f(o.kernel, std::ios::binary | std::ios::ate);
        auto size = f.tellg();
        if (!f || size < 4 || size_t(size) > dtpos)
            throw std::runtime_error("missing, truncated or oversized kernel");
        f.seekg(0);
        if (!f.read(reinterpret_cast<char *>(board.ram.data()), size))
            throw std::runtime_error("cannot read kernel");
    }
    using namespace std::chrono;
    Control control(o.control);
    GuestClock clock;
    while (!board.off) {
        board.time = clock.ticks();
        board.poll_io();
        cpu.batch(o.limit ? std::min<u64>(4096, o.limit - cpu.cycles) : 4096);
        std::fflush(stdout);
        if (o.limit && cpu.cycles >= o.limit && !board.off)
            return 124;
        // Never report a failed image load, disk lock or first batch as a running VM.
        if (!board.off)
            control.boundary(clock);
        if (board.idle) {
            std::this_thread::sleep_for(microseconds(250));
            // A permitted spurious WFI wake keeps instruction budgets observable.
            if (o.limit)
                board.idle = false;
        }
    }
    return 0;
} catch (const std::exception &e) {
    std::cerr << "minnowvm: " << e.what() << '\n';
    return 1;
}
