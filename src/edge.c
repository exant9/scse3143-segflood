#include "flood.h"
#include "cpu_profile.h"
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <semaphore.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

enum { SENSOR, ARCHIVER, LOAD, ACTUATOR, WORKER_COUNT };
enum {
    SENSOR_START, SENSOR_STAGED, SENSOR_FINISH, SENSOR_COMMITTED,
    ARCHIVE_START, ARCHIVE_HELD, ARCHIVE_RELEASE, ARCHIVE_DONE,
    LOAD_START, LOAD_DONE, CONTROL_START, CONTROL_DONE, GATE_COUNT
};

typedef struct {
    int32_t begin_tag;
    int32_t end_tag;
    int32_t water_cm;
    int32_t rain_mm_h;
} Frame;

typedef struct {
    Mode mode;
    bool contested;
    bool stop;
    int32_t sequence;
    int64_t release_ns;
    Frame ring[RING_SIZE];
    Record decision;
    pthread_mutex_t ring_lock;
    sem_t gates[GATE_COUNT];
} Edge;

static void notify(Edge *edge, int gate)
{
    if (sem_post(&edge->gates[gate]) == -1)
        require(errno, "sem_post");
}

static void await(Edge *edge, int gate)
{
    while (sem_wait(&edge->gates[gate]) == -1)
        if (errno != EINTR)
            require(errno, "sem_wait");
}

static void lock_ring(Edge *edge)
{
    require(pthread_mutex_lock(&edge->ring_lock), "pthread_mutex_lock");
}

static void unlock_ring(Edge *edge)
{
    require(pthread_mutex_unlock(&edge->ring_lock), "pthread_mutex_unlock");
}

static void burn_cpu(int ms)
{
    struct timespec ts;
    int64_t elapsed;
    clockid_t clock_id;
    require(pthread_getcpuclockid(pthread_self(), &clock_id), "pthread_getcpuclockid");
    if (clock_gettime(clock_id, &ts) == -1)
        require(errno, "thread CPU clock");
    int64_t start = (int64_t)ts.tv_sec * 1000000000 + ts.tv_nsec;
    do {
        if (clock_gettime(clock_id, &ts) == -1)
            require(errno, "thread CPU clock");
        elapsed = (int64_t)ts.tv_sec * 1000000000 + ts.tv_nsec - start;
    } while (elapsed < (int64_t)ms * 1000000);
}

static Frame *current_frame(Edge *edge)
{
    return &edge->ring[(edge->sequence - 1) % RING_SIZE];
}

static void *sensor(void *argument)
{
    Edge *edge = argument;
    CPU_PROFILE(cpu);
    for (;;) {
        await(edge, SENSOR_START);
        if (edge->stop) {
            cpu_save(&cpu, "sensor.cpu.csv");
            return NULL;
        }
        cpu_begin(&cpu);
        Frame *frame = current_frame(edge);
        lock_ring(edge);
        frame->begin_tag = edge->sequence;
        frame->water_cm = edge->contested ? 92 + edge->sequence % 12 : 35 + edge->sequence % 25;
        if (edge->mode == BASELINE && edge->contested) {
            unlock_ring(edge);
            notify(edge, SENSOR_STAGED);
            await(edge, SENSOR_FINISH);
            lock_ring(edge);
        }
        frame->rain_mm_h = edge->contested ? 42 : 12 + edge->sequence % 10;
        frame->end_tag = edge->sequence;
        unlock_ring(edge);
        notify(edge, SENSOR_COMMITTED);
        cpu_end(&cpu);
    }
}

static void *archiver(void *argument)
{
    Edge *edge = argument;
    CPU_PROFILE(cpu);
    for (;;) {
        await(edge, ARCHIVE_START);
        if (edge->stop) {
            cpu_save(&cpu, "archiver.cpu.csv");
            return NULL;
        }
        cpu_begin(&cpu);
        lock_ring(edge);
        notify(edge, ARCHIVE_HELD);
        await(edge, ARCHIVE_RELEASE);
        burn_cpu(HOLD_MS);
        unlock_ring(edge);
        notify(edge, ARCHIVE_DONE);
        cpu_end(&cpu);
    }
}

static void *load_worker(void *argument)
{
    Edge *edge = argument;
    CPU_PROFILE(cpu);
    for (;;) {
        await(edge, LOAD_START);
        if (edge->stop) {
            cpu_save(&cpu, "load.cpu.csv");
            return NULL;
        }
        cpu_begin(&cpu);
        burn_cpu(LOAD_MS);
        notify(edge, LOAD_DONE);
        cpu_end(&cpu);
    }
}

static void *actuator(void *argument)
{
    Edge *edge = argument;
    CPU_PROFILE(cpu);
    for (;;) {
        await(edge, CONTROL_START);
        if (edge->stop) {
            cpu_save(&cpu, "actuator.cpu.csv");
            return NULL;
        }
        cpu_begin(&cpu);
        Frame frame;
        const bool split = edge->mode == BASELINE && edge->contested;
        if (split)
            frame = *current_frame(edge);

        if (edge->contested) {
            notify(edge, ARCHIVE_RELEASE);
            notify(edge, LOAD_START);
        }
        const int64_t request = time_ns();
        lock_ring(edge);
        const int64_t acquired = time_ns();
        if (!split)
            frame = *current_frame(edge);
        unlock_ring(edge);

        edge->decision = (Record){
            .sequence = edge->sequence,
            .begin_tag = frame.begin_tag,
            .end_tag = frame.end_tag,
            .water_cm = frame.water_cm,
            .rain_mm_h = frame.rain_mm_h,
            .alert = frame.begin_tag == frame.end_tag &&
                frame.water_cm >= ALERT_LEVEL_CM && frame.rain_mm_h >= ALERT_RAIN_MM_H,
            .release_ns = edge->release_ns,
            .lock_request_ns = request,
            .lock_acquired_ns = acquired,
            .decision_ns = time_ns(),
        };
        notify(edge, CONTROL_DONE);
        cpu_end(&cpu);
    }
}

