// SPDX-FileCopyrightText: 2026 BOYZ0221
// SPDX-License-Identifier: Apache-2.0

#include "lab.hpp"
#include <d3d10.h>
#include <winternl.h>
#include <d3dkmthk.h>
#include <iomanip>
#include <iostream>
#include <set>
#include <sstream>

namespace lab {
namespace {
void print_topology(LUID luid) {
    D3DKMT_OPENADAPTERFROMLUID opened{luid, 0};
    const auto open_status = D3DKMTOpenAdapterFromLuid(&opened);
    std::cout << " kmt_open_status=" << open_status;
    if (open_status < 0) return;
    D3DKMT_ADAPTERADDRESS address{};
    D3DKMT_QUERYADAPTERINFO query{opened.hAdapter, KMTQAITYPE_ADAPTERADDRESS, &address, sizeof(address)};
    const auto address_status = D3DKMTQueryAdapterInfo(&query);
    std::cout << " kmt_address_status=" << address_status;
    if (address_status >= 0)
        std::cout << " pci_bus_device_function=" << address.BusNumber << ':' << address.DeviceNumber
                  << '.' << address.FunctionNumber;
    D3DKMT_PHYSICAL_ADAPTER_COUNT count{};
    query = {opened.hAdapter, KMTQAITYPE_PHYSICALADAPTERCOUNT, &count, sizeof(count)};
    const auto count_status = D3DKMTQueryAdapterInfo(&query);
    std::cout << " kmt_count_status=" << count_status;
    if (count_status >= 0) std::cout << " kmt_physical_count=" << count.Count;
    const D3DKMT_CLOSEADAPTER close{opened.hAdapter};
    const auto closed = D3DKMTCloseAdapter(&close);
    if (closed < 0) std::cout << " kmt_close_status=" << closed;
}
}

std::vector<Adapter> enumerate() {
    ComPtr<IDXGIFactory1> factory;
    check(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "CreateDXGIFactory1");
    std::vector<Adapter> adapters;
    std::set<std::string> identities;
    for (UINT index = 0; index < 32; ++index) {
        Adapter item;
        const auto hr = factory->EnumAdapters1(index, &item.handle);
        if (hr == DXGI_ERROR_NOT_FOUND) break;
        check(hr, "EnumAdapters1");
        item.index = index;
        check(item.handle->GetDesc1(&item.desc), "GetDesc1");
        char name[512]{};
        if (!WideCharToMultiByte(CP_UTF8, 0, item.desc.Description, -1, name, sizeof(name), nullptr, nullptr))
            throw std::runtime_error("adapter name conversion failed");
        item.name = name;
        std::ostringstream luid, pci;
        luid << std::hex << std::setfill('0') << std::setw(8)
             << static_cast<uint32_t>(item.desc.AdapterLuid.HighPart)
             << ':' << std::setw(8) << item.desc.AdapterLuid.LowPart;
        pci << std::hex << std::setfill('0') << std::setw(4) << item.desc.VendorId
            << ':' << std::setw(4) << item.desc.DeviceId;
        item.luid = luid.str();
        item.pci = pci.str();
        item.duplicate = !identities.insert(item.luid).second;
        item.driver = "unknown";
        LARGE_INTEGER version{};
        if (SUCCEEDED(item.handle->CheckInterfaceSupport(__uuidof(ID3D10Device), &version))) {
            const auto packed = static_cast<uint64_t>(version.QuadPart);
            item.driver = std::to_string((packed >> 48) & 65535) + '.' +
                          std::to_string((packed >> 32) & 65535) + '.' +
                          std::to_string((packed >> 16) & 65535) + '.' + std::to_string(packed & 65535);
        }
        adapters.push_back(std::move(item));
    }
    return adapters;
}

int print_info() {
    std::cout << "qpc_hz=" << qpc_frequency() << " enumerator=IDXGIFactory1::EnumAdapters1\n";
    unsigned usable = 0;
    for (const auto& item : enumerate()) {
        const bool software = (item.desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;
        std::cout << "adapter=" << item.index << " name=" << item.name << " luid=" << item.luid
                  << " pci=" << item.pci << " software=" << software << " duplicate_luid=" << item.duplicate
                  << " flags=" << item.desc.Flags << " driver=" << item.driver
                  << " dedicated_video_bytes=" << item.desc.DedicatedVideoMemory
                  << " dedicated_system_bytes=" << item.desc.DedicatedSystemMemory
                  << " shared_system_bytes=" << item.desc.SharedSystemMemory;
        if (!software) print_topology(item.desc.AdapterLuid);
        ComPtr<ID3D12Device> device;
        if (!software && !item.duplicate &&
            SUCCEEDED(D3D12CreateDevice(item.handle.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)))) {
            ++usable;
            D3D12_FEATURE_DATA_D3D12_OPTIONS1 wave{};
            if (SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS1, &wave, sizeof(wave))))
                std::cout << " wave_ops=" << wave.WaveOps << " wave_min=" << wave.WaveLaneCountMin
                          << " wave_max=" << wave.WaveLaneCountMax;
            else std::cout << " wave_ops=unknown wave_min=unknown wave_max=unknown";
            D3D12_FEATURE_DATA_D3D12_OPTIONS16 memory{};
            if (SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS16, &memory, sizeof(memory))))
                std::cout << " gpu_upload_heap=" << memory.GPUUploadHeapSupported;
            else std::cout << " gpu_upload_heap=unknown";
        } else std::cout << " capability_probe=SKIP";
        std::cout << '\n';
    }
    return usable ? 0 : 77;
}
}
