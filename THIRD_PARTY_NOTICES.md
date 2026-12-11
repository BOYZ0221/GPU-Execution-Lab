# Third-party dependencies and references

The candidate contains project-authored source, including AI-assisted work and synthetic HLSL authored for the benchmark. Platform headers, runtime DLLs, system libraries, and external analysis tools are obtained separately.

- Microsoft Windows SDK and Windows system components provide D3D12, DXGI, GDI/D3DKMT, ETW, and the D3DCompiler runtime. Their terms apply to their components. The candidate links against platform import libraries and includes no SDK headers or runtime redistribution package.
- CMake, optional Ninja, Git, and Python are external tools. Python scripts use the standard library. The candidate includes none of their executables.
- PresentMon is an optional external producer of CSV data. Its executable and source are absent. DXC is optional for future shader research; this version uses system D3DCompile for its synthetic compute shader.

Public API references appear in the [methodology](docs/benchmark-methodology.md). Project-owned files are covered by Apache-2.0 (Copyright 2026 BOYZ0221). Third-party components remain governed by their own terms. Windows binaries rely on system DLLs and the Microsoft Visual C++ x64 runtime, obtained separately.
