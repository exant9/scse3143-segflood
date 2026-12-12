#ifndef CPU_PROFILE_H
#define CPU_PROFILE_H

#include "flood.h"

#ifdef FLOOD_PROFILE
#include <errno.h>
#include <inttypes.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <time.h>

/* Only the profiling build records CPU time. Flush after the last job so
   writing the CSV never adds file I/O to a measured interval. */
typedef struct {
    clockid_t clock;
    int priority;
    int64_t start;
    int64_t elapsed[MAX_SAMPLES];
    unsigned count;
} CpuProfile;

static inline void cpu_init(CpuProfile *p)
{
    int policy;
    struct sched_param params;
    require(pthread_getschedparam(pthread_self(), &policy, &params), "read priority");
    p->priority = params.sched_priority;
    p->count = 0;
    require(pthread_getcpuclockid(pthread_self(), &p->clock), "thread CPU clock");
}

static inline int64_t cpu_now(const CpuProfile *p)
{
    struct timespec ts;
    if (clock_gettime(p->clock, &ts) == -1)
        require(errno, "read CPU clock");
    return (int64_t)ts.tv_sec * 1000000000 + ts.tv_nsec;
}

static inline void cpu_begin(CpuProfile *p)
{
    p->start = cpu_now(p);
}

static inline void cpu_end(CpuProfile *p)
{
    int64_t elapsed = cpu_now(p) - p->start;
    if (p->count >= MAX_SAMPLES || elapsed < 0)
        require(ERANGE, "invalid CPU profile");
    p->elapsed[p->count++] = elapsed;
}

static inline void cpu_save(const CpuProfile *p, const char *file)
{
    FILE *out = fopen(file, "w");
    if (!out)
        require(errno, file);
    fprintf(out, "job,base_priority,cpu_ns\n");
    for (unsigned i = 0; i < p->count; ++i)
        fprintf(out, "%u,%d,%" PRId64 "\n", i + 1, p->priority, p->elapsed[i]);
    if (ferror(out) || fclose(out) != 0)
        require(EIO, file);
}

#define CPU_PROFILE(name) CpuProfile name; cpu_init(&name)
#else
#define CPU_PROFILE(name) ((void)0)
#define cpu_begin(p) ((void)0)
#define cpu_end(p) ((void)0)
#define cpu_save(p, file) ((void)0)
#endif
#endif
