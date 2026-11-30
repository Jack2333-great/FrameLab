#include "OverlayController.h"
#include "core/FrameValidation.h"

#include <QApplication>
#include <QFileInfo>
#include <QThread>
#include <QWidget>
#include <QRegularExpression>
#include <cmath>

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#endif

namespace {
int defaultPrecision(const QString& type)
{
    if (type == "Temperature" || type == "Load" || type == "Clock" || type == "Fan") return 0;
    if (type == "Voltage" || type == "Factor") return 2;
    return 1;
}

QString hardwareCategory(const HardwareSensorValue& sensor)
{
    if (sensor.hardwareType == "Cpu") return "CPU · " + sensor.hardwareName;
    if (sensor.hardwareType.startsWith("Gpu")) return "GPU · " + sensor.hardwareName;
    if (sensor.hardwareType == "Memory") return "内存";
    if (sensor.hardwareType == "Motherboard") return "主板";
    if (sensor.hardwareType == "Storage") return "存储 · " + sensor.hardwareName;
    if (sensor.hardwareType == "Network") return "网络 · " + sensor.hardwareName;
    return sensor.hardwareName;
}

bool isOverlaySensor(const HardwareSensorValue& sensor)
{
    if (sensor.sensorType == "Fan") return false;
    if (sensor.sensorType != "Temperature" || !sensor.hardwareType.startsWith("Gpu")) return true;
    return sensor.name.compare("GPU Hot Spot", Qt::CaseInsensitive) != 0
        && sensor.name.compare("GPU Hotspot", Qt::CaseInsensitive) != 0
        && sensor.name.compare("GPU Junction", Qt::CaseInsensitive) != 0;
}

quint64 fileTimeValue(const FILETIME& value)
{
    return (static_cast<quint64>(value.dwHighDateTime) << 32) | value.dwLowDateTime;
}
}

OverlayController::OverlayController(QWidget* previewHost,
                                     const QString& settingsFile,
                                     QObject* parent)
    : QObject(parent)
    , previewHost(previewHost)
    , settingsStore(settingsFile)
{
#ifdef FRAME_LAB_RESIDENT_MONITORING_TEST_GUARD
    // 测试实例不得清掉正在运行的正式应用OSD，也不向真实游戏发布测试读数。
    rtssClient = RtssSharedMemoryClient(QString("FrameLabIsolatedController-%1")
        .arg(QCoreApplication::applicationPid()), QStringLiteral("FrameLabTest"));
#endif
    qRegisterMetaType<GameWindowInfo>();
    qRegisterMetaType<GameDetectionResult>();
    QStringList warnings;
    currentSettings = settingsStore.load(&warnings);
    for (const QString& warning : warnings) emit statusChanged(warning, true);
    overlayWindow.setOverlaySettings(currentSettings);
    refreshTimer.setInterval(qBound(100, currentSettings.refreshIntervalMs / 2, 1000));
    connect(&refreshTimer, &QTimer::timeout, this, &OverlayController::refreshNow);
    connect(&hardwareSource, &HardwareSensorSource::snapshotReady,
            this, &OverlayController::acceptHardwareSnapshot);
    connect(&hardwareSource, &HardwareSensorSource::statusChanged,
            this, &OverlayController::statusChanged);
    connect(&overlayWindow, &PerformanceOverlayWindow::dragDeltaRequested, this,
            [this](const QPoint& delta) {
        const int anchor = static_cast<int>(currentSettings.anchor);
        const bool right = anchor == 2 || anchor == 5 || anchor == 8;
        const bool bottom = anchor >= 6;
        currentSettings.offset += QPoint(right ? -delta.x() : delta.x(),
                                         bottom ? -delta.y() : delta.y());
        applySettings(currentSettings);
    });
    connect(&hotkeyManager, &GlobalHotkeyManager::toggleOverlayRequested, this, [this] {
        displayHidden = !displayHidden;
        refreshNow();
        publishCompatibilityStatus(!displayHidden
            ? QStringLiteral("已通过全局快捷键显示悬浮监控。")
            : QStringLiteral("已通过全局快捷键隐藏悬浮监控。"));
    });
    connect(&hotkeyManager, &GlobalHotkeyManager::toggleEditModeRequested, this, [this] {
        setEditMode(!editing);
        publishCompatibilityStatus(editing
            ? QStringLiteral("已进入悬浮窗位置编辑模式。")
            : QStringLiteral("已退出悬浮窗位置编辑模式。"));
    });
}

OverlayController::~OverlayController() { stop(); }

void OverlayController::start()
{
    lifecycleActive = true;
    rtssOutputHealth.reset();
    rtssFrameTelemetry.reset();
    rtssOutputClock.start();
    configureHotkeys();
    if (currentSettings.enabled && currentSettings.launchRtssAutomatically
        && currentSettings.outputMode != OverlayOutputMode::ExternalWindow) launchRtss();
    syncHardwareSource();
    refreshTimer.start();
    refreshNow();
}

void OverlayController::stop()
{
    lifecycleActive = false;
    refreshTimer.stop();
    hardwareSource.stop();
    hotkeyManager.stop();
    configuredToggleShortcut.clear();
    configuredEditShortcut.clear();
    rtssClient.clear();
    rtssOutputActive = false;
    rtssOutputHealth.reset();
    rtssFrameTelemetry.reset();
    overlayWindow.hide();
    hasFrame = false;
    latestFrameAge.invalidate();
    lastDisplayTimeMs = -1.0;
    originalRate.clear();
    displayedRate.clear();
    displayedFrameAge.invalidate();
    pcLatencyAge.invalidate();
    presentLatencyAge.invalidate();
    frameBuffer.clear();
    frameMetricsDirty = true;
    publishOutputStatus(QStringLiteral("显示状态：已停止"));
}

