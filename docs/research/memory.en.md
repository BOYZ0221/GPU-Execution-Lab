# GPU Memory Upload Strategy Evaluation

## Abstract

All 1,296 samples passed byte comparison and checksum validation. The relative end-to-end costs depended on size, write pattern, and transfer path.

## Research Question

How do Upload-direct, Upload→Default and GPU Upload compare across bounded buffer sizes and update patterns when every round checks a full readback?

## Experimental Environment

Windows x64 Release with MSVC 19.44 and SDK 10.0.26100.0. One A770 host on driver 32.0.101.9175 exposed logical identities A and B. A DIRECT queue recorded 19.2 MHz timestamps. Each buffer was bounded at 1 MiB.

## Methodology

Six processes per logical identity with seeds 300–305. Use 4 KiB, 64 KiB, and 1 MiB, three paths, three update patterns, and four rounds per group. Initialize on round one and separate three steady rounds. Modes are full overwrite, four sparse 256 B updates, and static reuse. Rotate path order by seed and compare same-process medians against Upload-direct. CPU end-to-end includes full readback and checksum. GPU timing reports the transfer intervals.

## Results

For steady 4 KiB sparse updates, Upload→Default was slower than Upload-direct by paired medians of +34.50/+35.90 µs for A/B. At 1 MiB, the respective medians were −100.85/−96.00 µs, with a reversal observed in the B group. GPU Upload 4 KiB sparse differences spanned zero; 1 MiB sparse medians were −182.75/−155.20 µs in this workload.

![Sparse-update differences](../figures/memory.svg)

[Measured statistics](../datasets/memory.csv). Steady differences use six process observations per group, shown in microseconds.

## Negative Results

Small sparse writes did not produce a consistent GPU Upload advantage. The study does not establish a universal winner.

## Limitations

Every round copies the entire buffer back and verifies it on the CPU, including reuse rounds. This limits workload generalization. The staging window includes transitions, and CPU/GPU durations use separate clocks. Segment order is fixed apart from rotated paths. AMD and NVIDIA were not tested.

## Reproduction Instructions

Use [Getting started](../getting-started.md), run `gpu-lab benchmark memory --out runs/memory --adapter 0 --iterations 4 --seed 300` and validate the run using `python scripts/evidence.py validate runs/memory`. Repeat serially with a new output directory for each seed and retain unsupported-path reasons.
