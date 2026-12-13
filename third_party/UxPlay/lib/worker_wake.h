/* QiScreen: interruptible socket waits for the HarmonyOS and macOS POSIX builds.
 * A byte remains pending even if Stop races the worker entering poll(). Only the
 * owner closes the descriptors, after joining the worker. */
#ifndef QISCREEN_WORKER_WAKE_H
#define QISCREEN_WORKER_WAKE_H
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

typedef struct { int read_fd, write_fd; } worker_wake_t;

static inline int worker_wake_init(worker_wake_t *wake) {
    int fds[2];
    if (pipe(fds) < 0) return -1;
    for (int i = 0; i < 2; ++i) {
        int flags = fcntl(fds[i], F_GETFL, 0);
        if (flags < 0 || fcntl(fds[i], F_SETFL, flags | O_NONBLOCK) < 0 ||
            fcntl(fds[i], F_SETFD, FD_CLOEXEC) < 0) {
            close(fds[0]); close(fds[1]); return -1;
        }
    }
    wake->read_fd = fds[0];
    wake->write_fd = fds[1];
    return 0;
}
static inline void worker_wake_signal(const worker_wake_t *wake) {
    const char byte = 1;
    while (write(wake->write_fd, &byte, 1) < 0 && errno == EINTR) {}
}
static inline void worker_wake_drain(const worker_wake_t *wake) {
    char buf[64];
    ssize_t n;
    do { n = read(wake->read_fd, buf, sizeof(buf)); } while (n > 0 || (n < 0 && errno == EINTR));
}
static inline void worker_wake_destroy(worker_wake_t *wake) {
    close(wake->read_fd);
    close(wake->write_fd);
}
/* Return a bit mask of ready sockets, 0 on timeout, -1 on wake, -2 on error.
 * HUP is readable: recv() must see EOF and release the accepted socket. */
static inline int worker_wait(const worker_wake_t *wake, int first, int second, int timeout_ms) {
    struct pollfd fds[] = {{wake->read_fd, POLLIN, 0}, {first, POLLIN, 0}, {second, POLLIN, 0}};
    int count;
    do { count = poll(fds, 3, timeout_ms); } while (count < 0 && errno == EINTR);
    if (count < 0 || ((fds[1].revents | fds[2].revents) & POLLNVAL)) return -2;
    if (fds[0].revents) return -1;
    return (fds[1].revents ? 1 : 0) | (fds[2].revents ? 2 : 0);
}
#endif