void OverlayController::acceptFrame(const FrameData& frame)
{
    if (!FrameValidation::usableTime(frame.frameTimeMs) || !std::isfinite(frame.frameIndex)) return;
    // 中断后恢复不能把上次的Low/平均值混入本次实时窗口；完整测试仍由Recorder独立保留。
    if (!frameDataFresh()) {
        frameBuffer.clear();
        originalRate.clear();
    }
    latestFrame = frame; hasFrame = true;
    latestFrameAge.restart();
    frameBuffer.addFrame(frame);
    originalRate.accept(frame.presentTimeMs);
    frameMetricsDirty = true;
}

void OverlayController::acceptDisplayedFrame(const DisplayedFrame& frame)
{
    if (!std::isfinite(frame.timeMs) || frame.timeMs <= lastDisplayTimeMs) return;
    const double delta = frame.timeMs - lastDisplayTimeMs;
    if (lastDisplayTimeMs >= 0 && FrameValidation::usableTime(delta) && delta <= DisplayFrameLimits::GapMs) {
        displayedFrameAge.restart();
    } else displayedFrameAge.invalidate();
    displayedRate.accept(frame.timeMs);
    lastDisplayTimeMs = frame.timeMs;
    if (DisplayFrameLimits::usableLatency(frame.pcLatencyMs)) {
        pcLatencyMs = frame.pcLatencyMs;
        pcLatencyAge.restart();
    }
    if (DisplayFrameLimits::usableLatency(frame.presentLatencyMs)) {
        presentLatencyMs = frame.presentLatencyMs;
        presentLatencyAge.restart();
    }
}

void OverlayController::clearFrames()
{
    frameBuffer.clear();
    frameMetricsDirty = true;
    latestFrame = {};
    hasFrame = false;
    latestFrameAge.invalidate();
    lastDisplayTimeMs = -1.0;
    originalRate.clear();
    displayedRate.clear();
    displayedFrameAge.invalidate();
    pcLatencyAge.invalidate();
    presentLatencyAge.invalidate();
    refreshNow();
}

bool OverlayController::frameDataFresh() const
{
    return hasFrame && latestFrameAge.isValid()
        && latestFrameAge.elapsed() <= qMax(3000, currentSettings.refreshIntervalMs * 3);
}

bool OverlayController::hardwareDataFresh() const
{
    return lifecycleActive && hardwareSource.isRunning() && hardwareSnapshotAge.isValid()
        && hardwareSnapshotAge.elapsed() <= qMax(3000, currentSettings.refreshIntervalMs * 3);
}

void OverlayController::applySettings(const OverlaySettings& settings, bool persist)
{
    const int oldInterval = currentSettings.refreshIntervalMs;
    if(settings.enabled && !currentSettings.enabled) profileInspectionAge.invalidate();
    currentSettings = settings;
    if (!currentSettings.enabled) {
        previewEnabled = false; editing = false;
        overlayWindow.setEditMode(false);
    }
    currentSettings.refreshIntervalMs = qBound(200, currentSettings.refreshIntervalMs, 5000);
    overlayWindow.setOverlaySettings(currentSettings);
    if (oldInterval != currentSettings.refreshIntervalMs) {
        refreshTimer.setInterval(qBound(100, currentSettings.refreshIntervalMs / 2, 1000));
        hardwareSource.stop();
        hardwareSnapshotAge.invalidate();
    }
    syncHardwareSource();
    if (lifecycleActive) configureHotkeys();
    if (persist) {
        QString error;
        bool saved = true;
        if (currentSettings.perGameProfiles && !activeProfileProcess.isEmpty()) {
            saved = settingsStore.saveForProcess(activeProfileProcess, currentSettings, &error);
            // 自动识别和快捷键属于应用全局行为，切换游戏时不能随上一款游戏丢失。
            OverlaySettings global = settingsStore.load();
            global.enabled = currentSettings.enabled;
            global.autoDetectTarget = currentSettings.autoDetectTarget;
            global.targetProcessName = currentSettings.targetProcessName;
            global.perGameProfiles = currentSettings.perGameProfiles;
            global.launchRtssAutomatically = currentSettings.launchRtssAutomatically;
            global.outputMode = currentSettings.outputMode;
            global.onlyWhenTargetForeground = currentSettings.onlyWhenTargetForeground;
            global.toggleOverlayShortcut = currentSettings.toggleOverlayShortcut;
            global.toggleEditShortcut = currentSettings.toggleEditShortcut;
            if (saved) saved = settingsStore.save(global, &error);
        } else saved = settingsStore.save(currentSettings, &error);
        if (!saved) emit statusChanged("无法保存悬浮窗设置：" + error, true);
    }
    emit settingsChanged(currentSettings);
    refreshNow();
}

QString OverlayController::rtssStatusText() const
{
    if (!rtssClient.isInstalled()) return QStringLiteral("RTSS 未安装");
    const QString version = rtssClient.installedVersion();
    return rtssClient.isRunning()
        ? QStringLiteral("RTSS %1 已运行，共享内存通道可用").arg(version)
        : QStringLiteral("RTSS %1 已安装，尚未运行").arg(version);
}

