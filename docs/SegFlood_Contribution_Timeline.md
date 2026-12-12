# SegFlood | SCSE3143-05 | Group 10

## File exchanges on 12 December 2026

We shared the source and test results through Telegram. These times come from the exported file messages in Malaysia time (UTC+8). They show when we sent the files. They cannot establish who wrote each line or how many Git commits each person made.

| Time | Sender | What we shared | Attachment |
|---|---|---|---|
| 05:40:06 | Fiyandha | Shared the source package and three QNX traces. | SCSE3143_Flood_Warning_Teammate_Pack.zip |
| 07:04:51 | Mohammed | Shared a second set of three traces, two analysis scripts and a timing summary. | Mohammed_QNX_Evidence_20261212.zip |
| 07:04:51 | Mohammed | Sent his written QNX results. | Mohammed_QNX_Results_for_Fiyandha.md |
| 11:28:30 | Fiyandha | Shared the presentation slides. | SCSE3143_Flood_Warning_QNX.pptx |
| 17:11:56 | Mohammed | Returned the combined source and test evidence. | SCSE3143-Flood-Handoff-20261212-1703.zip |

## What carried over into the submission

The four source files in Fiyandha's initial package match the copies in Mohammed's afternoon handoff. In the local submission ZIP, main.c and flood.h still match. The versions of edge.c and transport.c differ from the initial package.

Mohammed's Analyze-Timing.py, Analyze-Traces.py and timing summary CSV match the corresponding files in both the handoff and the submission ZIP. All six kernel traces in the submission match the original attachments byte for byte.

## Trace verification

Each SHA-256 digest below covers one trace file inside the original attachment and its matching copy in SegFlood_QNX_SIL.zip. The two sets are under evidence/fiyandha and evidence/mohammed.

~~~text
Sender     Mode       SHA-256
Fiyandha   baseline   bd4b242e18a161f532826b5bdf42c4ebc0f626aa37342b22e3e9032a222aefa1
Fiyandha   lock-only  ab90b16bbdb44907181ccb788cfa5d5625b2ae515758841b0075cd690c85fa00
Fiyandha   resolved   988a2d156604a0cd8304ee36ffe8ee328e339aa388790073d57b1b79286c6ad6
Mohammed   baseline   4ffa3787451339638b2e3c589f0319c7bc835d98e2dff19af2dfeaf73eec2494
Mohammed   lock-only  491fae4355f839a9879149ebce51ba1de3aa69d88fa3a5ba5fc62fd6c7ad850d
Mohammed   resolved   c3c9faa7c491955844dbdd0d638af3598a442df82c96b3f2887e04638e2b4a0e
~~~
