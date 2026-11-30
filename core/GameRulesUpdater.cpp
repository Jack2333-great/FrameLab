#include "GameRulesUpdater.h"
#include "GameConfigurationRules.h"
#include "BoundedNetworkReply.h"
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>

GameRulesUpdater::GameRulesUpdater(const QString& path,QObject* parent):QObject(parent),catalogPath(path)
{
    schedule.setInterval(6*60*60*1000);
    connect(&schedule,&QTimer::timeout,this,&GameRulesUpdater::checkNow);
}
QUrl GameRulesUpdater::rulesUrl(const QUrl& service)
{
    const auto host=service.host().toLower();
    const bool local=service.scheme()=="http" && (host=="127.0.0.1" || host=="localhost" || host=="::1");
    if(!service.isValid() || host.isEmpty() || !service.userInfo().isEmpty()
       || (service.scheme()!="https" && !local))return {};
    auto result=service;result.setPath("/api/v1/game-config/rules");result.setQuery(QString());result.setFragment(QString());return result;
}
void GameRulesUpdater::startForService(const QUrl& service)
{
    endpoint=rulesUrl(service);etag.clear();
    if(endpoint.isEmpty()){schedule.stop();return;}
    schedule.start();QTimer::singleShot(5000,this,&GameRulesUpdater::checkNow);
}
void GameRulesUpdater::checkNow()
{
    if(active || endpoint.isEmpty())return;
    QNetworkRequest request(endpoint);
    request.setTransferTimeout(8000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    request.setRawHeader("Accept","application/json");
    // 本地文件消失或损坏时重新取全量，不能被旧 ETag 永久卡在304。
    QFile current(catalogPath);QJsonObject parsed;QString error;
    if(current.open(QIODevice::ReadOnly) && GameConfigurationRules::validateCatalog(current.read(1024*1024+1),parsed,error)
        && parsed["revision"].toInt()>=GameConfigurationRules::builtinCatalog()["revision"].toInt() && !etag.isEmpty())
        request.setRawHeader("If-None-Match",etag.toUtf8());
    current.close();
    active=network.get(request);auto* reply=active.data();BoundedNetworkReply::guard(reply,1024*1024);
    connect(reply,&QNetworkReply::finished,this,[this,reply] {
        active.clear();const int status=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        bool installed=false;QString diagnostic;
        if(status==304 && reply->error()==QNetworkReply::NoError)diagnostic="规则已是最新";
        else if(status==200 && reply->error()==QNetworkReply::NoError && !reply->property("responseTooLarge").toBool()) {
            const auto bytes=reply->readAll();QJsonObject update;
            if(GameConfigurationRules::validateCatalog(bytes,update,diagnostic)) {
                const auto next=update["revision"].toInt();
                if(next>GameConfigurationRules::revision(catalogPath))installed=GameConfigurationRules::installCatalog(bytes,diagnostic,catalogPath);
                else diagnostic="保留当前规则版本";
                // 失败不记 ETag，后续仍可取得并重新验证全量规则。
                if(installed || next==GameConfigurationRules::revision(catalogPath))etag=QString::fromUtf8(reply->rawHeader("ETag"));
            }
        } else diagnostic="规则服务暂不可用，保留本地规则";
        reply->deleteLater();emit checked(installed,diagnostic);
    });
}