bool OverlayController::launchRtss()
{
    rtssLaunchAttempted = true;
#ifdef FRAME_LAB_RESIDENT_MONITORING_TEST_GUARD
    // 常规回归的默认开关也不能启动真实 RTSS；独立实机探针走自己的显式入口。
    publishCompatibilityStatus(QStringLiteral("测试实例已隔离，不启动真实 RTSS。"));
    return false;
#endif
    QString error;
    if (!rtssClient.launch(&error)) {
        publishCompatibilityStatus(error, true);
        return false;
    }
    // 总显示由监测通道自动确保开启；不修改检测等级、游戏信任或限帧。
    // RTSS 创建共享内存需要短暂初始化时间，刷新定时器会继续完成状态探测。
    publishCompatibilityStatus(QStringLiteral("RTSS 已启动；监测通道会自动开启总显示，等待游戏连接。"));
    return true;
}

bool OverlayController::restoreRtssDisplay()
{
    QString error;
    if (!rtssClient.enableOsdVisibility(&error)) {
        publishOutputStatus(error, true, true);
        return false;
    }
    profileInspectionAge.invalidate();
    refreshNow();
    return true;
}

void OverlayController::removeActiveProfile()
{
    if (activeProfileProcess.isEmpty()) return;
    QString error;
    if (!settingsStore.removeProfile(activeProfileProcess, &error)) {
        publishCompatibilityStatus(QStringLiteral("无法删除游戏独立配置：%1").arg(error), true);
        return;
    }
    const QString removed = activeProfileProcess;
    activeProfileProcess.clear();
    applySettings(settingsStore.load(), false);
    publishCompatibilityStatus(QStringLiteral("已删除 %1 的独立配置，恢复全局设置。").arg(removed));
}

void OverlayController::setTargetProcessName(const QString& processName)
{
    const QString cleaned = QFileInfo(processName.trimmed()).fileName();
    if (currentSettings.targetProcessName.compare(cleaned, Qt::CaseInsensitive) == 0) return;
    currentSettings.targetProcessName = cleaned;
    sampledProcessId = 0; previousProcessTime = 0; processMetricsAvailable = false;
    applySettings(currentSettings);
}

void OverlayController::setCaptureTarget(const QString& processName, quint32 processId)
{
    if (captureTargetName == processName && captureTargetPid == processId) return;
    captureTargetName = processName; captureTargetPid = processId;
    detectionAge.invalidate();
    // 新身份绑定前清空旧指标，硬件读数仍可独立显示；不把上一款游戏的帧率贴到新目标上。
    clearFrames();
}

void OverlayController::applyPreset(int index)
{
    if(index<0 || index>2) return;
    auto next=currentSettings;
    next.metricOrder={"frame.currentFps","frame.displayedFps","frame.latency","frame.frameTimeMs","frame.onePercentLow"};
    if(index==2) for(const auto& metric:builtInOverlayMetrics()) if(!next.metricOrder.contains(metric.id)) next.metricOrder.append(metric.id);
    // 用户明确选择预设后，不再由自动默认逻辑悄悄补回已取消的指标。
    next.hardwareDefaultsApplied=true;
    next.showUnavailable=false;
    if(index>0) for(const auto& sensor:hardwareSnapshot.sensors) {
        if(!sensor.available || !isOverlaySensor(sensor)) continue;
        const bool common=sensor.name=="CPU Total" || sensor.name=="CPU Package" || sensor.name=="CPU Temperature (Intel IPF)" || sensor.name=="GPU Core"
            || sensor.name=="GPU Memory Used" || sensor.name=="Memory";
        if(index==2 || common) next.metricOrder.append(sensor.id);
    }
    applySettings(next);
}

void OverlayController::setPreviewEnabled(bool enabled)
{
    previewEnabled = enabled;
    syncHardwareSource();
    refreshNow();
}

void OverlayController::setEditMode(bool enabled)
{
    editing = enabled;
    overlayWindow.setEditMode(enabled);
    refreshNow();
}

void OverlayController::setConfigurationVisible(bool visible)
{
    configurationVisible = visible;
    syncHardwareSource();
}

void OverlayController::syncHardwareSource()
{
    // 总开关关闭后，只有显式录制或预览才继续采样；隐藏的配置页不会唤醒硬件枚举。
    const bool needed = lifecycleActive
        && (currentSettings.enabled || previewEnabled || benchmarkRecording);
    if (needed) hardwareSource.start(currentSettings.refreshIntervalMs);
    else hardwareSource.stop();
}

void OverlayController::setBenchmarkRecording(bool recording)
{
    benchmarkRecording=recording;
    syncHardwareSource();
}

