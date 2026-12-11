# GPU Present Event Measurement Validation

GPU-Execution-Lab v0.1.0 · LAB-03 measurements

## Abstract

Across three capture runs, all 1,680 application Present calls matched one DXGI start/stop pair each. The three capture-off controls recorded another 1,680 application calls. The data establish correlation for this workload and leave capture overhead unresolved.

## Question

Can DXGI Present events be matched uniquely to application API calls, and what changes when the same workload runs with capture off?

## Environment

Windows x64 Release, Direct3D 12 on one logical adapter, a visible 640 × 360 Win32 window, one flip-model swap chain, and `Present(1, 0)`. The application QueryPerformanceCounter (QPC) frequency was 10 MHz. All six runs reported zero occluded calls.

## Method

Run the workload in a fresh process each time. Run two 240-call comparisons in opposite orders and one 1,200-call comparison with capture first. Record application QPC at API entry and return. With capture on, require DXGI event IDs 42 and 43 from the target process and thread to form a unique, ordered pair inside each application interval. Keep application call count, target event count, pair count, and ETW loss fields distinct.

## Results

P50 and P95 describe application API duration in µs. A dash indicates a counter that capture-off runs did not collect.

| Run | Application calls | DXGI events | Pairs | Calls/s | P50 / P95 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 240 off A | 240 | — | — | 59.586 | 125.65 / 375.60 |
| 240 on A | 240 | 480 | 240 | 59.791 | 214.35 / 387.30 |
| 240 on B | 240 | 480 | 240 | 59.610 | 159.50 / 327.10 |
| 240 off B | 240 | — | — | 59.877 | 212.00 / 340.00 |
| 1,200 on | 1,200 | 2,400 | 1,200 | 59.930 | 215.30 / 387.10 |
| 1,200 off | 1,200 | — | — | 59.936 | 220.20 / 393.30 |

All three captures reported zero session and ETL-header losses, zero decoder overflows, and zero events with ambiguous window matches. The maximum call-entry to event-start offset was 127.2 µs within the 1,200-call capture. See the [aggregate dataset](../datasets/etw.csv) and [figure](../figures/etw.svg).

## Negative results

In the two 240-call comparisons, capture-on minus capture-off API medians had opposite signs. The single 1,200-call comparison ran at roughly 60 calls/s in both arms. No derived CSV from a fixed PresentMon version was available for the same capture, so the historical 240-versus-137 count discrepancy remains untested here.

## Limitations

The sync interval constrains the call rate. With few independent runs and no separate measurement of the collector’s CPU cost, the results yield no overhead bound. Displayed-frame count remains unknown.

## Reproduction

From the repository root, build the candidate for Windows x64 Release. Run these commands in Windows PowerShell on a visible desktop with ETW session-control permission. Choose a new archive directory and confirm the adapter in the script against current enumeration.

```powershell
.\build\Release\gpu-lab.exe info
$exe = (Resolve-Path .\build\Release\gpu-lab.exe).Path
$archive = (New-Item -ItemType Directory -Path .\runs-etw).FullName
.\scripts\lab03-etw.ps1 -Executable $exe -Archive $archive
python scripts/lab03-etw-statistics.py $archive
```

With a single-config generator such as Ninja, use `build/gpu-lab.exe`. The protocol runs the first 240-call capture before proceeding to the longer comparison. An unavailable capture environment may produce a SKIP. The public CSV supports the aggregate comparisons above. Event-window validation requires a fresh run with raw traces.
