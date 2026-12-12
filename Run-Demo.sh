#!/bin/sh
set -eu

if [ "$(uname -s)" != QNX ]; then
    echo 'Run this script in the QNX guest.' >&2
    exit 2
fi

cd "$(dirname "$0")"
samples=${1:-12}
for mode in baseline lock-only resolved; do
    log="$mode.qnx.log"
    echo "Running $mode."
    if ! ./flood_demo "$mode" "$samples" >"$log" 2>&1; then
        cat "$log"
        exit 1
    fi
    cat "$log"
done
