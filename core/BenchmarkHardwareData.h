#pragma once
#include <QString>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <optional>
#include <vector>
#include <cmath>

// 硬件按录制单调时钟独立采样，不改变 FrameData，也不参与 FPS/Low 的计算。
struct BenchmarkHardwarePoint { double seconds = 0; std::optional<double> value; };
struct BenchmarkHardwareSeries {
    QString id, device, label, group, unit;
    std::vector<BenchmarkHardwarePoint> points;
};
namespace BenchmarkHardware {
inline constexpr size_t MaximumSeries = 64, MaximumPoints = 250000;
inline bool validMetadata(const BenchmarkHardwareSeries& s)
{
    if(s.id.isEmpty() || s.device.isEmpty() || s.label.isEmpty()) return false;
    for(const auto& text : {s.id,s.device,s.label,s.group,s.unit}) if(text.size()>512)return false;
    return (s.group=="cpuLoad" || s.group=="gpuLoad") ? s.unit=="%"
        : s.group=="vram" ? s.unit=="MiB"
        : (s.group=="temperature" || s.group=="hotspot") ? s.unit==QString::fromUtf8("°C")
        : s.group=="power" ? s.unit=="W"
        : s.group=="voltage" ? s.unit=="V"
        : s.group=="fan" ? s.unit=="RPM"
        : s.group=="clock" && s.unit=="MHz";
}
inline bool validValue(double value,const QString& unit)
{
    return std::isfinite(value) && value >= (unit==QString::fromUtf8("°C") ? -273.15 : 0)
        && value <= (unit=="%" ? 100.0 : 1e9);
}
inline QJsonObject serialize(const std::vector<BenchmarkHardwareSeries>& series,bool truncated)
{
    QJsonArray rows;
    for(const auto& s:series) {
        QJsonArray points;
        for(const auto& p:s.points) points.append(QJsonArray{p.seconds,p.value ? QJsonValue(*p.value) : QJsonValue(QJsonValue::Null)});
        rows.append(QJsonObject{{"id",s.id},{"device",s.device},{"label",s.label},{"group",s.group},{"unit",s.unit},{"points",points}});
    }
    return {{"version",1},{"clock","recording-wall"},{"truncated",truncated},{"series",rows}};
}
inline bool parse(const QJsonValue& input,std::vector<BenchmarkHardwareSeries>& output,bool& truncated)
{
    if(!input.isObject())return false;
    const auto root=input.toObject();
    if(root.value("version")!=QJsonValue(1) || root.value("clock")!=QJsonValue("recording-wall")
        || !root.value("truncated").isBool() || !root.value("series").isArray())return false;
    const auto rows=root.value("series").toArray();
    if(rows.size()>MaximumSeries)return false;
    std::vector<BenchmarkHardwareSeries> result; QSet<QString> ids; size_t count=0;
    for(const auto& row:rows) {
        if(!row.isObject())return false;
        const auto object=row.toObject(); BenchmarkHardwareSeries s;
        for(const auto& name: {"id","device","label","group","unit"}) if(!object.value(name).isString())return false;
        s.id=object.value("id").toString();s.device=object.value("device").toString();s.label=object.value("label").toString();
        s.group=object.value("group").toString();s.unit=object.value("unit").toString();
        if(!validMetadata(s) || ids.contains(s.id) || !object.value("points").isArray())return false;
        ids.insert(s.id); const auto points=object.value("points").toArray();count+=points.size();
        if(count>MaximumPoints)return false;
        double previous=-1;
        for(const auto& entry:points) {
            if(!entry.isArray())return false;
            const auto pair=entry.toArray();
            if(pair.size()!=2 || !pair[0].isDouble())return false;
            const double time=pair[0].toDouble();
            if(!std::isfinite(time) || time<0 || time>86400 || time<=previous)return false;
            BenchmarkHardwarePoint p; p.seconds=time;previous=time;
            if(!pair[1].isNull()) {
                if(!pair[1].isDouble() || !validValue(pair[1].toDouble(),s.unit))return false;
                p.value=pair[1].toDouble();
            }
            s.points.push_back(p);
        }
        result.push_back(std::move(s));
    }
    output=std::move(result);truncated=root.value("truncated").toBool();return true;
}
}
