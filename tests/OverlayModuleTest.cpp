#include "overlay/GameWindowLocator.h"
#include "overlay/OverlayController.h"
#include "overlay/OverlaySettingsStore.h"
#include "overlay/PerformanceOverlayWindow.h"
#include "collector/PresentMonFrameSource.h"
#include "CompositionOverlayProbe.h"
#include "GpuOutputInspection.h"
#include "OutputFrameInspection.h"
#include "PresentationApiInspection.h"
#include "PresentationApiProbe.h"
#include "PresentMonServiceInspection.h"
#include "LoopbackOverlayProbe.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>
#include <QMouseEvent>
#include <QScreen>
#include <QFileInfo>
#include <QLabel>
#include <QVBoxLayout>
#include <functional>
#include <iostream>

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#endif

bool waitForOverlay(const std::function<bool()>& predicate, int timeoutMs = 6000)
{
    QElapsedTimer timer; timer.start();
    while (!predicate() && timer.elapsed() < timeoutMs) {
        QApplication::processEvents(); QThread::msleep(5);
    }
    return predicate();
}

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    if (app.arguments().contains("--inspect-presentation-api")) {
        if (app.arguments().size() != 2) return 2;
#ifdef Q_OS_WIN
        return presentationInspection::inspect();
#else
        return 4;
#endif
    }
    if (app.arguments().contains("--inspect-output-frame")) {
        const auto args = app.arguments();
        const int i = args.indexOf("--inspect-output-frame");
        if (args.size() != i + 2) return 2;
#ifdef Q_OS_WIN
        return outputFrameInspection::inspect(args[i + 1]);
#else
        std::cout << "OUTPUT_FRAME_INSPECTION_UNAVAILABLE" << std::endl;
        return 4;
#endif
    }
    if (app.arguments().contains("--inspect-frame-service")) {
        const auto args = app.arguments();
        const int i = args.indexOf("--inspect-frame-service");
        if (args.size() < i + 5) return 2;
        return serviceInspection::inspect(args[i + 1], args[i + 2].toLocal8Bit(),
                                          args[i + 3].toUInt(), args[i + 4].toInt());
    }
    if (app.arguments().contains("--inspect-gpu-output")) {
#ifdef Q_OS_WIN
        return inspectGpuOutputs();
#else
        std::cout << "GPU_OUTPUT_INSPECTION_UNAVAILABLE" << std::endl;
        return 4;
#endif
    }
    if (app.arguments().contains("--probe-gpu-pattern")) {
#ifdef Q_OS_WIN
        // 无需 ETW 权限的显示对照。数值明确为诊断计数，不是游戏 FPS，不保存设置。
        const bool opaque = app.arguments().contains("--opaque-hwnd");
        int duration = 30;
        for (const auto& arg : app.arguments()) if (arg.startsWith("--probe-seconds=")) {
            bool valid = false;
            duration = arg.mid(QString("--probe-seconds=").size()).toInt(&valid);
            if (!valid || duration < 10 || duration > 120) return 2;
        }
        // 阳性对照采用普通可定位窗口，只供桌面检查；不是全屏测试结果。
        const bool desktopControl = app.arguments().contains("--desktop-control");
        const bool regularNoActivate = app.arguments().contains("--regular-noactivate");
        const bool activationEligibleNoFocus = app.arguments().contains("--activation-eligible-no-focus");
        // 与会获取焦点的桌面阳性窗口互斥，避免把切走游戏后可见误判为全屏可见。
        if (desktopControl && (regularNoActivate || activationEligibleNoFocus)) return 2;
        CompositionOverlayProbe probe(opaque, desktopControl, regularNoActivate, activationEligibleNoFocus);
        OverlaySettings settings;
        settings.fontFamily = "Microsoft YaHei UI"; settings.fontSize = 22;
        settings.layout = OverlayLayoutMode::Vertical; settings.backgroundOpacity = 100;
        settings.backgroundColor = QColor("#181126"); settings.textOutline = true;
        int sequence = 0; bool failed = false;
        QTimer timer;
        QObject::connect(&timer, &QTimer::timeout, &app, [&] {
            const QVector<OverlayDisplayItem> items = {
                {"diagnostic", "Frame Lab GPU 诊断", QString::number(++sequence), "", QColor("#ffffff"), true},
                {"mode", opaque ? "不透明 HWND" : "透明合成", "非游戏FPS", "", QColor("#ffcc66"), true}};
            if (!probe.present(settings, items, QPoint(24, 180))) {
                failed = true; timer.stop(); app.quit();
            }
        });
        timer.start(100);
        QTimer::singleShot(duration * 1000, &app, &QCoreApplication::quit);
        app.exec();
        probe.hide();
        std::cout << "GPU_PATTERN_END MODE " << (opaque ? "HWND" : "COMPOSITION")
            << " REGULAR_NOACTIVATE " << regularNoActivate
            << " ACTIVATION_ELIGIBLE_NO_FOCUS " << activationEligibleNoFocus
            << " PRESENTED " << sequence << " FAILED " << failed << std::endl;
        return failed ? 1 : 0;
#else
        return 4;
#endif
    }
    if (app.arguments().contains("--probe-presentation-pattern")) {
#ifdef Q_OS_WIN
        int duration = 30;
        for (const auto& argument : app.arguments()) if (argument.startsWith("--probe-seconds=")) {
            bool valid = false;
            duration = argument.mid(QString("--probe-seconds=").size()).toInt(&valid);
            if (!valid || duration < 10 || duration > 120) return 2;
        }
        PresentationApiProbe probe(app.arguments().contains("--desktop-control"),
                                   app.arguments().contains("--presentation-alpha"));
        OverlaySettings settings;
        settings.fontFamily = "Microsoft YaHei UI"; settings.fontSize = 22;
        settings.layout = OverlayLayoutMode::Vertical; settings.backgroundOpacity = 100;
        settings.backgroundColor = QColor("#181126"); settings.textOutline = true;
        int sequence = 0; bool failed = false;
        QTimer timer;
        QObject::connect(&timer, &QTimer::timeout, &app, [&] {
            const QVector<OverlayDisplayItem> items = {
                {"diagnostic", "Frame Lab 新呈现诊断", QString::number(++sequence), "", QColor("#ffffff"), true},
                {"mode", "Displayable", "非游戏FPS", "", QColor("#ffcc66"), true}};
            if (!probe.present(settings, items, QPoint(24, 180))) {
                failed = true; timer.stop(); app.quit();
            }
        });
        timer.start(100);
        QTimer::singleShot(duration * 1000, &app, &QCoreApplication::quit);
        app.exec();
        probe.printStatistics(); probe.hide();
        std::cout << "PRESENTATION_PATTERN_END updates=" << sequence << " failed=" << failed << std::endl;
        return failed ? 1 : 0;
#else
        return 4;
#endif
    }
    if (app.arguments().contains("--probe-opaque-render")) {
        // 只用于区分透明分层窗口与普通桌面窗口的呈现问题。独立不透明诊断窗，限时退出。
        // 不启动帧采集，不注入游戏，不修改正式悬浮窗或系统合成设置。
        QWidget probe(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint
                      | Qt::WindowDoesNotAcceptFocus | Qt::WindowTransparentForInput);
        probe.setWindowTitle("Frame Lab opaque fullscreen diagnostic");
        probe.setAttribute(Qt::WA_ShowWithoutActivating);
        probe.setAttribute(Qt::WA_OpaquePaintEvent);
        probe.setStyleSheet("background:#191625;color:#ffffff;font:18px 'Microsoft YaHei UI';");
        auto* layout = new QVBoxLayout(&probe);
        layout->addWidget(new QLabel(QStringLiteral("Frame Lab 不透明窗口诊断\n只测显示，不是游戏 FPS"), &probe));
        probe.setGeometry(24, 180, 340, 80);
        probe.show();
#ifdef Q_OS_WIN
        const HWND hwnd = reinterpret_cast<HWND>(probe.winId());
        auto style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        style &= ~(WS_EX_LAYERED | WS_EX_NOREDIRECTIONBITMAP);
        style |= WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT;
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, style);
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        RECT rect{}; GetWindowRect(hwnd, &rect);
        DWORD foreground = 0; GetWindowThreadProcessId(GetForegroundWindow(), &foreground);
        std::cout << "OPAQUE HWND " << reinterpret_cast<quintptr>(hwnd)
            << " EXSTYLE " << std::hex << GetWindowLongPtrW(hwnd, GWL_EXSTYLE) << std::dec
            << " RECT " << rect.left << ',' << rect.top << ',' << rect.right-rect.left << ',' << rect.bottom-rect.top
            << " FOREGROUND_PID " << foreground << std::endl;
