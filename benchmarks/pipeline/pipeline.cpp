// SPDX-FileCopyrightText: 2026 BOYZ0221
// SPDX-License-Identifier: Apache-2.0

#include "lab.hpp"

#include <d3dcompiler.h>

#include <array>
#include <cstddef>
#include <memory>
#include <stdexcept>
#include <vector>

namespace lab {
namespace {
using Microsoft::WRL::ComPtr;

constexpr wchar_t pipeline_name[] = L"lab02-compute-v1";
constexpr char shader_target[] = "cs_5_0";
constexpr char shader_source[] = R"(
RWStructuredBuffer<uint> values : register(u0);

[numthreads(8, 1, 1)]
void main(uint3 thread : SV_DispatchThreadID)
{
    values[thread.x] = (thread.x * 1664525u) ^ LAB_SEED;
}
)";
constexpr size_t max_library_bytes = 64 * 1024 * 1024;
constexpr std::array repeated_hit_metrics{
    "library_repeated_hit_1", "library_repeated_hit_2", "library_repeated_hit_3"
};

using File = std::unique_ptr<void, decltype(&CloseHandle)>;

File open_file(const std::filesystem::path& path, DWORD access, DWORD disposition)
{
    const HANDLE handle = CreateFileW(path.c_str(), access, 0, nullptr, disposition,
                                      FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        check(HRESULT_FROM_WIN32(GetLastError()), "CreateFileW pipeline library");
    }
    return File(handle, CloseHandle);
}

void save_library(const std::filesystem::path& path, const std::vector<std::byte>& blob)
{
    const auto file = open_file(path, GENERIC_WRITE, CREATE_NEW);
    const auto length = static_cast<DWORD>(blob.size());
    DWORD written = 0;
    if (!WriteFile(file.get(), blob.data(), length, &written, nullptr)) {
        check(HRESULT_FROM_WIN32(GetLastError()), "WriteFile pipeline library");
    }
    if (written != length) {
        throw std::runtime_error("short write of pipeline library");
    }
}

std::vector<std::byte> read_library(const std::filesystem::path& path, size_t expected_size)
{
    const auto file = open_file(path, GENERIC_READ, OPEN_EXISTING);
    LARGE_INTEGER length{};
    if (!GetFileSizeEx(file.get(), &length)) {
        check(HRESULT_FROM_WIN32(GetLastError()), "GetFileSizeEx pipeline library");
    }
    if (length.QuadPart != static_cast<LONGLONG>(expected_size)) {
        throw std::runtime_error("unexpected saved pipeline library size");
    }
    std::vector<std::byte> blob(expected_size);
    DWORD read = 0;
    if (!ReadFile(file.get(), blob.data(), static_cast<DWORD>(blob.size()), &read, nullptr)) {
        check(HRESULT_FROM_WIN32(GetLastError()), "ReadFile pipeline library");
    }
    if (read != static_cast<DWORD>(blob.size())) {
        throw std::runtime_error("short read of pipeline library");
    }
    return blob;
}

ComPtr<ID3D12RootSignature> create_root(ID3D12Device& device, Run& run)
{
    D3D12_ROOT_PARAMETER uav{};
    uav.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    uav.Descriptor.ShaderRegister = 0;
    uav.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    D3D12_ROOT_SIGNATURE_DESC desc{};
    desc.NumParameters = 1;
    desc.pParameters = &uav;

    ComPtr<ID3DBlob> serialized;
    auto start = qpc();
    check(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1,
                                     serialized.GetAddressOf(), nullptr),
          "D3D12SerializeRootSignature");
    run.metric(0, "root_signature_serialize", elapsed(start));

    ComPtr<ID3D12RootSignature> root;
    start = qpc();
    check(device.CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(),
                                     IID_PPV_ARGS(root.GetAddressOf())), "CreateRootSignature");
    run.metric(0, "root_signature_create", elapsed(start));
    return root;
}

