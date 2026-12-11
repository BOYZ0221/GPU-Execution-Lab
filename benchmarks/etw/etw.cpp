// SPDX-FileCopyrightText: 2026 BOYZ0221
// SPDX-License-Identifier: Apache-2.0

#include "lab.hpp"

#include <d3d12.h>
#include <evntrace.h>
#include <evntcons.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <fstream>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace lab {
namespace {
using Microsoft::WRL::ComPtr;

constexpr unsigned max_presents = 1200;
constexpr GUID dxgi_provider{0xca11c036, 0x0102, 0x4a2d, {0xa6, 0xad, 0xf0, 0x3c, 0xfe, 0xd5, 0xd3, 0xc9}};
// Descriptor IDs from the Microsoft-Windows-DXGI manifest.
constexpr USHORT present_start = 42;
constexpr USHORT present_stop = 43;
constexpr ULONGLONG events_keyword = 0x2;

struct TraceProperties {
    EVENT_TRACE_PROPERTIES properties{};
    wchar_t logger[128]{};
    wchar_t file[1024]{};

    TraceProperties() {
        properties.Wnode.BufferSize = sizeof(*this);
        properties.Wnode.Flags = WNODE_FLAG_TRACED_GUID;
        properties.LoggerNameOffset = offsetof(TraceProperties, logger);
        properties.LogFileNameOffset = offsetof(TraceProperties, file);
    }
};

std::wstring logger_name(unsigned process) {
    return L"GPUExecutionLab-DXGI-" + std::to_wstring(process);
}

void check_status(ULONG status, std::string_view action) {
    check(HRESULT_FROM_WIN32(status), action);
}

bool permission_denied(ULONG status) {
    return status == ERROR_ACCESS_DENIED || status == ERROR_PRIVILEGE_NOT_HELD;
}

class TraceSession {
public:
    TraceSession() = default;
    TraceSession(const TraceSession&) = delete;
    TraceSession& operator=(const TraceSession&) = delete;

    ~TraceSession() {
        if (running_) {
            (void)stop();
        }
    }

    ULONG start(const std::filesystem::path& path, DWORD process) {
        const auto file = std::filesystem::absolute(path).wstring();
        if (file.size() >= std::size(properties_.file)) {
            throw std::runtime_error("ETL path exceeds the trace logger path limit");
        }
        std::copy(file.begin(), file.end(), properties_.file);
        auto& props = properties_.properties;
        props.Wnode.ClientContext = 1; // QueryPerformanceCounter, shared with the app.
        props.BufferSize = 16;
        props.MaximumBuffers = 32;
        props.MaximumFileSize = 16; // MiB.
        props.LogFileMode = EVENT_TRACE_FILE_MODE_SEQUENTIAL;
        const auto name = logger_name(process);
        const auto status = StartTraceW(&handle_, name.c_str(), &props);
        running_ = status == ERROR_SUCCESS;
        return status;
    }

    ULONG enable(DWORD process, ULONG timeout_ms) const {
        struct EventIds {
            BOOLEAN include;
            UCHAR reserved;
            USHORT count;
            USHORT ids[2];
        } event_ids{TRUE, 0, 2, {present_start, present_stop}};
        static_assert(offsetof(EventIds, ids) == offsetof(EVENT_FILTER_EVENT_ID, Events));
        EVENT_FILTER_DESCRIPTOR filters[]{
            {reinterpret_cast<ULONGLONG>(&process), sizeof(process), EVENT_FILTER_TYPE_PID},
            {reinterpret_cast<ULONGLONG>(&event_ids), sizeof(event_ids), EVENT_FILTER_TYPE_EVENT_ID},
        };
        ENABLE_TRACE_PARAMETERS enable{};
        enable.Version = ENABLE_TRACE_PARAMETERS_VERSION_2;
        enable.EnableFilterDesc = filters;
        enable.FilterDescCount = static_cast<ULONG>(std::size(filters));
        return EnableTraceEx2(handle_, &dxgi_provider, EVENT_CONTROL_CODE_ENABLE_PROVIDER,
                              TRACE_LEVEL_VERBOSE, events_keyword, 0, timeout_ms, &enable);
    }

    ULONG stop() noexcept {
        TraceProperties final_properties;
        const auto status = ControlTraceW(handle_, nullptr, &final_properties.properties, EVENT_TRACE_CONTROL_STOP);
        if (status == ERROR_SUCCESS || status == ERROR_WMI_INSTANCE_NOT_FOUND || status == ERROR_MORE_DATA) {
            running_ = false;
        }
        if (status == ERROR_SUCCESS) {
            properties_.properties = final_properties.properties;
        }
        return status;
    }