QVector<OverlayMetricDescriptor> OverlayController::metricCatalog() const
{
    QVector<OverlayMetricDescriptor> result = builtInOverlayMetrics();
    result.reserve(result.size() + hardwareSnapshot.sensors.size());
    for (const HardwareSensorValue& sensor : hardwareSnapshot.sensors) {
        if (!isOverlaySensor(sensor)) continue;
        const QString group = sensor.hardwareType == "Cpu" ? "CPU"
            : sensor.hardwareType.startsWith("Gpu") ? "GPU"
            : sensor.hardwareType == "Memory" ? "内存"
            : sensor.hardwareType == "Motherboard" ? "主板"
            : sensor.hardwareType == "Storage" ? "存储"
            : sensor.hardwareType == "Network" ? "网络" : "其他";
        const QString type = sensor.sensorType;
        const QString section = type == "Load" ? "负载" : type == "Temperature" ? "温度"
            : type == "Clock" ? "频率" : type == "Power" || type == "Voltage" ? "功耗与电压"
            : type == "Fan" || type == "Control" ? "散热与风扇"
            : type == "Data" || type == "SmallData" ? "容量与使用量"
            : type == "Throughput" ? "传输速率" : "其他指标";
        const bool core = group == "CPU" && QRegularExpression(
            QStringLiteral("(?:Core|Thread)\\s*#?\\d+"), QRegularExpression::CaseInsensitiveOption).match(sensor.name).hasMatch();
        result.append({sensor.id, sensor.name, hardwareCategory(sensor), sensor.unit, sensor.available,
            group, section, sensor.hardwareName, core});
    }
    return result;
}

void OverlayController::acceptHardwareSnapshot(const HardwareSensorSnapshot& snapshot)
{
    QStringList catalogSignature;
    catalogSignature.reserve(snapshot.sensors.size());
    for (const auto& sensor : snapshot.sensors) {
        catalogSignature.append(QString("%1\x1f%2\x1f%3\x1f%4\x1f%5")
            .arg(sensor.id, sensor.name, sensor.hardwareName, sensor.unit)
            .arg(sensor.available));
    }
    const bool catalogChanged = catalogSignature != lastSensorCatalogSignature;
    hardwareSnapshot = snapshot;
    hardwareSnapshotAge.start();
    applyHardwareDefaults();
    if (catalogChanged) {
        lastSensorCatalogSignature = catalogSignature;
        emit metricCatalogChanged(metricCatalog());
    }
    refreshNow();
}

void OverlayController::applyHardwareDefaults()
{
    if (currentSettings.hardwareDefaultsApplied || hardwareSnapshot.sensors.isEmpty()) return;
    auto addFirst = [this](const QString& hardwarePrefix, const QString& type, const QString& name, bool requireValue = false) {
        for (const auto& sensor : hardwareSnapshot.sensors) {
            if (sensor.hardwareType.startsWith(hardwarePrefix, Qt::CaseInsensitive)
                && sensor.sensorType.compare(type, Qt::CaseInsensitive) == 0
                && sensor.name.compare(name, Qt::CaseInsensitive) == 0
                && (!requireValue || sensor.available)) {
                if (!currentSettings.metricOrder.contains(sensor.id)) currentSettings.metricOrder.append(sensor.id);
                return true;
            }
        }
        return false;
    };
    addFirst("Cpu", "Load", "CPU Total");
    if (!addFirst("Cpu", "Temperature", "CPU Package", true)
        && !addFirst("Cpu", "Temperature", "CPU Temperature (Intel IPF)", true))
        addFirst("Cpu", "Temperature", "CPU Package");
    addFirst("Cpu", "Power", "CPU Package");
    addFirst("GpuNvidia", "Load", "GPU Core");
    addFirst("GpuNvidia", "Temperature", "GPU Core");
    addFirst("GpuNvidia", "Clock", "GPU Core");
    addFirst("GpuNvidia", "Clock", "GPU Memory");
    addFirst("GpuNvidia", "SmallData", "GPU Memory Used");
    addFirst("Memory", "Load", "Memory");
    currentSettings.hardwareDefaultsApplied = true;
    applySettings(currentSettings);
}

