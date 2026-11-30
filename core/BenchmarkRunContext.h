#pragma once
#include <QVariantMap>
#include <QVariantList>
#include <QJsonDocument>
#include <cmath>

// 本地附件独立于原始成绩：修改备注/分组不改指纹，不发送到排行榜。
namespace BenchmarkRunContext {
inline QVariantMap normalized(const QVariantMap& source) {
    QVariantList events;double previous=-1;
    for(const auto& value:source.value("events").toList()) {
        const auto e=value.toMap();const double wall=e.value("seconds").toDouble(),frame=e.value("frameSeconds").toDouble();
        if(events.size()>=4096)break;
        if(!std::isfinite(wall)||!std::isfinite(frame)||wall<0||frame<0||wall<previous)continue;
        events.append(QVariantMap{{"seconds",wall},{"frameSeconds",frame},{"kind",e.value("kind").toString().left(40)},
                                  {"label",e.value("label").toString().left(160)}});previous=wall;
    }
    const auto group=source.value("group").toString().trimmed().left(80),notes=source.value("notes").toString().left(4000);
    return {{"group",group.isNull()?QStringLiteral(""):group},
            {"notes",notes.isNull()?QStringLiteral(""):notes},{"events",events}};
}
inline QByteArray encode(const QVariantMap& context){return QJsonDocument::fromVariant(normalized(context)).toJson(QJsonDocument::Compact);}
}
