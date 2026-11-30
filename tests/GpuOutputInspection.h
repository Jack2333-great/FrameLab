#pragma once

// 只读显示链路诊断：能力标志不等于某个悬浮窗口已经被提升到硬件叠加平面。
// 不创建可见窗口、不建立游戏句柄、不改驱动设置，不向其他进程写入代码。
#include <QString>
#include <iostream>
#include <vector>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

inline int inspectActiveDisplaySignals()
{
    // CCD 将桌面源尺寸和输出信号尺寸分开；EnumDisplaySettings 的尺寸不能代替两者。
    // 只查询当前路径，不调用 SetDisplayConfig；信号时钟也不能单独证明 DSC 已启用。
    constexpr UINT32 flags = QDC_ONLY_ACTIVE_PATHS;
    std::vector<DISPLAYCONFIG_PATH_INFO> paths;
    std::vector<DISPLAYCONFIG_MODE_INFO> modes;
    LONG result = ERROR_INSUFFICIENT_BUFFER;
    for (int attempt = 0; attempt < 3 && result == ERROR_INSUFFICIENT_BUFFER; ++attempt) {
        UINT32 pathCount = 0, modeCount = 0;
        result = GetDisplayConfigBufferSizes(flags, &pathCount, &modeCount);
        if (result != ERROR_SUCCESS) break;
        if (pathCount > 128 || modeCount > 1024) {
            std::cout << "DISPLAY_SIGNAL_LIMIT PATHS " << pathCount << " MODES " << modeCount << std::endl;
            return 1;
        }
        paths.resize(pathCount); modes.resize(modeCount);
        result = QueryDisplayConfig(flags, &pathCount, paths.data(), &modeCount, modes.data(), nullptr);
        if (result == ERROR_SUCCESS) { paths.resize(pathCount); modes.resize(modeCount); }
    }
    std::cout << "DISPLAY_SIGNAL_QUERY WIN32 " << result << std::endl;
    if (result != ERROR_SUCCESS) return 1;
    for (const auto& path : paths) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
        source.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof(source),
                         path.sourceInfo.adapterId, path.sourceInfo.id};
        const LONG sourceResult = DisplayConfigGetDeviceInfo(&source.header);
        DISPLAYCONFIG_TARGET_DEVICE_NAME target{};
        target.header = {DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME, sizeof(target),
                         path.targetInfo.adapterId, path.targetInfo.id};
        const LONG targetResult = DisplayConfigGetDeviceInfo(&target.header);
        std::cout << "DISPLAY_SIGNAL_PATH SOURCE_HR " << sourceResult << " NAME "
            << (sourceResult == ERROR_SUCCESS ? QString::fromWCharArray(source.viewGdiDeviceName).toStdString() : "unknown")
            << " TARGET_HR " << targetResult << " MONITOR "
            << (targetResult == ERROR_SUCCESS ? QString::fromWCharArray(target.monitorFriendlyDeviceName).toStdString() : "unknown")
            << " LUID " << std::hex << unsigned(path.targetInfo.adapterId.HighPart) << ':'
            << path.targetInfo.adapterId.LowPart << std::dec << " TARGET_ID " << path.targetInfo.id
            << " TECHNOLOGY " << unsigned(path.targetInfo.outputTechnology)
            << " SCALING " << unsigned(path.targetInfo.scaling)
            << " ROTATION " << unsigned(path.targetInfo.rotation)
            << " PATH_REFRESH " << path.targetInfo.refreshRate.Numerator << '/'
            << path.targetInfo.refreshRate.Denominator << std::endl;
        const UINT32 sourceIndex = path.sourceInfo.modeInfoIdx;
        const UINT32 targetIndex = path.targetInfo.modeInfoIdx;
        if (sourceIndex < modes.size() && modes[sourceIndex].infoType == DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE) {
            const auto& mode = modes[sourceIndex].sourceMode;
            std::cout << "DISPLAY_SIGNAL_SOURCE " << mode.width << 'x' << mode.height
                << " PIXEL_FORMAT " << unsigned(mode.pixelFormat) << std::endl;
        } else std::cout << "DISPLAY_SIGNAL_SOURCE_UNAVAILABLE" << std::endl;
        if (targetIndex < modes.size() && modes[targetIndex].infoType == DISPLAYCONFIG_MODE_INFO_TYPE_TARGET) {
            const auto& signal = modes[targetIndex].targetMode.targetVideoSignalInfo;
            std::cout << "DISPLAY_SIGNAL_TARGET ACTIVE " << signal.activeSize.cx << 'x' << signal.activeSize.cy
                << " TOTAL " << signal.totalSize.cx << 'x' << signal.totalSize.cy
                << " PIXEL_RATE " << signal.pixelRate
                << " VSYNC " << signal.vSyncFreq.Numerator << '/' << signal.vSyncFreq.Denominator << std::endl;
        } else std::cout << "DISPLAY_SIGNAL_TARGET_UNAVAILABLE" << std::endl;
    }
    return 0;
}

