# GPU 内存上传策略评估

## 摘要

1,296 个样本全部通过逐字节与 checksum 校验。端到端成本随传输路径、尺寸和更新模式变化。

## 研究问题

每轮都完整读回时，Upload-direct、Upload→Default 与 GPU Upload 在有界尺寸和更新模式下有何差异？

## 实验环境

Windows x64 Release、MSVC 19.44、SDK 10.0.26100.0。单一 A770 主机环境、驱动 32.0.101.9175，逻辑身份 A/B。DIRECT 队列计时频率 19.2 MHz。单个缓冲区上限 1 MiB。

## 方法

各身份六个进程，seed 300–305。4 KiB、64 KiB 与 1 MiB，三种路径、三种更新模式，各四轮。首轮全量初始化，后三轮另算稳态。模式为全写、四个 256 B 稀疏更新、静态复用。按 seed 轮换路径起点，在同进程配对对比 Upload-direct。CPU 端到端包含完整读回和校验，GPU 指标为传输区间。

## 结果

4 KiB 稳态稀疏时，Upload→Default 的 A/B 配对中位差为 +34.50/+35.90 µs。1 MiB 时为 −100.85/−96.00 µs，B 仍有反向观察。GPU Upload 在 4 KiB 稀疏时差值跨零，1 MiB 稀疏时中位差为 −182.75/−155.20 µs。

![稀疏更新配对差](../figures/memory.svg)

[实测统计表](../datasets/memory.csv)。稳态差的每组分母为六个进程，单位为微秒。

## 负面结果

小块稀疏未出现一致的 GPU Upload 优势。不同尺寸、更新方式与读回成本会改变观测结果。

## 局限

静态复用轮仍执行整缓冲读回和 CPU 校验，不能外推给计算型消费者。GPU staging 包含状态切换，CPU 和 GPU 计时域不同。尺寸及模式顺序固定。尚未测试 AMD 与 NVIDIA。

## 复现

按[构建和使用](../getting-started.md)操作，运行 `gpu-lab benchmark memory --out runs/memory --adapter 0 --iterations 4 --seed 300`，用 `python scripts/evidence.py validate runs/memory` 校验。在不同输出目录串行复测其余 seed，保留未支持的路径状态。
