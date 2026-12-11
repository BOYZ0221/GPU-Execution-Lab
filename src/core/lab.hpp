// SPDX-FileCopyrightText: 2026 BOYZ0221
// SPDX-License-Identifier: Apache-2.0

#pragma once
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace lab {
using Microsoft::WRL::ComPtr;
struct Skip : std::runtime_error { using std::runtime_error::runtime_error; };
struct Options {
    std::filesystem::path out;
    unsigned adapter = 0, iterations = 8, timeout_ms = 30000;
    uint32_t seed = 1;
    std::string strategy = "eager";
    bool capture = true;
};
struct Adapter {
    ComPtr<IDXGIAdapter1> handle;
    DXGI_ADAPTER_DESC1 desc{};
    unsigned index{};
    std::string name, luid, pci, driver;
    bool duplicate{};
};
struct Run {
    Run(const Options&, std::string module);
    void metric(unsigned sample, std::string_view name, double value,
                std::string_view unit = "us", std::string_view clock = "cpu_qpc");
    void setting(std::string key, std::string value);
    void limit(std::string);
    void finish(const Adapter*, std::string_view status, std::string_view reason);
    unsigned input_size{};
    std::string input_unit = "items", compiler = "none";
private:
    const Options& opts;
    std::string module;
    std::ofstream samples;
    std::set<unsigned> ids;
    std::map<std::string, std::string> settings;
    std::vector<std::string> limits;
};
std::vector<Adapter> enumerate();
int print_info();
int64_t qpc();
int64_t qpc_frequency();
double elapsed(int64_t);
void check(HRESULT, std::string_view);
void etw(const Options&, const Adapter&, Run&);
void pipeline(const Options&, const Adapter&, Run&);
void memory(const Options&, const Adapter&, Run&);
}
