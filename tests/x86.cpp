#include "options.hpp"
#include <algorithm>
#include <cassert>
#include <stdexcept>
using namespace minnow;

int main() {
    Options o;
    o.kernel = "linux.x86";
    o.initrd = "linux.initrd";
    o.memory = 256;
    o.cpus = 2;
    o.control = 4;
    o.network = 3;
    auto args = qemuCommand(o);
    const auto has = [&](std::string s) {
        return std::find(args.begin(), args.end(), s) != args.end();
    };
    assert(has("pc,accel=kvm:tcg") && has("2") && has("linux.initrd") &&
           has("socket,id=monitor,fd=4"));
    o.accel = "kvm";
    o.incoming = true;
    args = qemuCommand(o);
    assert(has("pc,accel=kvm") && has("defer"));
    o.accel = "tcg";
    o.kernel.clear();
    o.initrd.clear();
    o.disk = "/tmp/cloud,one.qcow2";
    o.format = "qcow2";
    o.iso = "/tmp/setup.iso";
    o.seed = "/tmp/seed.iso";
    o.firmware = "/tmp/code";
    o.variables = "/tmp/vars";
    o.vnc = "/tmp/vnc";
    o.agent = "/tmp/agent";
    args = qemuCommand(o);
    assert(!has("-kernel") && !has("-append") && has("once=d") && has("unix:/tmp/vnc"));
    assert(has("file=/tmp/cloud,,one.qcow2,if=virtio,cache=none,format=qcow2"));
    assert(has("file=/tmp/code,if=pflash,unit=0,format=raw,readonly=on"));
    auto rejects = [](Options bad) {
        try {
            qemuCommand(bad);
            assert(false);
        } catch (const std::runtime_error &) {
        }
    };
    auto profile = o;
    profile.cpu_model = "Haswell-v4";
    profile.machine = "pc-i440fx-10.0";
    profile.iops = 200;
    profile.affinity = "2,3";
    profile.sandbox = true;
    args = qemuCommand(profile);
    assert(has("Haswell-v4") && has("pc-i440fx-10.0,accel=tcg") && has("-sandbox"));
    assert(has("file=/tmp/cloud,,one.qcow2,if=virtio,cache=none,format=qcow2,iops=200"));
    profile.affinity = "1,1";
    rejects(profile);
    profile.affinity = "1";
    profile.cpu_model = "host";
    rejects(profile);
    profile.cpu_model = "qemu64,+feature";
    rejects(profile);
    auto hw = o;
    hw.nodes = 2;
    hw.hugepages = "/mnt/huge";
    hw.network = -1;
    hw.tap = "5:6";
    hw.tpm = "/run/tpm";
    hw.vfio = "0000:03:00.1";
    hw.accel = "kvm";
    rejects(hw);
    hw.incoming = false;
    args = qemuCommand(hw);
    assert(has("node,nodeid=1,cpus=1,memdev=mem1") &&
           has("memory-backend-file,mem-path=/mnt/huge,prealloc=on,share=on,id=mem0,size=128M"));
    assert(has("vfio-pci,host=0000:03:00.1") && has("tap,id=lan,fds=5:6") &&
           has("tpm-tis,tpmdev=tpm0"));
    for (const auto &list : {"3:", "3:3", "3:4", "3:1", "3:5:6", "3,5"}) {
        auto invalid = hw;
        invalid.tap = list;
        rejects(invalid);
    }
    auto invalid = hw;
    invalid.nodes = 3;
    rejects(invalid);
    invalid = hw;
    invalid.accel = "auto";
    rejects(invalid);
    invalid = hw;
    invalid.tpm = "/tmp/a,x";
    rejects(invalid);
    invalid = hw;
    invalid.vfio = "0000:00:20.0";
    rejects(invalid);
    auto bad = o;
    bad.variables.clear();
    rejects(bad);
    bad = o;
    bad.format = "raw,if=ide";
    rejects(bad);
    bad = o;
    bad.agent = "/tmp/name,server=off";
    rejects(bad);
    bad = o;
    bad.disk.clear();
    bad.iso.clear();
    rejects(bad);
    o.cpus = 0;
    try {
        qemuCommand(o);
        assert(false);
    } catch (const std::runtime_error &) {
    }
}
