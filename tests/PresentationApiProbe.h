#pragma once

#include "PresentationApiInspection.h"
#include "overlay/PerformanceOverlayWindow.h"
#include <QImage>
#include <QWindow>
#include <array>
#ifdef Q_OS_WIN
#include <dcomp.h>

// 测试专用：Windows 11 displayable 缓冲区与呈现管理器，不访问游戏的交换链。
class PresentationApiProbe : public QWindow
{
    template<class T> using ComPtr = Microsoft::WRL::ComPtr<T>;
    struct Library {
        HMODULE value = nullptr;
        ~Library() { if (value) FreeLibrary(value); }
    } library; // 最后释放系统 DLL，避免 COM 对象晚于代码模块析构。
    struct Handle {
        HANDLE value = nullptr;
        ~Handle() { if (value) CloseHandle(value); }
        Handle() = default;
        Handle(const Handle&) = delete;
        Handle& operator=(const Handle&) = delete;
    } surfaceHandle, lostEvent, statisticsEvent;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IPresentationFactory> factory;
    ComPtr<IPresentationManager> manager;
    ComPtr<IPresentationSurface> surface;
    ComPtr<IDCompositionDevice> composition;
    ComPtr<IDCompositionTarget> target;
    ComPtr<IDCompositionVisual> visual;
    ComPtr<IUnknown> content;
    struct Buffer {
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<IPresentationBuffer> presentation;
        Handle available;
    };
    std::array<Buffer, 3> buffers;
    PerformanceOverlayWindow painter;
    QSize pixelSize;
    bool initialized = false;
    bool desktopControl;
    bool alpha;
    quint64 submitted = 0, starved = 0, compositionStatistics = 0, independentStatistics = 0;
    quint64 queued = 0, skipped = 0, canceled = 0;

