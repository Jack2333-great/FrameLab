#pragma once

#include <QByteArray>
#include <QString>
#include <QVector>
#include <optional>

/* RTSS 当前跟踪的一项 3D 应用。graphicsApi 来自 RTSS 的渲染 API 标志。 */
struct RtssApplicationInfo
{
    quint32 processId = 0;
    QString executableName;
    QString graphicsApi;
    bool foreground = false;
    quint32 frameTimeMicroseconds = 0;
    // 官方 SDK 的采样区间与帧数；用于实时监测，不代表完整逐帧序列。
    quint32 sampleStartMs = 0;
    quint32 sampleEndMs = 0;
    quint32 sampleFrames = 0;
    // 游戏端消费的OSD版本，仅用于诊断；写入成功不等于肉眼可见。
    quint32 osdFrame = 0;
    bool osdFrameAvailable = false;
};

struct RtssOsdProfileState
{
    bool available = false;
    bool enabled = false;
    quint32 detectionLevel = 0;
    qint32 positionX = 0;
    qint32 positionY = 0;
    quint32 zoom = 0;
    bool visibilityAvailable = false;
    bool visible = false;
};

enum class RtssFrameLimitMode : quint32
{
    Async = 0,
    FrontEdgeSync = 1,
    BackEdgeSync = 2,
    NvidiaReflex = 3
};

struct RtssFrameLimit
{
    quint32 numerator = 0;
    quint32 denominator = 1;
    bool available = false;
    bool applicationProfile = false;
    std::optional<quint32> syncMode;
};

struct RtssFrameLimitProfile
{
    QString processName;
    RtssFrameLimit limit;
};

// 只读状态转成可操作提示；不依赖是否已收到帧，便于隔离回归测试。
inline QString rtssOutputBlocker(const RtssOsdProfileState& profile, bool running)
{
    if (!running) return QStringLiteral("显示状态：RTSS 未运行，请按需启动兼容组件或切换自绘悬浮窗");
    if (profile.visibilityAvailable && !profile.visible)
        return QStringLiteral("显示状态：RTSS 总显示开关关闭，请点击下方按钮打开；帧数采集另需正常权限");
    if (profile.available && !profile.enabled)
        return QStringLiteral("显示状态：RTSS 的目标游戏 OSD 支持关闭，请在 RTSS 中开启");
    if (profile.available && profile.detectionLevel == 0)
        return QStringLiteral("显示状态：RTSS 的目标游戏检测关闭，请在 RTSS 中检查；本程序不会自动修改");
    return {};
}

/*
 * RtssSharedMemoryClient
 *
 * 按 RTSS SDK 的 V2 共享内存协议发布 OSD 文本和读取 3D 应用列表。
 * 图形 API Hook 由 RTSS 自己完成；本类不会打开或修改游戏进程。
 */
class RtssSharedMemoryClient
{
public:
    explicit RtssSharedMemoryClient(const QString& mappingName = QStringLiteral("RTSSSharedMemoryV2"),
                                    const QString& ownerId = QStringLiteral("FrameLab"));

    QString installationDirectory() const;
    static bool isTrustedInstallationDirectory(const QString& path);
    QString executablePath() const;
    QString installedVersion() const;
    bool isInstalled() const;
    bool isRunning() const;
    bool launch(QString* error = nullptr) const;
    bool configureGlobalCompatibility(QString* error = nullptr) const;
    // 官方配置接口只读加载，不保存、不通知游戏重载，也不改检测/反作弊配置。
    RtssOsdProfileState osdProfile(const QString& processName, QString* error = nullptr) const;
    QVector<RtssFrameLimitProfile> frameLimitProfiles() const;
    RtssFrameLimit frameLimit(const QString& processName, QString* error = nullptr) const;
    bool setFrameLimit(const QString& processName, quint32 numerator, quint32 denominator,
                       QString* error = nullptr, std::optional<RtssFrameLimitMode> mode = std::nullopt) const;
    bool removeFrameLimit(const QString& processName, QString* error = nullptr) const;
    // 仅由用户显式操作启用总显示位；保留限帧/录制等其余RTSS标志。
    bool enableOsdVisibility(QString* error = nullptr) const;
    bool publish(const QString& text, QString* error = nullptr, bool* temporarilyBusy = nullptr) const;
    bool clear(QString* error = nullptr) const;
    QVector<RtssApplicationInfo> applications(QString* error = nullptr) const;

private:
    QString mappingName;
    QByteArray ownerId;
};