    const EVENT_TRACE_PROPERTIES& stats() const { return properties_.properties; }

private:
    TraceProperties properties_;
    TRACEHANDLE handle_ = 0;
    bool running_ = false;
};

struct NativeHandle {
    HANDLE value = nullptr;
    NativeHandle() = default;
    NativeHandle(const NativeHandle&) = delete;
    NativeHandle& operator=(const NativeHandle&) = delete;
    ~NativeHandle() { if (value) CloseHandle(value); }
};

class PresentWindow {
public:
    PresentWindow() = default;
    PresentWindow(const PresentWindow&) = delete;
    PresentWindow& operator=(const PresentWindow&) = delete;

    ~PresentWindow() {
        if (window_) DestroyWindow(window_);
        if (atom_) UnregisterClassW(class_name, instance_);
    }

    HWND open() {
        USEROBJECTFLAGS flags{};
        if (!GetUserObjectInformationW(GetProcessWindowStation(), UOI_FLAGS, &flags, sizeof(flags), nullptr) ||
            (flags.dwFlags & WSF_VISIBLE) == 0) {
            throw Skip("DXGI Present workload requires a visible Windows desktop");
        }
        WNDCLASSW window_class{};
        window_class.lpfnWndProc = DefWindowProcW;
        window_class.hInstance = instance_;
        window_class.lpszClassName = class_name;
        atom_ = RegisterClassW(&window_class);
        if (!atom_) check_status(GetLastError(), "RegisterClassW(Present)");
        constexpr DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
        constexpr DWORD ex_style = WS_EX_NOACTIVATE;
        RECT size{0, 0, width, height};
        if (!AdjustWindowRectEx(&size, style, FALSE, ex_style)) {
            check_status(GetLastError(), "AdjustWindowRectEx(Present)");
        }
        window_ = CreateWindowExW(ex_style, class_name, L"GPU Execution Lab - Present",
                                  style, CW_USEDEFAULT, CW_USEDEFAULT, size.right - size.left,
                                  size.bottom - size.top, nullptr, nullptr, instance_, nullptr);
        if (!window_) check_status(GetLastError(), "CreateWindowExW(Present)");
        ShowWindow(window_, SW_SHOWNOACTIVATE);
        return window_;
    }

    void pump() const {
        MSG message{};
        while (PeekMessageW(&message, window_, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        if (!IsWindow(window_)) {
            throw Skip("DXGI Present workload window was closed");
        }
    }

    static constexpr LONG width = 640;
    static constexpr LONG height = 360;

private:
    static constexpr wchar_t class_name[] = L"GPUExecutionLabPresentWindow";
    HINSTANCE instance_ = GetModuleHandleW(nullptr);
    ATOM atom_ = 0;
    HWND window_ = nullptr;
};

struct PresentCall {
    std::int64_t begin;
    std::int64_t end;
    HRESULT result;
};

class PresentWorkload {
public:
    void open(IDXGIAdapter1* adapter, HWND window) {
        check(D3D12CreateDevice(adapter, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device_)),
              "D3D12CreateDevice(Present)");
        D3D12_COMMAND_QUEUE_DESC queue_desc{};
        queue_desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        check(device_->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue_)), "CreateCommandQueue(Present)");
        ComPtr<IDXGIFactory2> factory;
        check(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "CreateDXGIFactory1(Present)");
        DXGI_SWAP_CHAIN_DESC1 swap_desc{};
        swap_desc.Width = PresentWindow::width;
        swap_desc.Height = PresentWindow::height;
        swap_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        swap_desc.SampleDesc.Count = 1;
        swap_desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        swap_desc.BufferCount = static_cast<UINT>(buffers_.size());
        swap_desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        swap_desc.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
        ComPtr<IDXGISwapChain1> swap;
        check(factory->CreateSwapChainForHwnd(queue_.Get(), window, &swap_desc, nullptr, nullptr, &swap),
              "CreateSwapChainForHwnd(Present)");
        check(factory->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER), "MakeWindowAssociation(Present)");
        check(swap.As(&swap_), "QueryInterface(IDXGISwapChain3)");
        check(swap_->SetMaximumFrameLatency(1), "SetMaximumFrameLatency(Present)");
        latency_.value = swap_->GetFrameLatencyWaitableObject();
        if (!latency_.value) throw std::runtime_error("DXGI did not return a frame latency handle");

