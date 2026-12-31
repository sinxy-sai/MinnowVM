#pragma once
#include "vm.hpp"

namespace minnow {
struct Options {
    std::string kernel, disk, data_disk, dtb, args;
    std::string format = "raw", iso, firmware, variables, seed, vnc, agent;
    u32 memory = 64, cpus = 1;
    u64 limit = 0;
    int network = -1, control = -1;
    bool managed = false, incoming = false, sandbox = false;
    std::string cpu_model = "qemu64", machine = "pc", affinity;
    u32 iops = 0, nodes = 1;
    std::string hugepages, vfio, tpm, tap;
    std::string arch = "rv32", qemu = "qemu-system-x86_64", initrd, accel = "auto",
                mac = "52:54:00:12:34:56";
};
std::vector<std::string> qemuCommand(const Options &o);
[[noreturn]] void runX86(const Options &o);
} // namespace minnow
