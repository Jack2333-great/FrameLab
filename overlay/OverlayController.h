#pragma once

#include "GameWindowLocator.h"
#include "GameDetectionService.h"
#include "GlobalHotkeyManager.h"
#include "HardwareSensorSource.h"
#include "OverlaySettingsStore.h"
#include "PerformanceOverlayWindow.h"
#include "RtssSharedMemoryClient.h"
#include "RtssOutputHealth.h"
#include "RtssFrameTelemetry.h"
#include "core/BenchmarkAnalyzer.h"
#include "core/FrameData.h"
#include "core/DisplayedFrame.h"
#include "core/RealtimeFrameBuffer.h"
#include "core/RollingFrameRate.h"

#include <QElapsedTimer>
#include <QTimer>
#include <QPointer>
#include <QWindow>

/*
 * OverlayController
 *
 * 汇合帧指标、硬件传感器和目标窗口位置，并以有限刷新率更新悬浮窗。
 * MainWindow 只需要传入 FrameData 和当前目标进程名，不承担传感器细节。
 */
class OverlayController : public QObject
{
    Q_OBJECT
public:
    explicit OverlayController(QWidget* previewHost,
                               const QString& settingsFile = QString(),
                               QObject* parent = nullptr);
    ~OverlayController() override;
    void start();
    void stop();
    void acceptFrame(const FrameData& frame);
    void acceptDisplayedFrame(const DisplayedFrame& frame);
    void clearFrames();
    OverlaySettings settings() const { return currentSettings; }
    void applySettings(const OverlaySettings& settings, bool persist = true);
    void applyPreset(int index);
    void setTargetProcessName(const QString& processName);
    // 同一采集器正在服务测试/监测时，悬浮数据必须绑定到这一个真实进程。
    void setCaptureTarget(const QString& processName, quint32 processId);
    void setPreviewEnabled(bool enabled);
    // Quick 外壳预览以真正可见的窗口定位，不能再使用隐藏控制器的几何。
    void setPreviewWindow(QWindow* window) { previewWindow = window; }
    void setEditMode(bool enabled);
    void setConfigurationVisible(bool visible);
    void setBenchmarkRecording(bool recording);
    void suspendHotkeys(bool suspended);
    void setRecordingStatus(const QString& text) { if(recordingStatus!=text){recordingStatus=text;refreshNow();} }
    QVector<OverlayMetricDescriptor> metricCatalog() const;
    QVector<GameWindowInfo> visibleGameWindows() const { return windowLocator.visibleWindows(); }
    GameDetectionResult detection() const { return currentDetection; }
    // 自动监测选目标和OSD数据绑定分开：新前台游戏可触发重绑定，记录仍锁定原PID。
    GameDetectionResult monitoringDetection() const { return monitoringCandidate; }
    QString activeProfileName() const { return activeProfileProcess; }
    QStringList savedProfileNames() const { return settingsStore.profileProcessNames(); }
    QString rtssStatusText() const;
    bool launchRtss();
    QString outputStatusText() const { return lastOutputStatus; }
    bool restoreRtssDisplay();
    void removeActiveProfile();
    PerformanceOverlayWindow* overlayWidget() { return &overlayWindow; }
    HardwareSensorSource* sensorSource() { return &hardwareSource; }
    // 传感器目录可保留，但过期或已停止的数据不能伪装成实时读数。
    bool hardwareDataFresh() const;
    // 接收时刻而非帧序号判断实时性；静默采集不能永久显示最后一帧。
    bool frameDataFresh() const;
    void refreshNow();
    QVector<OverlayDisplayItem> previewItems() const { return buildDisplayItems(); }
    void setSettingsPreviewActive(bool active) { settingsPreviewActive = active; refreshNow(); }

signals:
    void settingsChanged(const OverlaySettings& settings);
    void metricCatalogChanged(const QVector<OverlayMetricDescriptor>& metrics);
    void statusChanged(const QString& status, bool error);
    void targetWindowChanged(const GameWindowInfo& window);
    void gameDetectionChanged(const GameDetectionResult& detection);
    void compatibilityStatusChanged(const QString& status, bool error);
    void outputStatusChanged(const QString& status, bool error, bool canRestoreRtss);

private:
    QWidget* previewHost = nullptr;
    QPointer<QWindow> previewWindow;
    OverlaySettingsStore settingsStore;
    OverlaySettings currentSettings;
    HardwareSensorSource hardwareSource;
    HardwareSensorSnapshot hardwareSnapshot;
    // 单调时钟记录接收后的时长，不受系统时间调整影响。
    QElapsedTimer hardwareSnapshotAge;
    // 传感器数值会频繁变化，但配置页的目录只在传感器集合或可用性变化时重建。
    QStringList lastSensorCatalogSignature;
    GameWindowLocator windowLocator;
    RtssSharedMemoryClient rtssClient;
    GlobalHotkeyManager hotkeyManager;
    bool hotkeysSuspended=false;
    QString recordingStatus;
    PerformanceOverlayWindow overlayWindow;
    QTimer refreshTimer;
    RealtimeFrameBuffer frameBuffer{5000.0};
    BenchmarkAnalyzer analyzer;
    FrameData latestFrame;
    double lastDisplayTimeMs = -1.0;
    RollingFrameRate originalRate;
    RollingFrameRate displayedRate;
    QElapsedTimer displayedFrameAge;
    QElapsedTimer pcLatencyAge;
    QElapsedTimer presentLatencyAge;
    double pcLatencyMs = -1.0;
    double presentLatencyMs = -1.0;
    bool hasFrame = false;
    QElapsedTimer latestFrameAge;
    // 无新帧时直接复用指标；传感器刷新不应触发重复排序。
    mutable bool frameMetricsDirty = true;
    mutable BenchmarkResult cachedFrameResult;
    QElapsedTimer detectionAge;
    QString detectedTargetName;
    bool detectedAutomatically = false;
    bool lifecycleActive = false;
    bool previewEnabled = false;
    bool displayHidden = false; // 快捷键隐藏显示，不停止采集。
    QString captureTargetName;
    quint32 captureTargetPid = 0;
    bool editing = false;
    bool configurationVisible = false;
    bool benchmarkRecording = false;
    bool settingsPreviewActive = false;
    bool rtssLaunchAttempted = false;
    bool rtssOutputActive = false;
    // active 仅表示发布插槽归本程序持有；游戏端健康度独立观察，不伪装视觉验收。
    RtssOutputHealth rtssOutputHealth;
    RtssFrameTelemetry rtssFrameTelemetry;
    QElapsedTimer rtssOutputClock;
    QString activeProfileProcess;
    QString lastCompatibilityStatus;
    QString lastOutputStatus = QStringLiteral("显示状态：等待游戏");
    QString lastOutputStatusKey;
    QString inspectedProfile;
    QElapsedTimer profileInspectionAge;
    RtssOsdProfileState inspectedOsdProfile;
    QString configuredToggleShortcut;
    QString configuredEditShortcut;
    GameDetectionResult currentDetection;
    GameDetectionResult monitoringCandidate;
    quint32 sampledProcessId = 0;
    quint64 previousProcessTime = 0;
    QElapsedTimer processSampleClock;
    double processCpuLoad = 0.0;
    double processMemoryGb = 0.0;
    bool processMetricsAvailable = false;

    QVector<OverlayDisplayItem> buildDisplayItems() const;
    QString buildRtssText(const QVector<OverlayDisplayItem>& items) const;
    void acceptHardwareSnapshot(const HardwareSensorSnapshot& snapshot);
    void applyHardwareDefaults();
    void syncHardwareSource();
    void updateOverlayGeometry(const QRect& hostGeometry);
    void sampleProcessMetrics(quint32 processId);
    void configureHotkeys();
    void activateProfile(const QString& processName);
    void publishCompatibilityStatus(const QString& status, bool error = false);
    void publishOutputStatus(const QString& status, bool error = false, bool canRestoreRtss = false);
    static QPoint anchorPosition(const QRect& host, const QSize& overlay,
                                 OverlayAnchor anchor, const QPoint& offset);
};

Q_DECLARE_METATYPE(GameWindowInfo)
Q_DECLARE_METATYPE(GameDetectionResult)
