#include "options.hpp"
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <charconv>
#include <csignal>
#include <cstring>
#include <filesystem>
#include <sched.h>
#include <stdexcept>
#include <sys/prctl.h>
#include <unistd.h>
namespace minnow {
static std::string fileArg(const std::string &file) {
    // QEMU treats commas as suboption separators, even without a shell.
    auto path = std::filesystem::absolute(file).string();
    std::string escaped;
    for (char c : path) {
        if (c == ',')
            escaped += ',';
        escaped += c;
    }
    return "file=" + escaped;
}
static cpu_set_t affinity(const std::string &list) {
    cpu_set_t cpus;
    CPU_ZERO(&cpus);
    size_t i = 0;
    while (i < list.size()) {
        unsigned n = 0;
        const auto *end = list.data() + list.size();
        auto [p, ec] = std::from_chars(list.data() + i, end, n);
        if (ec != std::errc{} || n >= CPU_SETSIZE || CPU_ISSET(n, &cpus) ||
            (p != end && (*p != ',' || p + 1 == end)))
            throw std::runtime_error("invalid CPU affinity list");
        CPU_SET(n, &cpus);
        i = p - list.data() + 1;
    }
    return cpus;
}
static bool modelName(const std::string &s) {
    return !s.empty() && s.size() <= 64 && std::all_of(s.begin(), s.end(), [](unsigned char c) {
        return std::isalnum(c) || c == '-' || c == '.' || c == '_';
    });
}
std::vector<std::string> qemuCommand(const Options &o) {
    if (o.accel != "auto" && o.accel != "kvm" && o.accel != "tcg")
        throw std::runtime_error("expected auto, tcg or kvm");
    if (o.cpus < 1 || o.cpus > 16 || o.memory < 128 || o.memory > 16384 || o.mac.size() != 17)
        throw std::runtime_error("expected 1..16 CPUs, 128..16384 MiB and a MAC address");
    for (size_t i = 0; i < o.mac.size(); i++)
        if (i % 3 == 2 ? o.mac[i] != ':' : !std::isxdigit(static_cast<unsigned char>(o.mac[i])))
            throw std::runtime_error("invalid MAC address");
    if (o.limit || !o.dtb.empty() || (o.incoming && o.control < 0))
        throw std::runtime_error("unsupported x86 option or missing incoming QMP connection");
    if (!modelName(o.cpu_model) || !modelName(o.machine) ||
        (o.machine != "pc" && o.machine != "q35" && o.machine.rfind("pc-i440fx-", 0) != 0 &&
         o.machine.rfind("pc-q35-", 0) != 0))
        throw std::runtime_error("expected a PC machine and CPU model name");
    if (o.cpu_model == "host" && o.accel != "kvm")
        throw std::runtime_error("host CPU requires explicit KVM");
    if (!o.affinity.empty())
        affinity(o.affinity);
    std::string accel = o.accel == "auto" ? "kvm:tcg" : o.accel;
    std::vector<std::string> a{
        o.qemu,
        "-machine",
        o.machine + ",accel=" + accel,
        "-cpu",
        o.cpu_model,
        "-no-user-config",
        "-nodefaults",
        "-display",
        "none",
        "-monitor",
        "none",
        "-serial",
        "stdio",
        "-m",
        std::to_string(o.memory),
        "-smp",
        std::to_string(o.cpus),
    };
    if (o.sandbox)
        a.insert(a.end(),
                 {"-sandbox",
                  "on,obsolete=deny,elevateprivileges=deny,spawn=deny,resourcecontrol=deny"});
    if (o.format != "raw" && o.format != "qcow2")
        throw std::runtime_error("unsupported disk format");
    if (o.firmware.empty() != o.variables.empty())
        throw std::runtime_error("UEFI requires both code and private variables");
    if (o.kernel.empty()) {
        if ((o.disk.empty() && o.iso.empty()) || !o.initrd.empty() || !o.args.empty())
            throw std::runtime_error("firmware boot requires a disk or ISO and no kernel options");
    } else {
        if (!o.iso.empty())
            throw std::runtime_error("choose ISO or direct kernel boot");
        a.insert(a.end(), {"-kernel", o.kernel, "-append",
                           o.args.empty() ? "console=ttyS0 panic=-1" : o.args});
        if (!o.initrd.empty())
            a.insert(a.end(), {"-initrd", o.initrd});
    }
    if (!o.firmware.empty())
        a.insert(a.end(),
                 {"-drive", fileArg(o.firmware) + ",if=pflash,unit=0,format=raw,readonly=on",
                  "-drive", fileArg(o.variables) + ",if=pflash,unit=1,format=raw"});
    if (!o.disk.empty())
        a.insert(a.end(), {"-drive", fileArg(o.disk) + ",if=virtio,cache=none,format=" + o.format +
                                         (o.iops ? ",iops=" + std::to_string(o.iops) : "")});
    if (!o.data_disk.empty())
        a.insert(a.end(), {"-drive", fileArg(o.data_disk) + ",if=virtio,cache=none,format=raw"});
    if (!o.iso.empty())
        a.insert(a.end(), {"-drive", fileArg(o.iso) + ",media=cdrom,format=raw,readonly=on",
                           "-boot", "once=d"});
    if (!o.seed.empty())
        a.insert(a.end(), {"-drive", fileArg(o.seed) + ",media=cdrom,format=raw,readonly=on"});
    for (const auto &socket : {o.vnc, o.agent})
        if (!socket.empty() && (socket.front() != '/' || socket.find(',') != std::string::npos))
            throw std::runtime_error("expected absolute local socket path without commas");
    if (!o.vnc.empty())
        a.insert(a.end(), {"-device", "VGA", "-vnc", "unix:" + o.vnc});
    if (!o.agent.empty())
        a.insert(a.end(), {"-device", "virtio-serial-pci", "-chardev",
                           "socket,id=qga,path=" + o.agent + ",server=on,wait=off", "-device",
                           "virtserialport,chardev=qga,name=org.qemu.guest_agent.0"});
    if (o.network >= 0)
        a.insert(a.end(), {"-netdev", "socket,id=lan,fd=" + std::to_string(o.network), "-device",
                           "virtio-net-pci,netdev=lan,romfile=,mac=" + o.mac});
    // User networking is isolated. The host explicitly grants forwarding rules via QMP.
    a.insert(a.end(), {"-netdev", "user,id=wan,restrict=on", "-device",
                       "virtio-net-pci,netdev=wan,romfile="});
    if (o.control >= 0)
        a.insert(a.end(), {"-S", "-chardev", "socket,id=monitor,fd=" + std::to_string(o.control),
                           "-mon", "chardev=monitor,mode=control"});
    if (o.incoming)
        a.insert(a.end(), {"-incoming", "defer"});
    return a;
}
void runX86(const Options &o) {
    auto args = qemuCommand(o);
    if (!o.affinity.empty()) {
        auto set = affinity(o.affinity);
        cpu_set_t actual;
        if (sched_setaffinity(0, sizeof(set), &set) ||
            sched_getaffinity(0, sizeof(actual), &actual) || !CPU_EQUAL(&set, &actual))
            throw std::runtime_error("requested physical CPUs unavailable");
    }
    if (o.managed && prctl(PR_SET_PDEATHSIG, SIGKILL))
        throw std::runtime_error("cannot monitor parent");
    std::vector<char *> argv;
    for (auto &arg : args)
        argv.push_back(arg.data());
    argv.push_back(nullptr);
    execvp(argv.front(), argv.data());
    throw std::runtime_error("cannot launch QEMU: " + std::string(strerror(errno)));
}
} // namespace minnow
