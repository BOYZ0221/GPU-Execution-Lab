// SPDX-FileCopyrightText: 2026 BOYZ0221
// SPDX-License-Identifier: Apache-2.0

#include "lab.hpp"
#include <winternl.h>
#include <cmath>
#include <cstring>
#include <iomanip>
#include <sstream>

namespace lab {
namespace {
std::string json(std::string_view value) {
    std::ostringstream out;
    out << '"';
    for (const unsigned char ch : value) {
        if (ch == '"' || ch == '\\') out << '\\' << static_cast<char>(ch);
        else if (ch < 32) out << "\\u00" << std::hex << std::setw(2) << std::setfill('0') << unsigned(ch);
        else out << static_cast<char>(ch);
    }
    out << '"';
    return out.str();
}

std::string os_version() {
    using Query = LONG(WINAPI*)(RTL_OSVERSIONINFOW*);
    const auto proc = GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
    Query query{};
    static_assert(sizeof(query) == sizeof(proc));
    std::memcpy(&query, &proc, sizeof(query));
    RTL_OSVERSIONINFOW version{};
    version.dwOSVersionInfoSize = sizeof(version);
    if (!query || query(&version)) return "unknown";
    return std::to_string(version.dwMajorVersion) + "." +
           std::to_string(version.dwMinorVersion) + "." + std::to_string(version.dwBuildNumber);
}
}

void check(HRESULT hr, std::string_view operation) {
    if (SUCCEEDED(hr)) return;
    std::ostringstream out;
    out << operation << " failed (HRESULT 0x" << std::hex << static_cast<uint32_t>(hr) << ')';
    throw std::runtime_error(out.str());
}

int64_t qpc() {
    LARGE_INTEGER value{};
    if (!QueryPerformanceCounter(&value)) throw std::runtime_error("QueryPerformanceCounter failed");
    return value.QuadPart;
}
int64_t qpc_frequency() {
    static const auto frequency = [] {
        LARGE_INTEGER value{};
        if (!QueryPerformanceFrequency(&value) || value.QuadPart <= 0)
            throw std::runtime_error("QueryPerformanceFrequency failed");
        return value.QuadPart;
    }();
    return frequency;
}
double elapsed(int64_t start) {
    return static_cast<double>(qpc() - start) * 1e6 / static_cast<double>(qpc_frequency());
}

Run::Run(const Options& options, std::string name) : opts(options), module(std::move(name)) {
    if (!std::filesystem::create_directory(opts.out)) throw std::runtime_error("output directory already exists");
    std::filesystem::create_directory(opts.out / "raw");
    samples.exceptions(std::ios::badbit | std::ios::failbit);
    samples.open(opts.out / "raw/samples.csv", std::ios::binary);
    samples << "sample_id,metric,value,unit,clock\n" << std::setprecision(15);
    setting("qpc_hz", std::to_string(qpc_frequency()));
    setting("windows_sdk", LAB_SDK);
    setting("host_compiler", LAB_HOST_COMPILER);
    setting("source_state", LAB_SOURCE_STATE);
    setting("iterations_requested", std::to_string(opts.iterations));
    setting("timeout_ms", std::to_string(opts.timeout_ms));
}
void Run::metric(unsigned sample, std::string_view name, double value, std::string_view unit, std::string_view clock) {
    if (!std::isfinite(value) || name.empty() || name.find_first_of(",\"\r\n") != name.npos ||
        unit.empty() || unit.find_first_of(",\"\r\n") != unit.npos ||
        (clock != "cpu_qpc" && clock != "gpu_queue" && clock != "none"))
        throw std::runtime_error("invalid metric");
    ids.insert(sample);
    samples << sample << ',' << name << ',' << value << ',' << unit << ',' << clock << '\n';
}
void Run::setting(std::string key, std::string value) { settings[std::move(key)] = std::move(value); }
void Run::limit(std::string value) { limits.push_back(std::move(value)); }
void Run::finish(const Adapter* adapter, std::string_view status, std::string_view reason) {
    samples.close();
    if (status == "SKIP" && !ids.empty()) {
        std::filesystem::rename(opts.out / "raw/samples.csv", opts.out / "raw/partial_samples.csv");
        std::ofstream empty(opts.out / "raw/samples.csv");
        empty.exceptions(std::ios::badbit | std::ios::failbit);
        empty << "sample_id,metric,value,unit,clock\n";
        ids.clear();
    }
    if (adapter) {
        setting("adapter_luid", adapter->luid);
        setting("adapter_dxgi_index", std::to_string(adapter->index));
        setting("adapter_enumerator", "IDXGIFactory1::EnumAdapters1");
    }
    std::ofstream out(opts.out / "run.json", std::ios::binary);
    out.exceptions(std::ios::badbit | std::ios::failbit);
    out << "{\n  \"experiment_id\":" << json(module + "-lab02")
        << ",\n  \"experiment_version\":" << json(LAB_VERSION) << ",\n  \"schema_version\":1"
        << ",\n  \"git_commit\":" << json(LAB_COMMIT)
        << ",\n  \"module\":" << json(module) << ",\n  \"evidence_kind\":\"measured\""
        << ",\n  \"gpu_model\":" << json(adapter ? adapter->name : "unknown")
        << ",\n  \"gpu_device_id\":" << json(adapter ? adapter->pci : "unknown")
        << ",\n  \"driver_version\":" << json(adapter ? adapter->driver : "unknown")
        << ",\n  \"os_version\":" << json(os_version()) << ",\n  \"compiler_version\":" << json(compiler)
        << ",\n  \"configuration\":{";
    const char* separator = "";
    for (const auto& [key, value] : settings) {
        out << separator << json(key) << ':' << json(value);
        separator = ",";
    }
    out << "},\n  \"input_size\":" << input_size << ",\n  \"input_unit\":" << json(input_unit)
        << ",\n  \"seed\":" << opts.seed << ",\n  \"timing_unit\":\"us\""
        << ",\n  \"validation_result\":" << json(status) << ",\n  \"sample_count\":" << ids.size()
        << ",\n  \"limitations\":[";
    separator = "";
    for (const auto& entry : limits) {
        out << separator << json(entry);
        separator = ",";
    }
    out << "],\n  \"status_reason\":" << json(reason) << "\n}\n";
    out.close();
}
}
