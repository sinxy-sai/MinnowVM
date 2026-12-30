#include "options.hpp"
#include <cctype>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <filesystem>
#include <stdexcept>
#include <sys/prctl.h>
#include <unistd.h>
namespace minnow {
static std::string diskArg(const std::string &file) {
    // QEMU treats commas as suboption separators, even without a shell.
    auto path = std::filesystem::absolute(file).string();
    std::string escaped;
    for (char c : path) {
        if (c == ',')
            escaped += ',';
        escaped += c;
    }
    return "file=" + escaped + ",if=virtio,format=raw,cache=none";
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
    std::string accel = o.accel == "auto" ? "kvm:tcg" : o.accel;
    std::vector<std::string> a{o.qemu,
                               "-machine",
                               "pc,accel=" + accel,
                               "-cpu",
                               "qemu64",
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
                               "-kernel",
                               o.kernel,
                               "-append",
                               o.args.empty() ? "console=ttyS0 panic=-1" : o.args};
    if (!o.initrd.empty())
        a.insert(a.end(), {"-initrd", o.initrd});
    for (const auto &disk : {o.disk, o.data_disk})
        if (!disk.empty())
            a.insert(a.end(), {"-drive", diskArg(disk)});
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
