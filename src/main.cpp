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
struct Options {
    std::string kernel, disk, dtb, args = "console=ttyS0 earlycon=uart8250,mmio,0x10000000";
    u32 memory = 64;
    u64 limit = 0;
    int network = -1;
    bool managed = false;
};

static Options parse(int argc, char **argv) {
    Options o;
    for (int i = 1; i < argc; i++) {
        std::string k = argv[i];
        if (k == "--version") {
            std::cout << "MinnowVM 0.1.0 rv32ima\n";
            std::exit(0);
        }
        if (k == "--help") {
            std::cout << "minnowvm --kernel FILE [--memory MiB] [--disk FILE] [--dtb FILE]\n"
                         "         [--bootargs TEXT] [--max-steps N] [--net-fd FD] [--managed]\n";
            std::exit(0);
        }
        if (k == "--managed") {
            o.managed = true;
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
        else
            throw std::runtime_error("unknown argument " + k);
    }
    if (o.kernel.empty() || o.memory < 2 || o.memory > 512 || o.args.size() > 4096)
        throw std::runtime_error("provide --kernel FILE and 2..512 MiB of RAM");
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
    if (o.managed) {
        if (prctl(PR_SET_PDEATHSIG, SIGKILL) || getppid() == 1)
            throw std::runtime_error("missing supervisor");
    }
    Board board(o.memory << 20);
    if (!o.disk.empty())
        board.attach(o.disk);
    board.network = o.network;
    Cpu cpu(board);
    auto tree = o.dtb.empty() ? make_dtb(board.ram.size(), o.args) : load(o.dtb, 65536);
    auto dtpos = (board.ram.size() - tree.size()) & ~size_t(4095);
    std::copy(tree.begin(), tree.end(), board.ram.begin() + dtpos);
    cpu.x[11] = base + dtpos;
    {
        auto data = load(o.kernel, dtpos);
        std::copy(data.begin(), data.end(), board.ram.begin());
    }
    using namespace std::chrono;
    const auto start = steady_clock::now();
    while (!board.off) {
        const auto elapsed = steady_clock::now() - start;
        board.time = duration_cast<duration<u64, std::ratio<1, frequency>>>(elapsed).count();
        board.poll_io();
        cpu.batch(o.limit ? std::min<u64>(4096, o.limit - cpu.cycles) : 4096);
        std::fflush(stdout);
        if (o.limit && cpu.cycles >= o.limit && !board.off)
            return 124;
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
