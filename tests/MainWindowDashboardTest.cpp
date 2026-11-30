#include "mainwindow.h"
#include "UiEventProfiler.h"
#include <QApplication>
#include <QPushButton>
#include <QComboBox>
#include <QLineEdit>
#include <QLabel>
#include <QListWidget>
#include <QElapsedTimer>
#include <QThread>
#include <QDir>
#include <QTemporaryDir>
#include <QFileDialog>
#include <QMessageBox>
#include <QScrollArea>
#include <QScrollBar>
#include <QProgressBar>
#include <QStackedWidget>
#include <QScreen>
#include "core/BenchmarkJsonLoader.h"
#include "core/BenchmarkProtocol.h"
#include "core/benchmarkanalyzer.h"
#include <functional>
#include <algorithm>
#include <QChart>
#include <QLineSeries>
#include <QValueAxis>
#include <QDialog>
#include <QTableWidget>
#include <QJsonObject>
#include "ui/BenchmarkEnvironmentWidget.h"
#include "ui/FrameTimeChartWidget.h"
#include "ui/QuickHomePage.h"
#include "ui/ApplicationShell.h"
#include <QQuickItem>
#include <QQuickView>
#include "ui/CardShadow.h"
#include <iostream>
#include <QMouseEvent>
#include <QLibrary>
#include <QPlainTextEdit>
#include <QProcess>
#include <QTimer>
#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#endif

// 使用真实窗口控件验证状态，不增加生产代码测试后门。
bool waitFor(const std::function<bool()>& predicate, int milliseconds = 5000)
{
    QElapsedTimer timer;
    timer.start();
    while (!predicate() && timer.elapsed() < milliseconds) {
        QApplication::processEvents();
        QThread::msleep(5);
    }
    return predicate();
}

QQuickItem* findVisual(QQuickItem* root, const QString& name)
{
    if (!root) return nullptr;
    if (root->objectName() == name) return root;
    for (QQuickItem* child : root->childItems())
        if (QQuickItem* match = findVisual(child, name)) return match;
    return nullptr;
}

// 独立保留原来的矢量阴影作为视觉基准，避免用新实现去验证它自己。
class ReferenceCardShadow : public QWidget
{
public:
    using QWidget::QWidget;
protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setBrush(Qt::NoBrush);
        const QRectF cardRect = rect().adjusted(18, 12, -18, -24).translated(0, 6);
        for (int spread = 16; spread >= 2; spread -= 2) {
            painter.setPen(QPen(QColor(56, 36, 109, 4), 2));
            painter.drawRoundedRect(cardRect.adjusted(-spread, -spread, spread, spread),
                                    13 + spread, 13 + spread);
        }
    }
};

