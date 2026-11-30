#pragma once
#include <QStandardPaths>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QVariantMap>

// 只记录白名单事件和数值，不收集进程清单、账号、凭据、游戏路径或完整原始帧。
namespace FrameLabDiagnostics {
inline QString path() {
    const auto directory=QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)+"/diagnostics";
    QDir().mkpath(directory);return directory+"/lifecycle.jsonl";
}
inline void event(const QString& name,const QVariantMap& values={}) {
    if(!QStringList{"startup","shutdown","presentation","capture_started","capture_stopped"}.contains(name))return;
    const auto filePath=path();
    if(QFileInfo(filePath).size()>256*1024) { QFile::remove(filePath+".previous");QFile::rename(filePath,filePath+".previous"); }
    QJsonObject row{{"event",name},{"time",QDateTime::currentDateTimeUtc().toString(Qt::ISODate)},{"release","0.5.1-preview"}};
    for(const auto& key:QStringList{"screenHz","graphicsApi","samples","medianMs","p95Ms","resizeFloorReady"}) {
        if(values.contains(key))row.insert(key,QJsonValue::fromVariant(values.value(key)));
    }
    QFile file(filePath);if(file.open(QIODevice::Append))file.write(QJsonDocument(row).toJson(QJsonDocument::Compact)+"\n");
}
}
