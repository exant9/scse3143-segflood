SegFlood | SCSE3143-05 | Group 10
Fiyandha Ceyllo Fathurrahman
Mohammed Mohsen Mohammed Al-Sakkaf

Build and run
1. Load the QNX SDP 8.0 environment and run make. On Windows you can also use Build-Qnx.cmd with the path to qnxsdp-env.bat for the standard build. The target is QNX Neutrino x86-64.
2. Copy flood_demo, Run-Demo.sh and Capture-Qnx-Traces.sh to the same writable directory on a one-vCPU QNX guest. Use chmod +x flood_demo. Each run replaces files of the same name, so keep each batch in its own directory.
3. Run sh Run-Demo.sh 12 for the short demo or sh Run-Demo.sh 100 for one full batch. Each command runs baseline, lock-only and resolved. Copy the three *.qnx.log files to the host.
4. Run python Check-Logs.py qnx PATH_TO_BATCH on the host. Use at least three samples to exercise contention. The checker tests the action and stress misses by sample as well as the summary.
5. To capture kernel events, run sh Capture-Qnx-Traces.sh on the instrumented guest with tracelogger privileges. Open the .kev files in Momentics System Profiler. The included trace excerpts and trace-analysis.txt show scheduling order. The untraced logs provide the reported durations.

Reproduce the main comparison
Run the following on the host from the extracted project root. Use an unused output prefix to keep earlier CSV results.
python evidence/mohammed/Analyze-Timing.py pooled mine-500=evidence/mohammed/20261212-063014-qnx-500
The output has three subsets per mode. Use all for the main report table and stressed for the lock-wait comparison. There are 33 stress cycles per 100-sample batch.

Separate task CPU profile
In the SDK environment run make flood_profile. Copy flood_profile to a separate writable guest directory, run chmod +x flood_profile and then run
./flood_profile resolved 100 > resolved.profile.log 2>&1
Seven *.cpu.csv files hold the per-job thread CPU times in nanoseconds. Job k corresponds to sample 3k for the archiver and load, and sample k for the other five roles. The files are written at shutdown and replaced on each profiling run. The normal build omits these probes.
The original three-mode comparison predates the optional profile. The separate profile and the repeat check of the standard build are in evidence/cpu-profile-100 and evidence/review-qnx-12. The data from the original source and demo remain in their own directories.

See Evidence_Verification.txt for log checks and Git_Contribution_Status.txt for the available contribution record.
