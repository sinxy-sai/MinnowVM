#include "control.hpp"
#include "vm.hpp"
#include <cassert>
#include <cstdio>
#include <iostream>
#include <stdexcept>

#include <unistd.h>
using namespace minnow;

int main() {
    Board bus(2 << 20);
    Cpu cpu(bus);
    auto run = [&](u32 ins) {
        bus.write(cpu.pc, 4, ins);
        cpu.step();
    };
    run(0xfff00093);
    assert(cpu.x[1] == ~0u);
    run(0x00108013);
    assert(cpu.x[0] == 0);
    cpu.x[2] = 0x80000000;
    run(0x021141b3);
    assert(cpu.x[3] == 0x80000000); // INT_MIN / -1
    run(0x020151b3);
    assert(cpu.x[3] == ~0u); // divu by zero
    run(0x021121b3);
    assert(cpu.x[3] == 0x80000000); // mulhsu
    cpu.x[2] = base + 256;
    run(0x100121af);
    assert(cpu.x[3] == 0); // LR.W
    run(0x181121af);
    assert(!cpu.x[3] && bus.read(cpu.x[2], 4) == ~0u);
    run(0x181121af);
    assert(cpu.x[3] == 1); // SC without reservation
    cpu.x[2] = base + 128;
    run(0x30511073);
    run(0xffffffff);
    assert(cpu.pc == base + 128);
    run(0x342021f3);
    assert(cpu.x[3] == 2);
    try {
        bus.write(base + 1, 2, 1);
        assert(false);
    } catch (Fault f) {
        assert(f.cause == 6);
    }
    try {
        bus.read(base - 4, 4);
        assert(false);
    } catch (Fault f) {
        assert(f.cause == 5);
    }
    bus.write(clint + 0x4004, 4, 0);
    bus.write(clint + 0x4000, 4, 7);
    bus.time = 8;
    cpu.x[1] = 128;
    run(0x30409073);
    run(0x30046073); // pending timer fires as soon as MIE rises
    assert(cpu.pc == base + 128);
    run(0x342021f3);
    assert(cpu.x[3] == 0x80000007);
    char path[] = "build/diskXXXXXX";
    int fd = mkstemp(path);
    assert(fd >= 0 && !ftruncate(fd, 1024));
    close(fd);
    bus.attach(path);
    unlink(path);
    bus.write(block + 512, 4, 42);
    bus.write(block + 8, 4, 2);
    bus.write(block + 512, 4, 0);
    bus.write(block + 8, 4, 1);
    assert(bus.read(block + 512, 4) == 42);
    bus.write(block + 4, 4, 2);
    bus.write(block + 8, 4, 1);
    assert(bus.read(block + 8, 4) == 1);
    assert(bus.read(block + 512, 4) == 0);
    bus.write(block + 8, 4, 3);
    assert(bus.read(block + 8, 4) == 0);
    using namespace std::chrono_literals;
    auto origin = std::chrono::steady_clock::time_point{};
    GuestClock clock(origin);
    clock.pause(origin + 3s);
    clock.pause(origin + 7s);
    assert(clock.ticks(origin + 8s) == 3 * frequency);
    clock.resume(origin + 11s);
    clock.resume(origin + 13s);
    assert(clock.ticks(origin + 15s) == 7 * frequency);
    clock.pause(origin + 16s);
    clock.resume(origin + 26s);
    assert(clock.ticks(origin + 27s) == 9 * frequency);
    std::cout << "CPU, trap, timer and sector tests passed\n";
}