QVector<OverlayDisplayItem> OverlayController::buildDisplayItems() const
{
    QVector<OverlayDisplayItem> items;
    if(!recordingStatus.isEmpty()) {
        OverlayDisplayItem status;status.id="recording.status";status.label="REC";status.value=recordingStatus;
        status.color=QColor("#ef748c");status.available=true;items.append(status);
    }
    if(frameMetricsDirty){
        cachedFrameResult=analyzer.analyze(frameBuffer.frames());
        frameMetricsDirty=false;
    }
    const BenchmarkResult& frameResult = cachedFrameResult;
    QHash<QString, HardwareSensorValue> sensors;
    for (const auto& sensor : hardwareSnapshot.sensors) sensors.insert(sensor.id, sensor);
    QHash<QString, OverlayMetricDescriptor> descriptors;
    for (const auto& descriptor : metricCatalog()) descriptors.insert(descriptor.id, descriptor);

    const bool pcLatencyFresh = pcLatencyAge.isValid() && pcLatencyAge.elapsed() <= DisplayFrameLimits::GapMs;
    auto frameValue = [&](const QString& id, double& value, bool& available) {
        const auto endMs = std::max(latestFrame.presentTimeMs, lastDisplayTimeMs);
        if (id == "frame.latency") {
            available = pcLatencyFresh || (presentLatencyAge.isValid() && presentLatencyAge.elapsed() <= DisplayFrameLimits::GapMs);
            value = pcLatencyFresh ? pcLatencyMs : presentLatencyMs;
            return;
        }
        if (id == "frame.displayedFps") {
            const auto rate = displayedRate.fps(endMs);
            available = rate && displayedFrameAge.isValid() && displayedFrameAge.elapsed() <= DisplayFrameLimits::GapMs;
            if (available) value = *rate;
            return;
        }
        available = frameDataFresh();
        if (!available && lifecycleActive && currentSettings.enabled
            && currentSettings.outputMode != OverlayOutputMode::ExternalWindow
            && rtssFrameTelemetry.fresh(rtssOutputClock.elapsed())) {
            if (id == "frame.currentFps") { value = rtssFrameTelemetry.fps(); available = true; return; }
            if (id == "frame.frameTimeMs") { value = rtssFrameTelemetry.frameTimeMs(); available = true; return; }
        }
        if (id == "frame.currentFps") {
            const auto rate = originalRate.fps(endMs);
            if (rate) value = *rate;
            else if (hasFrame && latestFrame.presentTimeMs < 0.0) value = 1000.0 / latestFrame.frameTimeMs;
            else available = false;
        }
        else if (id == "frame.averageFps") value = frameResult.averageFps;
        else if (id == "frame.frameTimeMs") value = latestFrame.frameTimeMs;
        else if (id == "frame.averageFrameTimeMs") value = frameResult.averageFrameTimeMs;
        else if (id == "frame.onePercentLow") value = frameResult.onePercentLowFps;
        else if (id == "frame.zeroPointOnePercentLow") value = frameResult.zeroPointOnePercentLowFps;
        else if (id == "frame.p95FrameTimeMs") value = frameResult.p95FrameTimeMs;
        else if (id == "frame.p99FrameTimeMs") value = frameResult.p99FrameTimeMs;
        else available = false;
    };

    for (const QString& id : currentSettings.metricOrder) {
        OverlayMetricDescriptor descriptor = descriptors.value(id, {id, id, "", "", false});
        double value = 0.0; bool available = false; QString type;
        if (id.startsWith("frame.")) frameValue(id, value, available);
        else if (id == "process.cpuLoad") {
            value = processCpuLoad; available = processMetricsAvailable; type = "Load";
        } else if (id == "process.memoryWorkingSet") {
            value = processMemoryGb; available = processMetricsAvailable; type = "Data";
        } else if (sensors.contains(id)) {
            const auto sensor = sensors.value(id);
            if (!isOverlaySensor(sensor)) continue;
            value = sensor.value;
            available = sensor.available && hardwareDataFresh();
            type = sensor.sensorType;
        }
        if (!available && !currentSettings.showUnavailable) continue;
        const int precision = currentSettings.precisions.value(id,
            id.startsWith("frame.") ? 1 : defaultPrecision(type));
        OverlayDisplayItem item;
        item.id = id;
        item.label = currentSettings.aliases.value(id, descriptor.defaultLabel);
        if (id == "frame.latency" && available && !pcLatencyFresh) item.label = QStringLiteral("Present to Display");
        if (!frameDataFresh() && available && (id == "frame.currentFps" || id == "frame.frameTimeMs")) {
            // 明示数据源，区间 FPS 不冒充 PresentMon 的逐帧测试数据。
            item.label = id == "frame.currentFps" ? QStringLiteral("FPS (RTSS)") : QStringLiteral("Frametime (RTSS)");
        }
        item.value = available ? QString::number(value, 'f', precision) : QStringLiteral("--");
        item.unit = descriptor.unit;
        item.available = available;
        item.color = currentSettings.colors.value(id, currentSettings.textColor);
        items.append(item);
    }
    return items;
}

QString OverlayController::buildRtssText(const QVector<OverlayDisplayItem>& items) const
{
    QStringList cells;
    cells.reserve(items.size());
    for (const auto& item : items) {
        const QString unit = item.unit.isEmpty() ? QString{} : QStringLiteral(" ") + item.unit;
        auto safeText = [](QString text) {
            return text.replace('<', QStringLiteral("‹")).replace('>', QStringLiteral("›"));
        };
        const QString labelColor = currentSettings.accentColor.name(QColor::HexRgb).mid(1).toUpper();
        const QString valueColor = item.color.name(QColor::HexRgb).mid(1).toUpper();
        cells.append(QStringLiteral("<C=%1>%2<C>  <C=%3>%4%5<C>")
            .arg(labelColor, safeText(item.label), valueColor, safeText(item.value), safeText(unit)));
    }
    const QString positionTag = QStringLiteral("<P%1>").arg(static_cast<int>(currentSettings.anchor));
    if (currentSettings.layout == OverlayLayoutMode::Horizontal)
        return positionTag + cells.join(QStringLiteral("    |    "));
    if (currentSettings.layout == OverlayLayoutMode::Grid) {
        QStringList rows;
        const int columns = qMax(1, currentSettings.gridColumns);
        for (int index = 0; index < cells.size(); index += columns)
            rows.append(cells.mid(index, columns).join(QStringLiteral("    |    ")));
        return positionTag + rows.join('\n');
    }
    return positionTag + cells.join('\n');
}

