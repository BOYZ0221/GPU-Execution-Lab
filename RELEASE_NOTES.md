# GPU-Execution-Lab v0.1.0

Independent, bounded Windows experiments for Present event pairing, D3D12 pipeline initialization, and GPU memory upload. Includes bilingual research reports, reproducible figures, and 958 reviewed aggregate data rows.

- ETW: 1,680 of 1,680 Present calls matched in the archived authorized experiment, with zero recorded event and buffer loss. Three independent capture-off controls were retained. The results do not quantify capture overhead or verify displayed frames. No same-capture PresentMon CSV was available.
- Pipeline: 96 archived samples passed. Eager initialization moved roughly 2.1–2.2 ms into preparation. The combined preparation and request window showed no consistent gain. Driver cache was uncontrolled.
- Memory: all 1,296 archived samples passed byte comparison and checksum. Relative upload costs changed with size, update pattern and readback. The 4 KiB sparse GPU Upload results span both directions.

The research uses one Intel Arc A770 host with two DXGI logical identities. Physical board count remains unknown. AMD and NVIDIA are future validation platforms.

The final archive was built and checked on Windows x64. Ordinary-token ETW capture returned SKIP (77); capture-off passed. An elevated capture was not rerun on this release build. The authorized capture results above are from the archived study.

Copyright 2026 BOYZ0221. Project code, documentation, figures and approved aggregate tables are licensed under Apache-2.0. Platform components and external tools follow their own terms.
