#pragma once

#include <QColor>
#include <QDateTime>
#include <QHash>
#include <QMetaType>
#include <QPoint>
#include <QString>
#include <QStringList>
#include <QVector>

/* 硬件辅助进程报告的一项只读传感器。id 来自硬件路径，可跨刷新保持稳定。 */
struct HardwareSensorValue
{
    QString id;
    QString hardwareId;
    QString hardwareName;
    QString hardwareType;
    QString name;
    QString sensorType;
    QString unit;
    double value = 0.0;
    double minimum = 0.0;
    double maximum = 0.0;
    bool available = false;
};

struct HardwareSensorSnapshot
{
    QDateTime timestampUtc;
    QVector<HardwareSensorValue> sensors;
};

struct OverlayMetricDescriptor
{
    QString id;
    QString defaultLabel;
    QString category;
    QString unit;
    bool available = true;
    QString group; // 设备类型分类，不随显示名称/别名改变。
    QString subcategory; // 负载/温度等来自 sensorType，不依赖用户别名。
    QString device;
    bool perCore = false;
};

struct OverlayDisplayItem
{
    QString id;
    QString label;
    QString value;
    QString unit;
    QColor color;
    bool available = true;
};

enum class OverlayLayoutMode { Vertical = 0, Horizontal, Grid };
/*
 * Auto 与 Rtss 都使用 RTSS 游戏内显示，不因窗口几何或跟踪尚未建立而切回外部窗。
 * ExternalWindow 保留为显式桌面兼容选项；全屏设置预览始终由本程序绘制。
 * ExternalWindow 和 Rtss 分别用于用户明确指定输出通道。
 */
enum class OverlayOutputMode { Auto = 0, ExternalWindow, Rtss };

// 纯策略函数，不检查安装、不启动RTSS，也不修改游戏；预览始终由本程序绘制。
inline bool shouldUseRtssOverlay(OverlayOutputMode mode, bool /*externalHostAvailable*/,
                                 bool /*rtssTracked*/, bool previewActive = false)
{
    if (previewActive || mode == OverlayOutputMode::ExternalWindow) return false;
    return true;
}
enum class OverlayAnchor {
    TopLeft = 0, TopCenter, TopRight,
    MiddleLeft, Center, MiddleRight,
    BottomLeft, BottomCenter, BottomRight
};

/*
 * OverlaySettings
 *
 * 只保存显示偏好，不保存实时硬件值。metricOrder 同时表示启用状态和显示顺序，
 * aliases/colors/precisions 只覆盖用户单独修改过的项目。
 */
struct OverlaySettings
{
    bool enabled = true; // 首次默认常驻，用户关闭后按保存值恢复。
    QString targetProcessName;
    bool autoDetectTarget = true;
    bool perGameProfiles = true;
    OverlayOutputMode outputMode = OverlayOutputMode::Rtss;
    bool launchRtssAutomatically = true; // 常驻监测启动 RTSS，但不改其显示/安全/检测设置。
    QString toggleOverlayShortcut = QStringLiteral("Ctrl+Shift+F10");
    QString toggleEditShortcut = QStringLiteral("Ctrl+Shift+F11");
    bool onlyWhenTargetForeground = true;
    bool showUnavailable = false;
    int refreshIntervalMs = 500;
    OverlayLayoutMode layout = OverlayLayoutMode::Vertical;
    int gridColumns = 3;
    OverlayAnchor anchor = OverlayAnchor::TopLeft;
    QPoint offset{24, 24};
    int scalePercent = 100;
    QString fontFamily = QStringLiteral("Microsoft YaHei UI");
    int fontSize = 14;
    bool bold = true;
    int padding = 12;
    int spacing = 6;
    int cornerRadius = 8;
    int backgroundOpacity = 72;
    QColor backgroundColor{8, 14, 24};
    QColor textColor{235, 242, 250};
    QColor accentColor{92, 224, 195};
    QColor outlineColor{0, 0, 0, 185};
    bool textOutline = true;
    QStringList metricOrder{
        QStringLiteral("frame.currentFps"),
        QStringLiteral("frame.displayedFps"),
        QStringLiteral("frame.latency"),
        QStringLiteral("frame.frameTimeMs"),
        QStringLiteral("frame.onePercentLow")
    };
    QHash<QString, QString> aliases;
    QHash<QString, QColor> colors;
    QHash<QString, int> precisions;
    bool hardwareDefaultsApplied = false;
};

inline QVector<OverlayMetricDescriptor> builtInOverlayMetrics()
{
    return {
        {"frame.currentFps", "Original FPS", "帧数据", "FPS", true},
        {"frame.displayedFps", "Displayed FPS", "帧数据", "FPS", true},
        {"frame.latency", "PC Latency", "帧数据", "ms", true},
        {"frame.averageFps", "平均 FPS", "帧数据", "FPS", true},
        {"frame.frameTimeMs", "帧时间", "帧数据", "ms", true},
        {"frame.averageFrameTimeMs", "平均帧时间", "帧数据", "ms", true},
        {"frame.onePercentLow", "1% Low", "帧数据", "FPS", true},
        {"frame.zeroPointOnePercentLow", "0.1% Low", "帧数据", "FPS", true},
        {"frame.p95FrameTimeMs", "P95 帧时间", "帧数据", "ms", true},
        {"frame.p99FrameTimeMs", "P99 帧时间", "帧数据", "ms", true},
        {"process.cpuLoad", "游戏 CPU", "游戏进程", "%", false},
        {"process.memoryWorkingSet", "游戏内存", "游戏进程", "GB", false}
    };
}

Q_DECLARE_METATYPE(HardwareSensorSnapshot)