inline int inspectGpuOutputs()
{
    // 记录实际传输信号，避免因 DPI 或 GPU/显示器缩放误读全屏模式。
    inspectActiveDisplaySignals();
    using Microsoft::WRL::ComPtr;
    ComPtr<IDXGIFactory1> factory;
    const HRESULT created = CreateDXGIFactory1(IID_PPV_ARGS(&factory));
    if (FAILED(created)) {
        std::cout << "GPU_FACTORY_HR " << std::hex << unsigned(created) << std::dec << std::endl;
        return 1;
    }
    unsigned activeOutputs = 0;
    for (UINT a = 0; ; ++a) {
        ComPtr<IDXGIAdapter1> adapter;
        const HRESULT enumerated = factory->EnumAdapters1(a, &adapter);
        if (enumerated == DXGI_ERROR_NOT_FOUND) break;
        if (FAILED(enumerated)) return 2;
        DXGI_ADAPTER_DESC1 adapterDesc{};
        const HRESULT descResult = adapter->GetDesc1(&adapterDesc);
        std::cout << "GPU_ADAPTER " << a << " DESC_HR " << std::hex << unsigned(descResult)
            << " LUID " << unsigned(adapterDesc.AdapterLuid.HighPart) << ':' << adapterDesc.AdapterLuid.LowPart
            << std::dec << " NAME " << QString::fromWCharArray(adapterDesc.Description).toStdString()
            << " VENDOR " << adapterDesc.VendorId << " DEVICE " << adapterDesc.DeviceId << std::endl;
        ComPtr<ID3D11Device> device;
        const HRESULT deviceResult = D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN,
            nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION,
            &device, nullptr, nullptr);
        for (UINT o = 0; ; ++o) {
            ComPtr<IDXGIOutput> output;
            const HRESULT result = adapter->EnumOutputs(o, &output);
            if (result == DXGI_ERROR_NOT_FOUND) break;
            if (FAILED(result)) return 3;
            DXGI_OUTPUT_DESC desc{};
            const HRESULT outputDescResult = output->GetDesc(&desc);
            std::cout << "GPU_OUTPUT " << a << ':' << o << " DESC_HR " << std::hex << unsigned(outputDescResult)
                << std::dec << " NAME " << QString::fromWCharArray(desc.DeviceName).toStdString()
                << " ATTACHED " << desc.AttachedToDesktop << " RECT " << desc.DesktopCoordinates.left << ','
                << desc.DesktopCoordinates.top << ',' << desc.DesktopCoordinates.right-desc.DesktopCoordinates.left
                << ',' << desc.DesktopCoordinates.bottom-desc.DesktopCoordinates.top << std::endl;
            if (FAILED(outputDescResult) || !desc.AttachedToDesktop) continue;
            ++activeOutputs;
            DEVMODEW mode{}; mode.dmSize = sizeof(mode);
            const bool modeOk = EnumDisplaySettingsW(desc.DeviceName, ENUM_CURRENT_SETTINGS, &mode);
            std::cout << "GPU_DISPLAY_MODE OK " << modeOk << " WIDTH " << mode.dmPelsWidth
                << " HEIGHT " << mode.dmPelsHeight << " HZ_INTEGER " << mode.dmDisplayFrequency << std::endl;
            ComPtr<IDXGIOutput2> output2;
            const HRESULT query2 = output.As(&output2);
            std::cout << "GPU_OVERLAYS QUERY_HR " << std::hex << unsigned(query2) << std::dec;
            if (SUCCEEDED(query2)) std::cout << " SUPPORTED " << output2->SupportsOverlays();
            std::cout << std::endl;
            ComPtr<IDXGIOutput6> output6;
            const HRESULT query6 = output.As(&output6);
            DXGI_OUTPUT_DESC1 colorDesc{};
            const HRESULT colorResult = SUCCEEDED(query6) ? output6->GetDesc1(&colorDesc) : query6;
            std::cout << "GPU_OUTPUT_COLOR HR " << std::hex << unsigned(colorResult) << std::dec;
            if (SUCCEEDED(colorResult)) std::cout << " BITS " << colorDesc.BitsPerColor
                << " SPACE " << unsigned(colorDesc.ColorSpace);
            std::cout << std::endl;
            UINT flags = 0;
            const HRESULT compositionResult = SUCCEEDED(query6)
                ? output6->CheckHardwareCompositionSupport(&flags) : query6;
            std::cout << "GPU_HARDWARE_COMPOSITION HR " << std::hex << unsigned(compositionResult)
                << " FLAGS " << flags << std::dec;
            // 这是硬件能力位，不是当前游戏的 PresentMode，也不证明传统独占或 OSD 可见。
            if (SUCCEEDED(compositionResult)) std::cout << " FULLSCREEN_SUPPORTED "
                << bool(flags & DXGI_HARDWARE_COMPOSITION_SUPPORT_FLAG_FULLSCREEN) << " WINDOWED_SUPPORTED "
                << bool(flags & DXGI_HARDWARE_COMPOSITION_SUPPORT_FLAG_WINDOWED);
            std::cout << std::endl;
            ComPtr<IDXGIOutput3> output3;
            const HRESULT query3 = output.As(&output3);
            // 每种格式独立查询；失败时不把默认零伪装成“不支持”。NV12仅作视频平面对照。
            const DXGI_FORMAT formats[] = { DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM,
                DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_NV12 };
            for (const auto format : formats) {
                UINT support = 0;
                const HRESULT checked = FAILED(query3) ? query3 : FAILED(deviceResult) ? deviceResult
                    : output3->CheckOverlaySupport(format, device.Get(), &support);
                std::cout << "GPU_FORMAT " << unsigned(format) << " HR " << std::hex << unsigned(checked)
                    << " FLAGS " << support << std::dec << std::endl;
            }
        }
    }
    std::cout << "GPU_ACTIVE_OUTPUTS " << activeOutputs << std::endl;
    return activeOutputs ? 0 : 4;
}
#endif
