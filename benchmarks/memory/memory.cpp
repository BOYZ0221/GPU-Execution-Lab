// SPDX-FileCopyrightText: 2026 BOYZ0221
// SPDX-License-Identifier: Apache-2.0

#include "lab.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <sstream>
#include <vector>

namespace lab {
namespace {
constexpr unsigned sizes[] = {4096, 65536, 1024 * 1024};
constexpr unsigned query_count = 4;

ComPtr<ID3D12Resource> buffer(ID3D12Device* device, D3D12_HEAP_TYPE heap_type,
                              unsigned bytes, D3D12_RESOURCE_STATES state) {
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = heap_type;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = bytes;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> resource;
    check(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state,
                                           nullptr, IID_PPV_ARGS(&resource)), "CreateCommittedResource");
    return resource;
}

void transition(ID3D12GraphicsCommandList* list, ID3D12Resource* resource,
                D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, before, after};
    list->ResourceBarrier(1, &barrier);
}

struct Event {
    HANDLE handle = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    ~Event() { if (handle) CloseHandle(handle); }
};

uint32_t next_word(uint32_t& state) {
    state = state * 1664525u + 1013904223u;
    return state;
}

std::vector<unsigned> offsets(unsigned bytes, unsigned pattern, unsigned iteration, uint32_t seed) {
    if (iteration == 0 || pattern == 0) return {0};
    if (pattern == 2) return {};
    constexpr unsigned block = 256, chunks = 4;
    const auto blocks = bytes / block;
    const auto shift = (next_word(seed) >> 8) % blocks;
    std::vector<unsigned> result;
    for (unsigned index = 0; index < chunks; ++index)
        result.push_back(((shift + index * (blocks / chunks)) % blocks) * block);
    return result;
}

uint64_t digest(const unsigned char* data, unsigned bytes) {
    uint64_t hash = 14695981039346656037ull;
    for (unsigned n = 0; n < bytes; ++n) hash = (hash ^ data[n]) * 1099511628211ull;
    return hash;
}

void self_check() {
    const unsigned char hello[] = {'h','e','l','l','o'};
    if (digest(hello, 5) != 0xa430d84680aabd0bull || digest(hello, 0) != 14695981039346656037ull)
        throw std::runtime_error("checksum self-test failed");
    auto selection = offsets(4096, 1, 1, 123);
    std::sort(selection.begin(), selection.end());
    if (selection.size() != 4 || selection.back() >= 4096 ||
        std::adjacent_find(selection.begin(), selection.end()) != selection.end() ||
        !offsets(4096, 2, 1, 123).empty())
        throw std::runtime_error("input-generation self-test failed");
}

struct Queue {
    explicit Queue(ID3D12Device* device) {
        D3D12_COMMAND_QUEUE_DESC desc{};
        check(device->CreateCommandQueue(&desc, IID_PPV_ARGS(&queue)), "CreateCommandQueue");
        check(queue->GetTimestampFrequency(&frequency), "GetTimestampFrequency");
        if (!frequency) throw std::runtime_error("invalid GPU timestamp frequency");
        check(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)),
              "CreateCommandAllocator");
        check(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr,
                                        IID_PPV_ARGS(&list)), "CreateCommandList");
        check(list->Close(), "Close initial list");
        check(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), "CreateFence");
        if (!event.handle) throw std::runtime_error("CreateEvent failed");
        D3D12_QUERY_HEAP_DESC query_desc{D3D12_QUERY_HEAP_TYPE_TIMESTAMP, query_count, 0};
        check(device->CreateQueryHeap(&query_desc, IID_PPV_ARGS(&queries)), "CreateQueryHeap");
    }
    void reset() {
        check(allocator->Reset(), "Reset allocator");
        check(list->Reset(allocator.Get(), nullptr), "Reset list");
    }
    void stamp(UINT index) { list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, index); }
    void submit() {
        check(list->Close(), "Close command list");
        ID3D12CommandList* command = list.Get();
        queue->ExecuteCommandLists(1, &command);
        check(queue->Signal(fence.Get(), ++target), "Signal");
    }
    void wait(unsigned timeout) {
        check(fence->SetEventOnCompletion(target, event.handle), "SetEventOnCompletion");
        if (WaitForSingleObject(event.handle, timeout) != WAIT_OBJECT_0 ||
            fence->GetCompletedValue() == UINT64_MAX || fence->GetCompletedValue() < target)
            throw std::runtime_error("GPU fence wait failed or timed out");
    }
    double us(uint64_t ticks) const { return static_cast<double>(ticks) * 1e6 / static_cast<double>(frequency); }

    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12QueryHeap> queries;
    Event event;
    uint64_t frequency{}, target{};
};

