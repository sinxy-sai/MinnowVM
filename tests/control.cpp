// Exercise the same inherited control channel as a host supervisor.
#include <cassert>
#include <cstdio>
#include <fcntl.h>
#include <initializer_list>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

static void exercise(bool valid, bool pause) {
    int fds[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    int pid = fork();
    assert(pid >= 0);
    if (pid == 0) {
        close(fds[0]);
        assert(dup2(fds[1], 3) == 3);
        int null = open("/dev/null", O_RDWR);
        assert(null >= 0 && dup2(null, 0) == 0 && dup2(null, 1) == 1);
        execl("build/minnowvm", "minnowvm", "--kernel",
              valid ? "build/harbor.bin" : "build/.invalid-guest", "--control-fd", "3", "--memory",
              "2", "--managed", nullptr);
        _exit(127);
    }
    close(fds[1]);
    char c = 0;
    if (valid) {
        assert(read(fds[0], &c, 1) == 1 && c == 'R');
        for (char command : {'P', 'C', 'P'}) {
            assert(write(fds[0], &command, 1) == 1);
            assert(read(fds[0], &c, 1) == 1 && c == command);
        }
        if (!pause) {
            assert(write(fds[0], "C", 1) == 1);
            assert(read(fds[0], &c, 1) == 1 && c == 'C');
        }
    } else {
        assert(read(fds[0], &c, 1) == 0);
    }
    close(fds[0]);
    int status;
    assert(waitpid(pid, &status, 0) == pid);
    assert(WIFEXITED(status) && WEXITSTATUS(status) == 1);
}
int main() {
    auto f = fopen("build/.invalid-guest", "wb");
    assert(f && fwrite("\0\0\0\0", 1, 4, f) == 4 && !fclose(f));
    exercise(false, false);
    unlink("build/.invalid-guest");
    exercise(true, true);
    exercise(true, false);
    puts("startup, pause, resume and supervisor loss passed");
}