void edge_run(Pipeline pipeline, Mode mode, unsigned samples, bool host_check)
{
    Edge edge = {.mode = mode};
    pthread_mutexattr_t mutex_attr;
    require(pthread_mutexattr_init(&mutex_attr), "mutexattr_init");
    require(pthread_mutexattr_setprotocol(&mutex_attr,
        mode == RESOLVED ? PTHREAD_PRIO_INHERIT : PTHREAD_PRIO_NONE), "mutex protocol");
    require(pthread_mutex_init(&edge.ring_lock, &mutex_attr), "mutex_init");
    require(pthread_mutexattr_destroy(&mutex_attr), "mutexattr_destroy");
    for (int i = 0; i < GATE_COUNT; ++i)
        if (sem_init(&edge.gates[i], 0, 0) == -1)
            require(errno, "sem_init");

    sigset_t ticks;
    sigemptyset(&ticks);
    sigaddset(&ticks, SIGUSR1);
    require(pthread_sigmask(SIG_BLOCK, &ticks, NULL), "block timer signal");

    static void *(*const workers[])(void *) = {sensor, archiver, load_worker, actuator};
    static const int priorities[] = {16, 12, 18, 24};
    pthread_t threads[WORKER_COUNT];
    for (int i = 0; i < WORKER_COUNT; ++i) {
        pthread_attr_t attr;
        require(pthread_attr_init(&attr), "pthread_attr_init");
        if (!host_check) {
            struct sched_param priority = {.sched_priority = priorities[i]};
            require(pthread_attr_setinheritsched(&attr, PTHREAD_EXPLICIT_SCHED), "explicit scheduling");
            require(pthread_attr_setschedpolicy(&attr, SCHED_FIFO), "SCHED_FIFO");
            require(pthread_attr_setschedparam(&attr, &priority), "worker priority");
        }
        require(pthread_create(&threads[i], &attr, workers[i], &edge), "pthread_create");
        require(pthread_attr_destroy(&attr), "pthread_attr_destroy");
    }

    CPU_PROFILE(cpu);
    timer_t timer;
    struct sigevent event = {.sigev_notify = SIGEV_SIGNAL, .sigev_signo = SIGUSR1};
    if (timer_create(CLOCK_MONOTONIC, &event, &timer) == -1)
        require(errno, "timer_create");
    const struct timespec period = {.tv_nsec = PERIOD_MS * 1000000L};
    const struct itimerspec schedule = {.it_value = period, .it_interval = period};
    if (timer_settime(timer, 0, &schedule, NULL) == -1)
        require(errno, "timer_settime");

    for (unsigned i = 1; i <= samples; ++i) {
        int signal_number;
        require(sigwait(&ticks, &signal_number), "wait for sampling tick");
        cpu_begin(&cpu);
        int overrun = timer_getoverrun(timer);
        if (overrun == -1)
            require(errno, "timer_getoverrun");
        if (overrun > 0)
            fprintf(stderr, "Timer overrun at sample %u: %d extra tick(s)\n", i, overrun);
        edge.release_ns = time_ns();
        edge.sequence = (int32_t)i;
        edge.contested = (i % 3 == 0);
        notify(&edge, SENSOR_START);
        const bool split = mode == BASELINE && edge.contested;
        await(&edge, split ? SENSOR_STAGED : SENSOR_COMMITTED);
        if (edge.contested) {
            notify(&edge, ARCHIVE_START);
            await(&edge, ARCHIVE_HELD);
        }
        notify(&edge, CONTROL_START);
        await(&edge, CONTROL_DONE);
        if (split) {
            notify(&edge, SENSOR_FINISH);
            await(&edge, SENSOR_COMMITTED);
        }
        pipeline_send(pipeline, &edge.decision);
        if (edge.contested) {
            await(&edge, LOAD_DONE);
            await(&edge, ARCHIVE_DONE);
        }
        cpu_end(&cpu);
    }
    cpu_save(&cpu, "dispatcher.cpu.csv");
    if (timer_delete(timer) == -1)
        require(errno, "timer_delete");
    edge.stop = true;
    notify(&edge, SENSOR_START);
    notify(&edge, ARCHIVE_START);
    notify(&edge, LOAD_START);
    notify(&edge, CONTROL_START);
    for (int i = 0; i < WORKER_COUNT; ++i)
        require(pthread_join(threads[i], NULL), "pthread_join");
    require(pthread_mutex_destroy(&edge.ring_lock), "mutex_destroy");
    for (int i = 0; i < GATE_COUNT; ++i)
        if (sem_destroy(&edge.gates[i]) == -1)
            require(errno, "sem_destroy");
}
