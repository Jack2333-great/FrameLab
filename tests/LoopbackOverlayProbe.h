#pragma once

#include "overlay/OverlayTypes.h"
#include <QTcpServer>
#include <QTcpSocket>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>
#include <QUuid>
#include <functional>
#include <iostream>

// 仅供实机诊断：把本程序分析的真实读数交给 Steam 官方固定浏览器显示。
// 不监听局域网、不注入游戏、不访问外部网络、不提供文件或命令执行接口。
class LoopbackOverlayProbe final : public QObject
{
public:
    explicit LoopbackOverlayProbe(QObject* parent = nullptr) : QObject(parent)
    {
        connect(&server, &QTcpServer::newConnection, this, [this] {
            while (server.hasPendingConnections()) {
                auto* socket = server.nextPendingConnection();
                if (++connections > 8) {
                    --connections; socket->abort(); socket->deleteLater(); continue;
                }
                socket->setParent(this);
                socket->setReadBufferSize(8193);
                auto* deadline = new QTimer(socket);
                deadline->setSingleShot(true);
                connect(deadline, &QTimer::timeout, socket, &QTcpSocket::abort);
                deadline->start(3000);
                connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
                    --connections; socket->deleteLater();
                });
                connect(socket, &QTcpSocket::readyRead, this, [this, socket, deadline] {
                    QByteArray request = socket->property("request").toByteArray() + socket->readAll();
                    if (request.size() > 8192) { socket->abort(); return; }
                    socket->setProperty("request", request);
                    if (!request.contains("\r\n\r\n") || socket->property("answered").toBool()) return;
                    socket->setProperty("answered", true);
                    deadline->stop();
                    const auto lines = request.split('\n');
                    const auto first = lines.value(0).trimmed().split(' ');
                    bool validHost = false;
                    for (const auto& line : lines) if (line.toLower().startsWith("host:"))
                        validHost = line.mid(5).trimmed() == QByteArray("127.0.0.1:") + QByteArray::number(server.serverPort());
                    QByteArray body, type("text/plain; charset=utf-8"), status("404 Not Found");
                    if (validHost && first.size() == 3 && first[0] == "GET") {
                        if (first[1] == path) {
                            body = page(); type = "text/html; charset=utf-8"; status = "200 OK";
                            std::cout << "LOCAL_PAGE_REQUEST" << std::endl;
                        } else if (first[1] == path + "/metrics") {
                            body = metrics ? metrics() : QByteArray("{}");
                            type = "application/json; charset=utf-8"; status = "200 OK";
                            ++metricRequests;
                        }
                    }
                    const QByteArray headers = "HTTP/1.1 " + status + "\r\nContent-Type: " + type
                        + "\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY"
                          "\r\nContent-Security-Policy: default-src 'none'; style-src 'unsafe-inline'; script-src 'nonce-"
                        + nonce + "'; connect-src 'self'; base-uri 'none'; frame-ancestors 'none'"
                        + "\r\nConnection: close\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n";
                    socket->write(headers + body);
                    socket->disconnectFromHost();
                });
            }
        });
    }

    bool start(std::function<QByteArray()> provider)
    {
        metrics = std::move(provider);
        path = "/" + QUuid::createUuid().toString(QUuid::WithoutBraces).toUtf8();
        nonce = QUuid::createUuid().toString(QUuid::WithoutBraces).toUtf8();
        return server.listen(QHostAddress::LocalHost, 0);
    }

    QString url() const { return QString("http://127.0.0.1:%1%2").arg(server.serverPort()).arg(QString::fromUtf8(path)); }
    qint64 requests() const { return metricRequests; }
    void stop() { server.close(); }

private:
    QByteArray page() const
    {
        // 页面每500ms拉取一次短窗口指标；断流两秒立即显示--，不维持过期帧率。
        return QByteArray(R"HTML(<!doctype html><html lang="zh-CN"><meta charset="utf-8"><title>Frame Lab · CS2 实时读数</title>
<style>*{box-sizing:border-box}html,body{margin:0;background:#161323;color:#eee9ff;font-family:'Microsoft YaHei UI',sans-serif}
main{padding:12px 16px}header{font-size:12px;color:#bfa5ef;margin-bottom:8px}section{display:flex;gap:22px;flex-wrap:wrap}
.metric{font-size:20px;font-weight:600;white-space:nowrap}small{font-size:12px;color:#b5a4ca}b{color:#fff;font-variant-numeric:tabular-nums}
</style><main><header>FRAME LAB · CS2 · 真实采集 <small id="state">等待帧</small></header><section id="values"></section></main>
<script nonce=")HTML") + nonce + QByteArray(R"HTML(">
const values=document.getElementById('values'),state=document.getElementById('state');let good=0;
function empty(){values.replaceChildren();for(const label of ['FPS','帧时间','1% Low']){const e=document.createElement('div');e.className='metric';e.textContent=label+' --';values.appendChild(e)}state.textContent='读数暂不可用'}
async function update(){try{const r=await fetch(location.pathname+'/metrics',{cache:'no-store'});if(!r.ok)throw Error();const d=await r.json();if(!d.fresh){empty();return}values.replaceChildren();for(const item of d.items){const e=document.createElement('div');e.className='metric';e.append(document.createTextNode(item.label+' '));const b=document.createElement('b');b.textContent=item.value+' '+item.unit;e.appendChild(b);values.appendChild(e)}good=Date.now();state.textContent='#'+d.frames}catch(e){if(Date.now()-good>2000)empty()}}
empty();update();setInterval(update,500);
</script></html>)HTML");
    }
    QTcpServer server;
    std::function<QByteArray()> metrics;
    QByteArray path, nonce;
    int connections = 0;
    qint64 metricRequests = 0;
};
