#include "flood.h"
#include "cpu_profile.h"
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __QNXNTO__
#include <sys/neutrino.h>
#else
#include <sys/socket.h>
#endif

uint32_t checksum(const Record *record)
{
    const uint64_t fields[] = {
        (uint32_t)record->sequence, (uint32_t)record->begin_tag, (uint32_t)record->end_tag,
        (uint32_t)record->water_cm, (uint32_t)record->rain_mm_h, (uint32_t)record->alert,
        (uint64_t)record->release_ns, (uint64_t)record->lock_request_ns,
        (uint64_t)record->lock_acquired_ns, (uint64_t)record->decision_ns
    };
    uint32_t hash = UINT32_C(2166136261);
    for (size_t i = 0; i < sizeof fields / sizeof fields[0]; ++i)
        for (unsigned shift = 0; shift < 64; shift += 8) {
            hash ^= (uint32_t)((fields[i] >> shift) & UINT64_C(255));
            hash *= UINT32_C(16777619);
        }
    return hash;
}

static bool valid_record(const Record *r, int32_t last)
{
    if (r->checksum != checksum(r) || r->sequence != last + 1 ||
        r->sequence > MAX_SAMPLES || r->begin_tag != r->sequence ||
        r->end_tag < 0 || r->end_tag > r->begin_tag ||
        r->water_cm < 0 || r->water_cm > 200 || r->rain_mm_h < 0 || r->rain_mm_h > 200 ||
        r->release_ns <= 0 || r->release_ns > r->lock_request_ns ||
        r->lock_request_ns > r->lock_acquired_ns || r->lock_acquired_ns > r->decision_ns)
        return false;
    const bool alert = r->begin_tag == r->end_tag &&
        r->water_cm >= ALERT_LEVEL_CM && r->rain_mm_h >= ALERT_RAIN_MM_H;
    return r->alert == alert;
}

static void monitor(int input, Mode mode, bool host_check)
{
#ifdef FLOOD_HOST_FIFO_CHECK
    const char *const host_label = "LINUX FIFO CHECK (single CPU, QNX IPC excluded)";
#else
    const char *const host_label = "LINUX FUNCTIONAL CHECK (no real-time priority test)";
#endif
    printf("\nFlood warning SIL | %s | %s\n", mode_name(mode),
           host_check ? host_label : "QNX FIFO");
    printf("Period=%d ms | response deadline=%d ms | edge -> broker -> observer\n",
           PERIOD_MS, DEADLINE_MS);
    printf("sample water rain seq-begin seq-end  lock-ms   resp-ms   data        deadline  action\n");

    CPU_PROFILE(cpu);
    int count = 0, torn = 0, late = 0, alerts = 0;
    int64_t max_response = 0;
    Record record;
    while (read_exact(input, &record, sizeof record)) {
        cpu_begin(&cpu);
        const int64_t response = record.decision_ns - record.release_ns;
        const int64_t wait = record.lock_acquired_ns - record.lock_request_ns;
        const bool mixed = record.begin_tag != record.end_tag;
        const bool missed = response > (int64_t)DEADLINE_MS * 1000000;
        ++count;
        torn += mixed;
        late += missed;
        alerts += record.alert;
        if (response > max_response)
            max_response = response;
        printf("%6" PRId32 " %5" PRId32 " %4" PRId32 " %9" PRId32 " %7" PRId32
            " %8.3f %9.3f   %-10s  %-8s  %s\n",
            record.sequence, record.water_cm, record.rain_mm_h, record.begin_tag, record.end_tag,
            (double)wait / 1e6, (double)response / 1e6, mixed ? "TORN" : "OK",
            missed ? "MISS" : "OK", mixed ? "SUPPRESS" : (record.alert ? "FLOOD ALERT" : "MONITOR"));
        printf("  mono_ns=%" PRId64 ",%" PRId64 ",%" PRId64 ",%" PRId64 "\n",
            record.release_ns, record.lock_request_ns, record.lock_acquired_ns, record.decision_ns);
        cpu_end(&cpu);
    }
    cpu_save(&cpu, "observer.cpu.csv");
    printf("RESULT samples=%d torn=%d deadline_misses=%d alerts=%d max_response_ms=%.3f\n",
           count, torn, late, alerts, (double)max_response / 1e6);
    close(input);
    _exit(count == 0 ? EXIT_FAILURE : EXIT_SUCCESS);
}