    bool initialize(const QSize& pixels)
    {
        using presentationInspection::check;
        create();
        const HWND hwnd = reinterpret_cast<HWND>(winId());
        auto style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        style = (style & ~WS_EX_LAYERED) | WS_EX_NOREDIRECTIONBITMAP;
        if (!desktopControl) style |= WS_EX_NOACTIVATE | WS_EX_TRANSPARENT;
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, style);
        if (!presentationInspection::createDevice(device, context)) return false;
        library.value = LoadLibraryExW(L"dcomp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!library.value) return false;
        const auto createFactory = reinterpret_cast<decltype(&CreatePresentationFactory)>(
            GetProcAddress(library.value, "CreatePresentationFactory"));
        if (!createFactory) return false;
        if (!check(createFactory(device.Get(), IID_PPV_ARGS(&factory)), "factory")) return false;
        std::cout << "PRESENTATION_PROBE_CAPABILITY supported=" << bool(factory->IsPresentationSupported())
                  << " independentFlip=" << bool(factory->IsPresentationSupportedWithIndependentFlip()) << std::endl;
        // 必须具备 displayable/independent-flip 能力；不静默退回已验证失败的旧交换链。
        if (!factory->IsPresentationSupportedWithIndependentFlip()) return false;
        if (!check(factory->CreatePresentationManager(&manager), "manager")) return false;
        if (!check(DCompositionCreateSurfaceHandle(COMPOSITIONOBJECT_ALL_ACCESS, nullptr,
                                                  &surfaceHandle.value), "surface-handle")) return false;
        if (!check(manager->CreatePresentationSurface(surfaceHandle.value, &surface), "surface")) return false;
        if (!check(surface->SetAlphaMode(alpha ? DXGI_ALPHA_MODE_PREMULTIPLIED : DXGI_ALPHA_MODE_IGNORE), "alpha")) return false;
        if (!check(surface->SetColorSpace(DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709), "color-space")) return false;
        RECT source{0, 0, pixels.width(), pixels.height()};
        if (!check(surface->SetSourceRect(&source), "source-rect")) return false;
        PresentationTransform transform{}; transform.M11 = transform.M22 = 1.0f;
        if (!check(surface->SetTransform(&transform), "transform")) return false;
        if (!check(manager->GetLostEvent(&lostEvent.value), "lost-event")) return false;
        for (const auto kind : {PresentStatisticsKind_PresentStatus, PresentStatisticsKind_CompositionFrame,
                                PresentStatisticsKind_IndependentFlipFrame})
            if (!check(manager->EnablePresentStatisticsKind(kind, true), "statistics-kind")) return false;
        if (!check(manager->GetPresentStatisticsAvailableEvent(&statisticsEvent.value), "statistics-event")) return false;

        D3D11_TEXTURE2D_DESC description{};
        description.Width = pixels.width(); description.Height = pixels.height();
        description.MipLevels = description.ArraySize = description.SampleDesc.Count = 1;
        description.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        description.Usage = D3D11_USAGE_DEFAULT;
        description.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
        description.MiscFlags = D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE
                              | D3D11_RESOURCE_MISC_SHARED_DISPLAYABLE;
        for (auto& buffer : buffers) {
            if (!check(device->CreateTexture2D(&description, nullptr, &buffer.texture), "displayable-texture")) return false;
            // 当前 SDK 用 Resource 注册；不重复注册同一纹理以免破坏可用事件同步。
            if (!check(manager->AddBufferFromResource(buffer.texture.Get(), &buffer.presentation), "register-buffer")) return false;
            if (!check(buffer.presentation->GetAvailableEvent(&buffer.available.value), "available-event")) return false;
        }
        ComPtr<IDXGIDevice> dxgiDevice;
        if (!check(device.As(&dxgiDevice), "dxgi-device")) return false;
        if (!check(DCompositionCreateDevice(dxgiDevice.Get(), IID_PPV_ARGS(&composition)), "composition")) return false;
        if (!check(composition->CreateSurfaceFromHandle(surfaceHandle.value, &content), "composition-content")) return false;
        if (!check(composition->CreateVisual(&visual), "visual")) return false;
        if (!check(visual->SetContent(content.Get()), "content")) return false;
        if (!check(composition->CreateTargetForHwnd(hwnd, TRUE, &target), "target")) return false;
        if (!check(target->SetRoot(visual.Get()), "root")) return false;
        if (!check(composition->Commit(), "commit")) return false;
        pixelSize = pixels;
        initialized = true;
        std::cout << "PRESENTATION_INITIALIZED buffers=3 displayable=1 alpha=" << alpha << std::endl;
        return true;
    }