        D3D12_DESCRIPTOR_HEAP_DESC heap_desc{};
        heap_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        heap_desc.NumDescriptors = static_cast<UINT>(buffers_.size());
        check(device_->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&rtv_heap_)), "CreateDescriptorHeap(RTV)");
        auto rtv = rtv_heap_->GetCPUDescriptorHandleForHeapStart();
        const auto increment = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        for (UINT i = 0; i < buffers_.size(); ++i) {
            check(swap_->GetBuffer(i, IID_PPV_ARGS(&buffers_[i])), "GetBuffer(Present)");
            rtvs_[i] = rtv;
            device_->CreateRenderTargetView(buffers_[i].Get(), nullptr, rtv);
            rtv.ptr += increment;
        }

        check(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator_)),
              "CreateCommandAllocator(Present)");
        check(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator_.Get(), nullptr,
                                         IID_PPV_ARGS(&list_)), "CreateCommandList(Present)");
        check(list_->Close(), "Close initial Present command list");
        check(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)), "CreateFence(Present)");
        completion_.value = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!completion_.value) check_status(GetLastError(), "CreateEventW(Present fence)");
    }

    PresentCall present(unsigned index, std::uint32_t seed, DWORD wait_ms) {
        wait(latency_.value, wait_ms, "DXGI frame latency");
        check(allocator_->Reset(), "Reset Present allocator");
        check(list_->Reset(allocator_.Get(), nullptr), "Reset Present command list");
        const auto buffer = swap_->GetCurrentBackBufferIndex();
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition = {buffers_[buffer].Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                              D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET};
        list_->ResourceBarrier(1, &barrier);
        const auto shade = static_cast<float>((seed + index) & 15u) / 16.0f;
        const float rgba[]{0.125f, shade, 0.375f, 1.0f};
        list_->ClearRenderTargetView(rtvs_[buffer], rgba, 0, nullptr);
        std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
        list_->ResourceBarrier(1, &barrier);
        check(list_->Close(), "Close Present command list");
        ID3D12CommandList* commands[]{list_.Get()};
        queue_->ExecuteCommandLists(1, commands);
        const UINT64 fence = static_cast<UINT64>(index) + 1;
        check(queue_->Signal(fence_.Get(), fence), "Signal Present fence");
        check(fence_->SetEventOnCompletion(fence, completion_.value), "SetEventOnCompletion(Present)");
        wait(completion_.value, wait_ms, "Present clear fence");
        check(device_->GetDeviceRemovedReason(), "GetDeviceRemovedReason(Present)");

        const auto begin = qpc();
        const auto result = swap_->Present(1, 0);
        const auto end = qpc();
        return {begin, end, result};
    }

private:
    static void wait(HANDLE handle, DWORD timeout, const char* operation) {
        const auto status = WaitForSingleObject(handle, timeout);
        if (status == WAIT_TIMEOUT) throw std::runtime_error(std::string(operation) + " timed out");
        if (status == WAIT_FAILED) check_status(GetLastError(), operation);
    }

    ComPtr<ID3D12Device> device_;
    ComPtr<ID3D12CommandQueue> queue_;
    ComPtr<IDXGISwapChain3> swap_;
    ComPtr<ID3D12DescriptorHeap> rtv_heap_;
    std::array<ComPtr<ID3D12Resource>, 2> buffers_;
    std::array<D3D12_CPU_DESCRIPTOR_HANDLE, 2> rtvs_{};
    ComPtr<ID3D12CommandAllocator> allocator_;
    ComPtr<ID3D12GraphicsCommandList> list_;
    ComPtr<ID3D12Fence> fence_;
    NativeHandle completion_;
    NativeHandle latency_;
};

struct PresentEvent {
    std::int64_t tick;
    USHORT id;
    UCHAR opcode;
    UCHAR version;
};

struct TraceEvents {
    DWORD process;
    DWORD thread;
    std::array<PresentEvent, max_presents * 4> events{};
    std::size_t count = 0;
    std::size_t overflow = 0;
};