#endif
        QTimer::singleShot(45000, &app, &QCoreApplication::quit);
        return app.exec();
    }
    if (app.arguments().contains("--inspect-display-state")) {
        // 只读核对物理显示模式与目标/本项目窗口，不能用 Qt 的逻辑尺寸推断游戏分辨率。
        // 不创建叠加窗口、不操作其他窗口，也不改显示器、游戏或 RTSS 配置。
        for (const auto* screen : app.screens()) {
            const auto geometry = screen->geometry();
            std::cout << "QT_SCREEN " << screen->name().toStdString()
                << " RECT " << geometry.x() << ',' << geometry.y() << ','
                << geometry.width() << ',' << geometry.height()
                << " DPR " << screen->devicePixelRatio() << " HZ " << screen->refreshRate() << std::endl;
        }
#ifdef Q_OS_WIN
        EnumWindows([](HWND window, LPARAM) -> BOOL {
            DWORD pid = 0; GetWindowThreadProcessId(window, &pid);
            HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            if (!process) return TRUE;
            wchar_t path[32768]{}; DWORD length = static_cast<DWORD>(std::size(path));
            const bool queried = QueryFullProcessImageNameW(process, 0, path, &length);
            CloseHandle(process);
            if (!queried) return TRUE;
            const QString name = QFileInfo(QString::fromWCharArray(path, static_cast<int>(length))).fileName();
            if (name.compare("cs2.exe", Qt::CaseInsensitive) != 0
                && name.compare("QtRealtimePerformanceMonitor.exe", Qt::CaseInsensitive) != 0
                && name.compare("OverlayModuleTest.exe", Qt::CaseInsensitive) != 0) return TRUE;
            RECT rect{}, client{}; POINT origin{};
            GetWindowRect(window, &rect); GetClientRect(window, &client); ClientToScreen(window, &origin);
            MONITORINFOEXW monitor{}; monitor.cbSize = sizeof(monitor);
            GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor);
            DEVMODEW mode{}; mode.dmSize = sizeof(mode);
            const bool modeOk = EnumDisplaySettingsW(monitor.szDevice, ENUM_CURRENT_SETTINGS, &mode);
            wchar_t title[128]{}; GetWindowTextW(window, title, static_cast<int>(std::size(title)));
            std::cout << "NATIVE_WINDOW " << name.toStdString() << " PID " << pid
                << " HWND " << reinterpret_cast<quintptr>(window)
                << " TITLE " << QString::fromWCharArray(title).toStdString()
                << " VISIBLE " << IsWindowVisible(window) << " MIN " << IsIconic(window)
                << " FOREGROUND " << (GetForegroundWindow() == window)
                << " EXSTYLE " << std::hex << GetWindowLongPtrW(window, GWL_EXSTYLE) << std::dec
                << " DPI " << GetDpiForWindow(window)
                << " RECT " << rect.left << ',' << rect.top << ',' << rect.right-rect.left << ',' << rect.bottom-rect.top
                << " CLIENT " << origin.x << ',' << origin.y << ',' << client.right-client.left << ',' << client.bottom-client.top
                << " MONITOR " << monitor.rcMonitor.left << ',' << monitor.rcMonitor.top << ','
                << monitor.rcMonitor.right-monitor.rcMonitor.left << ',' << monitor.rcMonitor.bottom-monitor.rcMonitor.top
                << " DISPLAY_MODE_OK " << modeOk << " MODE " << mode.dmPelsWidth << ',' << mode.dmPelsHeight
                << " HZ " << mode.dmDisplayFrequency << std::endl;
            return TRUE;
        }, 0);
