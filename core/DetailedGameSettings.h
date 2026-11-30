#pragma once
#include <QJsonObject>
#include <QMap>
#include <QStringList>

// 显示名称可翻译，比较/上传使用原始选项名和值；不把更新时间等溯源数据算进画质。
namespace DetailedGameSettings {
inline bool metadata(const QString& key)
{
    return key.startsWith('@') || QStringList{"来源文件","读取时间","识别规则","规则库版本"}.contains(key);
}
inline QMap<QString,QString> raw(const QMap<QString,QString>& saved)
{
    QMap<QString,QString> result;
    for(auto it=saved.cbegin();it!=saved.cend();++it)
        if(it.key().startsWith("@game/"))result[it.key().mid(6)]=it.value();
    return result;
}
inline QJsonObject json(const QMap<QString,QString>& saved)
{
    QJsonObject result;const auto settings=raw(saved);
    for(auto it=settings.cbegin();it!=settings.cend();++it)result[it.key()]=it.value();
    return result;
}
inline QString description(const QMap<QString,QString>& saved)
{
    const auto settings=raw(saved);
    return settings.isEmpty()?QString():QString("逐项画质 · %1 项").arg(settings.size());
}
}
