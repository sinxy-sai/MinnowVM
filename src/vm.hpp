#pragma once
#include <array>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace minnow {
using u8 = uint8_t;
using u32 = uint32_t;
using i32 = int32_t;
using u64 = uint64_t;
using i64 = int64_t;
constexpr u32 base = 0x80000000, uart = 0x10000000, clint = 0x02000000;
constexpr u32 block = uart + 0x1000, nic = uart + 0x2000;
constexpr u32 frequency = 10000000;
struct Fault {
    u32 cause, value;
};
std::vector<u8> make_dtb(u32 ram, const std::string &args);

class Disk {
    std::array<u8, 512> sector{};
    int disk = -1;
    u32 sectors = 0, lba = 0, result = 0;

  public:
    Disk() = default;
    Disk(const Disk &) = delete;
    Disk &operator=(const Disk &) = delete;
    ~Disk();
    void attach(const std::string &path);
    u32 access(u32 offset, int width, bool write, u32 val);
};
class Board {
    Disk system;
    std::array<u8, 1536> packet{}, received{};
    u32 pending = 0;
    u8 lcr = 0, ier = 0, scratch = 0;
    u32 mmio(u32 addr, int width, bool write, u32 val);

  public:
    std::vector<u8> ram;
    int network = -1;
    std::deque<u8> input;
    u64 time = 0, deadline = ~u64(0);
    u32 software_irq = 0;
    bool off = false, idle = false;
    explicit Board(u32 bytes) : ram(bytes) {}
    Board(const Board &) = delete;
    Disk volume;
    void attach(const std::string &path) { system.attach(path); }
    void poll_io();
    u32 read(u32 addr, int width);
    void write(u32 addr, int width, u32 val);
};

class Cpu {
    Board &bus;
    std::array<u32, 4096> regs{};
    u32 privilege = 3, reservation = 0;
    u32 csr(u32 id, u32 instruction, bool modifying);
    void trap(u32 cause, u32 value);
    void interrupts();
    void execute(u32 inst);

  public:
    explicit Cpu(Board &board) : bus(board) {}
    u32 pc = base;
    std::array<u32, 32> x{};
    u64 cycles = 0, retired = 0;
    void step();
    void batch(u32 n);
};
} // namespace minnow