void test_case(ID3D12Device* device, Queue& queue, const Options& opts, Run& run,
               unsigned bytes, unsigned path, unsigned pattern, unsigned& sample) {
    constexpr auto write_state = D3D12_RESOURCE_STATE_COPY_DEST;
    constexpr auto read_state = D3D12_RESOURCE_STATE_COPY_SOURCE;
    const auto heap = path == 2 ? D3D12_HEAP_TYPE_GPU_UPLOAD : D3D12_HEAP_TYPE_UPLOAD;
    const auto upload = buffer(device, heap, bytes, D3D12_RESOURCE_STATE_GENERIC_READ);
    const auto staging = path == 1 ? buffer(device, D3D12_HEAP_TYPE_DEFAULT, bytes, write_state) : nullptr;
    const auto readback = buffer(device, D3D12_HEAP_TYPE_READBACK, bytes, write_state);
    const auto ticks_readback = buffer(device, D3D12_HEAP_TYPE_READBACK, query_count * sizeof(uint64_t), write_state);
    unsigned char* mapped{};
    const D3D12_RANGE no_read{0, 0};
    check(upload->Map(0, &no_read, reinterpret_cast<void**>(&mapped)), "Map upload");
    std::vector<unsigned char> expected(bytes);
    for (unsigned iteration = 0; iteration < opts.iterations; ++iteration) {
        const auto total_start = qpc();
        uint32_t input = opts.seed + iteration + bytes;
        const auto writes = offsets(bytes, pattern, iteration, input);
        const auto length = iteration == 0 || pattern == 0 ? bytes : 256u;
        const auto generation_start = qpc();
        for (const auto offset : writes) {
            for (unsigned n = offset; n < offset + length; ++n)
                expected[n] = static_cast<unsigned char>(next_word(input) >> 24);
        }
        const auto generation_us = elapsed(generation_start);
        const auto write_start = qpc();
        for (const auto offset : writes)
            std::memcpy(mapped + offset, expected.data() + offset, length);
        const auto cpu_write_us = elapsed(write_start);

        const auto record_start = qpc();
        queue.reset();
        queue.stamp(0);
        if (staging && !writes.empty()) {
            if (iteration) transition(queue.list.Get(), staging.Get(), D3D12_RESOURCE_STATE_COMMON, write_state);
            for (const auto offset : writes)
                queue.list->CopyBufferRegion(staging.Get(), offset, upload.Get(), offset, length);
            transition(queue.list.Get(), staging.Get(), write_state, read_state);
        }
        queue.stamp(1);
        queue.stamp(2);
        queue.list->CopyBufferRegion(readback.Get(), 0, staging ? staging.Get() : upload.Get(), 0, bytes);
        queue.stamp(3);
        queue.list->ResolveQueryData(queue.queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, query_count,
                                     ticks_readback.Get(), 0);
        const auto record_us = elapsed(record_start);
        const auto submit_start = qpc();
        queue.submit();
        const auto submit_us = elapsed(submit_start);
        const auto wait_start = qpc();
        queue.wait(std::min(5000u, opts.timeout_ms));
        const auto wait_us = elapsed(wait_start);

        const auto verify_start = qpc();
        const D3D12_RANGE data_range{0, bytes};
        void* raw_observed{};
        check(readback->Map(0, &data_range, &raw_observed),
              "Map readback");
        const auto* observed = static_cast<const unsigned char*>(raw_observed);
        const auto actual = digest(observed, bytes);
        const bool equal = std::memcmp(observed, expected.data(), bytes) == 0;
        readback->Unmap(0, &no_read);
        const auto wanted = digest(expected.data(), bytes);
        std::array<uint64_t, query_count> timestamps{};
        void* timestamp_data{};
        const D3D12_RANGE timestamp_range{0, sizeof(timestamps)};
        check(ticks_readback->Map(0, &timestamp_range, &timestamp_data), "Map timestamp readback");
        std::memcpy(timestamps.data(), timestamp_data, sizeof(timestamps));
        ticks_readback->Unmap(0, &no_read);
        const auto verify_us = elapsed(verify_start);
        const auto end_to_end = elapsed(total_start);
        if (!std::is_sorted(timestamps.begin(), timestamps.end()))
            throw std::runtime_error("GPU timestamps out of order");

        run.metric(sample, "path", path, "enum", "none");
        run.metric(sample, "pattern", pattern, "enum", "none");
        run.metric(sample, "iteration", iteration, "index", "none");
        run.metric(sample, "bytes", bytes, "bytes", "none");
        run.metric(sample, "updated_bytes", static_cast<double>(writes.size() * length), "bytes", "none");
        run.metric(sample, "checksum_ok", equal && actual == wanted, "bool", "none");
        run.metric(sample, "readback_hash_hi", static_cast<double>(actual >> 32), "u32", "none");
        run.metric(sample, "readback_hash_lo", static_cast<uint32_t>(actual), "u32", "none");
        run.metric(sample, "expected_hash_hi", static_cast<double>(wanted >> 32), "u32", "none");
        run.metric(sample, "expected_hash_lo", static_cast<uint32_t>(wanted), "u32", "none");
        run.metric(sample, "generate", generation_us);
        run.metric(sample, "cpu_write", cpu_write_us);
        run.metric(sample, "record", record_us);
        run.metric(sample, "submit", submit_us);
        run.metric(sample, "fence_wait", wait_us);
        run.metric(sample, "verify", verify_us);
        run.metric(sample, "end_to_end", end_to_end);
        if (staging && !writes.empty())
            run.metric(sample, "gpu_stage_copy", queue.us(timestamps[1] - timestamps[0]), "us", "gpu_queue");
        run.metric(sample, "gpu_readback_copy", queue.us(timestamps[3] - timestamps[2]), "us", "gpu_queue");
        for (unsigned n = 0; n < query_count; ++n) {
            run.metric(sample, "gpu_tick_" + std::to_string(n) + "_hi", static_cast<double>(timestamps[n] >> 32), "u32", "none");
            run.metric(sample, "gpu_tick_" + std::to_string(n) + "_lo", static_cast<uint32_t>(timestamps[n]), "u32", "none");
        }
        ++sample;
        if (!equal || actual != wanted) throw std::runtime_error("memory readback mismatch");
    }
    upload->Unmap(0, nullptr);
}
}