    bool drainStatistics()
    {
        // 每次更新及时清理，避免统计队列溢出；不把排队/合成统计冒充实屏可见。
        for (int index = 0; index < 256; ++index) {
            const DWORD result = WaitForSingleObject(statisticsEvent.value, 0);
            if (result == WAIT_TIMEOUT) return true;
            if (result != WAIT_OBJECT_0) return false;
            ComPtr<IPresentStatistics> statistics;
            if (!presentationInspection::check(manager->GetNextPresentStatistics(&statistics), "next-statistics")) return false;
            if (!statistics) return true;
            if (statistics->GetKind() == PresentStatisticsKind_CompositionFrame) ++compositionStatistics;
            else if (statistics->GetKind() == PresentStatisticsKind_IndependentFlipFrame) ++independentStatistics;
            else if (statistics->GetKind() == PresentStatisticsKind_PresentStatus) {
                ComPtr<IPresentStatusPresentStatistics> status;
                if (!presentationInspection::check(statistics.As(&status), "status-interface")) return false;
                switch (status->GetPresentStatus()) {
                case PresentStatus_Queued: ++queued; break;
                case PresentStatus_Skipped: ++skipped; break;
                case PresentStatus_Canceled: ++canceled; break;
                }
            }
        }
        return true;
    }
public:
    explicit PresentationApiProbe(bool desktop = false, bool transparent = false)
        : desktopControl(desktop), alpha(transparent)
    {
        setTitle(desktop ? "Frame Lab Presentation desktop control" : "Frame Lab Presentation diagnostic");
        setFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint
                 | (desktop ? Qt::WindowFlags{} : Qt::WindowDoesNotAcceptFocus | Qt::WindowTransparentForInput));
    }
    ~PresentationApiProbe() override
    {
        hide();
        if (visual) visual->SetContent(nullptr);
        if (target) target->SetRoot(nullptr);
        if (composition) composition->Commit();
        if (surface) surface->SetBuffer(nullptr);
        if (manager) manager->Present();
    }
    bool present(const OverlaySettings& settings, const QVector<OverlayDisplayItem>& items, const QPoint& position)
    {
        // 固定诊断画布，数字位数变化不触发重分配；正式版的尺寸迁移不在此探针范围。
        const QSize logicalSize(540, 160);
        setGeometry(QRect(position, logicalSize));
        const qreal scale = devicePixelRatio();
        const QSize pixels(qRound(logicalSize.width()*scale), qRound(logicalSize.height()*scale));
        if (!initialized && !initialize(pixels)) return false;
        if (pixels != pixelSize) { std::cout << "PRESENTATION_DPI_CHANGED" << std::endl; return false; }
        if (!drainStatistics() || WaitForSingleObject(lostEvent.value, 0) != WAIT_TIMEOUT) return false;
        Buffer* writable = nullptr;
        for (auto& buffer : buffers) {
            const DWORD result = WaitForSingleObject(buffer.available.value, 0);
            if (result == WAIT_OBJECT_0) { writable = &buffer; break; }
            if (result != WAIT_TIMEOUT) return false;
        }
        // 未退休的显示缓冲区不能覆写；跳过本次计时更新，不阻塞 Qt 事件线程。
        if (!writable) { ++starved; return true; }
        QImage image(pixels, QImage::Format_ARGB32_Premultiplied);
        image.setDevicePixelRatio(scale);
        image.fill(alpha ? Qt::transparent : QColor("#181126"));
        painter.setOverlaySettings(settings); painter.setDisplayItems(items); painter.render(&image);
        context->UpdateSubresource(writable->texture.Get(), 0, nullptr, image.constBits(), image.bytesPerLine(), 0);
        context->Flush();
        if (!presentationInspection::check(surface->SetBuffer(writable->presentation.Get()), "set-buffer")) return false;
        if (!presentationInspection::check(manager->Present(), "present")) return false;
        ++submitted;
        if (!isVisible()) {
            show();
            const HWND hwnd = reinterpret_cast<HWND>(winId());
            if (!desktopControl) {
                auto style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
                style = (style & ~WS_EX_LAYERED) | WS_EX_NOREDIRECTIONBITMAP | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT;
                SetWindowLongPtrW(hwnd, GWL_EXSTYLE, style);
                ShowWindow(hwnd, SW_SHOWNOACTIVATE);
            }
            DWORD foreground = 0; GetWindowThreadProcessId(GetForegroundWindow(), &foreground);
            RECT rect{}; GetWindowRect(hwnd, &rect);
            std::cout << "PRESENTATION_SHOW foregroundPid=" << foreground
                      << " ownPid=" << GetCurrentProcessId() << " nativeVisible=" << bool(IsWindowVisible(hwnd))
                      << " bounds=" << rect.left << ',' << rect.top << ',' << rect.right << ',' << rect.bottom << std::endl;
        }
        SetWindowPos(reinterpret_cast<HWND>(winId()), HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        return true;
    }
    void printStatistics()
    {
        if (initialized) drainStatistics();
        std::cout << "PRESENTATION_COUNTS submitted=" << submitted << " starved=" << starved
                  << " composition=" << compositionStatistics << " independent=" << independentStatistics
                  << " queued=" << queued << " skipped=" << skipped << " canceled=" << canceled
                  << " NOT_VISIBILITY_PROOF" << std::endl;
    }
};
#endif