#endif
        return 0;
    }
    if (app.arguments().contains("--probe-self-render") || app.arguments().contains("--probe-gpu-render")
        || app.arguments().contains("--probe-steam-render")) {
        // 实机诊断复用正式链路；使用临时配置，不覆盖用户设置，也不注入游戏。
        // 用真实帧持续驱动窗口，同时输出状态；isVisible只表示窗口请求显示，不等于游戏中可见。
        const auto args = app.arguments();
        const bool gpuMode = args.contains("--probe-gpu-render");
        const bool steamMode = args.contains("--probe-steam-render");
        const int index = args.indexOf(steamMode ? "--probe-steam-render" : gpuMode ? "--probe-gpu-render" : "--probe-self-render");
        if (args.size() < index + 5) return 2;
        const quint32 pid = args[index + 1].toUInt();
        const QString processName = args[index + 2];
        const QString capturePath = args[index + 3];
        const int seconds = qBound(10, args[index + 4].toInt(), steamMode ? 600 : 120);
        if (!pid || !QFile::exists(capturePath)) return 2;
        std::cout << std::unitbuf;
        QTemporaryDir temporary;
        OverlayController overlay(nullptr, temporary.filePath("probe.json"));
        auto settings = overlay.settings();
        settings.enabled = true;
        settings.autoDetectTarget = false;
        settings.perGameProfiles = false;
        settings.onlyWhenTargetForeground = false;
        settings.outputMode = OverlayOutputMode::ExternalWindow;
        settings.showUnavailable = true;
        settings.hardwareDefaultsApplied = true;
        settings.targetProcessName = processName;
        settings.metricOrder = {"frame.currentFps", "frame.frameTimeMs", "frame.onePercentLow"};
        settings.fontFamily = "Microsoft YaHei UI";
        settings.fontSize = 18;
        settings.scalePercent = 100;
        settings.layout = OverlayLayoutMode::Vertical;
        settings.anchor = OverlayAnchor::TopLeft;
        settings.offset = {24, 180};
        settings.refreshIntervalMs = 100;
        settings.backgroundOpacity = 80;
        overlay.applySettings(settings, false);
        overlay.setCaptureTarget(processName, pid);
        if (steamMode) overlay.setSettingsPreviewActive(true);
#ifdef Q_OS_WIN
        CompositionOverlayProbe gpuWindow;
        if (gpuMode) overlay.setSettingsPreviewActive(true);
        QTimer gpuRefresh;
        QObject::connect(&gpuRefresh, &QTimer::timeout, &app, [&] {
            const auto window = GameWindowLocator().findBestMatch(processName);
            if (!window.nativeHandle || window.minimized) { gpuWindow.hide(); return; }
            gpuWindow.present(settings, overlay.previewItems(), window.clientGeometry.topLeft() + settings.offset);
        });
        if (gpuMode) gpuRefresh.start(settings.refreshIntervalMs);
#endif
        PresentMonFrameSource capture;
        qint64 frames = 0;
        bool failed = false;
        LoopbackOverlayProbe web;
        if (steamMode) {
            if (!web.start([&] {
                QJsonArray items;
                for (const auto& item : overlay.previewItems()) {
                    items.append(QJsonObject{{"label",item.label},{"value",item.value},{"unit",item.unit}});
                }
                return QJsonDocument(QJsonObject{{"fresh",overlay.frameDataFresh()},
                    {"frames",frames},{"items",items}}).toJson(QJsonDocument::Compact);
            })) return 3;
            std::cout << "LOCAL_URL " << web.url().toStdString() << std::endl;
        }
        QObject::connect(&capture, &PresentMonFrameSource::frameReceived, &app, [&](const FrameData& frame) {
            ++frames; overlay.acceptFrame(frame);
        });
        QObject::connect(&capture, &PresentMonFrameSource::streamSelected, &app, [&](const QString& text) {
            std::cout << "STREAM " << text.toStdString() << std::endl;
        });
        QObject::connect(&capture, &PresentMonFrameSource::captureError, &app, [&](const QString& text) {
            failed = true; std::cout << "ERROR " << text.toStdString() << std::endl;
        });
        QObject::connect(&capture, &PresentMonFrameSource::captureStopped, &app, &QCoreApplication::quit);
        QTimer sample;
        QObject::connect(&sample, &QTimer::timeout, &app, [&] {
            const auto detection = overlay.detection();
            const auto nativeTarget = GameWindowLocator().findBestMatch(processName);
            const auto geometry = overlay.overlayWidget()->geometry();
            std::cout << "SAMPLE frames=" << frames << " fresh=" << overlay.frameDataFresh()
                << " items=" << overlay.previewItems().size() << " visible=" << overlay.overlayWidget()->isVisible()
                << " pid=" << detection.processId << " foreground=" << detection.window.foreground
                << " minimized=" << detection.window.minimized << " xywh=" << geometry.x() << ',' << geometry.y()
                << ',' << geometry.width() << ',' << geometry.height()
                << " status=" << overlay.outputStatusText().toStdString()
                << " nativePid=" << nativeTarget.processId << " nativeFg=" << nativeTarget.foreground
                << " nativeMin=" << nativeTarget.minimized
                << " localRequests=" << web.requests()
#ifdef Q_OS_WIN
                << " gpuVisible=" << gpuWindow.isVisible()
#endif
                << std::endl;
        });
        overlay.start();
        sample.start(1000);
        // 管理员启动/模式切换有不确定延迟；只在目标前台稳定后开始预热。
        QTimer awaitForeground;
        QElapsedTimer foregroundStable;
        QObject::connect(&awaitForeground, &QTimer::timeout, &app, [&] {
            const auto window = GameWindowLocator().findBestMatch(processName);
            if (window.processId != pid || !window.foreground || window.minimized) {
                foregroundStable.invalidate(); return;
            }
            if (!foregroundStable.isValid()) foregroundStable.start();
            if (foregroundStable.elapsed() < 2000) return;
            awaitForeground.stop();
            std::cout << "CAPTURE_FOREGROUND_READY" << std::endl;
            capture.startCapture(capturePath, processName, pid);
        });
        awaitForeground.start(200);
        QTimer::singleShot(seconds * 1000, &app, [&] {
            overlay.stop();
            awaitForeground.stop();
            web.stop();
#ifdef Q_OS_WIN
            gpuRefresh.stop(); gpuWindow.hide();
#endif
            capture.stopCapture();
            QTimer::singleShot(7000, &app, &QCoreApplication::quit);
        });
        app.exec();
        overlay.stop();
        std::cout << "END frames=" << frames << " failed=" << failed << std::endl;
        return !failed && frames > 30 ? 0 : 1;
    }
    if (app.arguments().contains("--inspect-targets")) {
        // 只读实机诊断：原生窗口和RTSS的前台标记分别输出，定位切屏后的身份冲突。
        // 不创建悬浮窗、不发布OSD、不启动采集，也不改任何游戏配置。
        RtssSharedMemoryClient rtss("RTSSSharedMemoryV2", "FrameLabTargetInspection");
        const auto windows = GameWindowLocator().visibleWindows();
        const auto applications = rtss.applications();
        for (const auto& window : windows) {
            if (GameDetectionService::isExcludedProcess(window.processName)) continue;
            std::cout << "WINDOW " << window.processName.toStdString() << " PID " << window.processId
                << " FOREGROUND " << window.foreground << " LARGE " << window.fullscreenLike
                << " MINIMIZED " << window.minimized << " GEOMETRY " << window.clientGeometry.x()
                << ',' << window.clientGeometry.y() << ',' << window.clientGeometry.width()
                << ',' << window.clientGeometry.height() << std::endl;
        }
        for (const auto& item : applications) {
            if (GameDetectionService::isExcludedProcess(item.executableName)) continue;
            std::cout << "RTSS " << item.executableName.toStdString() << " PID " << item.processId
                << " FOREGROUND " << item.foreground << " API " << item.graphicsApi.toStdString()
                << " FRAME_US " << item.frameTimeMicroseconds << std::endl;
        }
        const auto selected = GameDetectionService::detect({}, true, windows, applications);
        std::cout << "SELECTED " << selected.processName.toStdString() << " PID " << selected.processId
            << " FOREGROUND " << selected.window.foreground << " TRACKED " << selected.rtssTracked
            << " REASON " << selected.reason.toStdString() << std::endl;
        return 0;
    }
    if (app.arguments().contains("--inspect-rtss")) {
        RtssSharedMemoryClient rtss;
        for (const QString& name : {QString(), QString("cs2.exe")}) {
            QString error; const auto profile = rtss.osdProfile(name, &error);
            std::cout << "PROFILE " << (name.isEmpty()?"global":name.toStdString())
                << " AVAILABLE " << profile.available << " OSD " << profile.enabled
                << " DETECT " << profile.detectionLevel << " XY " << profile.positionX << ',' << profile.positionY
                << " ZOOM " << profile.zoom << " VISIBLE_AVAILABLE " << profile.visibilityAvailable
                << " VISIBLE " << profile.visible << " ERROR " << error.toStdString() << std::endl;
        }
        for (const auto& application : rtss.applications()) if (application.executableName == "cs2.exe")
            std::cout << "CS2 PID " << application.processId << " OSD_FRAME " << application.osdFrame
                << " AVAILABLE " << application.osdFrameAvailable << std::endl;
        return 0;
    }
    // 独立实机探针不改设置、不触发采集，用独立owner避免清掉正式程序的OSD。
    if (app.arguments().contains("--probe-rtss")) {
        std::cout << std::unitbuf;
        QString targetName = "cs2.exe";
        int duration = 15;
        for (const auto& argument : app.arguments()) {
            if (argument.startsWith("--rtss-process="))
                targetName = QFileInfo(argument.mid(QString("--rtss-process=").size())).fileName();
            if (argument.startsWith("--rtss-seconds=")) {
                bool ok = false;
                duration = argument.mid(QString("--rtss-seconds=").size()).toInt(&ok);
                if (!ok || duration < 5 || duration > 180) return 2;
            }
        }
        if (targetName.isEmpty()) return 2;
        RtssSharedMemoryClient rtss("RTSSSharedMemoryV2",QString("FrameLabProbe-%1").arg(app.applicationPid()));
        if (app.arguments().contains("--enable-rtss-display")) {
            QString error;
            if (!rtss.enableOsdVisibility(&error)) {std::cout << "ENABLE_FAILED " << error.toStdString() << std::endl;return 1;}
            std::cout << "RTSS_DISPLAY_ENABLED" << std::endl;
        }
        const auto detection=GameDetectionService::detect(targetName,false,GameWindowLocator().visibleWindows(),rtss.applications());
        std::cout << "RTSS_READY " << rtss.isRunning() << " PID " << detection.processId
                  << " TRACKED " << detection.rtssTracked << " FOREGROUND " << detection.window.foreground
                  << " FULLSCREEN " << detection.window.fullscreenLike << " MINIMIZED " << detection.window.minimized << std::endl;
        RtssOutputHealth health;
        QElapsedTimer clock; clock.start();
        int published = 0;
        bool failed = false;
        auto update = [&] {
            QString error; bool busy = false;
            const QString text = QStringLiteral("Frame Lab RTSS output check\nUpdate %1 (diagnostic, not game FPS)")
                .arg(published + 1);
            if (rtss.publish(text, &error, &busy)) ++published;
            else if (!busy) { failed = true; std::cout << "PUBLISH_FAILED " << error.toStdString() << std::endl; }
        };
        update();
        if (failed) return 1;
        std::cout << "PUBLISH_STARTED" << std::endl;
        QTimer publishTimer;
        QObject::connect(&publishTimer, &QTimer::timeout, &app, update);
        publishTimer.start(250);
        QTimer sample;
        QObject::connect(&sample,&QTimer::timeout,&app,[&]{
            const auto applications = rtss.applications();
            health.observe(detection.processId, applications, clock.elapsed());
            std::cout << "HEALTH " << static_cast<int>(health.state()) << " PID " << detection.processId
                << " PUBLISHED " << published << std::endl;
            for(const auto& application:applications) if(application.processId==detection.processId)
                std::cout << "GAME OSD_FRAME " << application.osdFrame << " FRAME_US " << application.frameTimeMicroseconds << std::endl;
        });
        sample.start(1000);
        QTimer::singleShot(duration*1000,&app,[&]{publishTimer.stop(); sample.stop();
            if (!rtss.clear()) failed = true;
            std::cout << "END published=" << published << " failed=" << failed << std::endl; app.quit();});
        app.exec();
        // 此退出值只验证发布；HEALTH 和实际截图仍需独立验证，不能混作显示通过。
        return !failed && published > 0 ? 0 : 1;
    }
    for (const auto& argument : app.arguments()) if(argument.startsWith("--interval-ms=")) {
        // 测试辅助进程仅输出一次，保持存活，验证“进程活着但读数过期”。
        const int interval=argument.mid(QString("--interval-ms=").size()).toInt();
        QTimer::singleShot(0,&app,[interval] {
            std::cout << "{\"type\":\"snapshot\",\"sensors\":[{\"id\":\"fixture\",\"name\":\"Fixture\",\"value\":"
                      << interval << "}]}" << std::endl;
        });
        return app.exec();
    }
    std::cout << std::unitbuf;
    int failures = 0;
    auto check = [&](bool ok, const char* name) {
        std::cout << (ok ? "PASS " : "FAIL ") << name << '\n'; if (!ok) ++failures;
    };

    QTemporaryDir temporary;
    check(OverlaySettings{}.outputMode==OverlayOutputMode::Rtss
          && OverlaySettings{}.launchRtssAutomatically,
          "first-run monitoring uses RTSS with automatic component startup");
    check(shouldUseRtssOverlay(OverlayOutputMode::Auto,true,true)
          && shouldUseRtssOverlay(OverlayOutputMode::Auto,true,false),
          "automatic RTSS route does not silently switch to external window");
    check(shouldUseRtssOverlay(OverlayOutputMode::Auto,false,true)
          && shouldUseRtssOverlay(OverlayOutputMode::Auto,false,false),
          "RTSS publication may wait for a game without native host or tracking");
    check(!shouldUseRtssOverlay(OverlayOutputMode::ExternalWindow,false,true)
          && shouldUseRtssOverlay(OverlayOutputMode::Rtss,true,false)
          && !shouldUseRtssOverlay(OverlayOutputMode::Rtss,true,true,true),
          "explicit channel choices and self-rendered preview take precedence");
    const QString settingsPath = temporary.filePath("nested/overlay.json");
    OverlaySettings original;
    {
        RtssFrameTelemetry telemetry;
        RtssApplicationInfo sample;
        sample.processId = 42; sample.sampleStartMs = 100; sample.sampleEndMs = 1100;
        sample.sampleFrames = 144; sample.frameTimeMicroseconds = 7000;
        telemetry.observe(42, {sample}, 0);
        check(!telemetry.fresh(0), "retained RTSS sample alone is not live data");
        sample.sampleStartMs += 1000; sample.sampleEndMs += 1000;
        telemetry.observe(42, {sample}, 1000);
        check(telemetry.fresh(1000) && telemetry.fps() == 144 && telemetry.frameTimeMs() == 7,
              "advancing RTSS interval supplies SDK FPS and measured frametime");
        telemetry.observe(42, {sample}, 5001);
        check(!telemetry.fresh(5001), "repeated reads cannot keep frozen RTSS telemetry fresh");
        telemetry.observe(43, {sample}, 5100);
        check(!telemetry.fresh(5100), "different PID cannot inherit another game's FPS");
        sample.sampleStartMs = 0xfffffc08u; sample.sampleEndMs = 0xfffffff0u; sample.sampleFrames = 60;
        telemetry.observe(42, {sample}, 6000);
        sample.sampleEndMs = 984; sample.sampleStartMs = 0xfffffff0u;
        telemetry.observe(42, {sample}, 7000);
        check(telemetry.fresh(7000) && telemetry.fps() == 60, "RTSS DWORD interval handles clock wrap");
        sample.sampleFrames = 0; telemetry.observe(42, {sample}, 7100);
        check(!telemetry.fresh(7100), "invalid RTSS interval removes prior valid metrics");
    }
    check(GameWindowLocator::toLogicalGeometry(QRect(0,0,3840,2160),{}, {},1.75)
          == QRect(0,0,2194,1234), "4K client coordinates use Qt screen scale independently of game DPI");
    check(GameWindowLocator::toLogicalGeometry(QRect(-1920,0,1920,1080),{-1920,0},{-1536,0},1.25)
          == QRect(-1536,0,1536,864), "mixed-DPI geometry preserves negative monitor origins");
    original.enabled = true; original.targetProcessName = "FrameTestGame.exe";
    original.autoDetectTarget = false; original.outputMode = OverlayOutputMode::Rtss;
    original.layout = OverlayLayoutMode::Grid; original.gridColumns = 4;
    original.anchor = OverlayAnchor::BottomRight; original.offset = {31, 42};
    original.scalePercent = 135; original.backgroundOpacity = 55;
    original.metricOrder = {"frame.currentFps", "/cpu/0/clock/1"};
    original.aliases["/cpu/0/clock/1"] = "CPU0 频率";
    original.colors["/cpu/0/clock/1"] = QColor("#ffbb44");
    original.precisions["/cpu/0/clock/1"] = 0;
    OverlaySettingsStore store(settingsPath);
    QString error;
    check(store.save(original, &error), "overlay settings save atomically");
    const OverlaySettings loaded = store.load();
    check(loaded.enabled && loaded.layout == OverlayLayoutMode::Grid
          && loaded.anchor == OverlayAnchor::BottomRight && loaded.offset == QPoint(31,42)
          && !loaded.autoDetectTarget && loaded.outputMode == OverlayOutputMode::Rtss
          && loaded.metricOrder == original.metricOrder
          && loaded.aliases.value("/cpu/0/clock/1") == "CPU0 频率",
          "overlay settings survive round trip");
    OverlaySettings gameProfile = loaded;
    gameProfile.layout = OverlayLayoutMode::Horizontal;
    gameProfile.metricOrder = {"frame.averageFps"};
    check(store.saveForProcess("ExampleGame.EXE", gameProfile, &error)
          && store.loadForProcess("examplegame.exe").layout == OverlayLayoutMode::Horizontal
          && store.profileProcessNames().contains("ExampleGame.EXE", Qt::CaseInsensitive),
          "per-game overlay profile survives normalized lookup");

    PerformanceOverlayWindow overlay;
    OverlaySettings visual = loaded; visual.layout = OverlayLayoutMode::Vertical;
    overlay.setOverlaySettings(visual);
    overlay.setDisplayItems({{"fps","FPS","144","FPS",QColor("#ffffff"),true},
                             {"cpu","CPU0 温度","72","°C",QColor("#ffbb44"),true}});
    const QSize verticalSize = overlay.contentSize();
    visual.layout = OverlayLayoutMode::Horizontal; overlay.setOverlaySettings(visual);
    const QSize horizontalSize = overlay.contentSize();
    check(horizontalSize.width() > verticalSize.width() && horizontalSize.height() < verticalSize.height(),
          "horizontal and vertical layouts produce different geometry");
    // 在真实绘制结果的内边距取样，避免文字和边框污染背景像素。
    bool backgroundCorrect=true;
    for(auto layout:{OverlayLayoutMode::Vertical,OverlayLayoutMode::Horizontal,OverlayLayoutMode::Grid}) {
        for(int opacity:{0,55,100}) {
            auto s=visual; s.layout=layout; s.backgroundColor=QColor("#c64c82"); s.backgroundOpacity=opacity;
            overlay.setOverlaySettings(s); overlay.resize(overlay.contentSize());
            QImage image(overlay.size(),QImage::Format_ARGB32_Premultiplied); image.fill(Qt::transparent);
            overlay.render(&image);
            const QColor pixel=image.pixelColor(4,image.height()/2);
            backgroundCorrect &= qAbs(pixel.alpha()-qRound(opacity*255.0/100))<=1;
            if(opacity) backgroundCorrect &= qAbs(pixel.red()-198)<=2
                && qAbs(pixel.green()-76)<=2 && qAbs(pixel.blue()-130)<=2;
        }
    }
    check(backgroundCorrect,"self-rendered background color and alpha match across three layouts");
    overlay.setOverlaySettings(visual); overlay.resize(overlay.contentSize());
    overlay.setEditMode(false); overlay.show(); QApplication::processEvents();
