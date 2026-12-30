#include "control.hpp"
#include <cerrno>
#include <stdexcept>
#include <sys/socket.h>

namespace minnow {
void Control::reply(char code) const {
    while (send(fd, &code, 1, MSG_NOSIGNAL) != 1) {
        if (errno != EINTR)
            throw std::runtime_error("supervisor disconnected");
    }
}

void Control::boundary(GuestClock &clock) {
    if (fd < 0)
        return;
    if (!announced) {
        reply('R');
        announced = true;
    }
    // Block while paused. Neither UART, network nor the virtual CPU advance.
    for (;;) {
        char command;
        auto n = recv(fd, &command, 1, clock.stopped() ? 0 : MSG_DONTWAIT);
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0 && !clock.stopped() && (errno == EAGAIN || errno == EWOULDBLOCK))
            return;
        if (n != 1)
            throw std::runtime_error("supervisor disconnected");
        if (command == 'P')
            clock.pause();
        else if (command == 'C')
            clock.resume();
        else
            throw std::runtime_error("invalid supervisor command");
        reply(command);
        if (!clock.stopped())
            return;
    }
}
} // namespace minnow