void WINAPI collect_event(EVENT_RECORD* record) noexcept {
    const auto& header = record->EventHeader;
    const auto& descriptor = header.EventDescriptor;
    if (!IsEqualGUID(header.ProviderId, dxgi_provider) ||
        (descriptor.Id != present_start && descriptor.Id != present_stop)) {
        return;
    }
    auto& trace = *static_cast<TraceEvents*>(record->UserContext);
    if (header.ProcessId != trace.process || header.ThreadId != trace.thread) {
        return;
    }
    if (trace.count == trace.events.size()) {
        ++trace.overflow;
        return;
    }
    trace.events[trace.count++] = {header.TimeStamp.QuadPart, descriptor.Id, descriptor.Opcode, descriptor.Version};
}

bool decode(const std::filesystem::path& path, LONGLONG frequency, TraceEvents& trace, Run& run) {
    auto file = path.wstring();
    EVENT_TRACE_LOGFILEW log{};
    log.LogFileName = file.data();
    log.ProcessTraceMode = PROCESS_TRACE_MODE_EVENT_RECORD | PROCESS_TRACE_MODE_RAW_TIMESTAMP;
    log.EventRecordCallback = collect_event;
    log.Context = &trace;
    auto handle = OpenTraceW(&log);
    if (handle == INVALID_PROCESSTRACE_HANDLE) {
        const auto error = GetLastError();
        run.setting("etw_open_trace_status", std::to_string(error));
        if (permission_denied(error)) throw Skip("OpenTraceW denied access to the DXGI ETL");
        check_status(error, "OpenTraceW(DXGI)");
    }
    const auto status = ProcessTrace(&handle, 1, nullptr, nullptr);
    const auto close_status = CloseTrace(handle);
    run.setting("etw_open_trace_status", "0");
    run.setting("etw_process_trace_status", std::to_string(status));
    run.setting("etw_close_trace_status", std::to_string(close_status));
    check_status(status, "ProcessTrace(DXGI)");
    check_status(close_status, "CloseTrace(DXGI)");
    run.setting("etw_clock_type", std::to_string(log.LogfileHeader.ReservedFlags));
    run.setting("etw_qpc_frequency_hz", std::to_string(log.LogfileHeader.PerfFreq.QuadPart));
    run.setting("etw_header_events_lost", std::to_string(log.LogfileHeader.EventsLost));
    run.setting("etw_header_buffers_lost", std::to_string(log.LogfileHeader.BuffersLost));
    if (log.LogfileHeader.ReservedFlags != 1 || log.LogfileHeader.PerfFreq.QuadPart != frequency) {
        throw std::runtime_error("DXGI ETL clock could not be matched to application QPC");
    }
    return log.LogfileHeader.EventsLost == 0 && log.LogfileHeader.BuffersLost == 0;
}

std::ofstream csv(const std::filesystem::path& path) {
    std::ofstream stream;
    stream.exceptions(std::ios::badbit | std::ios::failbit);
    stream.open(path, std::ios::out | std::ios::binary);
    return stream;
}

struct Pair {
    unsigned starts = 0;
    unsigned stops = 0;
    unsigned invalid = 0;
    std::int64_t start = 0;
    std::int64_t stop = 0;

    void add(const PresentEvent& event) {
        if (event.id == present_start && event.opcode == EVENT_TRACE_TYPE_START) {
            if (++starts == 1) start = event.tick;
        } else if (event.id == present_stop && event.opcode == EVENT_TRACE_TYPE_END) {
            if (++stops == 1) stop = event.tick;
        } else {
            ++invalid;
        }
    }

    bool matched() const { return starts == 1 && stops == 1 && invalid == 0 && start <= stop; }
};

std::optional<std::size_t> matching_call(std::span<const PresentCall> calls, std::int64_t tick) {
    std::optional<std::size_t> match;
    for (std::size_t i = 0; i < calls.size(); ++i) {
        if (calls[i].begin <= tick && tick <= calls[i].end) {
            if (match) return std::nullopt;
            match = i;
        }
    }
    return match;
}

