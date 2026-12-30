#include "vm.hpp"
#include <algorithm>
#include <bit>
#include <cstring>
#include <stdexcept>

namespace minnow {
static_assert(std::endian::native == std::endian::little);
static constexpr u32 status = 0x300, ie = 0x304, tvec = 0x305, epc = 0x341, ip = 0x344;
static constexpr u32 mie = 8, mpie = 128, mpp = 3 << 11, timer = 128;
static u32 sext(u32 n, int bits) {
    const u32 sign = 1u << (bits - 1);
    return (n ^ sign) - sign;
}

u32 Cpu::csr(u32 id, u32 ins, bool modifying) {
    if ((id >> 8 & 3) > privilege || (modifying && (id >> 10) == 3))
        throw Fault{2, ins};
    switch (id) {
    case 0x301:
        return 0x40101101; // RV32, U, M, I, A
    case 0xC00:
    case 0xB00:
        return cycles;
    case 0xC80:
    case 0xB80:
        return cycles >> 32;
    case 0xC01:
        return bus.time;
    case 0xC81:
        return bus.time >> 32;
    case 0xC02:
    case 0xB02:
        return retired;
    case 0xC82:
    case 0xB82:
        return retired >> 32;
    case 0xf11:
    case 0xf12:
    case 0xf13:
    case 0xf14:
    case 0xf15:
        return 0;
    case status:
    case ie:
    case tvec:
    case ip:
    case 0x306:
    case 0x310:
    case 0x340:
    case epc:
    case 0x342:
    case 0x343:
        return regs[id];
    default:
        throw Fault{2, ins};
    }
}

void Cpu::trap(u32 cause, u32 value) {
    u32 &s = regs[status];
    s = (s & ~(mie | mpie | mpp)) | ((s & mie) << 4) | privilege << 11;
    regs[epc] = pc;
    regs[0x342] = cause;
    regs[0x343] = value;
    privilege = 3;
    reservation = 0;
    pc = regs[tvec] & ~3u;
    if (!pc)
        throw std::runtime_error("unhandled trap " + std::to_string(cause) +
                                 " at pc=" + std::to_string(regs[epc]));
    if ((cause >> 31) && (regs[tvec] & 3) == 1)
        pc += 4 * cause;
}

static u32 muldiv(u32 f, u32 a, u32 b) {
    switch (f) {
    case 0:
        return a * b;
    case 1:
        return (i64(i32(a)) * i32(b)) >> 32;
    case 2:
        return (i64(i32(a)) * i64(b)) >> 32;
    case 3:
        return (u64(a) * b) >> 32;
    case 4:
        return b ? u32(i64(i32(a)) / i32(b)) : ~0u;
    case 5:
        return b ? a / b : ~0u;
    case 6:
        return b ? u32(i64(i32(a)) % i32(b)) : a;
    default:
        return b ? a % b : a;
    }
}

void Cpu::execute(u32 ins) {
    const u32 op = ins & 127, rd = ins >> 7 & 31, f = ins >> 12 & 7;
    const u32 rs = ins >> 15 & 31, a = x[rs], b = x[ins >> 20 & 31], top = ins >> 25;
    const u32 imm = sext(ins >> 20, 12);
    u32 next = pc + 4, v = 0;
    bool commit = true;
    const Fault illegal{2, ins};
    switch (op) {
    case 0x37:
        v = ins & ~4095u;
        break;
    case 0x17:
        v = pc + (ins & ~4095u);
        break;
    case 0x6f:
        v = next;
        next = pc + sext((ins >> 31 << 20) | (ins & 0xff000) | ((ins >> 20 & 1) << 11) |
                             ((ins >> 21 & 1023) << 1),
                         21);
        break;
    case 0x67:
        if (f)
            throw illegal;
        v = next;
        next = (a + imm) & ~1u;
        break;
    case 0x63: {
        bool take;
        switch (f >> 1) {
        case 0:
            take = a == b;
            break;
        case 2:
            take = i32(a) < i32(b);
            break;
        case 3:
            take = a < b;
            break;
        default:
            throw illegal;
        }
        if (take != bool(f & 1))
            next =
                pc + sext((ins >> 31 << 12) | ((rd & 1) << 11) | ((top & 63) << 5) | (rd & 30), 13);
        commit = false;
        break;
    }
    case 0x03: {
        if (f == 3 || f > 5)
            throw illegal;
        int width = 1 << (f & 3);
        v = bus.read(a + imm, width);
        if (f < 2)
            v = sext(v, width * 8);
        break;
    }
    case 0x23:
        if (f > 2)
            throw illegal;
        bus.write(a + sext((top << 5) | rd, 12), 1 << f, b);
        reservation = 0;
        commit = false;
        break;
    case 0x33:
    case 0x13: {
        const bool reg = op == 0x33;
        if (reg && top == 1) {
            v = muldiv(f, a, b);
            break;
        }
        if (reg && top && !(top == 32 && (f == 0 || f == 5)))
            throw illegal;
        u32 d = reg ? b : imm;
        switch (f) {
        case 0:
            v = (reg && top) ? a - d : a + d;
            break;
        case 1:
            if (top)
                throw illegal;
            v = a << (d & 31);
            break;
        case 2:
            v = i32(a) < i32(d);
            break;
        case 3:
            v = a < d;
            break;
        case 4:
            v = a ^ d;
            break;
        case 5:
            if (top && top != 32)
                throw illegal;
            v = top ? u32(i32(a) >> (d & 31)) : a >> (d & 31);
            break;
        case 6:
            v = a | d;
            break;
        case 7:
            v = a & d;
            break;
        }
        break;
    }
    case 0x0f:
        if (f > 1)
            throw illegal;
        commit = false;
        break;
    case 0x2f: {
        const u32 fun = ins >> 27;
        if (f != 2 || (fun == 2 && (ins >> 20 & 31)))
            throw illegal;
        if (a & 3)
            throw Fault{fun == 2 ? 4u : 6u, a};
        if (a - base >= bus.ram.size())
            throw Fault{fun == 2 ? 5u : 7u, a};
        const u32 old = bus.read(a, 4);
        v = old;
        u32 data = b;
        switch (fun) {
        case 0:
            data = old + b;
            break;
        case 1:
            break;
        case 2:
            reservation = a;
            break;
        case 3:
            v = reservation != a;
            break;
        case 4:
            data = old ^ b;
            break;
        case 8:
            data = old | b;
            break;
        case 12:
            data = old & b;
            break;
        case 16:
            data = std::min(i32(old), i32(b));
            break;
        case 20:
            data = std::max(i32(old), i32(b));
            break;
        case 24:
            data = std::min(old, b);
            break;
        case 28:
            data = std::max(old, b);
            break;
        default:
            throw illegal;
        }
        if (fun != 2) {
            if (fun != 3 || !v)
                bus.write(a, 4, data);
            reservation = 0;
        }
        break;
    }
    case 0x73: {
        const u32 id = ins >> 20;
        if (!f) {
            commit = false;
            if (ins == 0x73)
                throw Fault{8 + privilege, 0};
            if (ins == 0x100073)
                throw Fault{3, pc};
            if (privilege != 3)
                throw illegal;
            if (ins == 0x10500073)
                bus.idle = true;
            else if (ins == 0x30200073) {
                auto &s = regs[status];
                privilege = (s & mpp) >> 11;
                s = (s & ~(mpp | mie)) | mpie | ((s & mpie) >> 4);
                next = regs[epc];
            } else
                throw illegal;
        } else {
            if (f == 4)
                throw illegal;
            const bool write = (f & 3) == 1 || rs;
            v = csr(id, ins, write);
            if (write) {
                u32 data = f >= 5 ? rs : a;
                if ((f & 3) == 2)
                    data |= v;
                if ((f & 3) == 3)
                    data = v & ~data;
                if (id == epc)
                    data &= ~3u;
                if (id != ip)
                    regs[id] = data;
            }
        }
        break;
    }
    default:
        throw illegal;
    }
    if (next & 3)
        throw Fault{0, next};
    if (commit && rd)
        x[rd] = v;
    pc = next;
    retired++;
    // Linux briefly enables MIE between WFI and its next critical section.
    if (op == 0x73)
        interrupts();
}

void Cpu::step() {
    cycles++;
    try {
        const u32 off = pc - base;
        if (pc & 3)
            throw Fault{0, pc};
        if (off >= bus.ram.size())
            throw Fault{1, pc};
        u32 inst;
        std::memcpy(&inst, bus.ram.data() + off, 4);
        execute(inst);
    } catch (const Fault &f) {
        trap(f.cause, f.value);
    }
}

void Cpu::interrupts() {
    regs[ip] = (bus.time >= bus.deadline ? timer : 0) | (bus.software_irq ? 8 : 0);
    const u32 ready = regs[ip] & regs[ie];
    if (ready) {
        bus.idle = false;
        if (privilege != 3 || (regs[status] & mie))
            trap(0x80000000 | (ready & 8 ? 3 : 7), 0);
    }
}

void Cpu::batch(u32 n) {
    interrupts();
    while (n-- && !bus.off && !bus.idle)
        step();
}
} // namespace minnow