void sample_pipeline(const Options& options, unsigned sample, ID3D12Device1& device,
                     ID3D12RootSignature& root, Run& run)
{
    const auto serialized_path = options.out / "raw" /
        ("pipeline-library-" + std::to_string(sample) + ".bin");
    if (std::filesystem::exists(serialized_path)) {
        throw std::runtime_error("pipeline library path already exists");
    }

    const auto seed = std::to_string(options.seed + static_cast<uint32_t>(sample)) + "u";
    const D3D_SHADER_MACRO macros[] = {{"LAB_SEED", seed.c_str()}, {nullptr, nullptr}};
    ComPtr<ID3DBlob> shader;
    auto start = qpc();
    check(D3DCompile(shader_source, sizeof(shader_source) - 1, "lab02-pipeline.hlsl",
                     macros, nullptr, "main", shader_target,
                     D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
                     shader.GetAddressOf(), nullptr), "D3DCompile");
    run.metric(sample, "hlsl_compile", elapsed(start));

    D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = &root;
    desc.CS = {shader->GetBufferPointer(), shader->GetBufferSize()};

    ComPtr<ID3D12PipelineLibrary> library;
    ComPtr<ID3D12PipelineState> created;
    double empty_library_us = 0;
    double verified_miss_us = 0;
    double create_pso_us = 0;
    double store_us = 0;
    const auto initialize = [&] {
        auto stage_start = qpc();
        check(device.CreatePipelineLibrary(nullptr, 0, IID_PPV_ARGS(library.GetAddressOf())),
              "CreatePipelineLibrary empty");
        empty_library_us = elapsed(stage_start);

        ComPtr<ID3D12PipelineState> missing;
        stage_start = qpc();
        const auto result = library->LoadComputePipeline(pipeline_name, &desc,
                                                          IID_PPV_ARGS(missing.GetAddressOf()));
        verified_miss_us = elapsed(stage_start);
        if (result != E_INVALIDARG || missing) {
            check(result, "LoadComputePipeline expected empty library miss");
            throw std::runtime_error("unexpected result from empty pipeline library");
        }

        stage_start = qpc();
        check(device.CreateComputePipelineState(&desc, IID_PPV_ARGS(created.GetAddressOf())),
              "CreateComputePipelineState");
        create_pso_us = elapsed(stage_start);

        stage_start = qpc();
        check(library->StorePipeline(pipeline_name, created.Get()), "StorePipeline");
        store_us = elapsed(stage_start);
    };

    const bool eager = options.strategy == "eager";
    const auto prepare_start = qpc();
    if (eager) {
        initialize();
    }
    const auto prepare_us = elapsed(prepare_start);
    const auto request_start = qpc();
    if (!eager) {
        initialize();
    }
    auto requested = created;
    const auto request_us = elapsed(request_start);
    const auto prepare_and_request_us = elapsed(prepare_start);
    if (!requested) {
        throw std::runtime_error("first pipeline request did not return a PSO");
    }
    run.metric(sample, "strategy_prepare", prepare_us);
    run.metric(sample, "first_pipeline_request", request_us);
    run.metric(sample, "prepare_and_first_request", prepare_and_request_us);
    run.metric(sample, "library_create_empty", empty_library_us);
    run.metric(sample, "library_verified_miss", verified_miss_us);
    run.metric(sample, "create_compute_pso", create_pso_us);
    run.metric(sample, "library_store", store_us);

    start = qpc();
    const auto size = library->GetSerializedSize();
    run.metric(sample, "library_serialize_size", elapsed(start));
    if (size == 0 || size > max_library_bytes) {
        throw std::runtime_error("pipeline library size is outside the benchmark bounds");
    }
    std::vector<std::byte> serialized(size);
    start = qpc();
    check(library->Serialize(serialized.data(), serialized.size()), "Serialize pipeline library");
    run.metric(sample, "library_serialize", elapsed(start));

    start = qpc();
    save_library(serialized_path, serialized);
    run.metric(sample, "library_write_file", elapsed(start));
    requested.Reset();
    created.Reset();
    library.Reset();

    start = qpc();
    const auto reloaded = read_library(serialized_path, serialized.size());
    run.metric(sample, "library_read_file", elapsed(start));
    if (reloaded != serialized) {
        throw std::runtime_error("reloaded pipeline library differs from serialized bytes");
    }
    run.metric(sample, "library_blob_size", static_cast<double>(size), "bytes", "none");

    // CreatePipelineLibrary retains the input pointer. The library releases before reloaded.
    ComPtr<ID3D12PipelineLibrary> reopened;
    start = qpc();
    check(device.CreatePipelineLibrary(reloaded.data(), reloaded.size(),
                                      IID_PPV_ARGS(reopened.GetAddressOf())),
          "CreatePipelineLibrary from saved blob");
    run.metric(sample, "library_reopen", elapsed(start));

    ComPtr<ID3D12PipelineState> first_hit;
    start = qpc();
    check(reopened->LoadComputePipeline(pipeline_name, &desc, IID_PPV_ARGS(first_hit.GetAddressOf())),
          "LoadComputePipeline first hit after reopening");
    run.metric(sample, "library_reload_first_hit", elapsed(start));
    if (!first_hit) {
        throw std::runtime_error("first pipeline library hit did not return a PSO");
    }

    for (const auto* metric : repeated_hit_metrics) {
        ComPtr<ID3D12PipelineState> hit;
        start = qpc();
        check(reopened->LoadComputePipeline(pipeline_name, &desc, IID_PPV_ARGS(hit.GetAddressOf())),
              "LoadComputePipeline repeated hit");
        run.metric(sample, metric, elapsed(start));
        if (!hit) {
            throw std::runtime_error("repeated pipeline library hit did not return a PSO");
        }
    }
}
}