void OverlayController::refreshNow()
{
    // 鼠标按住期间冻结目标、尺寸和输出通道；否则定时器会用旧偏移把窗口移回去。
    if (overlayWindow.isDragging()) return;
    if (settingsPreviewActive) {
        overlayWindow.hide();
        if (rtssOutputActive) rtssClient.clear();
        rtssOutputActive = false;
        rtssOutputHealth.reset();
        publishOutputStatus(QStringLiteral("显示状态：正在全屏设置预览，游戏内显示暂时暂停"));
        return;
    }
    if (currentSettings.enabled && currentSettings.launchRtssAutomatically && !rtssLaunchAttempted
        && currentSettings.outputMode != OverlayOutputMode::ExternalWindow) launchRtss();
    // 多个刷新入口在同一时刻合并枚举，目标跟随仍最多每100ms更新一次。
    if(!detectionAge.isValid() || detectionAge.elapsed()>=100
        || detectedTargetName!=currentSettings.targetProcessName
        || detectedAutomatically!=currentSettings.autoDetectTarget){
        const QVector<GameWindowInfo> windows = windowLocator.visibleWindows();
        const auto previousDetection = currentDetection;
        currentDetection = GameDetectionService::detect(currentSettings.targetProcessName,
            currentSettings.autoDetectTarget, windows, rtssClient.applications());
        // 窗口切到后台后继续跟踪活着的游戏；前台出现新游戏时才重新选择。
        if (previousDetection.processId && GameWindowLocator::processRunning(previousDetection.processId)
            && !GameDetectionService::isExcludedProcess(previousDetection.processName)
            && (currentSettings.autoDetectTarget || previousDetection.processName.compare(
                currentSettings.targetProcessName, Qt::CaseInsensitive) == 0)
            && !currentDetection.window.foreground) {
            currentDetection = previousDetection;
            // 窗口消失时不能复用旧客户区；元数据可保留，但外部窗必须等新的窗口证据。
            currentDetection.window = {};
            for (const auto& window : windows) if (window.processId == previousDetection.processId) {
                currentDetection.window = window; break;
            }
        }
        if (!currentDetection.processId && !currentSettings.autoDetectTarget
            && !GameDetectionService::isExcludedProcess(currentSettings.targetProcessName)) {
            currentDetection.processId = GameWindowLocator::processIdForName(currentSettings.targetProcessName);
            currentDetection.processName = currentSettings.targetProcessName;
        }
        monitoringCandidate = currentDetection;
        if (captureTargetPid && GameWindowLocator::processRunning(captureTargetPid)) {
            currentDetection = GameDetectionService::detect(captureTargetName, false, windows, rtssClient.applications());
            // 切出全屏时可能没有可用窗口，仍保留进程用于采样，不强行显示外部窗。
            if (currentDetection.processId != captureTargetPid) {
                currentDetection = {};
                currentDetection.processId = captureTargetPid;
                currentDetection.processName = captureTargetName;
            }
        }
        detectedTargetName=currentSettings.targetProcessName;
        detectedAutomatically=currentSettings.autoDetectTarget;
        detectionAge.restart();
    }
    if (currentSettings.perGameProfiles && !currentDetection.processName.isEmpty())
        activateProfile(currentDetection.processName);
    GameWindowInfo target = currentDetection.window;
    if (!target.processId && currentDetection.processId) target.processId = currentDetection.processId;
    if (target.processName.isEmpty()) target.processName = currentDetection.processName;
    if (lifecycleActive && currentSettings.enabled && !previewEnabled)
        rtssFrameTelemetry.observe(target.processId, rtssClient.applications(), rtssOutputClock.elapsed());
    const bool targetFound = target.processId != 0 && !target.minimized;
    if (targetFound) sampleProcessMetrics(target.processId);
    else processMetricsAvailable = false;
    emit targetWindowChanged(target);
    emit gameDetectionChanged(currentDetection);

    QRect hostGeometry;
    bool mayShow = currentSettings.enabled && !displayHidden && targetFound
        && (!currentSettings.onlyWhenTargetForeground || target.foreground || editing);
    if (previewEnabled && previewWindow) {
        hostGeometry = previewWindow->frameGeometry();
        mayShow = previewWindow->isVisible();
    } else if (previewEnabled && previewHost) {
        QWidget* top = previewHost->window();
        hostGeometry = top->frameGeometry();
        mayShow = true;
    } else if (targetFound) hostGeometry = target.clientGeometry;

    const bool useRtss = shouldUseRtssOverlay(currentSettings.outputMode,
        target.nativeHandle && !hostGeometry.isEmpty(), currentDetection.rtssTracked, previewEnabled);
    // 通道诊断先于前台/指标门禁：没有帧数据也必须能看到总开关关闭及恢复入口。
    // 这里只读检查，不在选择通道时自动修改RTSS或启动游戏挂钩。
    if (currentSettings.enabled && useRtss) {
        if (inspectedProfile != target.processName || !profileInspectionAge.isValid()
            || profileInspectionAge.elapsed() >= 5000) {
            inspectedOsdProfile = rtssClient.osdProfile(target.processName);
#ifndef FRAME_LAB_RESIDENT_MONITORING_TEST_GUARD
            if(inspectedOsdProfile.visibilityAvailable && !inspectedOsdProfile.visible) {
                QString visibilityError;
                if(rtssClient.enableOsdVisibility(&visibilityError)) inspectedOsdProfile=rtssClient.osdProfile(target.processName);
                else publishCompatibilityStatus(visibilityError,true);
            }
#endif
            inspectedProfile = target.processName; profileInspectionAge.restart();
        }
        const QString blocker = rtssOutputBlocker(inspectedOsdProfile, rtssClient.isRunning());
        if (!blocker.isEmpty()) {
            if (rtssOutputActive) rtssClient.clear();
            rtssOutputActive = false; overlayWindow.hide();
            rtssOutputHealth.reset();
            publishOutputStatus(blocker, true,
                inspectedOsdProfile.visibilityAvailable && !inspectedOsdProfile.visible);
            return;
        }
    }
    if (!mayShow) {
        if (rtssOutputActive) rtssClient.clear();
        rtssOutputActive = false;
        rtssOutputHealth.reset();
        overlayWindow.hide();
        publishOutputStatus(!currentSettings.enabled ? QStringLiteral("显示状态：游戏监测已关闭")
            : displayHidden ? QStringLiteral("显示状态：已被快捷键隐藏，再按 %1 恢复").arg(currentSettings.toggleOverlayShortcut)
            : !targetFound ? QStringLiteral("显示状态：等待游戏窗口，或游戏已最小化")
            : QStringLiteral("显示状态：游戏不在前台，切回游戏后显示"));
        return;
    }
    const QVector<OverlayDisplayItem> items = buildDisplayItems();
    if (items.isEmpty()) {
        if (rtssOutputActive) rtssClient.clear();
        rtssOutputActive = false; overlayWindow.hide();
        rtssOutputHealth.reset();
        publishOutputStatus(QStringLiteral("显示状态：没有可显示指标；若采集提示权限不足，请以管理员身份重新启动 Frame Lab；否则检查已选指标"), true);
        return;
    }
    if (useRtss) {
        QString error;
        bool busy = false;
        if (!rtssOutputClock.isValid()) rtssOutputClock.start();
        rtssOutputHealth.observe(target.processId, rtssClient.applications(), rtssOutputClock.elapsed());
        if (rtssClient.publish(buildRtssText(items), &error, &busy)) {
            rtssOutputActive = true;
            overlayWindow.hide();
            const QString sourceHint = !frameDataFresh() && rtssFrameTelemetry.fresh(rtssOutputClock.elapsed())
                ? QStringLiteral(" · 实时帧率来自 RTSS；完整性能测试仍需 PresentMon") : QString{};
            publishOutputStatus(rtssOutputHealth.statusText(target.processName) + sourceHint, rtssOutputHealth.isError());
            publishCompatibilityStatus(QStringLiteral("RTSS OSD · %1 · %2")
                .arg(target.processName, currentDetection.graphicsApi.isEmpty()
                    ? QStringLiteral("图形 API 识别中") : currentDetection.graphicsApi));
            return;
        }
        // 渲染器短暂持锁不是通道故障；保留上一帧，下次刷新重试，不能切外部窗闪动。
        if (busy && rtssOutputActive) {
            publishOutputStatus(rtssOutputHealth.statusText(target.processName), rtssOutputHealth.isError());
            return;
        }
        rtssOutputActive = false;
        rtssOutputHealth.reset();
        overlayWindow.hide();
        publishCompatibilityStatus(QStringLiteral("RTSS 输出失败：%1").arg(error), true);
        publishOutputStatus(QStringLiteral("显示状态：RTSS 输出失败：%1").arg(error), true);
        return;
    } else if (rtssOutputActive) {
        rtssClient.clear();
        rtssOutputActive = false;
        rtssOutputHealth.reset();
    }
    if (hostGeometry.isEmpty()) {
        overlayWindow.hide();
        publishOutputStatus(QStringLiteral("显示状态：目标没有可用客户区，无法显示外部悬浮窗"), true);
        return;
    }
    overlayWindow.setDisplayItems(items);
    overlayWindow.setOverlaySettings(currentSettings);
    updateOverlayGeometry(hostGeometry);
    if (!overlayWindow.isVisible()) overlayWindow.show();
    overlayWindow.raise();
    publishOutputStatus(QStringLiteral("显示状态：自绘悬浮窗 · %1（桌面兼容选项；不保证独占全屏可见）").arg(target.processName));
}

