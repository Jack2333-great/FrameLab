#pragma once

#include <QColor>
#include <QQuickWindow>

#ifdef Q_OS_WIN
// Qt 暂无公开的原生交换链接口；仅此适配文件依赖与部署 DLL 完全匹配的头文件。
// 升级 Qt 时必须复核布局，不允许把旧版私有结构强转到新版 DLL。
#if QT_VERSION != QT_VERSION_CHECK(6, 10, 1)
#error Review WindowsSwapChainFloor for the new Qt version before building.
#endif
#include <QtGui/private/qrhid3d11_p.h>
#endif

namespace FrameLab {
struct SwapChainFloorState {
    bool ready = false;
    bool changed = false;
    int scaling = -1;
    quint32 argb = 0;
    qint64 error = 0;
};

// 只能在 Quick 渲染线程、交换链已创建之后调用。不持有 COM 指针，也不改缓冲大小。
inline SwapChainFloorState configureSwapChainFloor(QQuickWindow* window, const QColor& floor)
{
    SwapChainFloorState state;
#ifdef Q_OS_WIN
    if (window->rendererInterface()->graphicsApi() != QSGRendererInterface::Direct3D11
        || !window->swapChain()) return state;
    auto* rhiSwapChain = static_cast<QD3D11SwapChain*>(window->swapChain());
    if (!rhiSwapChain->swapChain) return state;
    IDXGISwapChain1* swapChain = nullptr;
    HRESULT hr = rhiSwapChain->swapChain->QueryInterface(__uuidof(IDXGISwapChain1),
                                                        reinterpret_cast<void**>(&swapChain));
    if (FAILED(hr)) { state.error = hr; return state; }
    DXGI_SWAP_CHAIN_DESC1 desc{};
    hr = swapChain->GetDesc1(&desc);
    if (SUCCEEDED(hr)) {
        state.scaling = static_cast<int>(desc.Scaling);
        DXGI_RGBA background{};
        hr = swapChain->GetBackgroundColor(&background);
        const DXGI_RGBA desired{float(floor.redF()), float(floor.greenF()),
                                float(floor.blueF()), 1.0f};
        if (SUCCEEDED(hr) && (background.r != desired.r || background.g != desired.g
            || background.b != desired.b || background.a != desired.a)) {
            // SCALING_NONE 的新增区域由 DXGI 填色，不靠 GDI 覆盖 GPU 客户区。
            hr = swapChain->SetBackgroundColor(&desired);
            state.changed = SUCCEEDED(hr);
            if (SUCCEEDED(hr)) hr = swapChain->GetBackgroundColor(&background);
        }
        if (SUCCEEDED(hr)) {
            state.argb = QColor::fromRgbF(background.r, background.g, background.b, background.a).rgba();
            state.ready = state.argb == floor.rgba() && desc.Scaling == DXGI_SCALING_NONE;
        }
    }
    state.error = FAILED(hr) ? hr : 0;
    swapChain->Release();
#else
    Q_UNUSED(window);
    Q_UNUSED(floor);
#endif
    return state;
}
}
