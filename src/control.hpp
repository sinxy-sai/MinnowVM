#pragma once

#include "vm.hpp"
#include <chrono>

namespace minnow {
// No wall time elapses for a guest between the acknowledged P and C commands.
class GuestClock {
    using Clock = std::chrono::steady_clock;
    using Ticks = std::chrono::duration<u64, std::ratio<1, frequency>>;
    Clock::time_point origin;
    Clock::time_point paused_at{};
    bool paused = false;

  public:
    explicit GuestClock(Clock::time_point start = Clock::now()) : origin(start) {}
    void pause(Clock::time_point now = Clock::now()) {
        if (!paused) {
            paused_at = now;
            paused = true;
        }
    }
    void resume(Clock::time_point now = Clock::now()) {
        if (paused) {
            origin += now - paused_at;
            paused = false;
        }
    }
    bool stopped() const { return paused; }
    u64 ticks(Clock::time_point now = Clock::now()) const {
        return std::chrono::duration_cast<Ticks>((paused ? paused_at : now) - origin).count();
    }
};

// The inherited socket is never mapped into the guest or multiplexed with UART.
class Control {
    int fd;
    bool announced = false;
    void reply(char code) const;

  public:
    explicit Control(int fd) : fd(fd) {}
    void boundary(GuestClock &clock);
};
} // namespace minnow
