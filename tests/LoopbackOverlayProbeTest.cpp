#include "LoopbackOverlayProbe.h"
#include <QCoreApplication>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QEventLoop>
#include <iostream>

// 只测试本机HTTP边界，不启动采集、不产生模拟帧、不访问游戏或互联网。
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    LoopbackOverlayProbe server;
    if (!server.start([] { return QByteArray("{\"fresh\":false,\"frames\":0,\"items\":[]}"); })) return 1;
    QNetworkAccessManager manager;
    auto check = [&](const QString& path, int expected, bool post = false) {
        QNetworkRequest request{QUrl(path)};
        QNetworkReply* reply = post ? manager.post(request, QByteArray()) : manager.get(request);
        QEventLoop wait;
        QTimer timeout; timeout.setSingleShot(true);
        QObject::connect(reply, &QNetworkReply::finished, &wait, &QEventLoop::quit);
        QObject::connect(&timeout, &QTimer::timeout, reply, &QNetworkReply::abort);
        timeout.start(3000); wait.exec();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        bool good = status == expected;
        if (expected == 200) good = good && reply->rawHeader("Cache-Control") == "no-store"
            && reply->rawHeader("Content-Security-Policy").contains("connect-src 'self'");
        if (path.endsWith("/metrics") && expected == 200)
            good = good && body.contains("\"fresh\":false") && !body.contains("FPS");
        reply->deleteLater();
        return good;
    };
    const QString url = server.url();
    const bool good = check(url, 200) && check(url + "/metrics", 200)
        && check(url + "/wrong", 404) && check(url + "/metrics", 404, true)
        && server.requests() == 1;
    server.stop();
    // stop后不再接受新请求，避免诊断结束后残留本机服务。
    QNetworkReply* stopped = manager.get(QNetworkRequest{QUrl(url)});
    QEventLoop wait;
    QTimer timeout; timeout.setSingleShot(true);
    QObject::connect(stopped, &QNetworkReply::finished, &wait, &QEventLoop::quit);
    QObject::connect(&timeout, &QTimer::timeout, stopped, &QNetworkReply::abort);
    timeout.start(3000); wait.exec();
    const bool closed = stopped->error() != QNetworkReply::NoError;
    stopped->deleteLater();
    std::cout << "LOOPBACK_BOUNDARY_TEST " << good << " STOP_CLOSED " << closed << std::endl;
    return good && closed ? 0 : 1;
}
