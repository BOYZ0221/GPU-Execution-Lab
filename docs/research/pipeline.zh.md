# D3D12 Pipeline 初始化开销分析

## 摘要

32 个独立进程的 96 个样本全部通过缓存库校验。Eager 将约 2.1–2.2 ms 移到准备阶段。准备与首请求合计窗口未呈现一致收益。

## 研究问题

将准备与实际 PSO 创建分别计时后，Eager 与 Lazy 的首请求差异还剩多少？

## 实验环境

Windows x64 Release，MSVC 19.44、SDK 10.0.26100.0、系统 D3DCompile，使用合成 cs_5_0 Compute Shader。Intel Arc A770 研究环境的驱动为 32.0.101.9175。两个 DXGI 逻辑适配器以 A/B 表示，物理板卡数量未知。

## 方法

每个逻辑适配器八个相邻进程对，四对 Eager 优先、四对 Lazy 优先。每对共用 seed，每臂三个样本，每样本从空应用库开始。分测设备、Root、空库、miss、Create、Store、序列化、读写、重开与命中。进程内取中位数，再按进程对计算 Eager−Lazy 的差值和四分位。驱动及文件系统缓存未控制。

## 结果

A/B 首请求配对差的中位数为 −2,123.40 / −2,203.70 µs，合计窗口为 +2.35 / −31.00 µs，CreateComputePipelineState 为 +9.05 / −30.65 µs。两者的合计窗口差均为四正四负。

![配对中位数与四分位](../figures/pipeline.svg)

[实测统计表](../datasets/pipeline.csv)。时间为 CPU QPC 微秒，每个图表组含八个进程对。

## 负面结果

首请求更短未支持总成本降低，合计窗口的四分位区间均跨零。

## 局限

库重开在同进程内完成，未验证跨进程重载，未提交 GPU workload。n=8 时 nearest-rank P95 为最大观察值。两个逻辑身份不能用作两张已确认的物理卡。

## 复现

按[构建和使用](../getting-started.md)编译。运行 `python scripts/experiment.py pipeline-pairs build/gpu-lab.exe runs/pipeline --pairs 8 --iterations 3 --adapter 0 --seed 201`，使用新输出目录，并通过 `info` 确认设备。
第二个已记录逻辑适配器使用其当前索引，基线 seed 为 1201。
