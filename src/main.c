#include "flood.h"
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

void require(int status, const char *operation)
{
    if (status != 0) {
        fprintf(stderr, "%s: %s\n", operation, strerror(status));
        exit(EXIT_FAILURE);
    }
}

int64_t time_ns(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) == -1)
        require(errno, "clock_gettime");
    return (int64_t)now.tv_sec * 1000000000 + now.tv_nsec;
}

bool read_exact(int fd, void *data, size_t bytes)
{
    unsigned char *cursor = data;
    while (bytes > 0) {
        ssize_t count = read(fd, cursor, bytes);
        if (count == 0)
            return false;
        if (count == -1 && errno == EINTR)
            continue;
        if (count == -1)
            require(errno, "read");
        cursor += count;
        bytes -= (size_t)count;
    }
    return true;
}

void write_exact(int fd, const void *data, size_t bytes)
{
    const unsigned char *cursor = data;
    while (bytes > 0) {
        ssize_t count = write(fd, cursor, bytes);
        if (count == -1 && errno == EINTR)
            continue;
        if (count <= 0)
            require(count < 0 ? errno : EIO, "write");
        cursor += count;
        bytes -= (size_t)count;
    }
}

const char *mode_name(Mode mode)
{
    static const char *const names[] = {"baseline", "lock-only", "resolved"};
    return names[mode];
}

int main(int argc, char **argv)
{
    if (argc < 2 || argc > 3) {
        fprintf(stderr, "usage: %s baseline|lock-only|resolved [sample-count]\n", argv[0]);
        return EXIT_FAILURE;
    }
    Mode mode;
    for (mode = BASELINE; mode <= RESOLVED; ++mode)
        if (strcmp(argv[1], mode_name(mode)) == 0)
            break;
    if (mode > RESOLVED)
        require(EINVAL, "unknown mode");

    unsigned samples = 12;
    if (argc == 3) {
        char *end;
        unsigned long value = strtoul(argv[2], &end, 10);
        if (end == argv[2] || *end != '\0' || value < 1 || value > MAX_SAMPLES)
            require(EINVAL, "sample-count must be 1 to 100");
        samples = (unsigned)value;
    }

#ifdef __QNXNTO__
    const bool host_check = false;
    if (sysconf(_SC_NPROCESSORS_ONLN) != 1) {
        fprintf(stderr, "Set the dedicated QNX VM to one virtual CPU, then restart it.\n");
        return EXIT_FAILURE;
    }
#else
    const bool host_check = true;
#endif
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (signal(SIGPIPE, SIG_IGN) == SIG_ERR)
        require(errno, "ignore SIGPIPE");
    Pipeline pipeline = pipeline_start(mode, host_check);
#if defined(FLOOD_HOST_FIFO_CHECK) && !defined(__QNXNTO__)
    edge_run(pipeline, mode, samples, false);
#else
    edge_run(pipeline, mode, samples, host_check);
#endif
    pipeline_stop(pipeline);
    return EXIT_SUCCESS;
}
