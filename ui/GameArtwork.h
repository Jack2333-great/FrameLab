#pragma once

#include <QObject>
#include <QHash>
#include <QSet>
#include <QStringList>
#include <functional>

class QNetworkAccessManager;
class QNetworkReply;

// Steam 清单与精确别名确定游戏身份，只读取通过尺寸验证的竖版封面。
// 返回本机封面后异步补齐高清图，不阻塞首页，不修改 Steam 缓存或测试记录。
class GameArtwork : public QObject
{
public:
    explicit GameArtwork(QObject* parent = nullptr, const QString& cacheDirectory = {},
                         const QString& steamDirectory = {}, QNetworkAccessManager* network = nullptr);
    ~GameArtwork() override;
    QString request(const QString& gameName);
    std::function<void(const QString& gameName, const QString& path)> artworkReady;
    static bool validCover(const QString& path, int minimumWidth = 300);

private:
    void readManifests();
    void pump();
    void download(const QString& appId, int variant);
    void complete(const QString& appId, const QString& path);
    QString cachePath(const QString& appId) const;

    QString steamRoot;
    QString cacheRoot;
    QNetworkAccessManager* manager;
    QHash<QString, QString> appIds;
    QHash<QString, QString> resolved;
    QHash<QString, QSet<QString>> waiting;
    QHash<QString, qint64> attempted;
    QStringList queue;
    QSet<QNetworkReply*> replies;
    int active = 0;
};