void OverlayController::updateOverlayGeometry(const QRect& hostGeometry)
{
    if (overlayWindow.isDragging()) return;
    const QSize size = overlayWindow.contentSize();
    overlayWindow.resize(size);
    QPoint position = anchorPosition(hostGeometry, size, currentSettings.anchor, currentSettings.offset);
    // 多显示器和不同 DPI 下都把可见区域限制在目标客户区内，避免拖到屏幕外无法找回。
    position.setX(qBound(hostGeometry.left(), position.x(),
                         qMax(hostGeometry.left(), hostGeometry.right() - size.width() + 1)));
    position.setY(qBound(hostGeometry.top(), position.y(),
                         qMax(hostGeometry.top(), hostGeometry.bottom() - size.height() + 1)));
    overlayWindow.move(position);
}

void OverlayController::configureHotkeys()
{
    if(hotkeysSuspended)return;
    if (configuredToggleShortcut == currentSettings.toggleOverlayShortcut
        && configuredEditShortcut == currentSettings.toggleEditShortcut) return;
    QString error;
    if (!hotkeyManager.configure(currentSettings.toggleOverlayShortcut,
                                 currentSettings.toggleEditShortcut, &error)) {
        configuredToggleShortcut.clear(); configuredEditShortcut.clear();
        publishCompatibilityStatus(QStringLiteral("全局快捷键不可用：%1").arg(error), true);
        return;
    }
    configuredToggleShortcut = currentSettings.toggleOverlayShortcut;
    configuredEditShortcut = currentSettings.toggleEditShortcut;
}

void OverlayController::suspendHotkeys(bool suspended)
{
    hotkeysSuspended=suspended;
    if(suspended){hotkeyManager.stop();configuredToggleShortcut.clear();configuredEditShortcut.clear();}
    else if(lifecycleActive)configureHotkeys();
}

