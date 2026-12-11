# Measured aggregate datasets

These tables preserve the numerical observations from the LAB-03 hardware validation. ETW rows are per process, Pipeline rows summarize process-pair differences, and Memory rows summarize six independent process medians per logical adapter and condition. Units are microseconds except for explicitly named counts, bytes, QPC frequency and calls per second.

Adapter A/B aliases replace device LUIDs. Direct identifiers, PIDs, private paths, raw ETLs, per-run native cache blobs and machine topology records are outside this projection. The tables provide aggregate evidence and figure input; they cannot reconstruct the original event pairing independently.

- `etw.csv` projects ETW_STATISTICS.csv. Vacant event or loss fields in controls indicate no collection.
- `pipeline.csv` projects PIPELINE_STATISTICS.csv, with inclusive Q1/Q3 and nearest-rank P95 of paired process-level differences.
- `memory.csv` projects MEMORY_STATISTICS.csv. Absolute groups and `delta_vs_upload_direct` groups appear separately. First and steady iterations are separate.

All reported data are measured or derived from measurements. Use `python scripts/research_figures.py docs` from the candidate root to regenerate figures.

Copyright 2026 BOYZ0221. Apache-2.0 covers the three published aggregate tables only: 6 ETW rows, 22 Pipeline rows and 930 Memory rows.
