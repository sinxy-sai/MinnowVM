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
