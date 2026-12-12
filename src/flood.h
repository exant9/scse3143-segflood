#ifndef FLOOD_H
#define FLOOD_H

#define _POSIX_C_SOURCE 200809L
#define _QNX_SOURCE 1
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    MAX_SAMPLES = 100,
    PERIOD_MS = 200,
    DEADLINE_MS = 20,
    HOLD_MS = 3,
    LOAD_MS = 45,
    RING_SIZE = 8,
    ALERT_LEVEL_CM = 75,
    ALERT_RAIN_MM_H = 25
};

typedef enum { BASELINE, LOCK_ONLY, RESOLVED } Mode;

typedef struct {
    int32_t sequence;
    int32_t begin_tag;
    int32_t end_tag;
    int32_t water_cm;
    int32_t rain_mm_h;
    int32_t alert;
    int64_t release_ns;
    int64_t lock_request_ns;
    int64_t lock_acquired_ns;
    int64_t decision_ns;
    uint32_t checksum;
} Record;

typedef struct {
    int link;
    int broker_pid;
    int monitor_pid;
} Pipeline;

void require(int status, const char *operation);
int64_t time_ns(void);
bool read_exact(int fd, void *data, size_t bytes);
void write_exact(int fd, const void *data, size_t bytes);
uint32_t checksum(const Record *record);
const char *mode_name(Mode mode);
Pipeline pipeline_start(Mode mode, bool host_check);
void pipeline_send(Pipeline pipeline, Record *record);
void pipeline_stop(Pipeline pipeline);
void edge_run(Pipeline pipeline, Mode mode, unsigned samples, bool host_check);
#endif
