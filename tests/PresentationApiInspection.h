#pragma once

// Windows 11 公共呈现接口的只读能力检查。只创建自己的 D3D 设备，不操作游戏。
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <presentation.h>
#include <wrl/client.h>
#include <iostream>

namespace presentationInspection {
template<class T> using ComPtr = Microsoft::WRL::ComPtr<T>;

inline bool check(HRESULT result, const char* stage)
{
    if (SUCCEEDED(result)) return true;
    std::cout << "PRESENTATION_ERROR " << stage << " hr=" << std::hex
              << static_cast<unsigned long>(result) << std::dec << std::endl;
    return false;
}

inline bool createDevice(ComPtr<ID3D11Device>& device, ComPtr<ID3D11DeviceContext>& context)
{
    ComPtr<IDXGIFactory1> dxgi;
    if (!check(CreateDXGIFactory1(IID_PPV_ARGS(&dxgi)), "dxgi-factory")) return false;
    const HMONITOR monitor = MonitorFromWindow(GetForegroundWindow(), MONITOR_DEFAULTTOPRIMARY);
    ComPtr<IDXGIAdapter1> selected;
    // 有界枚举；必须匹配前台所在输出，不能把默认集显能力当成游戏屏幕能力。
    for (UINT index = 0; index < 32 && !selected; ++index) {
        ComPtr<IDXGIAdapter1> adapter;
        const HRESULT result = dxgi->EnumAdapters1(index, &adapter);
        if (result == DXGI_ERROR_NOT_FOUND) break;
        if (!check(result, "adapter")) return false;
        for (UINT outputIndex = 0; outputIndex < 32; ++outputIndex) {
            ComPtr<IDXGIOutput> output;
            const HRESULT outputResult = adapter->EnumOutputs(outputIndex, &output);
            if (outputResult == DXGI_ERROR_NOT_FOUND) break;
            if (!check(outputResult, "output")) return false;
            DXGI_OUTPUT_DESC description{};
            if (!check(output->GetDesc(&description), "output-description")) return false;
            if (description.Monitor == monitor) { selected = adapter; break; }
        }
    }
    if (!selected) { std::cout << "PRESENTATION_NO_MATCHING_ADAPTER" << std::endl; return false; }
    DXGI_ADAPTER_DESC1 description{};
    if (!check(selected->GetDesc1(&description), "adapter-description")) return false;
    std::cout << "PRESENTATION_ADAPTER vendor=" << description.VendorId
              << " device=" << description.DeviceId << " luid=" << description.AdapterLuid.HighPart
              << ':' << description.AdapterLuid.LowPart << std::endl;
    // 新 API 要求禁止驱动内部线程优化；所有调用留在当前线程。
    const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_SINGLETHREADED
                     | D3D11_CREATE_DEVICE_PREVENT_INTERNAL_THREADING_OPTIMIZATIONS;
    return check(D3D11CreateDevice(selected.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, flags,
                 nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context), "device");
}

inline int inspect()
{
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    if (!createDevice(device, context)) return 5;
    // 动态查询系统导出，旧版 Windows 不会因测试入口产生装载失败。
    HMODULE library = LoadLibraryExW(L"dcomp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!library) { std::cout << "PRESENTATION_NO_LIBRARY" << std::endl; return 4; }
    struct LibraryGuard { HMODULE value; ~LibraryGuard() { FreeLibrary(value); } } guard{library};
    const auto create = reinterpret_cast<decltype(&CreatePresentationFactory)>(
        GetProcAddress(library, "CreatePresentationFactory"));
    if (!create) { std::cout << "PRESENTATION_NO_ENTRYPOINT" << std::endl; return 4; }
    ComPtr<IPresentationFactory> factory;
    if (!check(create(device.Get(), IID_PPV_ARGS(&factory)), "presentation-factory")) return 5;
    const bool supported = factory->IsPresentationSupported();
    const bool independent = factory->IsPresentationSupportedWithIndependentFlip();
    std::cout << "PRESENTATION_CAPABILITY supported=" << supported
              << " independentFlip=" << independent << std::endl;
    if (!supported) return 6;
    ComPtr<IPresentationManager> manager;
    if (!check(factory->CreatePresentationManager(&manager), "presentation-manager")) return 5;
    std::cout << "PRESENTATION_MANAGER_CREATED nextPresentId=" << manager->GetNextPresentId()
              << " NOT_VISIBILITY_PROOF" << std::endl;
    return 0;
}
}
#endif