void compare(const std::filesystem::path& raw, const std::vector<PresentCall>& calls, const TraceEvents& trace,
             LONGLONG frequency, bool lossless, Run& run) {
    auto events_csv = csv(raw / "dxgi_events.csv");
    auto pairs_csv = csv(raw / "dxgi_pairs.csv");
    events_csv << "process_id,thread_id,qpc_tick,event_id,opcode,version,sample_id\n";
    pairs_csv << "sample_id,begin_qpc,end_qpc,starts,stops,invalid,start_qpc,stop_qpc,pair_status\n";
    std::vector<Pair> pairs(calls.size());
    unsigned outside = 0;
    for (std::size_t i = 0; i < trace.count; ++i) {
        const auto& event = trace.events[i];
        const auto call = matching_call(calls, event.tick);
        events_csv << trace.process << ',' << trace.thread << ',' << event.tick << ',' << event.id << ','
                   << static_cast<unsigned>(event.opcode) << ',' << static_cast<unsigned>(event.version) << ',';
        if (call) {
            events_csv << *call;
            pairs[*call].add(event);
        } else {
            ++outside;
        }
        events_csv << '\n';
    }

    unsigned matched = 0;
    for (std::size_t i = 0; i < calls.size(); ++i) {
        const auto& call = calls[i];
        const auto& pair = pairs[i];
        pairs_csv << i << ',' << call.begin << ',' << call.end << ',' << pair.starts << ',' << pair.stops << ','
                  << pair.invalid << ',';
        if (pair.starts == 1) pairs_csv << pair.start;
        pairs_csv << ',';
        if (pair.stops == 1) pairs_csv << pair.stop;
        pairs_csv << ',' << (pair.matched() ? "matched" : "invalid") << '\n';
        if (pair.matched()) ++matched;
    }
    events_csv.close();
    pairs_csv.close();

    run.setting("etw_events_decoded", std::to_string(trace.count));
    run.setting("etw_events_outside_unique_window", std::to_string(outside));
    run.setting("etw_decode_overflow", std::to_string(trace.overflow));
    run.setting("etw_pairs_matched", std::to_string(matched));
    if (!lossless || trace.overflow != 0 || outside != 0 || matched != calls.size()) {
        throw std::runtime_error("DXGI trace lost events or did not contain one unambiguous Present pair per call");
    }

    const auto us = [frequency](std::int64_t ticks) { return static_cast<double>(ticks) * 1e6 / static_cast<double>(frequency); };
    for (unsigned i = 0; i < calls.size(); ++i) {
        const auto& call = calls[i];
        const auto& pair = pairs[i];
        run.metric(i, "present_app_duration", us(call.end - call.begin));
        run.metric(i, "present_etw_duration", us(pair.stop - pair.start));
        run.metric(i, "present_etw_entry_offset", us(pair.start - call.begin));
        run.metric(i, "present_etw_exit_offset", us(call.end - pair.stop));
    }
}
} // namespace

void etw_cpu_test() {
    const std::array calls{PresentCall{10, 30, S_OK}, PresentCall{30, 60, S_OK}};
    const PresentEvent start{10, present_start, EVENT_TRACE_TYPE_START, 0};
    const PresentEvent stop{20, present_stop, EVENT_TRACE_TYPE_END, 0};
    const auto start_call = matching_call(calls, start.tick);
    const auto stop_call = matching_call(calls, stop.tick);
    if (start_call != 0 || stop_call != 0 || matching_call(calls, 60) != 1) {
        throw std::runtime_error("ETW pairing rejected an event in a unique call window");
    }
    if (matching_call(calls, 9) || matching_call(calls, 61) || matching_call(calls, 30)) {
        throw std::runtime_error("ETW pairing accepted an event outside a unique call window");
    }
    Pair pair;
    pair.add(start);
    if (pair.matched()) throw std::runtime_error("ETW pairing accepted a missing stop");
    pair.add(stop);
    if (!pair.matched()) throw std::runtime_error("ETW pairing rejected a complete pair");
    pair.add(start);
    if (pair.matched()) throw std::runtime_error("ETW pairing accepted a duplicate start");

    Pair inverted;
    inverted.add(PresentEvent{25, present_start, EVENT_TRACE_TYPE_START, 0});
    inverted.add(stop);
    if (inverted.matched()) throw std::runtime_error("ETW pairing accepted an inverted time interval");
}

void stop_etw_session(unsigned process) noexcept {
    try {
        auto name = logger_name(process);
        TraceProperties properties;
        (void)ControlTraceW(0, name.c_str(), &properties.properties, EVENT_TRACE_CONTROL_STOP);
    } catch (...) {
        // The timed-out worker's status remains the primary failure.
    }
}

