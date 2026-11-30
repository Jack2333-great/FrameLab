#pragma once

// 测试专用的整屏取帧证据，不是新的悬浮后端，也不用于发送键鼠或控制其他窗口。
// 使用公开 DXGI 接口，限时/限量保存本机 PNG；受保护内容不尝试解锁或绕过。
#include <QImage>
#include <QString>
#include <iostream>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

namespace outputFrameInspection {
template<class T> using ComPtr = Microsoft::WRL::ComPtr<T>;
inline bool succeeded(HRESULT hr, const char* stage)
{
    std::cout << "OUTPUT_FRAME " << stage << " HR " << std::hex << unsigned(hr) << std::dec << std::endl;
    return SUCCEEDED(hr);
}

inline int inspect(const QString& pngPath)
{
    if (pngPath.isEmpty()) return 2;
    DWORD foregroundBefore = 0;
    const HWND foreground = GetForegroundWindow();
    GetWindowThreadProcessId(foreground, &foregroundBefore);
    const HMONITOR monitor = MonitorFromWindow(foreground, MONITOR_DEFAULTTOPRIMARY);
    ComPtr<IDXGIFactory1> factory;
    if (!succeeded(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "FACTORY")) return 3;
    ComPtr<IDXGIAdapter1> chosen;
    ComPtr<IDXGIOutput1> output;
    DXGI_OUTPUT_DESC outputDesc{};
    for (UINT a = 0; !output; ++a) {
        ComPtr<IDXGIAdapter1> adapter;
        const auto hr = factory->EnumAdapters1(a, &adapter);
        if (hr == DXGI_ERROR_NOT_FOUND) break;
        if (FAILED(hr)) return 4;
        for (UINT o = 0; ; ++o) {
            ComPtr<IDXGIOutput> candidate;
            const auto enumerated = adapter->EnumOutputs(o, &candidate);
            if (enumerated == DXGI_ERROR_NOT_FOUND) break;
            if (FAILED(enumerated)) return 5;
            DXGI_OUTPUT_DESC desc{};
            if (FAILED(candidate->GetDesc(&desc)) || !desc.AttachedToDesktop || desc.Monitor != monitor) continue;
            if (!succeeded(candidate.As(&output), "OUTPUT1")) return 6;
            chosen = adapter; outputDesc = desc;
            break;
        }
    }
    if (!output) { std::cout << "OUTPUT_FRAME NO_ATTACHED_OUTPUT" << std::endl; return 7; }
    std::cout << "OUTPUT_FRAME DEVICE " << QString::fromWCharArray(outputDesc.DeviceName).toStdString()
        << " FOREGROUND_BEFORE " << foregroundBefore << std::endl;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    if (!succeeded(D3D11CreateDevice(chosen.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr,
        D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context), "DEVICE")) return 8;
    QImage owned;
    DXGI_OUTDUPL_FRAME_INFO info{};
    // 模式切换可以使 duplication 失效；最多重建两次，永不使用无限等待。
    for (int generation = 0; generation < 2 && owned.isNull(); ++generation) {
        ComPtr<IDXGIOutputDuplication> duplication;
        if (!succeeded(output->DuplicateOutput(device.Get(), &duplication), "DUPLICATE")) return 9;
        for (int attempt = 0; attempt < 8; ++attempt) {
            ComPtr<IDXGIResource> resource;
            const HRESULT acquired = duplication->AcquireNextFrame(500, &info, &resource);
            if (acquired == DXGI_ERROR_WAIT_TIMEOUT) continue;
            if (acquired == DXGI_ERROR_ACCESS_LOST) break;
            if (!succeeded(acquired, "ACQUIRE")) return 10;
            // 无论解析是否失败，每个成功取得的帧都恰好释放一次。
            struct FrameGuard {
                IDXGIOutputDuplication* value;
                ~FrameGuard() { value->ReleaseFrame(); }
            } guard{duplication.Get()};
            if (info.ProtectedContentMaskedOut) {
                std::cout << "OUTPUT_FRAME PROTECTED_CONTENT_MASKED" << std::endl;
                return 11;
            }
            if (info.LastPresentTime.QuadPart == 0) continue; // 指针更新不能当作游戏新画面。
            ComPtr<ID3D11Texture2D> texture;
            if (!succeeded(resource.As(&texture), "TEXTURE")) return 12;
            D3D11_TEXTURE2D_DESC desc{}; texture->GetDesc(&desc);
            if (!desc.Width || !desc.Height || quint64(desc.Width) * desc.Height > 16000000
                || desc.Format != DXGI_FORMAT_B8G8R8A8_UNORM || desc.ArraySize != 1 || desc.SampleDesc.Count != 1) {
                std::cout << "OUTPUT_FRAME UNSUPPORTED_TEXTURE " << desc.Width << 'x' << desc.Height
                    << " FORMAT " << unsigned(desc.Format) << std::endl;
                return 13;
            }
            desc.Usage = D3D11_USAGE_STAGING; desc.BindFlags = 0;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ; desc.MiscFlags = 0;
            ComPtr<ID3D11Texture2D> staging;
            if (!succeeded(device->CreateTexture2D(&desc, nullptr, &staging), "STAGING")) return 14;
            context->CopyResource(staging.Get(), texture.Get());
            D3D11_MAPPED_SUBRESOURCE mapped{};
            if (!succeeded(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "MAP")) return 15;
            if (mapped.RowPitch >= desc.Width * 4 && mapped.RowPitch <= 0x7fffffff) {
                // 深拷贝之后才能 Unmap / ReleaseFrame，不能保留映射内存的 QImage 视图。
                owned = QImage(static_cast<const uchar*>(mapped.pData), int(desc.Width), int(desc.Height),
                    int(mapped.RowPitch), QImage::Format_RGB32).copy();
            }
            context->Unmap(staging.Get(), 0);
            if (owned.isNull()) return 16;
            std::cout << "OUTPUT_FRAME SIZE " << owned.width() << 'x' << owned.height()
                << " LAST_PRESENT " << info.LastPresentTime.QuadPart
                << " ACCUMULATED " << info.AccumulatedFrames << std::endl;
            break;
        }
    }
    if (owned.isNull()) { std::cout << "OUTPUT_FRAME NO_FRESH_FRAME" << std::endl; return 17; }
    DWORD foregroundAfter = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &foregroundAfter);
    std::cout << "OUTPUT_FRAME FOREGROUND_AFTER " << foregroundAfter << std::endl;
    if (foregroundAfter != foregroundBefore) {
        std::cout << "OUTPUT_FRAME FOREGROUND_CHANGED_NOT_VALIDATION" << std::endl;
        return 18;
    }
    const bool saved = owned.save(pngPath, "PNG");
    std::cout << "OUTPUT_FRAME SAVED " << saved << " PATH " << pngPath.toStdString() << std::endl;
    // 成功只证明取得未屏蔽的输出帧，不能证明无取帧时的 OSD 可见或原呈现模式未变化。
    return saved ? 0 : 19;
}
}
#endif
