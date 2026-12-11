// SPDX-FileCopyrightText: 2026 BOYZ0221
// SPDX-License-Identifier: Apache-2.0

#include <iostream>

#ifdef _WIN32
#include "lab.hpp"
#include <cwchar>
#include <limits>
#include <optional>

namespace lab {
void memory_cpu_test();
void etw_cpu_test();
void stop_etw_session(unsigned) noexcept;
}

namespace {
constexpr std::wstring_view worker_flag = L"--internal-worker";

void help() {
    std::cout << "gpu-lab info\n"
              << "gpu-lab benchmark etw|pipeline|memory --out <new-directory>"
              << " [--adapter <DXGI index>] [--iterations <n>] [--seed <uint>]"
              << " [--timeout-ms <n>] [--strategy eager|lazy (pipeline)] [--capture on|off (etw)]\n";
}

unsigned number(std::wstring_view value, unsigned minimum, unsigned maximum) {
    if (value.empty() || value.find_first_not_of(L"0123456789") != value.npos)
        throw std::invalid_argument("expected unsigned decimal argument");
    unsigned result{};
    for (wchar_t ch : value) {
        const auto digit = static_cast<unsigned>(ch - L'0');
        if (result > maximum / 10 || (result == maximum / 10 && digit > maximum % 10))
            throw std::invalid_argument("numeric argument outside allowed range");
        result = result * 10 + digit;
    }
    if (result < minimum) throw std::invalid_argument("numeric argument outside allowed range");
    return result;
}

lab::Options parse(int argc, wchar_t** argv, std::wstring_view module, bool worker) {
    lab::Options options;
    std::set<std::wstring_view> seen;
    const auto end = worker ? argc - 1 : argc;
    for (int index = 3; index < end; index += 2) {
        const std::wstring_view key = argv[index];
        if (index + 1 >= end || !seen.insert(key).second)
            throw std::invalid_argument("each option requires exactly one value");
        const std::wstring_view value = argv[index + 1];
        if (key == L"--out") options.out = value;
        else if (key == L"--adapter") options.adapter = number(value, 0, 31);
        else if (key == L"--iterations") options.iterations = number(value, 1, module == L"etw" ? 1200 : 8);
        else if (key == L"--timeout-ms") options.timeout_ms = number(value, 1000, module == L"etw" ? 60000 : 30000);
        else if (key == L"--seed") options.seed = number(value, 0, std::numeric_limits<unsigned>::max());
        else if (key == L"--strategy" && module == L"pipeline" && (value == L"eager" || value == L"lazy"))
            options.strategy = value == L"eager" ? "eager" : "lazy";
        else if (key == L"--capture" && module == L"etw" && (value == L"on" || value == L"off"))
            options.capture = value == L"on";
        else throw std::invalid_argument("unknown option or invalid value");
    }
    if (options.out.empty() || options.out.filename().empty() ||
        (module == L"memory" && options.iterations < 2))
        throw std::invalid_argument("a new --out directory and at least two memory iterations are required");
    return options;
}

int supervise(const lab::Options& options, bool etw) {
    std::wstring command = GetCommandLineW();
    command += L" ";
    command += worker_flag;
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION child{};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &child))
        throw std::runtime_error("CreateProcessW failed");
    CloseHandle(child.hThread);
    DWORD code = 1;
    const auto outcome = WaitForSingleObject(child.hProcess, options.timeout_ms);
    bool worker_exited = outcome == WAIT_OBJECT_0;
    if (worker_exited) GetExitCodeProcess(child.hProcess, &code);
    else {
        worker_exited = TerminateProcess(child.hProcess, 1) &&
                        WaitForSingleObject(child.hProcess, 3000) == WAIT_OBJECT_0;
        std::cerr << "FAIL: worker exceeded the deadline or could not be observed\n";
    }
    if (worker_exited && etw) lab::stop_etw_session(child.dwProcessId);
    CloseHandle(child.hProcess);
    return static_cast<int>(code);
}

int run(const lab::Options& options, std::wstring_view module) {
    const std::string name = module == L"etw" ? "etw" : module == L"pipeline" ? "pipeline" : "memory";
    lab::Run bundle(options, name);
    std::optional<lab::Adapter> selected;
    std::string reason, status = "PASS";
    int code = 0;
    try {
        const auto adapters = lab::enumerate();
        if (options.adapter >= adapters.size())
            throw lab::Skip("DXGI adapter index unavailable");
        selected = adapters.at(options.adapter);
        if ((selected->desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) || selected->duplicate)
            throw lab::Skip("software adapter or duplicate LUID");
        if (FAILED(D3D12CreateDevice(selected->handle.Get(), D3D_FEATURE_LEVEL_11_0,
                                     __uuidof(ID3D12Device), nullptr)))
            throw lab::Skip("adapter lacks a usable D3D12 device");
        if (module == L"etw") lab::etw(options, *selected, bundle);
        else if (module == L"pipeline") lab::pipeline(options, *selected, bundle);
        else lab::memory(options, *selected, bundle);
    } catch (const lab::Skip& error) {
        status = "SKIP";
        reason = error.what();
        code = 77;
    } catch (const std::exception& error) {
        status = "FAIL";
        reason = error.what();
        code = 1;
    }
    bundle.finish(selected ? &*selected : nullptr, status, reason);
    std::cout << status << ": " << name << (reason.empty() ? "" : ": " + reason) << '\n';
    return code;
}
}

int wmain(int argc, wchar_t** argv) {
    try {
        if (argc == 2 && std::wstring_view(argv[1]) == L"--help") { help(); return 0; }
        if (argc == 2 && std::wstring_view(argv[1]) == L"info") return lab::print_info();
        if (argc == 2 && std::wstring_view(argv[1]) == L"--memory-cpu-test") {
            lab::memory_cpu_test();
            return 0;
        }
        if (argc == 2 && std::wstring_view(argv[1]) == L"--etw-cpu-test") {
            lab::etw_cpu_test();
            return 0;
        }
        if (argc >= 3 && std::wstring_view(argv[1]) == L"benchmark") {
            const std::wstring_view module = argv[2];
            if (module == L"etw" || module == L"pipeline" || module == L"memory") {
                const bool worker = std::wstring_view(argv[argc - 1]) == worker_flag;
                const auto options = parse(argc, argv, module, worker);
                return worker ? run(options, module) : supervise(options, module == L"etw" && options.capture);
            }
        }
        help();
        return 2;
    } catch (const std::invalid_argument& error) {
        std::cerr << error.what() << '\n';
        return 2;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
#else
#include <string_view>

int main(int argc, char** argv) {
    using namespace std::literals;
    if (argc == 2 && argv[1] == "--help"sv) {
        std::cout << "Usage: gpu-lab info\n";
        return 0;
    }
    if (argc == 2 && argv[1] == "info"sv) {
        std::cout << "SKIP: D3D12 capability queries require Windows\n";
        return 77;
    }
    return 2;
}
#endif
