# Benchmark methodology

**ETW.** A synthetic window saves application Present entry/return QPC. The collector filters DXGI events, then checks unambiguous Start/Stop pairs within application windows and checks controller and ETL loss counters. Run an independent capture-off process to assess measurement overhead. Application calls, ETW event records and displayed frames are separate metrics.

**Pipeline.** Run isolated eager and lazy processes with the same shader variant seeds, balancing which strategy goes first. Separate preparation, first request, combined time, actual CreateComputePipelineState call, serialization, reopen and hits. Application libraries begin empty. Driver and OS caches may be warm. Use the combined window to evaluate total preparation plus first-request time.

**Memory.** Use identical synthetic input across Upload-direct, Upload→Default and GPU Upload where supported. Distinguish initialization and steady rounds. Each round checks the full readback. Copy-stage GPU timestamps describe transfer work on one DIRECT queue. CPU elapsed time includes command generation, completion and verification, separately from resource creation. Compare within the same process, size, pattern, stage, and logical adapter.

The three [research reports](research/etw.en.md) link to versioned aggregate datasets. Reproduce with small runs before increasing iteration counts.

[DXGI Present](https://learn.microsoft.com/en-us/windows/win32/api/dxgi/nf-dxgi-idxgiswapchain-present) · [Pipeline Library](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/nf-d3d12-id3d12device1-createpipelinelibrary) · [D3D12 timing](https://learn.microsoft.com/en-us/windows/win32/direct3d12/timing) · [GPU Upload heaps](https://microsoft.github.io/DirectX-Specs/d3d/D3D12GPUUploadHeaps.html)