void OverlayController::activateProfile(const QString& processName)
{
    const QString normalized = QFileInfo(processName).fileName();
    if (normalized.isEmpty() || activeProfileProcess.compare(normalized, Qt::CaseInsensitive) == 0) return;
    OverlaySettings profile = settingsStore.loadForProcess(normalized);
    profile.enabled = currentSettings.enabled; // 总开关不随独立显示配置切换。
    const bool globalAutoDetect = currentSettings.autoDetectTarget;
    const bool globalPerGameProfiles = currentSettings.perGameProfiles;
    const bool globalLaunchRtss = currentSettings.launchRtssAutomatically;
    const auto globalOutputMode = currentSettings.outputMode;
    const bool globalForegroundOnly = currentSettings.onlyWhenTargetForeground;
    const QString globalToggleShortcut = currentSettings.toggleOverlayShortcut;
    const QString globalEditShortcut = currentSettings.toggleEditShortcut;
    profile.targetProcessName = normalized;
    profile.autoDetectTarget = globalAutoDetect;
    profile.perGameProfiles = globalPerGameProfiles;
    profile.launchRtssAutomatically = globalLaunchRtss;
    // 输出通道和前台门禁是用户当前选择，游戏样式档案不得悄悄覆盖。
    profile.outputMode = globalOutputMode;
    profile.onlyWhenTargetForeground = globalForegroundOnly;
    profile.toggleOverlayShortcut = globalToggleShortcut;
    profile.toggleEditShortcut = globalEditShortcut;
    activeProfileProcess = normalized;
    const int oldInterval = currentSettings.refreshIntervalMs;
    currentSettings = profile;
    overlayWindow.setOverlaySettings(currentSettings);
    if (oldInterval != currentSettings.refreshIntervalMs) {
        refreshTimer.setInterval(qBound(100, currentSettings.refreshIntervalMs / 2, 1000));
        // 游戏独立配置也要同步修改辅助进程采样间隔。
        hardwareSource.stop();
        hardwareSnapshotAge.invalidate();
        syncHardwareSource();
    }
    configureHotkeys();
    emit settingsChanged(currentSettings);
    publishCompatibilityStatus(QStringLiteral("已应用 %1 的独立悬浮配置。").arg(normalized));
}

void OverlayController::publishCompatibilityStatus(const QString& status, bool error)
{
    const QString key = QString::number(error) + status;
    if (lastCompatibilityStatus == key) return;
    lastCompatibilityStatus = key;
    emit compatibilityStatusChanged(status, error);
}

void OverlayController::publishOutputStatus(const QString& status, bool error, bool canRestoreRtss)
{
    const QString key = QString::number(error) + QString::number(canRestoreRtss) + status;
    if (lastOutputStatusKey == key) return;
    lastOutputStatusKey = key; lastOutputStatus = status;
    emit outputStatusChanged(status, error, canRestoreRtss);
}

QPoint OverlayController::anchorPosition(const QRect& host, const QSize& overlay,
                                         OverlayAnchor anchor, const QPoint& offset)
{
    const int value = static_cast<int>(anchor);
    int x = host.left(); int y = host.top();
    if (value % 3 == 1) x = host.center().x() - overlay.width() / 2 + offset.x();
    else if (value % 3 == 2) x = host.right() - overlay.width() + 1 - qAbs(offset.x());
    else x += qAbs(offset.x());
    if (value / 3 == 1) y = host.center().y() - overlay.height() / 2 + offset.y();
    else if (value / 3 == 2) y = host.bottom() - overlay.height() + 1 - qAbs(offset.y());
    else y += qAbs(offset.y());
    return {x, y};
}

void OverlayController::sampleProcessMetrics(quint32 processId)
{
#ifdef Q_OS_WIN
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, processId);
    if (!process) { processMetricsAvailable = false; return; }
    PROCESS_MEMORY_COUNTERS_EX memory{};
    memory.cb = sizeof(memory);
    const bool memoryOk = GetProcessMemoryInfo(process,
        reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory));
    FILETIME creation{}, exit{}, kernel{}, user{};
    const bool timeOk = GetProcessTimes(process, &creation, &exit, &kernel, &user);
    CloseHandle(process);
    if (!memoryOk || !timeOk) { processMetricsAvailable = false; return; }
    processMemoryGb = static_cast<double>(memory.WorkingSetSize) / (1024.0 * 1024.0 * 1024.0);
    const quint64 total = fileTimeValue(kernel) + fileTimeValue(user);
    if (sampledProcessId != processId || !processSampleClock.isValid()) {
        sampledProcessId = processId; previousProcessTime = total; processSampleClock.restart();
        processCpuLoad = 0.0;
    } else {
        const qint64 elapsedMs = processSampleClock.restart();
        SYSTEM_INFO info{}; GetSystemInfo(&info);
        if (elapsedMs > 0 && total >= previousProcessTime && info.dwNumberOfProcessors > 0) {
            const double usedMs = static_cast<double>(total - previousProcessTime) / 10000.0;
            processCpuLoad = qBound(0.0, usedMs / elapsedMs / info.dwNumberOfProcessors * 100.0, 100.0);
        }
        previousProcessTime = total;
    }
    processMetricsAvailable = true;
#else
    Q_UNUSED(processId)
    processMetricsAvailable = false;
#endif
}
