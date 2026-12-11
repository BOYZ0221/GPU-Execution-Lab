# Getting started

Install an x64 C++20 MSVC toolset with Visual Studio Build Tools, Windows SDK 10.0.26100.0 or a compatible SDK with D3D12 Options16 headers, CMake 3.24+, and Python 3.10+ for tests and analysis. Git is needed for a checkout. The source archive carries a SOURCE_REVISION file for builds without Git. DXC is optional. The Pipeline benchmark uses the Windows D3DCompile runtime.

Use a Visual Studio x64 developer shell for Ninja. A Windows x64 Release configuration can be built either with the Visual Studio generator or with Ninja.

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
New-Item -ItemType Directory -Force runs
.\build\Release\gpu-lab.exe info
.\build\Release\gpu-lab.exe benchmark pipeline --out runs/pipeline --strategy eager --iterations 2
.\build\Release\gpu-lab.exe benchmark memory --out runs/memory --iterations 2
.\build\Release\gpu-lab.exe benchmark etw --out runs/etw-control --capture off --iterations 8
python scripts/evidence.py validate runs/memory
python scripts/experiment.py summarize runs/memory
```

With Ninja use `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TRY_COMPILE_CONFIGURATION=Release` and `build/gpu-lab.exe`. An ETW capture uses `--capture on` and needs a visible Windows desktop and authorized trace session control. The tool never elevates itself. [Windows trace-session permissions](https://learn.microsoft.com/en-us/windows/win32/etw/controlling-event-tracing-sessions)

Select `--adapter <DXGI index>` only after checking `info`. Pass a new output directory under an existing parent. Defaults are seed 1, eight iterations, 30 s worker timeout. Pipeline supports eager/lazy and 1–8 iterations. Memory supports 2–8 iterations. ETW supports 1–1,200 calls and a timeout up to 60 s; start with eight. Exit codes are 0 PASS, 1 FAIL, 2 invalid arguments, and 77 SKIP.
