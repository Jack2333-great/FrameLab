#pragma once
#include <QMap>
#include <QStringList>

// 配置文件快照不是游戏内存：只返回有明确键值证据的字段，缺失不猜测。
struct DetectedGameConfiguration
{
    QMap<QString, QString> fields;
    QStringList files;
    QStringList notes;
    // 只含图形设置白名单，可展示并随测试冻结；不包含账户和原文件正文。
    QMap<QString, QString> details;
    // 规则和配置分别观察；规则路径不会作为游戏来源文件导出。
    QStringList watchPaths;
    QString ruleId, ruleVersion, ruleOrigin;
};

class GameConfigurationDetector
{
public:
    // 只读目标游戏相关固定路径，不递归扫描用户目录；可在后台线程调用。
    static DetectedGameConfiguration detect(const QString& executable, const QString& localAppData,
                                            const QString& homeDirectory, const QString& roamingDirectory = QString(),
                                            const QString& steamDirectory = QString(), quint32 activeSteamUser = 0,
                                            const QString& rulesFile = QString());
    // 纯解析入口用于固定样本测试；UE 的自定义数字枚举不会擅自映射。
    static DetectedGameConfiguration parseUnreal(const QByteArray& text);
    static DetectedGameConfiguration parseApex(const QByteArray& text);
    static DetectedGameConfiguration parseCs2(const QByteArray& text);
    static DetectedGameConfiguration parseSlayTheSpire2(const QByteArray& text);
    static QString processExecutable(quint32 pid);
};