static void broker(int channel, int output, int parent)
{
    Record record;
    CPU_PROFILE(cpu);
    int32_t last = 0;
    for (;;) {
#ifdef __QNXNTO__
        union { struct _pulse pulse; Record record; } message;
        struct _msg_info info;
        int receive_id = MsgReceive(channel, &message, sizeof message, &info);
        if (receive_id == -1 && errno == EINTR)
            continue;
        if (receive_id == -1)
            require(errno, "MsgReceive");
        if (receive_id == 0) {
            if (message.pulse.code == _PULSE_CODE_DISCONNECT) {
                ConnectDetach(message.pulse.scoid);
                break;
            }
            continue;
        }
        cpu_begin(&cpu);
        if (info.pid != parent || info.msglen != (int)sizeof record ||
            info.srcmsglen != (int)sizeof record) {
            MsgError(receive_id, EINVAL);
            continue;
        }
        record = message.record;
#else
        (void)parent;
        if (!read_exact(channel, &record, sizeof record))
            break;
        cpu_begin(&cpu);
#endif
        const bool stop = record.sequence == 0 && record.checksum == checksum(&record);
        int status = 0;
        if (!stop) {
            if (valid_record(&record, last)) {
                write_exact(output, &record, sizeof record);
                last = record.sequence;
            } else {
                status = EBADMSG;
            }
        }
#ifdef __QNXNTO__
        if (MsgReply(receive_id, status, NULL, 0) == -1)
            require(errno, "MsgReply");
#else
        write_exact(channel, &status, sizeof status);
#endif
        if (stop)
            break;
        cpu_end(&cpu);
    }
    cpu_save(&cpu, "broker.cpu.csv");
#ifdef __QNXNTO__
    ChannelDestroy(channel);
#else
    close(channel);
#endif
    close(output);
    _exit(last == 0 ? EXIT_FAILURE : EXIT_SUCCESS);
}

static void make_pipe(int ends[2])
{
    if (pipe(ends) == -1)
        require(errno, "pipe");
}

static pid_t spawn(void)
{
    pid_t child = fork();
    if (child == -1)
        require(errno, "fork");
    return child;
}

Pipeline pipeline_start(Mode mode, bool host_check)
{
    int output[2];
    make_pipe(output);
    const pid_t observer = spawn();
    if (observer == 0) {
        close(output[1]);
        monitor(output[0], mode, host_check);
    }
    close(output[0]);

    int endpoint[2];
#ifdef __QNXNTO__
    make_pipe(endpoint);
#else
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, endpoint) == -1)
        require(errno, "socketpair");
#endif
    const pid_t parent = getpid();
    const pid_t server = spawn();
    if (server == 0) {
        close(endpoint[0]);
#ifdef __QNXNTO__
        int channel = ChannelCreate(_NTO_CHF_DISCONNECT | _NTO_CHF_FIXED_PRIORITY);
        if (channel == -1)
            require(errno, "ChannelCreate");
        write_exact(endpoint[1], &channel, sizeof channel);
        close(endpoint[1]);
#else
        int channel = endpoint[1];
#endif
        broker(channel, output[1], parent);
    }
    close(output[1]);
    close(endpoint[1]);

    int link = endpoint[0];
#ifdef __QNXNTO__
    int channel;
    if (!read_exact(endpoint[0], &channel, sizeof channel))
        require(EPIPE, "broker startup");
    close(endpoint[0]);
    link = ConnectAttach(0, server, channel, _NTO_SIDE_CHANNEL, 0);
    if (link == -1)
        require(errno, "ConnectAttach");
#endif
    return (Pipeline){.link = link, .broker_pid = server, .monitor_pid = observer};
}

void pipeline_send(Pipeline pipeline, Record *record)
{
    record->checksum = checksum(record);
    int status;
#ifdef __QNXNTO__
    status = MsgSend(pipeline.link, record, sizeof *record, NULL, 0);
    if (status == -1)
        require(errno, "MsgSend");
#else
    write_exact(pipeline.link, record, sizeof *record);
    if (!read_exact(pipeline.link, &status, sizeof status))
        require(EPIPE, "broker reply");
#endif
    require(status, "broker rejected message");
}

static void wait_for(int pid)
{
    int status;
    while (waitpid(pid, &status, 0) == -1)
        if (errno != EINTR)
            require(errno, "waitpid");
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
        require(EIO, "child process failed");
}

void pipeline_stop(Pipeline pipeline)
{
    Record stop = {0};
    pipeline_send(pipeline, &stop);
#ifdef __QNXNTO__
    ConnectDetach(pipeline.link);
#else
    close(pipeline.link);
#endif
    wait_for(pipeline.broker_pid);
    wait_for(pipeline.monitor_pid);
}
