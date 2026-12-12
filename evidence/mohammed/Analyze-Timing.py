"""Compute response-time statistics from the raw mono_ns timestamps in flood_demo QNX logs.

Usage:  python -X utf8 Analyze-Timing.py OUT_PREFIX LABEL=DIR [LABEL=DIR ...]

Each DIR is searched recursively for baseline.qnx.log, lock-only.qnx.log and resolved.qnx.log
(so a 500-cycle set made of batch1..batch5 is pooled automatically).

Per sample, from mono_ns = release, lock_request, lock_acquired, decision (CLOCK_MONOTONIC, ns):
  response  = decision - release            (the program's 20 ms deadline check uses this)
  lock wait = lock_acquired - lock_request
  pre-lock  = lock_request - release
  post-lock = decision - lock_acquired
A sample is a deadline miss when response > 20 ms (same rule as transport.c).
p99 uses the nearest-rank method: the ceil(0.99 * n)-th smallest value.
These are observed response times on a one-vCPU VirtualBox guest, not a WCET bound.

Writes OUT_PREFIX-samples.csv (one row per sample) and OUT_PREFIX-summary.csv, and prints a
Markdown summary table.
"""
import csv
import math
import re
import sys
from pathlib import Path

DEADLINE_NS = 20_000_000
MODES = ("baseline", "lock-only", "resolved")
ROW = re.compile(
    r"^\s*(?P<sample>\d+)\s+(?P<water>\d+)\s+(?P<rain>\d+)\s+(?P<begin>\d+)\s+(?P<end>\d+)\s+"
    r"(?P<lock_ms>\d+\.\d+)\s+(?P<resp_ms>\d+\.\d+)\s+(?P<data>TORN|OK)\s+(?P<deadline>MISS|OK)\s+"
    r"(?P<action>SUPPRESS|FLOOD ALERT|MONITOR)\s*$")
MONO = re.compile(r"^\s*mono_ns=(\d+),(\d+),(\d+),(\d+)\s*$")
RESULT = re.compile(r"^RESULT samples=(\d+) torn=(\d+) deadline_misses=(\d+) alerts=(\d+) max_response_ms=(\d+\.\d+)$")


def parse_log(path):
    rows, pending, results = [], None, []
    for line in path.read_text(encoding="utf-8-sig").splitlines():
        m = ROW.match(line)
        if m:
            pending = m.groupdict()
            continue
        m = MONO.match(line)
        if m and pending is not None:
            rel, req, acq, dec = (int(x) for x in m.groups())
            if not rel <= req <= acq <= dec:
                raise ValueError(f"timestamps out of order in {path}: {line}")
            sample = int(pending["sample"])
            rows.append({
                "sample": sample,
                "stressed": sample % 3 == 0,
                "water_cm": int(pending["water"]),
                "rain_mm_h": int(pending["rain"]),
                "seq_begin": int(pending["begin"]),
                "seq_end": int(pending["end"]),
                "data": pending["data"],
                "action": pending["action"],
                "printed_deadline": pending["deadline"],
                "release_ns": rel, "lock_request_ns": req, "lock_acquired_ns": acq, "decision_ns": dec,
                "response_ns": dec - rel, "lock_wait_ns": acq - req,
                "pre_lock_ns": req - rel, "post_lock_ns": dec - acq,
            })
            # cross-check the program's own printed values against mono_ns
            if abs((dec - rel) / 1e6 - float(pending["resp_ms"])) > 0.0011:
                raise ValueError(f"printed resp-ms disagrees with mono_ns in {path} sample {sample}")
            if ((dec - rel) > DEADLINE_NS) != (pending["deadline"] == "MISS"):
                raise ValueError(f"printed deadline flag disagrees with mono_ns in {path} sample {sample}")
            pending = None
            continue
        m = RESULT.match(line.strip())
        if m:
            results.append(tuple(m.groups()))
    if len(results) != 1:
        raise ValueError(f"expected exactly one RESULT line in {path}")
    if int(results[0][0]) != len(rows):
        raise ValueError(f"RESULT sample count does not match parsed rows in {path}")
    return rows


def p_nearest(values, q):
    ordered = sorted(values)
    return ordered[max(0, math.ceil(q * len(ordered)) - 1)]


def stats(rows):
    r = [x["response_ns"] / 1e6 for x in rows]
    w = [x["lock_wait_ns"] / 1e6 for x in rows]
    misses = sum(x["response_ns"] > DEADLINE_NS for x in rows)
    return {
        "n": len(rows),
        "torn": sum(x["data"] == "TORN" for x in rows),
        "alerts": sum(x["action"] == "FLOOD ALERT" for x in rows),
        "misses": misses,
        "miss_rate_pct": 100.0 * misses / len(rows) if rows else float("nan"),
        "resp_min_ms": min(r), "resp_mean_ms": sum(r) / len(r), "resp_p99_ms": p_nearest(r, 0.99),
        "resp_max_ms": max(r), "jitter_ms": max(r) - min(r),
        "wait_mean_ms": sum(w) / len(w), "wait_max_ms": max(w),
    }


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    prefix = Path(sys.argv[1])
    sets = [a.split("=", 1) for a in sys.argv[2:]]
    all_rows, summary = [], []
    for label, directory in sets:
        for mode in MODES:
            logs = sorted(Path(directory).rglob(f"{mode}.qnx.log"))
            if not logs:
                raise SystemExit(f"no {mode}.qnx.log under {directory}")
            rows = []
            for run_index, log in enumerate(logs, 1):
                for row in parse_log(log):
                    row.update(set=label, mode=mode, run=run_index, log=str(log))
                    rows.append(row)
            all_rows.extend(rows)
            for subset, subset_rows in (("all", rows),
                                        ("stressed", [x for x in rows if x["stressed"]]),
                                        ("normal", [x for x in rows if not x["stressed"]])):
                if subset_rows:
                    summary.append({"set": label, "mode": mode, "samples": subset, "runs": len(logs),
                                    **stats(subset_rows)})

    sample_fields = ["set", "mode", "run", "sample", "stressed", "water_cm", "rain_mm_h", "seq_begin", "seq_end",
                     "data", "action", "printed_deadline", "release_ns", "lock_request_ns", "lock_acquired_ns",
                     "decision_ns", "response_ns", "lock_wait_ns", "pre_lock_ns", "post_lock_ns", "log"]
    with open(f"{prefix}-samples.csv", "w", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(f, fieldnames=sample_fields)
        writer.writeheader()
        writer.writerows(all_rows)
    summary_fields = list(summary[0].keys())
    with open(f"{prefix}-summary.csv", "w", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(f, fieldnames=summary_fields)
        writer.writeheader()
        for s in summary:
            writer.writerow({k: (f"{v:.3f}" if isinstance(v, float) else v) for k, v in s.items()})

    print("| Set | Mode | Samples | n | Torn | Alerts | Misses | Miss % | Min ms | Mean ms | p99 ms | Max ms "
          "| Jitter ms | Mean wait ms | Max wait ms |")
    print("|---|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|")
    for s in summary:
        print(f"| {s['set']} | {s['mode']} | {s['samples']} | {s['n']} | {s['torn']} | {s['alerts']} | {s['misses']} "
              f"| {s['miss_rate_pct']:.1f} | {s['resp_min_ms']:.3f} | {s['resp_mean_ms']:.3f} | {s['resp_p99_ms']:.3f} "
              f"| {s['resp_max_ms']:.3f} | {s['jitter_ms']:.3f} | {s['wait_mean_ms']:.3f} | {s['wait_max_ms']:.3f} |")


if __name__ == "__main__":
    main()
