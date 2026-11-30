#pragma once

// 仅用于实机诊断：独立GPU合成窗口。不向游戏注入、不改变游戏显示模式。
#include "overlay/PerformanceOverlayWindow.h"
#include <QImage>
#include <QWindow>
#include <iostream>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dcomp.h>
#include <wrl/client.h>

class CompositionOverlayProbe : public QWindow
{
    template<class T> using ComPtr = Microsoft::WRL::ComPtr<T>;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain1> swap;
    ComPtr<IDCompositionDevice> composition;
    ComPtr<IDCompositionTarget> target;
    ComPtr<IDCompositionVisual> visual;
    QSize bufferSize;
    PerformanceOverlayWindow painter;
    bool initialized = false;
    bool opaqueHwndMode = false;
    bool desktopControlMode = false;
    bool regularNoActivateMode = false;
    bool activationEligibleNoFocusMode = false;

    bool check(HRESULT hr, const char* stage) {
        if (SUCCEEDED(hr)) return true;
        std::cout << "GPU_ERROR " << stage << " hr=" << std::hex << quint32(hr) << std::dec << std::endl;
        return false;
    }
    bool initialize(const QSize& size) {
        create();
        const HWND hwnd = reinterpret_cast<HWND>(winId());
        auto style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        style &= ~WS_EX_LAYERED;
        style |= WS_EX_NOREDIRECTIONBITMAP;
        if (desktopControlMode) style &= ~(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT);
        else {
            style |= WS_EX_NOACTIVATE | WS_EX_TRANSPARENT;
            // 将窗口类型单独作为对照变量；不获取焦点，也不使用受信任的系统窗口带。
            if (regularNoActivateMode) style &= ~WS_EX_TOOLWINDOW;
            else style |= WS_EX_TOOLWINDOW;
        }
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, style);
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        ComPtr<IDXGIFactory2> factory;
        if (!check(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "factory")) return false;
        // 优先采用当前窗口所在显示器的适配器，避免多GPU机器默认设备不匹配。
        ComPtr<IDXGIAdapter1> chosen;
        const HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        for (UINT a = 0; !chosen; ++a) {
            ComPtr<IDXGIAdapter1> adapter;
            if (factory->EnumAdapters1(a, &adapter) == DXGI_ERROR_NOT_FOUND) break;
            if (!adapter) break;
            for (UINT o = 0; ; ++o) {
                ComPtr<IDXGIOutput> output;
                if (adapter->EnumOutputs(o, &output) == DXGI_ERROR_NOT_FOUND) break;
                if (!output) break;
                DXGI_OUTPUT_DESC desc{}; output->GetDesc(&desc);
                if (desc.Monitor != monitor) continue;
                chosen = adapter;
                ComPtr<IDXGIOutput2> output2;
                if (SUCCEEDED(output.As(&output2)))
                    std::cout << "GPU_MPO_CAPABILITY " << output2->SupportsOverlays() << std::endl;
                break;
            }
        }
        if (chosen) {
            DXGI_ADAPTER_DESC1 desc{}; chosen->GetDesc1(&desc);
            std::cout << "GPU_VENDOR " << desc.VendorId << " GPU_DEVICE " << desc.DeviceId << std::endl;
        }
        if (!check(D3D11CreateDevice(chosen.Get(), chosen ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE,
                                    nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                                    D3D11_SDK_VERSION, &device, nullptr, &context), "device")) return false;
        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width = size.width(); desc.Height = size.height();
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.Scaling = DXGI_SCALING_STRETCH;
        if (opaqueHwndMode) {
            // 不透明 HWND flip 链作为 Alpha/DirectComposition 对照，不借用全屏或受保护平面。
            desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
            desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
            if (!check(factory->CreateSwapChainForHwnd(device.Get(), hwnd, &desc, nullptr, nullptr, &swap), "hwnd-swapchain")) return false;
        } else {
            ComPtr<IDXGIDevice> dxgiDevice;
            if (!check(device.As(&dxgiDevice), "dxgi-device")) return false;
            if (!check(DCompositionCreateDevice(dxgiDevice.Get(), IID_PPV_ARGS(&composition)), "composition")) return false;
            desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
            desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
            if (!check(factory->CreateSwapChainForComposition(device.Get(), &desc, nullptr, &swap), "swapchain")) return false;
            if (!check(composition->CreateTargetForHwnd(hwnd, TRUE, &target), "target")) return false;
            if (!check(composition->CreateVisual(&visual), "visual")) return false;
            if (!check(visual->SetContent(swap.Get()), "content")) return false;
            if (!check(target->SetRoot(visual.Get()), "root")) return false;
            if (!check(composition->Commit(), "commit")) return false;
        }
        bufferSize = size;
        initialized = true;
        std::cout << "GPU_INITIALIZED" << std::endl;
        return true;
    }