#ifdef Q_OS_WIN
    const LONG_PTR style = GetWindowLongPtrW(reinterpret_cast<HWND>(overlay.winId()), GWL_EXSTYLE);
    check((style & WS_EX_TRANSPARENT) && (style & WS_EX_NOACTIVATE) && (style & WS_EX_TOOLWINDOW),
          "overlay is click-through, non-activating and hidden from taskbar");
#endif
    check(overlay.grab().save("overlay-preview.png"), "overlay visual evidence saved");
    overlay.hide();

    {
        OverlayController frames(nullptr, temporary.filePath("frame-freshness.json"));
        auto s = frames.settings();
        s.enabled = false; s.perGameProfiles = false; s.autoDetectTarget = false;
        s.targetProcessName = "MissingFixture.exe"; s.refreshIntervalMs = 200;
        s.showUnavailable = true; s.launchRtssAutomatically = false;
        s.metricOrder = {"frame.currentFps", "frame.frameTimeMs", "frame.onePercentLow"};
        frames.applySettings(s, false);
        frames.setCaptureTarget("FirstFixture.exe", 100001);
        frames.acceptFrame({1, 33.333333});
        check(frames.frameDataFresh() && frames.previewItems().front().available,
              "frame metrics initially represent fresh capture data");
        frames.setCaptureTarget("FirstFixture.exe", 100001);
        check(frames.frameDataFresh(), "same capture identity does not reset current metrics");
        frames.setCaptureTarget("SecondFixture.exe", 100002);
        bool emptyAfterBind = true;
        for (const auto& item : frames.previewItems()) emptyAfterBind &= !item.available && item.value == "--";
        check(!frames.frameDataFresh() && emptyAfterBind,
              "new capture identity clears every old frame metric before receiving frames");
        frames.acceptFrame({1, 10});
        check(waitForOverlay([&]{ return !frames.frameDataFresh(); }, 4000),
              "silent capture expires by monotonic receive time while process may still run");
        frames.acceptFrame({2, 0});
        check(!frames.frameDataFresh(), "invalid frames cannot refresh a stale capture");
        bool expired = true;
        for (const auto& item : frames.previewItems()) expired &= !item.available && item.value == "--";
        check(expired, "expired frame readings show unavailable instead of the last numeric FPS");
        frames.acceptFrame({3, 8});
        check(frames.frameDataFresh() && frames.previewItems().last().value == "125.0",
              "recovered stream starts a clean low-FPS window without old samples");
        frames.clearFrames();
        s.metricOrder = {"frame.currentFps", "frame.displayedFps"};
        frames.applySettings(s, false);
        for (int time = 0; time <= 1020; time += 10) {
            if (time % 30 == 0) frames.acceptFrame({double(time / 30), 30.0, double(time)});
            frames.acceptDisplayedFrame({double(time), false});
        }
        const auto dual = frames.previewItems();
        check(dual.size() == 2 && dual[0].value == "34.0" && dual[1].value == "100.0",
              "two frame rates count distinct events on the same one-second boundary");
        s.metricOrder = {"frame.latency"}; frames.applySettings(s, false);
        frames.acceptDisplayedFrame({1030, false, -1.0, 21.5});
        auto latency = frames.previewItems();
        check(latency.size() == 1 && latency[0].label == "Present to Display" && latency[0].value == "21.5",
              "latency fallback keeps the present-to-display measurement label");
        frames.acceptDisplayedFrame({1040, false, 84.0, 22.0});
        latency = frames.previewItems();
        check(latency.size() == 1 && latency[0].label == "PC Latency" && latency[0].value == "84.0",
              "latency overlay prefers an available PC latency sample");
        s.showUnavailable = false; frames.applySettings(s, false);
        frames.clearFrames();
        check(frames.previewItems().isEmpty(), "hidden unavailable policy removes empty frame rows");
        frames.acceptFrame({4, 8}); frames.stop();
        check(!frames.frameDataFresh(), "stopped overlay cannot expose frames as live");
    }

    if (argc >= 2) {
        QProcess game;
        game.start(QString::fromLocal8Bit(argv[1]), {"--seconds", "8"});
        check(game.waitForStarted(3000), "FrameTestGame starts for attachment test");
        GameWindowLocator locator;
        GameWindowInfo found;
        check(waitForOverlay([&] {
            found = locator.findBestMatch("FrameTestGame.exe"); return found.nativeHandle != 0;
        }), "game window is found automatically by process name");
        check(found.clientGeometry.width() >= 700 && found.clientGeometry.height() >= 400,
              "locator reports the game client area");
        const auto withoutRtss=GameDetectionService::detect("FrameTestGame.exe",false,{found},{});
        check(withoutRtss.processId==found.processId && !withoutRtss.rtssTracked
              && withoutRtss.window.nativeHandle,
              "configured game recognition works with an empty RTSS application list");

        QWidget host; host.resize(900,650); host.show();
        OverlayController controller(&host, temporary.filePath("controller.json"));
        if (argc >= 3) controller.sensorSource()->setProgramPath(QString::fromLocal8Bit(argv[2]));
        OverlaySettings settings = controller.settings();
        settings.enabled = true; settings.targetProcessName = "FrameTestGame.exe";
        settings.autoDetectTarget = false;
        settings.outputMode = OverlayOutputMode::ExternalWindow;
        settings.onlyWhenTargetForeground = false;
        settings.metricOrder = {"frame.currentFps", "frame.frameTimeMs", "frame.onePercentLow"};
        controller.applySettings(settings);
        for (int index = 0; index < 80; ++index) controller.acceptFrame({double(index), 16.7});
        controller.refreshNow();
        check(waitForOverlay([&] { return controller.overlayWidget()->isVisible(); }),
              "controller attaches a populated overlay to the game");
        check(controller.outputStatusText().contains("自绘悬浮窗"),"explicit desktop output has independent status from frame capture");
        controller.setSettingsPreviewActive(true);
        check(!controller.overlayWidget()->isVisible() && controller.outputStatusText().contains("全屏设置预览"),
              "fullscreen settings suppression has an explicit display reason");
        controller.setSettingsPreviewActive(false);
        auto noMetrics=controller.settings(); noMetrics.metricOrder.clear();
        controller.applySettings(noMetrics,false);
        check(!controller.overlayWidget()->isVisible() && controller.outputStatusText().contains("没有可显示指标"),
              "empty metrics do not silently publish a blank overlay");
        controller.applySettings(settings,false);
        const QRect gameRect = controller.detection().window.clientGeometry;
        const QRect overlayRect = controller.overlayWidget()->geometry();
        check(gameRect.intersects(overlayRect), "attached overlay stays inside the game client region");
        check(controller.overlayWidget()->grab().save("overlay-attached.png"),
              "attached overlay visual evidence saved");
        controller.setPreviewEnabled(true);
        controller.setEditMode(true);
        bool dragStable = true;
        for (int anchor=0;anchor<9;++anchor) {
            auto s=controller.settings();s.anchor=static_cast<OverlayAnchor>(anchor);
            s.offset={120,120};s.perGameProfiles=false;controller.applySettings(s,false);
            auto* w=controller.overlayWidget();const QPoint start=w->pos();
            const QPoint global=start+QPoint(12,12);
            QMouseEvent press(QEvent::MouseButtonPress,QPointF(12,12),QPointF(global),Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
            QApplication::sendEvent(w,&press);
            QMouseEvent move(QEvent::MouseMove,QPointF(12,12),QPointF(global+QPoint(-30,-20)),Qt::NoButton,Qt::LeftButton,Qt::NoModifier);
            QApplication::sendEvent(w,&move);
            controller.refreshNow();controller.refreshNow();
            dragStable &= w->isDragging() && w->pos()==start+QPoint(-30,-20);
            QMouseEvent release(QEvent::MouseButtonRelease,QPointF(12,12),QPointF(global+QPoint(-30,-20)),Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
            QApplication::sendEvent(w,&release);
            dragStable &= !w->isDragging() && w->pos()==start+QPoint(-30,-20);
        }
        check(dragStable,"nine anchors preserve mouse position across controller refresh and release");
        controller.stop();
        check(controller.outputStatusText().contains("已停止"),"stop updates display status without stale success text");
        {
            const auto profilePath=temporary.filePath("freshness.json");
            OverlayController freshController(&host,profilePath);
            freshController.sensorSource()->setProgramPath(QCoreApplication::applicationFilePath());
            auto freshSettings=freshController.settings();
            freshSettings.enabled=true;freshSettings.perGameProfiles=false;
            freshSettings.onlyWhenTargetForeground=false;
            freshSettings.autoDetectTarget=false;freshSettings.targetProcessName="FrameTestGame.exe";
            freshSettings.outputMode=OverlayOutputMode::ExternalWindow;
            freshSettings.launchRtssAutomatically=false;freshSettings.refreshIntervalMs=200;
            freshSettings.toggleOverlayShortcut.clear();freshSettings.toggleEditShortcut.clear();
            freshController.applySettings(freshSettings,false);
            int observedInterval=0;
            QObject::connect(freshController.sensorSource(),&HardwareSensorSource::snapshotReady,&app,
                [&](const HardwareSensorSnapshot& snapshot) {
                    if(!snapshot.sensors.isEmpty()) observedInterval=int(snapshot.sensors.front().value);
                });
            freshController.start();
            check(waitForOverlay([&]{return observedInterval==200 && freshController.hardwareDataFresh();}),
                "hardware snapshot initially fresh at configured interval");
            check(waitForOverlay([&]{return !freshController.hardwareDataFresh();},4000)
                &&freshController.sensorSource()->isRunning(),"silent running helper becomes stale");
            auto profile=freshSettings;profile.refreshIntervalMs=600;profile.perGameProfiles=true;
            profile.outputMode=OverlayOutputMode::Rtss;profile.onlyWhenTargetForeground=true;
            check(OverlaySettingsStore(profilePath).saveForProcess("FrameTestGame.exe",profile),"save per-game sampling profile");
            freshSettings.perGameProfiles=true;freshController.applySettings(freshSettings,false);
            freshController.refreshNow();
            check(freshController.settings().outputMode==OverlayOutputMode::ExternalWindow
                  && !freshController.settings().onlyWhenTargetForeground,
                "game profile cannot override the current output channel or foreground choice");
            freshController.applySettings(freshController.settings(),true);
            const auto savedGlobal=OverlaySettingsStore(profilePath).load();
            check(savedGlobal.outputMode==OverlayOutputMode::ExternalWindow
                  && !savedGlobal.onlyWhenTargetForeground
                  && savedGlobal.targetProcessName==QStringLiteral("FrameTestGame.exe"),
                "explicit channel and foreground choices persist in global settings");
            check(waitForOverlay([&]{return observedInterval==600 && freshController.hardwareDataFresh();}),
                "per-game profile restarts helper with actual new sampling interval");
            freshController.stop();
            check(!freshController.hardwareDataFresh(),"stopped helper cannot expose old data as live");
            freshSettings.enabled=false;freshSettings.perGameProfiles=false;
            freshController.applySettings(freshSettings,false);
            freshController.setPreviewEnabled(false);
            freshController.start();
            check(waitForOverlay([&]{return !freshController.sensorSource()->isRunning();}),
                "disabled overlay does not keep the hardware helper running");
            freshController.setBenchmarkRecording(true);
            check(waitForOverlay([&]{return freshController.hardwareDataFresh();})
                  && !freshController.overlayWidget()->isVisible(),
                "benchmark samples hardware even when overlay display is disabled");
            freshController.setBenchmarkRecording(false);
            check(waitForOverlay([&]{return !freshController.sensorSource()->isRunning();}),
                "ending benchmark releases hardware helper when overlay is disabled");
            freshController.stop();
        }
        game.terminate(); if (!game.waitForFinished(2000)) game.kill();
    } else check(false, "FrameTestGame path supplied");
    return failures ? 1 : 0;
}