void pipeline(const Options& options, const Adapter& adapter, Run& run)
{
    if (options.iterations == 0 || options.iterations > 8) {
        throw std::invalid_argument("pipeline iterations must be 1 through 8");
    }
    if (options.strategy != "eager" && options.strategy != "lazy") {
        throw std::invalid_argument("pipeline strategy must be eager or lazy");
    }

    run.input_size = 1;
    run.input_unit = "compute_pso_per_sample";
    run.compiler = "D3DCompile (d3dcompiler_47.dll)";
    run.setting("strategy", options.strategy);
    run.setting("hlsl_target", shader_target);
    run.setting("hlsl_compile_flags", "enable_strictness, optimization_level3");
    run.setting("application_cache_start", "isolated empty library per sample");
    run.setting("driver_cache_start", "unknown, not cleared");
    run.setting("shader_variant", "uint32 seed + zero-based sample index");
    run.setting("repeated_hits_per_sample", std::to_string(repeated_hit_metrics.size()));
    run.limit("CPU timings measure PSO lifecycle and first acquisition. The workload submits no GPU work.");
    run.limit("Serialized library reopens in the same process and device. OS and driver caches may be warm.");
    run.limit("File timings include open and close and use ordinary OS buffering without a forced flush.");

    ComPtr<ID3D12Device> base_device;
    const auto start = qpc();
    const auto created = D3D12CreateDevice(adapter.handle.Get(), D3D_FEATURE_LEVEL_11_0,
                                            IID_PPV_ARGS(base_device.GetAddressOf()));
    const auto device_us = elapsed(start);
    if (created == DXGI_ERROR_UNSUPPORTED) {
        throw Skip("D3D12 device creation is unsupported on the selected adapter");
    }
    check(created, "D3D12CreateDevice");

    ComPtr<ID3D12Device1> device;
    const auto device1_result = base_device.As(&device);
    if (device1_result == E_NOINTERFACE) {
        throw Skip("ID3D12Device1 is unavailable on the selected adapter");
    }
    check(device1_result, "QueryInterface ID3D12Device1");

    D3D12_FEATURE_DATA_SHADER_CACHE support{};
    const auto support_result = device->CheckFeatureSupport(D3D12_FEATURE_SHADER_CACHE,
                                                            &support, sizeof(support));
    if (support_result == E_INVALIDARG || support_result == DXGI_ERROR_UNSUPPORTED) {
        throw Skip("D3D12 shader cache support query is unavailable");
    }
    check(support_result, "CheckFeatureSupport D3D12_FEATURE_SHADER_CACHE");
    if ((support.SupportFlags & D3D12_SHADER_CACHE_SUPPORT_LIBRARY) == 0) {
        throw Skip("D3D12 pipeline libraries are unsupported on the selected adapter");
    }

    run.metric(0, "d3d12_device_create", device_us);
    const auto root = create_root(*device.Get(), run);
    for (unsigned sample = 0; sample < options.iterations; ++sample) {
        sample_pipeline(options, sample, *device.Get(), *root.Get(), run);
    }
}
}