void etw(const Options& opts, const Adapter& adapter, Run& run) {
    if (opts.iterations == 0 || opts.iterations > max_presents) {
        throw std::invalid_argument("ETW requires 1 through 1200 Present calls");
    }
    const auto process = GetCurrentProcessId();
    const auto thread = GetCurrentThreadId();
    const auto wait_ms = static_cast<DWORD>(std::min(5000u, opts.timeout_ms));
    const auto raw = opts.out / "raw";
    const auto path = std::filesystem::absolute(raw / "dxgi_present.etl");
    const auto frequency = qpc_frequency();
    run.input_size = opts.iterations;
    run.input_unit = "Present calls";
    run.setting("present_process_id", std::to_string(process));
    run.setting("present_thread_id", std::to_string(thread));
    run.setting("present_qpc_frequency_hz", std::to_string(frequency));
    run.setting("present_workload", "640x360 RGBA8 flip-discard HWND, 2 buffers, latency 1, clear then Present(1,0)");
    run.setting("etw_provider", "Microsoft-Windows-DXGI {CA11C036-0102-4A2D-A6AD-F03CFED5D3C9}");
    run.setting("etw_decoder", "gpu-lab LAB-02 DXGI Present header decoder v1");
    run.setting("etw_event_ids", "42,43");
    run.setting("etw_capture", opts.capture ? "on" : "off");
    run.limit("CPU API and DXGI provider boundaries reflect this paced synthetic workload. Display, compositor, and GPU execution times are outside these intervals.");

    PresentWindow window;
    PresentWorkload workload;
    workload.open(adapter.handle.Get(), window.open());
    TraceSession session;
    std::string unavailable;
    if (opts.capture) {
        const auto start_status = session.start(path, process);
        run.setting("etw_start_status", std::to_string(start_status));
        if (permission_denied(start_status)) {
            unavailable = "StartTraceW denied permission for the DXGI ETW session (Win32 " + std::to_string(start_status) + ")";
        } else {
            check_status(start_status, "StartTraceW(DXGI)");
            const auto enable_status = session.enable(process, wait_ms);
            run.setting("etw_enable_status", std::to_string(enable_status));
            if (permission_denied(enable_status)) {
                const auto stop_status = session.stop();
                run.setting("etw_stop_status", std::to_string(stop_status));
                check_status(stop_status, "ControlTraceW(stop denied DXGI provider session)");
                unavailable = "EnableTraceEx2 denied permission for the DXGI provider (Win32 " + std::to_string(enable_status) + ")";
            } else {
                check_status(enable_status, "EnableTraceEx2(DXGI)");
            }
        }
    }

    auto app_csv = csv(raw / "app_present.csv");
    app_csv << "sample_id,process_id,thread_id,begin_qpc,end_qpc,qpc_frequency_hz,sync_interval,flags,hresult\n";
    std::vector<PresentCall> calls;
    calls.reserve(opts.iterations);
    unsigned occluded = 0;
    for (unsigned i = 0; i < opts.iterations; ++i) {
        window.pump();
        const auto call = workload.present(i, opts.seed, wait_ms);
        calls.push_back(call);
        app_csv << i << ',' << process << ',' << thread << ',' << call.begin << ',' << call.end << ','
                << frequency << ",1,0," << call.result << '\n';
        app_csv.flush();
        if (call.result == DXGI_STATUS_OCCLUDED) ++occluded;
        check(call.result, "IDXGISwapChain::Present");
    }
    app_csv.close();
    run.setting("present_calls_recorded", std::to_string(calls.size()));
    run.setting("present_occluded_calls", std::to_string(occluded));
    if (!opts.capture) {
        run.limit("Application-only control; no ETW event or displayed-frame validation.");
        for (unsigned index = 0; index < calls.size(); ++index)
            run.metric(index, "present_app_duration",
                       static_cast<double>(calls[index].end - calls[index].begin) * 1e6 /
                       static_cast<double>(frequency));
        return;
    }
    if (!unavailable.empty()) throw Skip(unavailable);

    const auto stop_status = session.stop();
    run.setting("etw_stop_status", std::to_string(stop_status));
    check_status(stop_status, "ControlTraceW(stop DXGI)");
    const auto& stats = session.stats();
    run.setting("etw_events_lost", std::to_string(stats.EventsLost));
    run.setting("etw_log_buffers_lost", std::to_string(stats.LogBuffersLost));
    run.setting("etw_realtime_buffers_lost", std::to_string(stats.RealTimeBuffersLost));
    run.setting("etw_buffers_written", std::to_string(stats.BuffersWritten));
    const bool lossless = stats.EventsLost == 0 && stats.LogBuffersLost == 0 && stats.RealTimeBuffersLost == 0;
    TraceEvents trace{process, thread};
    const bool header_lossless = decode(path, frequency, trace, run);
    compare(raw, calls, trace, frequency, lossless && header_lossless, run);
}
} // namespace lab
