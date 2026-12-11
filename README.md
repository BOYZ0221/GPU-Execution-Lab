# GPU-Execution-Lab

Reproducible GPU execution experiments, D3D12 microbenchmarks, and performance measurement validation.

The v0.1.0 candidate has three Windows experiments: DXGI Present event pairing, eager/lazy D3D12 pipeline-library timing, and GPU memory upload strategies. The experiments use bounded synthetic inputs and save a run bundle suitable for offline validation.

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
.\build\Release\gpu-lab.exe info
```

Use the [getting-started guide](docs/getting-started.md) for prerequisites and runnable commands. The [methodology](docs/benchmark-methodology.md), [data format](docs/data-format.md), and [limitations](docs/limitations.md) describe measurement boundaries.

| Research report | English | 中文 |
| --- | --- | --- |
| Present event validation | [Report](docs/research/etw.en.md) | [报告](docs/research/etw.zh.md) |
| Pipeline initialization | [Report](docs/research/pipeline.en.md) | [报告](docs/research/pipeline.zh.md) |
| Memory upload | [Report](docs/research/memory.en.md) | [报告](docs/research/memory.zh.md) |

Results describe one Intel Arc A770 host. Its two DXGI logical identities have an unresolved physical relationship. [中文 README](README.zh-CN.md)

Copyright 2026 BOYZ0221. Project source, reports, figures and the 958 reviewed aggregate rows are licensed under [Apache-2.0](LICENSE). See [third-party notices](THIRD_PARTY_NOTICES.md).

[Release notes](RELEASE_NOTES.md)
