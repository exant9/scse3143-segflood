"""Summarise flood_demo kernel traces decoded by QNX traceprinter.

Usage:  python -X utf8 Analyze-Traces.py MODE=DECODED.txt [MODE=DECODED.txt ...]

For the edge process (the flood_demo parent), every time the actuator thread enters the MUTEX
state the script looks at the next edge-process thread events and reports which thread the
kernel runs first while the actuator waits, and at what priority:
  - lock-only / baseline (PTHREAD_PRIO_NONE): the medium load thread runs first at 18,
    so the low-priority lock owner (archiver, 12) is delayed - priority inversion;
  - resolved (PTHREAD_PRIO_INHERIT): the archiver runs first at the actuator's priority 24
    (priority inheritance boost), finishes its critical section and releases the mutex.
Block durations are NOT taken from the trace: the busy loops flood the trace with CLOCK_TIME
kernel calls and tracelogger drops buffers (see the DROPPED count), so timing comes from the
program's mono_ns timestamps instead. Thread roles come from the base FIFO priorities in edge.c:
actuator 24, load 18, sensor 16, archiver 12, dispatcher/main 10.
"""
import re
import sys

EVENT = re.compile(r"^t:0x([0-9a-f]+) CPU:\d+ (\w+)\s*:(\w+)\s*(.*)$")
STATE = re.compile(r"pid:(\d+) tid:(\d+) priority:(\d+) policy:(\d+)")
ROLES = {24: "actuator", 18: "load", 16: "sensor", 12: "archiver", 10: "dispatcher"}


def parse(path):
    cps, events, procs, dropped = None, [], {}, 0
    lines = open(path, encoding="utf-8", errors="replace").read().splitlines()
    high, last = 0, None
    i = 0
    while i < len(lines):
        line = lines[i]
        if "TRACE_CYCLES_PER_SEC::" in line:
            cps = int(line.split("::")[1])
        m = EVENT.match(line)
        if m:
            lsb = int(m.group(1), 16)
            if last is not None and lsb < last:
                high += 1 << 32          # 32-bit cycle counter wrapped
            last = lsb
            cycles = high + lsb
            cls, name, rest = m.group(2), m.group(3), m.group(4)
            dropped += name == "DROPPED"
            if name == "PROCCREATE_NAME":
                info = {}
                j = i + 1
                while j < len(lines) and not lines[j].startswith("t:"):
                    k, _, v = lines[j].strip().partition(":")
                    info[k] = v
                    j += 1
                if "flood_demo" in info.get("name", ""):
                    procs[int(info["pid"])] = int(info["ppid"])
            s = STATE.search(rest)
            if cls == "THREAD" and s:
                events.append((cycles, name, int(s.group(1)), int(s.group(2)), int(s.group(3))))
        i += 1
    if cps is None:
        raise SystemExit(f"{path}: no TRACE_CYCLES_PER_SEC header")
    edges = [pid for pid, ppid in procs.items() if ppid not in procs]
    if len(edges) != 1:
        raise SystemExit(f"{path}: expected one flood_demo parent process, found {edges}")
    return cps, events, edges[0], dropped


def analyse(mode, path):
    cps, events, edge, dropped = parse(path)
    ms = lambda c: c * 1000.0 / cps
    mine = [e for e in events if e[2] == edge]
    base = {}
    for _, _, _, tid, prio in mine:
        base[tid] = min(prio, base.get(tid, 99))
    role = {tid: ROLES.get(p, f"tid{tid}") for tid, p in base.items()}
    actuator = next(t for t, r in role.items() if r == "actuator")
    archiver = next((t for t, r in role.items() if r == "archiver"), None)
    load = next((t for t, r in role.items() if r == "load"), None)

    blocks = []
    for idx, (c0, name, _, tid, _) in enumerate(mine):
        if tid != actuator or name != "THMUTEX":
            continue
        window = mine[idx:idx + 8]
        first_run = next((e for e in window[1:] if e[1] == "THRUNNING"), None)
        boosted = any(e[3] == archiver and e[4] == 24 for e in window)
        blocks.append({"start": c0, "first_run": first_run, "boost": boosted, "window": window})

    print(f"## {mode}: {path}")
    print(f"edge pid {edge}; roles: " + ", ".join(f"tid {t}={role[t]} (base {base[t]})" for t in sorted(role)))
    print(f"tracelogger DROPPED markers in this trace: {dropped}")
    boost_events = sum(1 for e in mine if e[3] == archiver and e[4] == 24)
    print(f"archiver events at priority 24 (inheritance boost) in the whole trace: {boost_events}")
    if not blocks:
        print("No actuator MUTEX block found in this trace.\n")
        return
    firsts = {}
    for b in blocks:
        fr = b["first_run"]
        key = f"{role[fr[3]]}@{fr[4]}" if fr else "not captured"
        firsts[key] = firsts.get(key, 0) + 1
    print(f"actuator MUTEX blocks: {len(blocks)}; first edge thread to run while the actuator waits: "
          + ", ".join(f"{k} x{v}" for k, v in firsts.items())
          + f"; blocks with archiver boosted to 24: {sum(b['boost'] for b in blocks)}")
    print("First block, edge-process thread events in the first 5 ms (time relative to the actuator entering MUTEX):")
    first = blocks[0]
    for c, name, _, tid, prio in first["window"]:
        if ms(c - first["start"]) > 5.0:
            break
        note = ""
        if tid == archiver and prio == 24:
            note = "   <-- archiver running at inherited priority 24"
        elif tid == actuator and name == "THMUTEX":
            note = "   <-- actuator blocked on the ring mutex"
        elif tid == load and name == "THRUNNING":
            note = "   <-- medium load takes the CPU while the lock owner waits"
        elif tid == archiver and name == "THRUNNING":
            note = "   <-- archiver (lock owner) runs at its own priority"
        elif tid == actuator and name == "THRUNNING":
            note = "   <-- actuator runs again"
        print(f"  +{ms(c - first['start']):9.3f} ms  {name:<10} {role[tid]:<10} (tid {tid}) priority {prio}{note}")
    print()


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    for arg in sys.argv[1:]:
        mode, path = arg.split("=", 1)
        analyse(mode, path)


if __name__ == "__main__":
    main()
