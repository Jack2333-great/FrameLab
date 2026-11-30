#pragma once
#include <QNetworkReply>
#include <QVariant>

// 限制实际响应缓冲，不相信 Content-Length；匿名错误正文也受同样预算约束。
namespace BoundedNetworkReply {
inline void guard(QNetworkReply* reply, qint64 maximum=128*1024)
{
    // 为分块解码留出有界余量；过小的缓冲会在阈值上停读而不再发 readyRead。
    reply->setReadBufferSize(maximum*2+1);
    auto check=[reply,maximum] {
        if(reply->bytesAvailable()>maximum || reply->header(QNetworkRequest::ContentLengthHeader).toLongLong()>maximum) {
            reply->setProperty("responseTooLarge",true);reply->abort();
        }
    };
    QObject::connect(reply,&QNetworkReply::readyRead,reply,check);
    QObject::connect(reply,&QNetworkReply::metaDataChanged,reply,check);
    QObject::connect(reply,&QNetworkReply::downloadProgress,reply,[reply,maximum](qint64 received,qint64 total){
        if(received>maximum || total>maximum){reply->setProperty("responseTooLarge",true);reply->abort();}
    });
}
}
