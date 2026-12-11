# D3D12 Pipeline Initialization Cost Analysis

## Abstract

All 96 samples passed library correctness checks in 32 isolated workers. Eager initialization moved about 2.1–2.2 ms into preparation. The combined preparation-and-request window showed no consistent benefit.

## Research Question

How much of the apparent difference between eager and lazy first requests remains when preparation and actual PSO creation are measured separately?

## Experimental Environment

Windows x64 Release, MSVC 19.44, SDK 10.0.26100.0, Windows system D3DCompile and a synthetic cs_5_0 compute program. One Intel Arc A770 host exposed two DXGI logical identities, A and B, on driver 32.0.101.9175. Physical board count was unresolved.

## Methodology

Eight adjacent eager/lazy process pairs per logical identity, balanced four in each order. Match seed within pairs, use three samples per arm and a fresh application library per sample. Record device and root initialization, empty library, miss, Create, Store, serialize, file read/write, reopen and hits. Take medians within process, then paired eager-minus-lazy differences and inclusive quartiles. System driver and filesystem caches were not controlled.

## Results

First-request paired medians were −2,123.40 µs (A) and −2,203.70 µs (B). Combined-window medians were +2.35 and −31.00 µs. Paired CreateComputePipelineState medians were +9.05 and −30.65 µs. Both logical identities had four positive and four negative combined differences.

![Paired median and Q1–Q3](../figures/pipeline.svg)

[Measured statistics](../datasets/pipeline.csv). All durations are CPU QPC microseconds. Each plotted group has eight process pairs.

## Negative Results

Lower first-request latency did not establish lower total initialization cost. The combined-window interquartile intervals crossed zero for both identities.

## Limitations

In-process library reopen does not validate cross-process persistence. No GPU work was dispatched. P95 with eight pairs is the largest observed difference. The logical identities do not constitute two confirmed physical GPUs.

## Reproduction Instructions

Build as described in [Getting started](../getting-started.md). Run `python scripts/experiment.py pipeline-pairs build/gpu-lab.exe runs/pipeline --pairs 8 --iterations 3 --adapter 0 --seed 201` with a new output directory and an existing parent. Adjust the executable path to the generator and confirm the adapter index with `info`.
For the other recorded logical adapter, use its current index and the baseline seed 1201.