void memory_cpu_test() { self_check(); }

void memory(const Options& opts, const Adapter& adapter, Run& run) {
    self_check();
    ComPtr<ID3D12Device> device;
    check(D3D12CreateDevice(adapter.handle.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)),
          "D3D12CreateDevice");
    D3D12_FEATURE_DATA_D3D12_OPTIONS16 support{};
    const auto supported = device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS16, &support, sizeof(support));
    run.setting("gpu_upload_heap", FAILED(supported) ? "SKIP: Options16 unavailable" :
                support.GPUUploadHeapSupported ? "supported" : "SKIP: adapter does not support GPU Upload");
    run.setting("path_codes", "0=upload-direct,1=upload-default,2=gpu-upload");
    run.setting("pattern_codes", "0=full,1=random sparse,2=static reuse");
    run.setting("queue", "DIRECT, all copies and timestamp queries on one queue");
    run.setting("maximum_buffer_bytes", "1048576");
    run.setting("update_schedule", "full each round, sparse after first round, or no writes after first round");
    run.input_size = sizes[2];
    run.input_unit = "bytes";
    run.limit("First round initializes the whole buffer. End-to-end includes input generating, command recording, wait, and checksum verification; excludes resource setup.");
    run.limit("Transfer-only probe uses readback as the consumer; there is no shader execution or separate copy queue.");
    Queue queue(device.Get());
    run.setting("gpu_timestamp_hz", std::to_string(queue.frequency));
    unsigned sample = 0;
    const auto path_count = SUCCEEDED(supported) && support.GPUUploadHeapSupported ? 3u : 2u;
    run.setting("path_order", "cyclic rotation by seed modulo supported path count");
    for (const auto bytes : sizes)
        for (unsigned pattern = 0; pattern < 3; ++pattern)
            for (unsigned position = 0; position < path_count; ++position)
                test_case(device.Get(), queue, opts, run, bytes,
                          (position + opts.seed % path_count) % path_count, pattern, sample);
}
}
