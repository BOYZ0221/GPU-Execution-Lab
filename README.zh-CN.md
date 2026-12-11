# GPU-Execution-Lab

可复现的 GPU 执行实验、D3D12 微基准和性能测量验证。

v0.1.0 候选提供三个 Windows 实验。DXGI Present 事件配对、D3D12 Pipeline Library 提前与延后初始化、三种 GPU 内存上传策略。实验使用有界合成输入，生成可离线校验的运行记录。

从[构建和使用](docs/getting-started.md)开始，按[实验方法](docs/benchmark-methodology.md)解释数据。另见[数据格式](docs/data-format.md)和[局限](docs/limitations.md)。

- [GPU Present 事件测量验证](docs/research/etw.zh.md)
- [D3D12 Pipeline 初始化开销分析](docs/research/pipeline.zh.md)
- [GPU 内存上传策略评估](docs/research/memory.zh.md)

实测来自一台 Intel Arc A770 环境。两个 DXGI 逻辑身份的物理关系仍待确认。[English README](README.md)

Copyright 2026 BOYZ0221。项目源码、报告、图表和已审查的 958 行汇总数据采用 [Apache-2.0](LICENSE)。第三方材料遵循[各自条款](THIRD_PARTY_NOTICES.md)。

[版本说明](RELEASE_NOTES.md)
