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
    o.cpus = 0;
    try {
        qemuCommand(o);
        assert(false);
    } catch (const std::runtime_error &) {
    }
}