int main(int argc, char** argv)
{
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    UiEventProfiler app(argc, argv);
    std::cout << std::unitbuf;
    // 注入临时历史目录，回归测试不得写入用户的真实历史库。
    QTemporaryDir temporary;
    const QString historyPath=temporary.filePath("history");
    MainWindow window(nullptr, historyPath);
#ifdef Q_OS_WIN
    if (qEnvironmentVariableIntValue("FRAME_LAB_RESIZE_STRATEGY") >= 4)
        window.setAttribute(Qt::WA_StaticContents);
#endif
    int failures = 0;
    auto check = [&](bool ok, const char* name) {
        std::cout << (ok ? "PASS " : "FAIL ") << name << '\n';
        if (!ok) ++failures;
    };
    // 与不裁剪的旧阴影逐像素对照；裁去透明中心不能改变圆角、柔光或背景。
    if (!app.arguments().contains("--profile-only")) {
        QWidget canvas;
        canvas.resize(440, 340);
        canvas.setAutoFillBackground(true);
        QWidget card(&canvas);
        auto* shadow = new CardShadowBackdrop(&card);
        ReferenceCardShadow legacy(&canvas);
        legacy.hide();
        card.show();
        canvas.show();
        bool identical = true;
        int largestDifference = 0;
        for (const QSize size : {QSize(40, 30), QSize(80, 60), QSize(181, 121), QSize(350, 250)}) {
            card.setGeometry(QRect(QPoint(35, 35), size));
            QApplication::processEvents();
            const QRegion ring = shadow->mask();
            shadow->clearMask();
            const QImage reference = canvas.grab().toImage();
            shadow->setMask(ring);
            const QImage optimized = canvas.grab().toImage();
            identical &= reference == optimized;
            shadow->hide();
            legacy.setGeometry(shadow->geometry());
            legacy.show(); legacy.lower();
            const QImage original = canvas.grab().toImage();
            for (int y = 0; y < original.height(); ++y) {
                for (int x = 0; x < original.width(); ++x) {
                    const QColor before = original.pixelColor(x, y), after = optimized.pixelColor(x, y);
                    largestDifference = qMax(largestDifference, qMax(qAbs(before.red() - after.red()),
                        qMax(qAbs(before.green() - after.green()), qAbs(before.blue() - after.blue()))));
                }
            }
            legacy.hide(); shadow->show();
        }
        check(identical, "shadow transparent-center clipping preserves every pixel");
        std::cout << "UI_SHADOW dpr=" << canvas.devicePixelRatioF()
                  << " max_channel_difference=" << largestDifference << '\n';
        // 分数 DPI 的边界光栅化允许极小舍入误差，不允许丢失阴影层或出现接缝。
        check(largestDifference <= 3, "cached shadow matches original vector appearance");
        canvas.close();
    }
    if (app.arguments().contains("--shadow-only")) return failures ? 1 : 0;
    auto button = [&](const char* name) { return window.findChild<QPushButton*>(name); };
    auto profileResize = [&](const char* pageName) {
        const int backdropBefore = window.property("nativeBackdropPaintCount").toInt();
        app.samples.clear();
        qint64 slowestMs = 0;
        QVector<qint64> samples;
        bool geometryValid = true, framesValid = true;
        const QSize base(1080, 800);
        // 高 DPI 下屏幕的逻辑高度更小，不能要求窗口超过系统最大跟踪尺寸。
        const QSize available = window.screen()->availableGeometry().size();
        const int horizontal = qBound(0, available.width() - base.width(), 400);
        const int vertical = qBound(0, available.height() - base.height(), 260);
        const QSize directions[] = {QSize(horizontal, 0), QSize(0, vertical), QSize(horizontal, vertical)};
        // 三个方向分别放大再缩小，不能只验证一次斜向变大的最终截图。
        for (int axis = 0; axis < 3; ++axis) {
            for (int step = 0; step <= 16; ++step) {
                const int distance = step <= 8 ? step : 16 - step;
                const QSize requested = base + directions[axis] * distance / 8;
                // resize() 本身也可能同步绘制，计时必须覆盖它，不能只测事件队列。
                QElapsedTimer event; event.start();
                app.measuring = app.arguments().contains("--profile-only")
                    || app.arguments().contains("--native-profile-only");
#ifdef Q_OS_WIN
                if (app.arguments().contains("--native-profile-only")) {
                    // 模拟原生尺寸消息，避免 QWidget::resize() 自己追加 update() 掩盖差异。
                    RECT frame{};
                    GetWindowRect(reinterpret_cast<HWND>(window.winId()), &frame);
                    const qreal scale = window.devicePixelRatioF();
                    SetWindowPos(reinterpret_cast<HWND>(window.winId()), nullptr, 0, 0,
                        frame.right - frame.left + qRound((requested.width() - window.width()) * scale),
                        frame.bottom - frame.top + qRound((requested.height() - window.height()) * scale),
                        SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
                } else
#endif
                    window.resize(requested);
                QApplication::processEvents();
                app.measuring = false;
                const qint64 elapsed = event.elapsed();
                samples.push_back(elapsed); slowestMs = qMax(slowestMs, elapsed);
                auto* stack = window.findChild<QStackedWidget*>("applicationPageStack");
                const QSize sizeError = window.size() - requested;
                // Windows 原生尺寸以物理像素为单位，分数 DPI 换算允许 ±1 逻辑像素。
                const bool sizeMatches = app.arguments().contains("--native-profile-only")
                    ? qAbs(sizeError.width()) <= 1 && qAbs(sizeError.height()) <= 1
                    : window.size() == requested;
                if (!sizeMatches)
                    std::cout << "UI_GEOMETRY " << pageName << " requested=" << requested.width()
                              << 'x' << requested.height() << " actual=" << window.width()
                              << 'x' << window.height() << '\n';
                geometryValid &= sizeMatches && stack
                    && stack->rect().contains(stack->currentWidget()->geometry());
                if (step == 4 || step == 8 || step == 12) {
                    const QImage frame = window.grab().toImage();
                    framesValid &= !frame.isNull() && frame.pixelColor(2, 2).alpha() == 255;
                    if (step == 8)
                        framesValid &= frame.save(QString("resize-%1-axis-%2.png").arg(pageName).arg(axis));
                }
            }
        }
        window.resize(1280, 840); QApplication::processEvents();
        check(geometryValid, (std::string(pageName) + " horizontal vertical diagonal layout bounds").c_str());
        // 同步截图只验证停顿后的内容，不能据此宣称连续拖动时没有残影。
        check(framesValid, (std::string(pageName) + " paused resize screenshots captured").c_str());
        std::sort(samples.begin(), samples.end());
        std::cout << "UI_PROFILE resize_" << pageName << "_max_event_ms=" << slowestMs
                  << " p95_ms=" << samples[samples.size() * 95 / 100] << '\n';
        std::cout << "UI_PROFILE resize_" << pageName << "_native_backdrop_messages="
                  << window.property("nativeBackdropPaintCount").toInt() - backdropBefore << '\n';
        if (app.arguments().contains("--profile-only") || app.arguments().contains("--native-profile-only")) app.report(pageName);
    };
    auto* mode = window.findChild<QComboBox*>("sourceModeCombo");
    auto* path = window.findChild<QLineEdit*>("presentMonPathEdit");
    auto* process = window.findChild<QLineEdit*>("processNameEdit");
    auto* value = window.findChild<QLabel*>("averageFpsValueLabel");
    auto* result = window.findChild<QLabel*>("benchmarkResultLabel");
    auto* resultView = window.findChild<QWidget*>("benchmarkResultView");
    auto resultField = [&](const char* name) { return window.findChild<QLabel*>(name); };
    auto resultText = [&](const char* name) {
        auto* field = resultField(name);
        return field ? field->text() : QString();
    };
    auto* hint = window.findChild<QLabel*>("captureHintLabel");
    window.show();
    if (app.arguments().contains("--live-resize-profile")) {
        // 留出实际拖边操作时间，结束后一次性报告；并非合成 window.resize() 数据。
        const QSize available = window.screen()->availableGeometry().size();
        window.resize(qMax(1080, qMin(1550, available.width() - 80)),
                      qMax(800, qMin(1000, available.height() - 80)));
        QApplication::processEvents();
        std::cout << "UI_LIVE_READY strategy=" << qEnvironmentVariableIntValue("FRAME_LAB_RESIZE_STRATEGY") << '\n';
        app.measuring = true;
        QTimer::singleShot(60000, &app, &QCoreApplication::quit);
        app.exec();
        app.measuring = false;
        app.reportLive();
        app.report("live_drag");
        window.close();
        waitFor([&] { return !window.isVisible(); });
        return 0;
    }
    if (app.arguments().contains("--profile-only") || app.arguments().contains("--native-profile-only")) {
        // 固定条件：探测完成、淡入完成、无采集与业务更新；不把初次探测混入缩放成本。
        auto* home = window.findChild<QuickHomePage*>("homePage");
        waitFor([&] { return !home->snapshot()->isHardwareProbeRunning(); }, 23000);
        for (const char* page : {"home", "overlay", "gameTest"}) {
            button((std::string(page) + "NavigationButton").c_str())->click();
            QElapsedTimer settle; settle.start();
            waitFor([&] { return settle.elapsed() >= 400; });
            profileResize(page);
        }
        window.close();
        waitFor([&] { return !window.isVisible(); });
        return failures ? 1 : 0;
    }
    // 自绘窗口按钮必须改变真实窗口状态，不能仅验证外观。
#ifdef Q_OS_WIN
    // 自绘外观不能以禁用原生状态切换为代价；Qt 无边框路径没有 Windows 过渡。
    check(!window.windowFlags().testFlag(Qt::FramelessWindowHint), "native window transition path retained");
#else
    check(window.windowFlags().testFlag(Qt::FramelessWindowHint), "native light title removed");
#endif
    auto* titleBar = window.findChild<QWidget*>("windowTitleBar");
    check(titleBar && titleBar->height() == 44, "custom title present");
    auto* shell = window.findChild<ApplicationShell*>("applicationShell");
    auto* surface = window.findChild<QWidget*>("workspaceSurface");
    check(shell && surface && surface->x() >= 224 && surface->y() == 8,
          "white content surface is inset above the continuous light floor");
    button("gameTestNavigationButton")->click();
    check(!button("workspaceBackButton") && !button("workspaceForwardButton"), "title bar omits unused history arrows");
    check(shell->canGoBack(), "page history remains available internally");
    shell->goBack();
    check(shell->currentPage() == ApplicationShell::Page::Home
          && shell->canGoForward(), "page history restores home");
    shell->goForward();
    check(shell->currentPage() == ApplicationShell::Page::GameTest, "page history restores test page");
    button("homeNavigationButton")->click();
    button("workspaceSidebarButton")->click();
    check(waitFor([&] { return surface->x() == 12; }), "sidebar toggle expands content surface");
    button("workspaceSidebarButton")->click();
    check(waitFor([&] { return surface->x() == 224; }), "sidebar toggle restores navigation");
    const QSize layeredBefore = window.size();
    const QRect surfaceBefore = surface->geometry();
    window.resize(layeredBefore + QSize(100, 50));
    check(surface->geometry().right() == shell->width() - 17,
          "content geometry synchronizes immediately without catch-up animation");
    const QImage floorFrame = shell->grab().toImage();
    const qreal floorDpr = floorFrame.devicePixelRatio();
    check(floorFrame.pixelColor(qRound((shell->width() - 8) * floorDpr), qRound(40 * floorDpr))
              == QColor("#f5f3f7"), "expanded region is painted light floor, not black or stretched content");
    check(waitFor([&] { return surface->geometry().right() == shell->width() - 17; }),
          "content easing settles at the new inset bounds");
    window.resize(layeredBefore);
    check(waitFor([&] { return surface->geometry() == surfaceBefore; }), "content returns after shrink");
    // 同时验证窗口图标和自绘标题栏使用同一套正式资源。
    auto* titleMark = window.findChild<QLabel*>("titleBarMark");
    check(!window.windowIcon().isNull() && !window.windowIcon().pixmap(32, 32).isNull(),
          "window icon resource loaded");
    check(titleMark && !titleMark->pixmap().isNull(), "custom title icon loaded");
    button("windowMinimizeButton")->click();
    check(waitFor([&] { return window.isMinimized(); }), "custom minimize");
    window.showNormal(); QApplication::processEvents();
    const QRect normalWindowRect = window.geometry();
    button("windowMaximizeButton")->click();
    check(waitFor([&] { return window.isMaximized(); }) && button("windowMaximizeButton")->toolTip() == "还原", "custom maximize and icon state");
    check(window.grab().save("titlebar-maximized.png"), "maximized title screenshot");
#ifdef Q_OS_WIN
    const HWND maximizedHwnd = reinterpret_cast<HWND>(window.winId());
    // 只读取系统动效偏好，不为测试修改用户设置；关闭系统动效时原生切换也会瞬切。
    ANIMATIONINFO animationInfo{};
    animationInfo.cbSize = sizeof(animationInfo);
    const bool animationSettingKnown = SystemParametersInfoW(
        SPI_GETANIMATION, sizeof(animationInfo), &animationInfo, 0);
    std::cout << "UI_PROFILE native_minmax_animation="
              << (animationSettingKnown ? animationInfo.iMinAnimate : -1) << '\n';
    check(IsZoomed(maximizedHwnd)
          && (GetWindowLongPtrW(maximizedHwnd, GWL_STYLE) & WS_MAXIMIZE),
          "maximize is a real native state, not a frameless geometry shortcut");
    check(SendMessageW(maximizedHwnd, WM_GETICON, ICON_SMALL, 0) != 0
          || SendMessageW(maximizedHwnd, WM_GETICON, ICON_BIG, 0) != 0,
          "native window icon available to Windows");
    MONITORINFO monitor{}; monitor.cbSize = sizeof(monitor);
    RECT clientRect{}; GetClientRect(maximizedHwnd, &clientRect);
    POINT clientOrigin{}; ClientToScreen(maximizedHwnd, &clientOrigin);
    GetMonitorInfoW(MonitorFromWindow(maximizedHwnd,MONITOR_DEFAULTTONEAREST),&monitor);
    check(clientOrigin.x >= monitor.rcWork.left && clientOrigin.y >= monitor.rcWork.top
          && clientOrigin.x + clientRect.right <= monitor.rcWork.right
          && clientOrigin.y + clientRect.bottom <= monitor.rcWork.bottom, "maximized content avoids taskbar");
#endif
    button("windowMaximizeButton")->click();
    check(waitFor([&] { return !window.isMaximized(); }), "custom restore");
    check(window.geometry() == normalWindowRect, "restore preserves original position and size");
    QMouseEvent doubleClick(QEvent::MouseButtonDblClick, QPointF(180,22), QPointF(window.mapToGlobal(QPoint(180,22))), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(titleBar, &doubleClick);
    check(window.isMaximized(), "title double click maximizes");
    button("windowMaximizeButton")->click(); QApplication::processEvents();
#ifdef Q_OS_WIN
    // 直接询问操作系统命中测试，验证缩放边缘和标题/按钮的拖动区隔离。
    const HWND hwnd = reinterpret_cast<HWND>(window.winId());
    // 读取真实 DWM 属性；旧系统不支持该属性时不伪装成验证通过。
    QLibrary dwm(QStringLiteral("dwmapi"));
    using GetDwmAttribute = HRESULT (WINAPI*)(HWND, DWORD, PVOID, DWORD);
    if (auto get = reinterpret_cast<GetDwmAttribute>(dwm.resolve("DwmGetWindowAttribute"))) {
        DWORD corner = 0;
        const HRESULT status = get(hwnd, 33, &corner, sizeof(corner));
        std::cout << "UI_NATIVE corner_preference=" << corner << " status=" << status << '\n';
        if (SUCCEEDED(status)) check(corner == 2, "native rounded corner preference");
        else std::cout << "INFO native corner attribute unsupported on this OS\n";
    }
    NCCALCSIZE_PARAMS sizeCalculation{};
    GetWindowRect(hwnd, &sizeCalculation.rgrc[0]);
    sizeCalculation.rgrc[1] = sizeCalculation.rgrc[0];
    sizeCalculation.rgrc[2] = sizeCalculation.rgrc[0];
    WINDOWPOS proposed{};
    proposed.hwnd = hwnd;
    proposed.x = sizeCalculation.rgrc[0].left; proposed.y = sizeCalculation.rgrc[0].top;
    proposed.cx = sizeCalculation.rgrc[0].right - proposed.x;
    proposed.cy = sizeCalculation.rgrc[0].bottom - proposed.y;
    proposed.flags = SWP_NOZORDER | SWP_NOACTIVATE;
    sizeCalculation.lppos = &proposed;
    const LRESULT redrawResult = SendMessageW(hwnd, WM_NCCALCSIZE, TRUE, reinterpret_cast<LPARAM>(&sizeCalculation));
    std::cout << "UI_NATIVE nccalcsize_result=" << redrawResult << '\n';
    check(redrawResult == WVR_REDRAW,
          "resize invalidates old client pixels in both directions");
    // 验证快速扩窗时的原生背景兜底颜色，不把 Qt 完成态截图误当作中间帧证明。
    RECT backdropRect{}; GetClientRect(hwnd, &backdropRect);
    HDC windowDc = GetDC(hwnd);
    HDC backdropDc = CreateCompatibleDC(windowDc);
    HBITMAP backdropBitmap = CreateCompatibleBitmap(windowDc, backdropRect.right, backdropRect.bottom);
    HGDIOBJ oldBitmap = SelectObject(backdropDc, backdropBitmap);
    const LRESULT eraseResult = SendMessageW(hwnd, WM_ERASEBKGND,
                                              reinterpret_cast<WPARAM>(backdropDc), 0);
    std::cout << "UI_NATIVE backdrop_erase=" << eraseResult
              << " right=" << GetPixel(backdropDc, backdropRect.right - 2, 80)
              << " left=" << GetPixel(backdropDc, 15, 80)
              << " caption=" << GetPixel(backdropDc, backdropRect.right - 2, 10)
              << " status=" << GetPixel(backdropDc, backdropRect.right - 2, backdropRect.bottom - 2) << '\n';
    const COLORREF rightBackdrop = GetPixel(backdropDc, backdropRect.right - 2, 80);
    check(eraseResult != 0
          && rightBackdrop == RGB(245, 243, 247)
          && GetPixel(backdropDc, 15, 80) == RGB(245, 243, 247)
          && GetPixel(backdropDc, backdropRect.right - 2, 10) == RGB(245, 243, 247)
          && GetPixel(backdropDc, backdropRect.right - 2, backdropRect.bottom - 2) == RGB(245, 243, 247),
          "native resize backdrop is the light floor across all edges");
    SelectObject(backdropDc, oldBitmap);
    DeleteObject(backdropBitmap);
    DeleteDC(backdropDc);
    ReleaseDC(hwnd, windowDc);
    // 原生尺寸通知返回前就必须出现真实 Paint；中间不泵事件，避免把排队重绘当作同步提交。
    struct ResizePaintObserver : QObject {
        int paints = 0;
        bool eventFilter(QObject*, QEvent* event) override {
            if (event->type() == QEvent::Paint) ++paints;
            return false;
        }
    } resizePaintObserver;
    window.installEventFilter(&resizePaintObserver);
    RECT beforeInteractiveResize{}; GetWindowRect(hwnd, &beforeInteractiveResize);
    SendMessageW(hwnd, WM_ENTERSIZEMOVE, 0, 0);
    SetWindowPos(hwnd, nullptr, 0, 0,
                 beforeInteractiveResize.right - beforeInteractiveResize.left + 64,
                 beforeInteractiveResize.bottom - beforeInteractiveResize.top + 32,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    check(window.property("synchronousResizePaintCount").toInt() > 0
          && resizePaintObserver.paints > 0,
          "interactive native resize paints before returning without pumping queued events");
    SendMessageW(hwnd, WM_EXITSIZEMOVE, 0, 0);
    window.removeEventFilter(&resizePaintObserver);
    SetWindowPos(hwnd, nullptr, beforeInteractiveResize.left, beforeInteractiveResize.top,
                 beforeInteractiveResize.right - beforeInteractiveResize.left,
                 beforeInteractiveResize.bottom - beforeInteractiveResize.top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    QApplication::processEvents();
    // 原生系统命令与自绘按钮共用状态流程，验证连续切换不丢失还原位置。
    bool nativeCyclesValid = true;
    for (int cycle = 0; cycle < 3; ++cycle) {
        SendMessageW(hwnd, WM_SYSCOMMAND, SC_MAXIMIZE, 0);
        QApplication::processEvents();
        nativeCyclesValid &= window.isMaximized() && IsZoomed(hwnd);
        SendMessageW(hwnd, WM_SYSCOMMAND, SC_RESTORE, 0);
        QApplication::processEvents();
        nativeCyclesValid &= !window.isMaximized() && window.geometry() == normalWindowRect;
    }
    check(nativeCyclesValid, "rapid native maximize restore cycles stay consistent");
    RECT wr{}; GetWindowRect(hwnd, &wr);
    auto hit = [&](int x, int y) { return SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(x,y)); };
    check(hit(wr.left+1,wr.top+1) == HTTOPLEFT && hit(wr.right-2,wr.top+1) == HTTOPRIGHT
          && hit(wr.left+1,wr.bottom-2) == HTBOTTOMLEFT && hit(wr.right-2,wr.bottom-2) == HTBOTTOMRIGHT,
          "native corner resize hits");
    check(hit(wr.left+1,(wr.top+wr.bottom)/2) == HTLEFT && hit(wr.right-2,(wr.top+wr.bottom)/2) == HTRIGHT
          && hit((wr.left+wr.right)/2,wr.top+1) == HTTOP && hit((wr.left+wr.right)/2,wr.bottom-2) == HTBOTTOM,
          "native edge resize hits");
    auto nativePoint = [&](const QPoint& p) {
        POINT pt{qRound(p.x()*window.devicePixelRatioF()),qRound(p.y()*window.devicePixelRatioF())};
        ClientToScreen(hwnd,&pt); return pt;
    };
    auto captionPoint = nativePoint(titleBar->mapTo(&window,QPoint(560,22)));
    auto buttonPoint = nativePoint(button("windowCloseButton")->mapTo(&window,button("windowCloseButton")->rect().center()));
    check(hit(captionPoint.x,captionPoint.y) == HTCAPTION && hit(buttonPoint.x,buttonPoint.y) == HTCLIENT,
          "title draggable but close button not draggable");
#endif
    auto* pages = window.findChild<QStackedWidget*>("applicationPageStack");
    check(pages && pages->currentWidget()->objectName()=="homePage", "home page is default");
    auto* home = window.findChild<QuickHomePage*>("homePage");
    auto* snapshot = home ? home->snapshot() : nullptr;
    auto* quickRoot = home ? home->sceneRoot() : nullptr;
    check(home && home->quickView() && !home->quickWidget(),
          "GPU content is independent from the raster floor window");
#ifdef Q_OS_WIN
    // 只给主窗发送 WM_NCHITTEST 不足以证明鼠标能碰到它；旧原生 Quick 子窗会抢走右边缘。
    RECT homeWindowRect{}; GetWindowRect(hwnd, &homeWindowRect);
    POINT rightBorder{homeWindowRect.right - 2,
                      (homeWindowRect.top + homeWindowRect.bottom) / 2};
    ScreenToClient(hwnd, &rightBorder);
    check(ChildWindowFromPointEx(hwnd, rightBorder, CWP_SKIPINVISIBLE) == hwnd,
          "middle of right resize border belongs to the main HWND");
#endif
    check(snapshot && !snapshot->hardwareRows()[0].toMap().value("value").toString().isEmpty()
          && !snapshot->hardwareRows()[1].toMap().value("value").toString().isEmpty(),
          "home page shows hardware");
    check(home->quickView()->grabWindow().save("home-page.png"), "home page screenshot");
    auto* gameSpace = quickRoot ? quickRoot->findChild<QQuickItem*>("homeGameSpace") : nullptr;
    check(quickRoot && quickRoot->findChild<QQuickItem*>("homeHardwareDetailsButton"),
          "hardware detail entry exists");
    home->showHardwareDetails();
    auto* hardwareDialog = window.findChild<QDialog*>("hardwareDetailsDialog");
    check(hardwareDialog && hardwareDialog->findChild<QPlainTextEdit*>()->isReadOnly(), "hardware details read only");
    if (hardwareDialog) hardwareDialog->close();
    auto* firstTest = quickRoot ? quickRoot->findChild<QQuickItem*>("homeFirstTestButton") : nullptr;
    auto firstTestInside = [&] {
        if (!firstTest || !gameSpace) return false;
        const QRectF bounds = firstTest->mapRectToItem(gameSpace, firstTest->boundingRect());
        return gameSpace->boundingRect().contains(bounds);
    };
    check(firstTest && firstTest->isVisible() && firstTestInside(),
          "empty home star map shows an in-bounds first test action");
    // 在最小窗口检查入口仍在星图内，并验证点击会进入真正的游戏测试页。
    const QSize originalSize = window.size();
    window.resize(1080, 800); QApplication::processEvents();
    check(firstTestInside(),
          "first test action stays in bounds at minimum window size");
    check(home->quickView()->grabWindow().save("home-page-small.png"), "minimum home page screenshot");
    home->startTest();
    check(pages->currentWidget()->objectName() == "gameTestPage",
          "first test action opens game test page");
    button("homeNavigationButton")->click();
    window.resize(originalSize);
    check(waitFor([&] { return pages->currentWidget()->objectName() == "homePage"; }),
          "home navigation returns after first test action");
    // 等页面淡入完成再截图，避免把动画中间帧误当作最终视觉效果。
    QElapsedTimer homeTransition; homeTransition.start();
    waitFor([&] { return homeTransition.elapsed() >= 350; }, 500);
    // 用临时会话检查星图由真实会话列表驱动；不写入正式历史库。
    std::vector<BenchmarkSession> visualGames;
    for (const QString& name : {"Cyberpunk 2077", "Black Myth: Wukong", "PUBG: BATTLEGROUNDS"}) {
        BenchmarkSession session;
        session.gameName = name;
        session.testTime = QDateTime::currentDateTimeUtc();
        session.dataSource = BenchmarkDataSource::DevelopmentSimulation;
        session.result.averageFps = 89.4;
        visualGames.push_back(session);
    }
    home->setHistory(visualGames);
    check(snapshot->gameCount() == 3 && gameSpace && !firstTest->isVisible(),
          "home star map follows native history");
    check(home->quickView()->grabWindow().save("home-page-with-games.png"), "home star map screenshot");
    profileResize("home");
    // 同一宽度、同一硬件快照下，仅增加高度不能让每一行轮流分配像素。
    check(waitFor([&] { return !snapshot->isHardwareProbeRunning(); }, 23000),
          "hardware probe finishes or times out before fixed-snapshot resize test");
    window.resize(1280, 810); QApplication::processEvents();
    check(waitFor([&] { return surface->width() == shell->width() - surface->x() - 16; }),
          "horizontal easing settles before fixed-width text stability check");
    auto* hardwareCard = quickRoot->findChild<QQuickItem*>("homeHardwareCard");
    auto* cpuRow = findVisual(quickRoot, "homeHardwareRow0");
    auto* storageRow = findVisual(quickRoot, "homeHardwareRow6");
    check(hardwareCard && cpuRow && storageRow, "quick hardware card and edge rows exist");
    bool rowPositionsStable = hardwareCard && cpuRow && storageRow;
    if (rowPositionsStable) {
        const QPointF cpuPosition = cpuRow->mapToItem(hardwareCard, QPointF());
        const QPointF storagePosition = storageRow->mapToItem(hardwareCard, QPointF());
        for (int height = 811; height < 840; ++height) {
            window.resize(1280, height); QApplication::processEvents();
            rowPositionsStable &= cpuRow->mapToItem(hardwareCard, QPointF()) == cpuPosition
                && storageRow->mapToItem(hardwareCard, QPointF()) == storagePosition;
        }
    }
    check(rowPositionsStable, "hardware row text does not jump during vertical resize");
    // 性能基线：记录一次界面事件循环的最长阻塞，而非只看固定动画总时长。
    qint64 worstSwitchMs = 0;
    for (int index = 0; index < 4; ++index) {
        button("gameTestNavigationButton")->click();
        QElapsedTimer duration; duration.start();
        while (duration.elapsed() < 360) {
            QElapsedTimer event; event.start(); QApplication::processEvents();
            worstSwitchMs = qMax(worstSwitchMs, event.elapsed());
            QThread::msleep(5);
        }
        button("homeNavigationButton")->click();
        duration.restart();
        while (duration.elapsed() < 360) {
            QElapsedTimer event; event.start(); QApplication::processEvents();
            worstSwitchMs = qMax(worstSwitchMs, event.elapsed());
            QThread::msleep(5);
        }
    }
    qint64 worstResizeMs = 0;
    for (int index = 0; index < 14; ++index) {
        window.resize(1280 + index * 12, 840 + index * 7);
        QElapsedTimer event; event.start(); QApplication::processEvents();
        worstResizeMs = qMax(worstResizeMs, event.elapsed());
    }
    window.resize(1280, 840); QApplication::processEvents();
    std::cout << "UI_PROFILE switch_max_event_ms=" << worstSwitchMs
              << " resize_max_event_ms=" << worstResizeMs << '\n';
    home->setHistory({});
    // 页面遮罩跟随缩放后必须正常结束，不能残留一块半透明旧页面。
    button("gameTestNavigationButton")->click();
    window.resize(1100, 820);
    button("homeNavigationButton")->click();
    window.resize(1280, 840);
    auto* veil = window.findChild<QWidget*>("pageTransitionVeil");
    check(veil && waitFor([&] { return !veil->isVisible(); }), "interrupted page transition clears after resizing");
    // 悬浮监控必须作为独立页面存在，并能在同一页完成目标窗口、指标和样式配置。
    button("overlayNavigationButton")->click();
    auto* overlayMetrics = window.findChild<QListWidget*>("overlayMetricList");
    const bool hardwareCatalogLoaded = waitFor([&] {
        return overlayMetrics && overlayMetrics->count() > 10;
    }, 12000);
    int checkedOverlayMetrics = 0;
    if (overlayMetrics) {
        for (int row = 0; row < overlayMetrics->count(); ++row)
            if (overlayMetrics->item(row)->checkState() == Qt::Checked) ++checkedOverlayMetrics;
    }
    check(pages->currentWidget()->objectName()=="overlayPage"
          && hardwareCatalogLoaded && checkedOverlayMetrics >= 3
          && window.findChild<QLineEdit*>("overlayTargetProcessEdit")
          && window.findChild<QComboBox*>("overlayLayoutCombo"),
          "overlay navigation opens settings and loads dynamic hardware catalog");
    check(window.grab().save("overlay-settings-page.png"), "overlay settings screenshot");
    profileResize("overlay");
    button("homeNavigationButton")->click();
    home->startTest();
    check(pages->currentWidget()->objectName()=="gameTestPage", "home action opens game test page");
    check(waitFor([&] { return value->text() != "—"; }), "simulation updates metrics");
    // 使用实际编辑器验证手动配置、未知值和开始时快照隔离。
    auto edit = [&](const char* name) { return window.findChild<QLineEdit*>(name); };
    // 输入现在位于分组卡内；按编辑器类型查找，不能假定直属父控件永远是编辑器。
    BenchmarkEnvironmentWidget* environment = nullptr;
    for (QWidget* ancestor = edit("environmentGameEdit"); ancestor && !environment; ancestor = ancestor->parentWidget())
        environment = dynamic_cast<BenchmarkEnvironmentWidget*>(ancestor);
    check(environment != nullptr, "grouped environment editor remains discoverable");
    if (!environment) return 1;
    check(!edit("environmentCpuEdit")->text().isEmpty()
          && !window.findChild<QComboBox*>("environmentGpuCombo")->currentData().toString().isEmpty(), "hardware detection has safe fallback");
    edit("environmentGameEdit")->setText("测试游戏甲");
    edit("environmentResolutionEdit")->setText("1920x1080");
    edit("environmentPresetEdit")->setText("Ultra");
    edit("environmentCpuEdit")->setText("Manual CPU");
    auto manualEnvironment=environment->snapshot(); manualEnvironment.gpuName="Manual GPU";
    environment->setSession(manualEnvironment);
    edit("environmentQualityEdit")->clear();
    check(environment->snapshot().upscalingQualityMode == "Unknown", "blank metadata normalized");
    button("editEnvironmentButton")->click();
    QApplication::processEvents();
    auto* environmentDialog = window.findChild<QDialog*>("environmentDialog");
    check(environmentDialog->grab().save("environment-editor.png"), "environment screenshot");
    environmentDialog->hide();
    const auto beforeStart = QDateTime::currentDateTime();
    button("startBenchmarkButton")->click();
    check(resultView && !resultView->isVisible() && result->isVisible(),
          "new recording replaces old result with a short state message");
    auto* benchmarkProgress = window.findChild<QProgressBar*>("benchmarkProgressBar");
    auto* benchmarkProgressLabel = window.findChild<QLabel*>("benchmarkProgressLabel");
    check(benchmarkProgress && benchmarkProgress->value() == 0
          && benchmarkProgressLabel->text().contains("120.0 秒"),
          "standard run starts with two-minute progress");
    check(!button("historyCompareButton")->isVisible(), "recording hides historical comparison");
    edit("environmentGameEdit")->setText("下一次游戏");
    edit("environmentCpuEdit")->setText("Changed CPU");
    check(!mode->isEnabled() && !button("loadJsonButton")->isEnabled(), "recording locks mode and loading");
    QElapsedTimer recordTime; recordTime.start();
    waitFor([&] { return recordTime.elapsed() > 1200; });
    button("stopBenchmarkButton")->click();
    check(waitFor([&] { return button("exportJsonButton")->isEnabled(); }),
          "background finalization completes before export");
    QApplication::processEvents();
    check(benchmarkProgressLabel->text().contains("用户手动提前结束")
          && benchmarkProgress->value() < 100,
          "manual stop retains incomplete standard progress");
    const bool completedResultVisible = button("exportJsonButton")->isEnabled() && resultView->isVisible()
          && !result->isVisible() && resultText("resultP99Value").endsWith(" ms")
          && resultText("resultScoreCaption").contains("综合分数")
          && resultText("resultTrustLabel").contains("开发模拟")
          && resultText("resultFinishReasonLabel").contains("用户手动提前结束");
    check(completedResultVisible, "simulation result separates metrics, score and source");
    check(window.grab().save("result-panel-recorded.png"), "recorded result panel screenshot");
    check(!button("currentSubmissionButton"), "offline build has no upload widget");
    check(!button("historyCompareButton")->isVisible(), "first test has no historical comparison");
    // 实际经过文件对话框和消息框，验证按钮到导出/加载器的完整调用路径。
    auto runFileAction = [&](const char* buttonName, const QString& filename) {
        QTimer dialogDriver;
        QElapsedTimer deadline;
        deadline.start();
        dialogDriver.setInterval(30);
        bool selected = false;
        QObject::connect(&dialogDriver, &QTimer::timeout, &window, [&] {
            if (auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget())) {
                if (deadline.elapsed() > 4000) { dialog->reject(); return; }
                if (!selected) {
                    selected = true;
                    dialog->selectFile(filename);
                    if (auto* edit = dialog->findChild<QLineEdit*>("fileNameEdit")) edit->setText(filename);
                    QMetaObject::invokeMethod(dialog, "accept", Qt::QueuedConnection);
                }
            } else if (auto* message = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) message->accept();
        });
        dialogDriver.start();
        std::cout << "ACTION " << buttonName << '\n';
        button(buttonName)->click();
        dialogDriver.stop();
    };
    const QString jsonPath = temporary.filePath("session.json");
    runFileAction("exportJsonButton", jsonPath);
    BenchmarkSession session;
    BenchmarkJsonLoader loader;
    check(loader.loadSession(jsonPath, session) && session.result.frameCount > 0
          && session.cpuName == "Manual CPU" && session.gpuName == "Manual GPU"
          && session.gameName == "测试游戏甲" && session.resolution == "1920x1080"
          && session.graphicsPreset == "Ultra" && !session.rayTracingKnown
          && session.testTime >= beforeStart && session.protocolId==BenchmarkProtocol::ProtocolId
          && BenchmarkProtocol::evaluate(session).score>0 && !BenchmarkProtocol::evaluate(session).candidate,
          "UI JSON preserves environment, protocol and development trust state");
    const QString csvPath = temporary.filePath("session.csv");
    runFileAction("exportCsvButton", csvPath);
    check(QFileInfo(csvPath).size() > 0, "UI CSV export");
    QFile csv(csvPath);
    check(csv.open(QIODevice::ReadOnly), "CSV readable");
    const auto csvData = csv.readAll();
    check(csvData.contains("Manual CPU") && csvData.contains("Session,Ray Tracing Enabled,Unknown"), "CSV includes captured hardware and unknown ray tracing");
    // 先存一份别的游戏记录，确认它不会使历史入口出现。
    BenchmarkHistoryStore history(temporary.filePath("history"));
    auto baseline = session;
    baseline.gameName = "别的游戏";
    baseline.testTime = session.testTime.addDays(-1);
    check(history.save(baseline), "other-game history fixture");
    auto* historyWorker=window.findChild<MySqlHistoryWorker*>("historyDatabaseWorker");
    bool historySynced=false;
    QObject::connect(historyWorker,&MySqlHistoryWorker::syncFinished,&window,[&](int,int,bool){historySynced=true;});
    historyWorker->synchronize(history.directory());
    check(waitFor([&]{return historySynced;}),"other-game JSON migrated into SQLite");
    runFileAction("loadJsonButton", jsonPath);
    waitFor([&]{QApplication::processEvents();return true;});
    check(!button("historyCompareButton")->isVisible(), "other game does not expose history entry");
    baseline.gameName = session.gameName;
    baseline.graphicsPreset = "Low";
    baseline.frames={{0,20},{1,20}};
    baseline.result=BenchmarkAnalyzer().analyze(baseline.frames);
    check(history.save(baseline), "same-game history fixture");
    auto older = baseline;
    older.testTime = baseline.testTime.addDays(-1);
    older.graphicsPreset = "High";
    older.frames={{0,25},{1,25}};
    older.result=BenchmarkAnalyzer().analyze(older.frames);
    check(history.save(older), "mixed-configuration history fixture");
    historySynced=false; historyWorker->synchronize(history.directory());
    check(waitFor([&]{return historySynced;}),"same-game JSON migrated into SQLite");
    runFileAction("loadJsonButton", jsonPath);
    check(waitFor([&]{return button("historyCompareButton")->isVisible();}), "same-game previous result exposes comparison");
    check(benchmarkProgressLabel->text().contains("已加载记录"),
          "loaded session replaces stale live-run progress text");
    // 实际点击入口，在模态窗口事件循环中读取表格并截图，然后关闭。
    QTimer::singleShot(100, &window, [&] {
        auto* dialog = window.findChild<QDialog*>("historyComparisonDialog");
        check(dialog && dialog->isVisible(), "comparison dialog opens");
        if (!dialog) return;
        auto* configs = dialog->findChild<QTableWidget*>("historyConfigTable");
        auto* metrics = dialog->findChild<QTableWidget*>("historyMetricsTable");
        check(metrics && metrics->rowCount() == 6, "both historical baselines shown");
        check(metrics && metrics->item(0, 2)->text() == "45.00"
              && metrics->item(0, 4)->text() == "50.00"
              && dialog->findChild<QLabel*>("historyComparisonTitle")->text().contains("混合配置平均"),
              "historical mean and last result are distinct");
        check(configs && configs->item(1, 1)->font().bold()
              && configs->item(1, 3)->text() == "Low", "changed configuration highlighted");
        if (metrics && configs) {
            metrics->scrollToBottom(); configs->scrollToBottom();
            check(metrics->visualItemRect(metrics->item(5, 0)).intersects(metrics->viewport()->rect())
                  && configs->visualItemRect(configs->item(configs->rowCount()-1, 0)).intersects(configs->viewport()->rect()),
                  "all metrics and configurations reachable");
            metrics->scrollToTop(); configs->scrollToTop();
        }
        check(dialog->grab().save("history-comparison.png"), "comparison screenshot");
        dialog->reject();
    });
    button("historyCompareButton")->click();
    check(resultView->isVisible() && resultText("resultP99Value").endsWith(" ms")
          && resultText("resultAverageFpsValue").toDouble() > 0
          && resultField("resultFinishReasonLabel")
          && resultField("resultFinishReasonLabel")->isHidden()
          && button("exportCsvButton")->isEnabled(), "UI JSON load roundtrip");
    check(edit("environmentGameEdit")->text() == "测试游戏甲"
          && edit("environmentCpuEdit")->text() == "Manual CPU"
          && !environment->snapshot().rayTracingKnown, "loading restores environment without redetection");
    // 保存两种尺寸的真实渲染图，随后由 agent 检查。
    window.resize(1120, 820);
    QApplication::processEvents();
    check(window.grab().save("dashboard-default.png"), "default screenshot");
    profileResize("game_test");
    window.resize(window.minimumSize());
    QApplication::processEvents();
    check(window.grab().save("dashboard-small.png"), "small screenshot");
    auto* scroll = window.findChild<QScrollArea*>("resultScrollArea");
    check(scroll->horizontalScrollBar()->maximum() == 0,
          "result cards fit the narrow window without horizontal scrolling");
    scroll->verticalScrollBar()->setValue(scroll->verticalScrollBar()->maximum());
    check(scroll->verticalScrollBar()->value() == scroll->verticalScrollBar()->maximum(), "full result reachable by scrolling");
    auto* gamePageScroll = window.findChild<QScrollArea*>("gameTestPage");
    check(gamePageScroll && gamePageScroll->verticalScrollBar()->maximum() > 0,
          "small game-test page scrolls instead of compressing controls");
    for (const char* name : {"startCaptureButton", "exportJsonButton", "resultScrollArea", "frameTimeChartWidget"}) {
        auto* widget = window.findChild<QWidget*>(name);
        if (gamePageScroll && widget) {
            gamePageScroll->ensureWidgetVisible(widget);
            QApplication::processEvents();
        }
        const QRect rect(widget->mapTo(&window, QPoint(0,0)), widget->size());
        check(window.rect().contains(rect), "key widget stays inside window");
    }
    mode->setCurrentIndex(1);
    check(value->text() == "—" && !button("startBenchmarkButton")->isEnabled(), "mode switch clears metrics and prevents empty real recording");
    path->setText("missing.exe");
    button("startCaptureButton")->click();
    check(hint->text().contains("采集组件缺失") && mode->isEnabled()
        && !button("stopCaptureButton")->isEnabled(), "missing component inline guidance and retry");
    if (argc > 1) {
        path->setText(QFileInfo(QString::fromLocal8Bit(argv[1])).absoluteFilePath());
        process->setText("normal");
        button("startCaptureButton")->click();
        check(waitFor([&] { return value->text() != "—"; }), "QProcess frames reach UI");
        check(waitFor([&] { return mode->isEnabled(); }), "normal exit restores controls");
        process->setText("hold");
        button("startCaptureButton")->click();
        check(waitFor([&] { return button("startBenchmarkButton")->isEnabled(); }), "real recording enabled only after a frame");
        button("startBenchmarkButton")->click();
        check(!mode->isEnabled() && !path->isEnabled(), "active capture inputs locked");
        button("stopCaptureButton")->click();
        check(!button("stopBenchmarkButton")->isEnabled(), "stopping capture ends recording");
        check(waitFor([&] { return mode->isEnabled(); }), "stop completes asynchronously");
    }
    mode->setCurrentIndex(0);
    check(waitFor([&] { return value->text() != "—"; }), "simulation resumes after real source");
    FrameTimeChartWidget chart;
    chart.addFrame({0, 140});
    auto* axis = qobject_cast<QValueAxis*>(chart.chart()->axes(Qt::Vertical).front());
    check(axis->titleText().contains("FPS") && std::abs(qobject_cast<QLineSeries*>(chart.chart()->series().front())->at(0).y()-1000.0/140)<1e-9, "long frame shown as FPS without changing source");
    chart.clearFrames();
    check(qobject_cast<QLineSeries*>(chart.chart()->series().front())->count() == 0
          && axis->max() == 60, "chart reset clears data and range");
    if (argc > 1) {
        mode->setCurrentIndex(1);
        process->setText("hold");
        button("startCaptureButton")->click();
        check(waitFor([&] { return button("startBenchmarkButton")->isEnabled(); }), "capture ready before close");
        button("windowCloseButton")->click();
        check(waitFor([&] { return !window.isVisible(); }), "closing active capture waits for cleanup");
    }
    window.close();
    // 主窗口关闭是异步流程；返回 main 前继续处理 stopped，避免析构阶段失去主线程事件循环。
    historyWorker->shutdown();
    check(waitFor([&] { return historyWorker->isStopped(); }, 10000),
          "database worker stopped before window destruction");
    return failures ? 1 : 0;
}
