#include "vm.hpp"
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <stdexcept>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

namespace minnow {
Disk::~Disk() {
    if (disk >= 0)
        close(disk);
}
void Disk::attach(const std::string &path) {
    disk = open(path.c_str(), O_RDWR | O_NOFOLLOW | O_CLOEXEC);
    struct stat st{};
    if (disk < 0 || fstat(disk, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 ||
        st.st_size % 512 || u64(st.st_size / 512) > UINT32_MAX || flock(disk, LOCK_EX | LOCK_NB))
        throw std::runtime_error("expected an unlocked, sector-aligned raw disk");
    sectors = st.st_size / 512;
}

void Board::poll_io() {
    u8 buf[512];
    pollfd serial{STDIN_FILENO, POLLIN, 0};
    if (input.size() < 4096 && poll(&serial, 1, 0) > 0 && (serial.revents & POLLIN)) {
        auto n = ::read(0, buf, sizeof(buf));
        if (n > 0)
            input.insert(input.end(), buf, buf + n);
    }
    if (network >= 0 && !pending) {
        auto n = recv(network, received.data(), received.size(), MSG_DONTWAIT);
        if (n > 0)
            pending = n;
    }
}

u32 Board::read(u32 addr, int width) {
    if (addr & (width - 1))
        throw Fault{4, addr};
    u32 val = 0;
    if (addr - base < ram.size())
        std::memcpy(&val, ram.data() + (addr - base), width);
    else
        val = mmio(addr, width, false, 0);
    return val & (~0u >> (32 - width * 8));
}

void Board::write(u32 addr, int width, u32 val) {
    if (addr & (width - 1))
        throw Fault{6, addr};
    if (addr - base < ram.size())
        std::memcpy(ram.data() + (addr - base), &val, width);
    else
        mmio(addr, width, true, val & (~0u >> (32 - width * 8)));
}

u32 Board::mmio(u32 addr, int width, bool write, u32 val) {
    if (addr - uart < 8) {
        switch (addr - uart) {
        case 0:
            if (lcr & 128)
                return 1;
            if (write) {
                std::putchar(val & 255);
                return 0;
            }
            if (!input.empty()) {
                auto ch = input.front();
                input.pop_front();
                return ch;
            }
            return 0;
        case 1:
            if (write && !(lcr & 128))
                ier = val;
            return ier;
        case 2:
            return !input.empty() && (ier & 1) ? 4 : (ier & 2) ? 2 : 1;
        case 3:
            if (write)
                lcr = val;
            return lcr;
        case 5:
            return 0x60 | !input.empty();
        case 6:
            return 0xb0;
        case 7:
            if (write)
                scratch = val;
            return scratch;
        default:
            return 0;
        }
    }
    if (addr == 0x100000) {
        if (write && (val == 0x5555 || val == 0x7777))
            off = true;
        return 0;
    }
    if (addr == clint) {
        if (write)
            software_irq = val & 1;
        return software_irq;
    }
    if (addr == clint + 0xbff8)
        return time;
    if (addr == clint + 0xbffc)
        return time >> 32;
    if (addr == clint + 0x4000) {
        if (write)
            deadline = (deadline & ~u64(UINT32_MAX)) | val;
        return deadline;
    }
    if (addr == clint + 0x4004) {
        if (write)
            deadline = (u64(val) << 32) | u32(deadline);
        return deadline >> 32;
    }
    if (addr - block < 1024)
        return system.access(addr, width, write, val);
    if (addr - (block + 0x2000) < 1024)
        return volume.access(addr, width, write, val);
    if (addr == nic)
        return network >= 0;
    if (addr == nic + 4) {
        if (write && val && val <= packet.size() && network >= 0)
            send(network, packet.data(), val, MSG_DONTWAIT | MSG_NOSIGNAL);
        return 0;
    }
    if (addr == nic + 8) {
        if (write)
            pending = 0;
        return pending;
    }
    auto window = [&](u8 *bytes, u32 offset) {
        u32 out = 0;
        if (write)
            std::memcpy(bytes + offset, &val, width);
        else
            std::memcpy(&out, bytes + offset, width);
        return out;
    };
    if (addr - (nic + 512) < packet.size())
        return window(packet.data(), addr - nic - 512);
    if (addr - (nic + 2048) < received.size())
        return window(received.data(), addr - nic - 2048);
    throw Fault{write ? 7u : 5u, addr};
}
u32 Disk::access(u32 addr, int width, bool write, u32 val) {
    u32 offset = addr & 4095;
    if (offset == 0)
        return sectors;
    if (offset == 4) {
        if (write)
            lba = val;
        return lba;
    }
    if (offset == 8) {
        if (write) {
            const off_t pos = off_t(lba) * 512;
            result = 1;
            if (val == 1) {
                if (lba < sectors)
                    result = pread(disk, sector.data(), sector.size(), pos) != 512;
                // Never expose stale bytes on a short read or invalid sector.
                if (result)
                    sector.fill(0);
            } else if (val == 2 && lba < sectors) {
                result = pwrite(disk, sector.data(), sector.size(), pos) != 512;
            } else if (val == 3 && disk >= 0) {
                // A flush applies to the whole disk even after a failed seek.
                result = fdatasync(disk) != 0;
            }
        }
        return result;
    }
    if (offset >= 512 && offset + width <= 1024) {
        if (write)
            std::memcpy(sector.data() + (offset - 512), &val, width);
        else
            std::memcpy(&val, sector.data() + (offset - 512), width);
        return val;
    }
    throw Fault{write ? 7u : 5u, addr};
}
} // namespace minnow
