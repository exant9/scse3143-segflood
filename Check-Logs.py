"""Check three paired SIL logs and print the measured results."""
import argparse
from pathlib import Path
import re


RESULT = re.compile(
    r"^RESULT samples=(?P<samples>\d+) torn=(?P<torn>\d+) "
    r"deadline_misses=(?P<deadline_misses>\d+) alerts=(?P<alerts>\d+) "
    r"max_response_ms=(?P<max_response_ms>\d+\.\d+)$",
    re.MULTILINE,
)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("platform", choices=["host", "host-fifo", "qnx"])
    parser.add_argument("logs", type=Path, nargs="?", default=Path("."))
    args = parser.parse_args()

    results = {}
    for mode in ("baseline", "lock-only", "resolved"):
        path = args.logs / f"{mode}.{args.platform}.log"
        output = path.read_text(encoding="utf-8-sig")
        match = RESULT.search(output)
        marker = {
            "qnx": "QNX FIFO",
            "host": "LINUX FUNCTIONAL CHECK",
            "host-fifo": "LINUX FIFO CHECK",
        }[args.platform]
        if not match or marker not in output or "Timer overrun" in output:
            parser.error(f"Missing or invalid completed run in {path}")
        result = {k: float(v) if "." in v else int(v) for k, v in match.groupdict().items()}
        rows = [line.split(maxsplit=9) for line in output.splitlines()
                if re.match(r"^\s*\d+\s+", line)]
        if len(rows) != result["samples"]:
            parser.error(f"Sample count does not match the summary in {path}")
        misses = 0
        for number, row in enumerate(rows, 1):
            if len(row) != 10 or row[0] != str(number) or row[8] not in ("OK", "MISS"):
                parser.error(f"Missing or invalid sample {number} in {path}")
            stressed = number % 3 == 0
            expected = "MONITOR"
            if stressed:
                expected = "SUPPRESS" if mode == "baseline" else "FLOOD ALERT"
            if row[9].strip() != expected:
                parser.error(f"Unexpected action for sample {number} in {path}")
            missed = row[8] == "MISS"
            misses += missed
            if args.platform != "host" and stressed and mode != "resolved" and not missed:
                parser.error(f"Missing stress deadline miss for sample {number} in {path}")
        if misses != result["deadline_misses"]:
            parser.error(f"Deadline count does not match the summary in {path}")
        results[mode] = result
        print(mode, match.group())

    baseline, lock_only, resolved = (results[k] for k in results)
    count = baseline["samples"]
    stress = count // 3
    if stress < 1 or count != lock_only["samples"] or count != resolved["samples"]:
        parser.error("Runs must have a matching sample count and at least one stress cycle")
    if baseline["torn"] != stress or baseline["alerts"] != 0:
        parser.error("Baseline did not reproduce and suppress the staged torn frames")
    for run in (lock_only, resolved):
        if run["torn"] != 0 or run["alerts"] != stress:
            parser.error("The locked publication must maintain coherent frames and detect all injected floods")
    if args.platform in ("qnx", "host-fifo"):
        if resolved["deadline_misses"] != 0:
            parser.error("At least one deadline was missed in resolved mode")


if __name__ == "__main__":
    main()
