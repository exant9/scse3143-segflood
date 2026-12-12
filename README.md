# SegFlood | Flood warning on QNX Neutrino

SCSE3143-05, Group 10, Universiti Teknologi Malaysia

Can a flood warning use two readings from the same sample and still meet a 20 ms deadline? We tested this in C on a single-vCPU QNX Neutrino 8.0 virtual machine. The inputs are simulated. We use 75 cm of water and 25 mm/h of rainfall as the two thresholds for this exercise.

Every 200 ms the edge process samples the inputs and makes a decision. The broker checks the record, passes it to the observer through a pipe and replies to the edge process. We measure the interval from release to the decision. The time spent forwarding and displaying the result falls outside that interval.

## What changed in sample 3

Every third sample introduces contention. In the baseline we deliberately let the reader see a partly updated record, so it suppresses the warning. Locking the whole update fixes that mismatch. A medium-priority worker can still delay the low-priority thread holding the mutex. With priority inheritance enabled, the lock holder can run at the waiting thread’s priority and release the mutex sooner.

## Results on Mohammed’s VM

We ran five batches of 100 samples per mode. Each batch contained 33 simulated floods.

| Mode | Torn samples | Alerts | Deadline misses | Longest observed response |
| --- | ---: | ---: | ---: | ---: |
| Baseline | 165 | 0 | 165 | 51.244 ms |
| Lock only | 0 | 165 | 165 | 51.291 ms |
| Lock with priority inheritance | 0 | 165 | 0 | 3.150 ms |

These maxima apply to [these five batches](evidence/mohammed/20261212-063014-qnx-500). Other runs and the separate CPU profile are listed in [Evidence_Verification.txt](Evidence_Verification.txt).

## Check the saved results

With Python 3, run the following from the repository root. The second command writes two CSVs in the current directory using the prefix `pooled`.

```sh
python Check-Logs.py qnx evidence/review-qnx-12
python evidence/mohammed/Analyze-Timing.py pooled mine-500=evidence/mohammed/20261212-063014-qnx-500
```

For a new run, load the QNX SDP 8.0 environment and run `make` for x86-64. See [build and demo instructions](README.txt) for the Windows build, guest commands, trace capture and optional CPU profiling.

## Project history

We exchanged the source and results as files before opening this repository. The first commit imports that work. The [exchange timeline](docs/SegFlood_Contribution_Timeline.md) records the original handoffs and trace checksums. See [contributions](Git_Contribution_Status.txt) for each member’s role and the tools we used.

This copy omits student numbers and replaces local Windows paths in the evidence. The sample logs and six kernel traces retain their original bytes.
