#include "QuickWorkspaceWindow.h"
#include "../mainwindow.h"
#include "ApplicationShell.h"
#include "QuickHomePage.h"
#include "AppIcon.h"
#include "WindowsSwapChainFloor.h"
#include "QuickBusinessBridge.h"
#include "PlayerExperience.h"
#include "DiagnosticLog.h"
#include "SecondaryDialogStyle.h"
#include "TextRendering.h"
#include "AppSettings.h"
#include "RecordingShortcutController.h"
#include <QSystemTrayIcon>
#include <QQmlContext>
#include <QPalette>
#include "overlay/OverlayController.h"
#include "overlay/RtssSharedMemoryClient.h"
#include "overlay/GameWindowLocator.h"
#include "core/GameConfigurationDetector.h"
#include <QApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QQuickItem>
#include <QStackedWidget>
#include <QScreen>
#include <QStatusBar>
#include <QDialog>
#include <QFileDialog>
#include <QFileIconProvider>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>
#include <QMessageBox>
#include <QSGRendererInterface>
#include <QSurfaceFormat>
#include <QLibrary>
#include <QEvent>
#include <QMutexLocker>
#include <QToolTip>
#include <QRegularExpression>
#include <QMenu>
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include "WorkspaceActivation.h"
#endif

QuickWorkspaceWindow::QuickWorkspaceWindow(const QString& historyDirectory)
{
    const QString localData = historyDirectory.isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
        : historyDirectory;
    rtssIconsDirectory = QDir(localData).filePath("rtss-game-icons/v1");
    FrameLab::configureTextRendering();
    setObjectName("quickWorkspaceWindow");
    setTitle(QStringLiteral("Frame Lab · 游戏性能分析"));
    setIcon(FrameLab::appIcon());
    setColor(QColor("#f8eff3"));
    // 让呈现后端与显示器垂直同步，不用 16ms/60Hz 的 GUI 定时器驱动动画。
    QSurfaceFormat format = requestedFormat();
    format.setSwapInterval(1);
    setFormat(format);
    setResizeMode(QQuickView::SizeRootObjectToView);
    setMinimumSize(QSize(1080, 800));
    resize(1280, 840);
    controller = std::make_unique<MainWindow>(nullptr, historyDirectory, false, true);
    controller->workspaceNavigation()->setDataOnlyNavigation(true);
    // 不再创建业务页面子 HWND；旧页面留在隐藏控制器内，所有可见像素由 Quick 绘制。
    bridge = std::make_unique<QuickBusinessBridge>(controller.get());
    bridge->setWorkspaceWindow(this);
    experience = std::make_unique<PlayerExperience>(controller.get());
    if (auto* overlay = controller->findChild<OverlayController*>()) overlay->setPreviewWindow(this);
    settings=std::make_unique<AppSettings>(historyDirectory);
    recordingControls=std::make_unique<RecordingShortcutController>(controller.get(),settings.get(),historyDirectory.isEmpty());
    rootContext()->setContextProperty("workspaceSettings",settings.get());
    trayMenu=std::make_unique<QMenu>();
    trayMenu->addAction(QStringLiteral("打开 Frame Lab"),this,&QuickWorkspaceWindow::restoreFromTray);
    trayMenu->addSeparator();
    trayMenu->addAction(QStringLiteral("退出"),this,&QuickWorkspaceWindow::quitApplication);
    tray=std::make_unique<QSystemTrayIcon>(FrameLab::appIcon());
    tray->setObjectName("frameLabTray");
    tray->setToolTip(QStringLiteral("Frame Lab · 游戏性能监测"));
    tray->setContextMenu(trayMenu.get());
    connect(tray.get(),&QSystemTrayIcon::activated,this,[this](QSystemTrayIcon::ActivationReason reason){
        if(reason==QSystemTrayIcon::Trigger || reason==QSystemTrayIcon::DoubleClick) restoreFromTray();
    });
    connect(settings.get(),&AppSettings::changed,this,[this]{
        tray->setVisible(settings->closeToTray() && QSystemTrayIcon::isSystemTrayAvailable()); updateTheme();
    });
    connect(settings.get(),&AppSettings::message,this,[this](const QString& text){
        if(rootObject()) QMetaObject::invokeMethod(rootObject(),"showToast",Q_ARG(QVariant,text));
    });
    tray->setVisible(settings->closeToTray() && QSystemTrayIcon::isSystemTrayAvailable());
    updateTheme();
    setSource(QUrl(QStringLiteral("qrc:/ui/qml/WorkspaceScene.qml")));
    if (rootObject()) {
        rootObject()->setProperty("windowController", QVariant::fromValue(static_cast<QObject*>(this)));
        rootObject()->setProperty("homeSnapshot", QVariant::fromValue(static_cast<QObject*>(controller->workspaceHome()->snapshot())));
        rootObject()->setProperty("homeActions", QVariant::fromValue(static_cast<QObject*>(controller->workspaceHome())));
        rootObject()->setProperty("businessBridge", QVariant::fromValue(static_cast<QObject*>(bridge.get())));
        rootObject()->setProperty("playerExperience", QVariant::fromValue(static_cast<QObject*>(experience.get())));
    }
    connect(controller->workspaceNavigation(), &ApplicationShell::currentPageChanged,
            this, &QuickWorkspaceWindow::syncPage);
    connect(experience.get(),&PlayerExperience::reportRequested,this,[this]{navigate(5);});
    connect(this, &QWindow::widthChanged, this, &QuickWorkspaceWindow::positionBusinessPage);
    connect(this, &QWindow::heightChanged, this, &QuickWorkspaceWindow::positionBusinessPage);
    connect(controller.get(), &MainWindow::workspaceCloseReady, this, [this] {
        closingAccepted = true;
        close();
    }, Qt::QueuedConnection);
    // 删除常驻底部文字，业务提示仍通过有限时长的 Quick 提示层显示。
    connect(controller->statusBar(), &QStatusBar::messageChanged, this, [this](const QString& text) {
        if (!text.isEmpty() && rootObject()) {
            QMetaObject::invokeMethod(rootObject(), "showToast", Q_ARG(QVariant, text));
        }
    });
    qApp->installEventFilter(this);
    connect(this, &QWindow::screenChanged, this, &QuickWorkspaceWindow::observeScreen);
    observeScreen(screen());
    frameClock.start();
    connect(this, &QQuickWindow::sceneGraphInitialized, this, [this] {
        QMutexLocker lock(&frameMutex);
        actualGraphicsApi = static_cast<int>(rendererInterface()->graphicsApi());
    }, Qt::DirectConnection);
    // 设备重建后重新创建矢量装饰；Qt CurveRenderer 的旧路径缓存不能跨 RHI 设备复用。
    connect(this,&QQuickWindow::sceneGraphInitialized,this,[this]{
        if(rootObject()) QMetaObject::invokeMethod(rootObject(),"recoverGraphics");
    },Qt::QueuedConnection);
    connect(this, &QQuickWindow::beforeRendering, this, [this] {
        // 背景色属于交换链，而不是 QML 清屏色。每帧复核也涵盖设备重建/隐藏恢复。
        // 不延迟布局、不拉伸上一帧，仍由同一 Quick 场景绘制所有主页文字。
#ifdef FRAME_LAB_SWAPCHAIN_FLOOR_TEST_PROBE
        if (qEnvironmentVariableIsSet("FRAME_LAB_TEST_DEFAULT_SWAPCHAIN_FLOOR")) return;
#endif
        QColor currentFloor; { QMutexLocker lock(&frameMutex); currentFloor=floorColor; }
        const auto state = FrameLab::configureSwapChainFloor(this, currentFloor);
        QMutexLocker lock(&frameMutex);
        resizeFloorReady = state.ready;
        resizeFloorArgb = state.argb;
        resizeFloorScaling = state.scaling;
        resizeFloorError = state.error;
        resizeFloorUpdates += state.changed;
    }, Qt::DirectConnection);
    connect(this, &QQuickWindow::frameSwapped, this, [this] {
        QMutexLocker lock(&frameMutex);
        const qint64 now = frameClock.nsecsElapsed();
        const qreal interval = (now - lastFrameNs) / 1000000.0;
        if (lastFrameNs && interval > 0 && interval < 200) {
            frameIntervals.append(interval);
            if (frameIntervals.size() > 1200) frameIntervals.remove(0, 200);
        }
        lastFrameNs = now;
    }, Qt::DirectConnection);
#ifdef Q_OS_WIN
    const HWND hwnd = reinterpret_cast<HWND>(winId());
    ChangeWindowMessageFilterEx(hwnd,FrameLab::workspaceRestoreMessage(QCoreApplication::applicationDirPath()),MSGFLT_ALLOW,nullptr);
    SetWindowLongPtrW(hwnd, GWL_STYLE, GetWindowLongPtrW(hwnd, GWL_STYLE)
        | WS_THICKFRAME | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    using DwmAttribute = HRESULT (WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    static QLibrary dwm(QStringLiteral("dwmapi"));
    if (auto set = reinterpret_cast<DwmAttribute>(dwm.resolve("DwmSetWindowAttribute"))) {
        const DWORD round = 2; // DWMWCP_ROUND：标准圆角，最大化时仍由系统处理边界。
        set(hwnd, 33, &round, sizeof(round));
    }
#endif
    syncPage();
}

QuickWorkspaceWindow::~QuickWorkspaceWindow()
{
    qApp->removeEventFilter(this);
    // 先让渲染线程退出，再释放它访问的采样锁和业务对象。
    hide();
    releaseResources();
    disconnect(this, &QQuickWindow::frameSwapped, this, nullptr);
    disconnect(this, &QQuickWindow::sceneGraphInitialized, this, nullptr);
    disconnect(this, &QQuickWindow::beforeRendering, this, nullptr);
}

int QuickWorkspaceWindow::currentPage() const
{ return static_cast<int>(controller->workspaceNavigation()->currentPage()); }
bool QuickWorkspaceWindow::canGoBack() const { return controller->workspaceNavigation()->canGoBack(); }
bool QuickWorkspaceWindow::canGoForward() const { return controller->workspaceNavigation()->canGoForward(); }
QString QuickWorkspaceWindow::displayName() const { return observedScreen ? observedScreen->name() : QString(); }
// 历史兼容查询：正式页面已经没有 Widgets 宿主。
QWidget* QuickWorkspaceWindow::businessHost() const { return nullptr; }
void QuickWorkspaceWindow::navigate(int page)
{
    if (page >= 0 && page <= static_cast<int>(ApplicationShell::Page::Rtss))
        controller->workspaceNavigation()->setCurrentPage(static_cast<ApplicationShell::Page>(page));
}
namespace {
QString frameLimitText(const RtssFrameLimit& limit)
{
    QString fps = QString::number(double(limit.numerator) / limit.denominator, 'f', 3);
    while (fps.endsWith('0')) fps.chop(1);
    if (fps.endsWith('.')) fps.chop(1);
    return fps;
}

int frameLimitModeIndex(const RtssFrameLimit& limit)
{
    if (!limit.syncMode || *limit.syncMode > static_cast<quint32>(RtssFrameLimitMode::NvidiaReflex)) return -1;
    return static_cast<int>(*limit.syncMode);
}
}

QString QuickWorkspaceWindow::rtssGameIconPath(const QString& processName) const
{
    const auto key = QCryptographicHash::hash(processName.toCaseFolded().toUtf8(), QCryptographicHash::Sha256).toHex();
    return QDir(rtssIconsDirectory).filePath(QString::fromLatin1(key) + ".png");
}

void QuickWorkspaceWindow::cacheRtssGameIcon(const QString& executable) const
{
    const QFileInfo program(executable);
    if (!program.isFile() || program.suffix().compare("exe", Qt::CaseInsensitive) != 0) return;
    const QPixmap icon = QFileIconProvider().icon(program).pixmap(QSize(96, 96));
    if (icon.isNull() || !QDir().mkpath(rtssIconsDirectory)) return;
    QSaveFile file(rtssGameIconPath(program.fileName()));
    if (file.open(QIODevice::WriteOnly) && icon.save(&file, "PNG")) file.commit();
}

QVariantList QuickWorkspaceWindow::rtssFrameLimitProfiles() const
{
    QVariantList rows;
    const auto profiles = RtssSharedMemoryClient().frameLimitProfiles();
    rows.reserve(profiles.size());
    for (const auto& profile : profiles) {
        const QString iconPath = rtssGameIconPath(profile.processName);
        if (!QFileInfo(iconPath).isFile()) {
            const auto pid = GameWindowLocator::processIdForName(profile.processName);
            if (pid) cacheRtssGameIcon(GameConfigurationDetector::processExecutable(pid));
        }
        rows.append(QVariantMap{{"name", profile.processName}, {"fps", frameLimitText(profile.limit)},
                                {"available", profile.limit.available}, {"unlimited", profile.limit.numerator == 0},
                                {"mode", frameLimitModeIndex(profile.limit)},
                                {"iconUrl", QFileInfo(iconPath).isFile() ? QUrl::fromLocalFile(iconPath) : QUrl{}}});
    }
    return rows;
}

QString QuickWorkspaceWindow::chooseRtssGameProgram()
{
    QFileDialog dialog;
    dialog.setWindowTitle(QStringLiteral("选择游戏程序"));
    dialog.setFileMode(QFileDialog::ExistingFile);
    dialog.setNameFilter(QStringLiteral("Windows 游戏程序 (*.exe)"));
    dialog.setWindowModality(Qt::WindowModal);
    dialog.winId();
    dialog.windowHandle()->setTransientParent(this);
    if (dialog.exec() != QDialog::Accepted) return {};
    const QString path = dialog.selectedFiles().value(0);
    cacheRtssGameIcon(path);
    return QFileInfo(path).fileName();
}

QVariantMap QuickWorkspaceWindow::readRtssFrameLimit(const QString& processName) const
{
    const RtssSharedMemoryClient client;
    QString error;
    const auto limit = client.frameLimit(processName, &error);
    return {{"available", limit.available}, {"applicationProfile", limit.applicationProfile},
            {"fps", frameLimitText(limit)}, {"unlimited", limit.numerator == 0},
            {"mode", frameLimitModeIndex(limit)}, {"modeSupported", limit.syncMode.has_value()},
            {"running", client.isRunning()}, {"error", error}};
}

QVariantMap QuickWorkspaceWindow::saveRtssFrameLimit(const QString& processName, const QString& fps, int mode) const
{
    if (mode < -1 || mode > static_cast<int>(RtssFrameLimitMode::NvidiaReflex) || (mode >= 0 && processName.isEmpty()))
        return {{"ok", false}, {"message", QStringLiteral("请选择有效的游戏限帧模式。")}};
    const auto limitMode = mode < 0 ? std::nullopt : std::optional{static_cast<RtssFrameLimitMode>(mode)};
    static const QRegularExpression format(QStringLiteral(R"(^([0-9]+)(?:\.([0-9]{1,3}))?$)"));
    const auto number = format.match(fps.trimmed());
    bool converted = false;
    quint32 denominator = 1;
    const QString fraction = number.captured(2);
    for (qsizetype i = 0; i < fraction.size(); ++i) denominator *= 10;
    quint64 numerator = (number.captured(1) + fraction).toULongLong(&converted);
    const auto divisor = std::gcd(numerator, quint64(denominator));
    numerator /= divisor;
    denominator /= divisor;
    if (!number.hasMatch() || !converted || numerator > (std::numeric_limits<quint32>::max)())
        return {{"ok", false}, {"message", QStringLiteral("请输入有效的帧率。最多保留三位小数，0 表示不限帧。")}};

    QString error;
    const RtssSharedMemoryClient client;
    if (!client.setFrameLimit(processName, quint32(numerator), denominator, &error, limitMode))
        return {{"ok", false}, {"message", error}};
    return {{"ok", true}, {"message", client.isRunning() ? QStringLiteral("帧率上限已保存。")
                                                         : QStringLiteral("帧率上限已保存。启动 RTSS 后生效。")}};
}

QString QuickWorkspaceWindow::startRtssForFrameLimit() const
{
    QString error;
    RtssSharedMemoryClient().launch(&error);
    return error;
}

QVariantMap QuickWorkspaceWindow::removeRtssFrameLimit(const QString& processName) const
{
    QString error;
    const bool ok = RtssSharedMemoryClient().removeFrameLimit(processName, &error);
    return {{"ok", ok}, {"message", error}};
}

void QuickWorkspaceWindow::goBack() { controller->workspaceNavigation()->goBack(); }
void QuickWorkspaceWindow::goForward() { controller->workspaceNavigation()->goForward(); }
void QuickWorkspaceWindow::showHistory() {
    experience->openHistory();navigate(5);
}
void QuickWorkspaceWindow::restoreFromTray()
{
    if(windowState()==Qt::WindowMinimized) showNormal(); else show();
    raise(); requestActivate();
}
void QuickWorkspaceWindow::quitApplication()
{
    quitRequested=true;
    close(); // 沿用业务控制器等待会话保存/采集退出的关闭流程。
}
void QuickWorkspaceWindow::updateTheme()
{
    const auto map=[this](const char* c,bool ink=false){return settings->themeColor(c,ink,settings->darkMode(),settings->accentColor());};
    { QMutexLocker lock(&frameMutex); floorColor=map("#f8eff3"); }
    setColor(map("#f8eff3"));
    QPalette palette=qApp->palette();
    palette.setColor(QPalette::Window,map("#f5f3f9")); palette.setColor(QPalette::Base,map("#ffffff"));
    palette.setColor(QPalette::WindowText,map("#3d2d53",true)); palette.setColor(QPalette::Text,map("#483558",true));
    palette.setColor(QPalette::Button,map("#ffffff")); palette.setColor(QPalette::ButtonText,map("#67448e",true));
    palette.setColor(QPalette::Highlight,map("#916acb")); palette.setColor(QPalette::HighlightedText,Qt::white);
    qApp->setPalette(palette);
    const QString menuStyle=QString("QMenu { background:%1; color:%2; border:1px solid %3; padding:6px; } QMenu::item { padding:9px 20px; } QMenu::item:selected { background:%4; }")
        .arg(map("#ffffff").name(),map("#625274",true).name(),map("#ddd5e9").name(),map("#eee7ff").name());
    if(trayMenu) trayMenu->setStyleSheet(menuStyle);
    for(auto* dialog:controller->findChildren<QDialog*>()) FrameLab::applySecondaryTheme(dialog,settings.get());
    requestUpdate();
}
void QuickWorkspaceWindow::toggleMaximized()
{
#ifdef Q_OS_WIN
    if (IsZoomed(reinterpret_cast<HWND>(winId()))) showNormal(); else showMaximized();
#else
    if (windowState() == Qt::WindowMaximized) showNormal(); else showMaximized();
#endif
}
void QuickWorkspaceWindow::syncPage()
{
    bridge->setActivePage(currentPage());
    emit navigationChanged();
}
void QuickWorkspaceWindow::positionBusinessPage()
{
    // 几何由 WorkspaceScene 的 anchors 同步完成，没有 QWidget 追赶或延迟定时器。
}
void QuickWorkspaceWindow::observeScreen(QScreen* current)
{
    for (const auto& connection : displayConnections) disconnect(connection);
    displayConnections.clear();
    observedScreen = current;
    auto update = [this] {
        const qreal hz = observedScreen ? observedScreen->refreshRate() : 0;
        currentRefreshRate = std::isfinite(hz) && hz > 0 ? hz : 0;
        emit displayChanged();
        requestUpdate();
    };
    if (current) {
        displayConnections << connect(current, &QScreen::refreshRateChanged, this, update);
        displayConnections << connect(current, &QScreen::logicalDotsPerInchChanged, this, update);
        displayConnections << connect(current, &QScreen::physicalDotsPerInchChanged, this, update);
        displayConnections << connect(current, &QScreen::geometryChanged, this, update);
        displayConnections << connect(current, &QScreen::availableGeometryChanged, this, update);
    }
    update();
}
QVariantMap QuickWorkspaceWindow::frameStatistics() const
{
    QMutexLocker lock(&frameMutex);
    QVariantMap result{{"graphicsApi", actualGraphicsApi}, {"samples", frameIntervals.size()},
                       {"screenHz", currentRefreshRate}, {"resizeFloorReady", resizeFloorReady},
                       {"resizeFloorArgb", resizeFloorArgb}, {"resizeFloorScaling", resizeFloorScaling},
                       {"resizeFloorError", resizeFloorError}, {"resizeFloorUpdates", resizeFloorUpdates}};
    result.insert("devicePixelRatio", devicePixelRatio());
    result.insert("logicalDpi", observedScreen ? observedScreen->logicalDotsPerInch() : 0);
    if (!frameIntervals.isEmpty()) {
        auto sorted = frameIntervals;
        std::sort(sorted.begin(), sorted.end());
        result.insert("medianMs", sorted[sorted.size() / 2]);
        result.insert("p95Ms", sorted[qMin(sorted.size() - 1, sorted.size() * 95 / 100)]);
    }
    return result;
}
void QuickWorkspaceWindow::resetFrameStatistics()
{
    QMutexLocker lock(&frameMutex);
    frameIntervals.clear();
    lastFrameNs = 0;
}
void QuickWorkspaceWindow::showDiagnostics()
{
    const auto stats = frameStatistics();
    // 诊断信息与硬件详情使用同一轻量 Quick 详情层，避免顶部帮助仍弹出旧消息框。
    if (rootObject()) {
        QVariantList sections;
        auto add = [&sections](const QString& title, const QString& value) {
            sections.append(QVariantMap{{"title", title}, {"value", value}});
        };
        add("当前显示器", QString("%1 · %2 Hz").arg(displayName()).arg(refreshRate(), 0, 'f', 2));
        add("应用版本与测量口径", "Frame Lab 0.5.1-preview\nPresentMon 2.5.1 · 原始 FPS 来自应用提交间隔，显示 FPS 来自屏幕显示事件。\n仅在采集器能观测到时计入生成帧。");
        add("本地诊断", "只记录白名单启动/退出/呈现数值，256KiB轮换，不自动上传；不记录账号、凭据、进程清单或原始帧。文件在本机应用数据目录 diagnostics/lifecycle.jsonl。");
        FrameLabDiagnostics::event("presentation",stats);
        add("呈现方式", "Qt Quick 场景图 · 跟随当前显示器垂直同步\n静止页面按需绘制，不以固定 60 Hz 定时器驱动动画。");
        add("已提交帧采样", QString("%1 个间隔 · 中位 %2 ms · P95 %3 ms\n采样并不等于屏幕实际显示帧率保证。")
            .arg(stats.value("samples").toInt()).arg(stats.value("medianMs").toDouble(), 0, 'f', 2)
            .arg(stats.value("p95Ms").toDouble(), 0, 'f', 2));
        add("缩放地板", stats.value("resizeFloorReady").toBool() ? "交换链背景已匹配当前主题" : "等待交换链就绪");
        QMetaObject::invokeMethod(rootObject(), "openDiagnostics", Q_ARG(QVariant, QVariant(sections)));
        return;
    }
    auto* dialog = new QMessageBox(QMessageBox::Information, QStringLiteral("显示与呈现"),
        QStringLiteral("当前显示器：%1\n刷新率：%2 Hz\n垂直同步：由 Qt 场景图跟随当前显示器\n渲染后端编号：%3\n已采样帧间隔：%4\n中位间隔：%5 ms\nP95 间隔：%6 ms\n\n静止页面按需绘制；采样不是屏幕实际显示帧率保证。")
            .arg(displayName()).arg(refreshRate(), 0, 'f', 2)
            .arg(stats.value("graphicsApi").toInt()).arg(stats.value("samples").toInt())
            .arg(stats.value("medianMs").toDouble(), 0, 'f', 2).arg(stats.value("p95Ms").toDouble(), 0, 'f', 2),
        QMessageBox::Ok, controller.get());
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->show();
}
bool QuickWorkspaceWindow::event(QEvent* e)
{
    if (e->type() == QEvent::Close && !closingAccepted) {
        e->ignore();
        if (!quitRequested && settings && settings->closeToTray() && QSystemTrayIcon::isSystemTrayAvailable()) {
            hide(); return true; // 不关闭控制器，采集和测试继续运行。
        }
        controller->close();
        return true;
    }
    const bool handled = QQuickView::event(e);
    if (e->type() == QEvent::DevicePixelRatioChange) {
        // Qt 已更新原生窗口DPR后通知详情和场景；不重建页面、不手动缩放旧纹理。
        emit displayChanged(); requestUpdate();
    }
    if (e->type() == QEvent::Close && closingAccepted && e->isAccepted()
        && qApp->quitOnLastWindowClosed()) {
        // 隐藏的 Widgets 控制器有自己的原生句柄，不能让它阻止正式窗口退出。
        QCoreApplication::quit();
    }
    if (e->type() == QEvent::Show) syncPage();
    return handled;
}
bool QuickWorkspaceWindow::eventFilter(QObject* watched, QEvent* e)
{
    // 旧业务对话框以真正可见的 Quick 窗口为 transient owner，避免躲到隐藏窗口后面。
    auto* widget = qobject_cast<QWidget*>(watched);
    if (e->type() == QEvent::Show && widget && widget->isWindow()) {
        QObject* owner = widget->parent();
        while (owner && owner != controller.get()) owner = owner->parent();
        if (owner == controller.get()) {
            if (auto* dialog = qobject_cast<QDialog*>(widget)) { FrameLab::polishSecondaryDialog(dialog); FrameLab::applySecondaryTheme(dialog,settings.get()); }
            widget->winId();
            widget->windowHandle()->setTransientParent(this);
        }
    }
    return QQuickView::eventFilter(watched, e);
}
bool QuickWorkspaceWindow::nativeEvent(const QByteArray& type, void* message, qintptr* result)
{
#ifdef Q_OS_WIN
    auto* msg = static_cast<MSG*>(message);
    if(msg->message == FrameLab::workspaceRestoreMessage(QCoreApplication::applicationDirPath())) {
        restoreFromTray(); *result=0; return true;
    }
    if (msg->message == WM_NCCALCSIZE && msg->wParam) {
        if (IsZoomed(msg->hwnd)) {
            MONITORINFO info{}; info.cbSize = sizeof(info);
            if (GetMonitorInfoW(MonitorFromWindow(msg->hwnd, MONITOR_DEFAULTTONEAREST), &info))
                reinterpret_cast<NCCALCSIZE_PARAMS*>(msg->lParam)->rgrc[0] = info.rcWork;
        }
        *result = WVR_REDRAW;
        return true;
    }
    if (msg->message == WM_NCACTIVATE) {
        *result = DefWindowProcW(msg->hwnd, msg->message, msg->wParam, -1);
        return true;
    }
    if (msg->message == WM_NCHITTEST) {
        RECT rect{}; GetWindowRect(msg->hwnd, &rect);
        const POINT screenPoint{GET_X_LPARAM(msg->lParam), GET_Y_LPARAM(msg->lParam)};
        const int border = qRound(8 * devicePixelRatio());
        if (!IsZoomed(msg->hwnd)) {
            const bool left = screenPoint.x < rect.left + border, right = screenPoint.x >= rect.right - border;
            const bool top = screenPoint.y < rect.top + border, bottom = screenPoint.y >= rect.bottom - border;
            const int edge = top ? (left ? HTTOPLEFT : right ? HTTOPRIGHT : HTTOP)
                : bottom ? (left ? HTBOTTOMLEFT : right ? HTBOTTOMRIGHT : HTBOTTOM)
                : left ? HTLEFT : right ? HTRIGHT : HTCLIENT;
            if (edge != HTCLIENT) { *result = edge; return true; }
        }
        POINT point = screenPoint; ScreenToClient(msg->hwnd, &point);
        const qreal x = point.x / devicePixelRatio(), y = point.y / devicePixelRatio();
        // 左侧侧栏按钮与帮助结束于 x=102，其余标题区域继续支持原生拖动/贴靠。
        if (y >= 0 && y < 44 && x >= 116 && x < width() - 156) {
            *result = HTCAPTION;
            return true;
        }
    }
#endif
    // 不在这里用 GDI 覆盖客户端：地板及文字由同一个 GPU 场景原子提交。
    return QQuickView::nativeEvent(type, message, result);
}
