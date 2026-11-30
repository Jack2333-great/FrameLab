#pragma once
#include <QObject>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QTimer>
#include <QUrl>
class QNetworkReply;

// 无玩家操作入口的声明式规则更新；服务不可达时继续使用已经验证的本地规则。
class GameRulesUpdater : public QObject
{
    Q_OBJECT
public:
    explicit GameRulesUpdater(const QString& catalogPath,QObject* parent=nullptr);
    void startForService(const QUrl& submissionEndpoint);
    void checkNow();
    static QUrl rulesUrl(const QUrl& submissionEndpoint);
signals:
    void checked(bool installed,const QString& diagnostic);
private:
    QString catalogPath,etag;
    QUrl endpoint;
    QNetworkAccessManager network;
    QTimer schedule;
    QPointer<QNetworkReply> active;
};
