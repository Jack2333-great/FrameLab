#pragma once
#include <QJsonObject>
#include "GameConfigurationDetector.h"

struct GameConfigurationContext
{
    QString executable, localAppData, homeDirectory, roamingDirectory, steamDirectory;
    quint32 activeSteamUser = 0;
};

// 规则只描述读取路径、解析格式和字段白名单，不含脚本、命令或下载地址。
class GameConfigurationRules
{
public:
    static QString defaultCatalogPath();
    static QJsonObject builtinCatalog();
    static QString catalogSummary(const QString& path = defaultCatalogPath());
    static bool validateCatalog(const QByteArray& bytes, QJsonObject& catalog, QString& error);
    static bool importCatalog(const QString& source, QString& error,
                              const QString& destination = defaultCatalogPath());
    static int revision(const QString& path = defaultCatalogPath());
    static bool installCatalog(const QByteArray& bytes, QString& error,
                               const QString& destination = defaultCatalogPath());
    static DetectedGameConfiguration detect(const GameConfigurationContext& context,
                                            const QString& catalogPath = defaultCatalogPath());
    // 保留旧纯解析入口的行为，固定使用内置规则，不受用户更新和文件系统影响。
    static DetectedGameConfiguration parseBuiltin(const QString& id, const QByteArray& bytes);
};
