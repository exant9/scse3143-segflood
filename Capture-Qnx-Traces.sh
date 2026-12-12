#!/bin/sh
set -eu
cd "$(dirname "$0")"
command -v tracelogger
for mode in baseline lock-only resolved; do
    tracelogger -s 5 -n 0 -w -A "scenario=$mode" -f "$mode.kev" >"$mode.trace-capture.log" 2>&1 &
    trace_pid=$!
    sleep 1
    if ! ./flood_demo "$mode" 12 >"$mode.trace-run.log" 2>&1; then
        wait "$trace_pid" || true
        cat "$mode.trace-run.log"
        exit 1
    fi
    if ! wait "$trace_pid"; then
        cat "$mode.trace-capture.log"
        exit 1
    fi
    test -s "$mode.kev"
    ls -l "$mode.kev"
    grep '^RESULT' "$mode.trace-run.log"
done