public:
    explicit CompositionOverlayProbe(bool opaqueHwnd = false, bool desktopControl = false,
                                     bool regularNoActivate = false, bool activationEligibleNoFocus = false)
        : opaqueHwndMode(opaqueHwnd), desktopControlMode(desktopControl),
          regularNoActivateMode(regularNoActivate || activationEligibleNoFocus),
          activationEligibleNoFocusMode(activationEligibleNoFocus) {
        setTitle(desktopControl ? "Frame Lab GPU desktop control" : "Frame Lab GPU composition diagnostic");
        if (desktopControl) setFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
        else setFlags((regularNoActivate ? Qt::Window : Qt::Tool)
                      | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint
                      | Qt::WindowDoesNotAcceptFocus | Qt::WindowTransparentForInput);
    }
    bool present(const OverlaySettings& settings, const QVector<OverlayDisplayItem>& items, const QPoint& position) {
        painter.setOverlaySettings(settings);
        painter.setDisplayItems(items);
        const QSize logicalSize = painter.contentSize();
        setGeometry(QRect(position, logicalSize));
        const qreal dpr = devicePixelRatio();
        const QSize pixels(qMax(1, qRound(logicalSize.width()*dpr)), qMax(1, qRound(logicalSize.height()*dpr)));
        if (!initialized && !initialize(pixels)) return false;
        if (pixels != bufferSize) {
            if (!check(swap->ResizeBuffers(2, pixels.width(), pixels.height(), DXGI_FORMAT_B8G8R8A8_UNORM, 0), "resize")) return false;
            bufferSize = pixels;
        }
        QImage image(pixels, QImage::Format_ARGB32_Premultiplied);
        image.setDevicePixelRatio(dpr); image.fill(Qt::transparent);
        painter.render(&image);
        ComPtr<ID3D11Texture2D> buffer;
        if (!check(swap->GetBuffer(0, IID_PPV_ARGS(&buffer)), "buffer")) return false;
        // BGRA预乘Alpha图像直接传入交换链；无需着色器，不操作游戏的纹理/交换链。
        context->UpdateSubresource(buffer.Get(), 0, nullptr, image.constBits(), image.bytesPerLine(), 0);
        context->Flush();
        if (!check(swap->Present(0, 0), "present")) return false;
        if (!isVisible()) {
            // Qt也明确设置输入穿透；原生扩展样式在show后复核，避免焦点干扰实测。
            show();
            const HWND hwnd = reinterpret_cast<HWND>(winId());
            const auto exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
            const bool visibleBeforeNativeShow = IsWindowVisible(hwnd);
            if (!desktopControlMode) {
                auto restoredStyle = exStyle | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT;
                if (regularNoActivateMode) restoredStyle &= ~WS_EX_TOOLWINDOW;
                SetWindowLongPtrW(hwnd, GWL_EXSTYLE, restoredStyle);
                // 后台启动器的 STARTUPINFO/SW_HIDE 可能覆盖进程的首次 ShowWindow。
                // Qt 的逻辑 isVisible() 不能代替 HWND 可见性；第二次无激活显示显式复核。
                ShowWindow(hwnd, SW_SHOWNOACTIVATE);
                if (activationEligibleNoFocusMode) {
                    // 独立对照：普通可激活样式，但仅用无激活显示/定位，绝不设置前台。
                    // 先沿用 Qt 无激活首显，之后只改自己的 HWND，不触碰游戏窗口。
                    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & ~WS_EX_NOACTIVATE);
                    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED);
                }
            }
            RECT bounds{}; GetWindowRect(hwnd, &bounds);
            DWORD foregroundPid = 0;
            GetWindowThreadProcessId(GetForegroundWindow(), &foregroundPid);
            std::cout << "GPU_SHOW foregroundPid=" << foregroundPid << " ownPid=" << GetCurrentProcessId()
                      << " noActivate=" << bool(GetWindowLongPtrW(hwnd,GWL_EXSTYLE)&WS_EX_NOACTIVATE)
                      << " toolWindow=" << bool(GetWindowLongPtrW(hwnd,GWL_EXSTYLE)&WS_EX_TOOLWINDOW)
                      << " regularNoActivate=" << regularNoActivateMode
                      << " activationEligibleNoFocus=" << activationEligibleNoFocusMode
                      << " visibleBeforeNativeShow=" << visibleBeforeNativeShow
                      << " nativeVisible=" << bool(IsWindowVisible(hwnd))
                      << " nativeIconic=" << bool(IsIconic(hwnd))
                      << " bounds=" << bounds.left << "," << bounds.top << ","
                      << bounds.right << "," << bounds.bottom << std::endl;
        }
        SetWindowPos(reinterpret_cast<HWND>(winId()), HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        return true;
    }
};
#endif
