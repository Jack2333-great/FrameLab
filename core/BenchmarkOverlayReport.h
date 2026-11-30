#pragma once
#include "BenchmarkReport.h"
#include <QSet>

// 比较只复用原始整帧与原始传感器；各次从录制起点按秒对齐，短记录结束后不延长、不插值。
namespace BenchmarkOverlayReport {
inline QVariantMap build(const std::vector<BenchmarkSession>& sessions,double from=0,double to=0) {
    if(sessions.empty() || sessions.size()>20)return {};
    auto result=BenchmarkReport::build(sessions.front(),sessions,from,to);
    const QStringList colors={"#008b9b","#d44763","#ae7900","#4674c6","#72933d","#ba57ad","#d27938","#585ab0","#21835b","#a35471","#457e96","#9b713f","#597c48","#ad5260","#6367a1","#9d7532","#337c72","#a64c96","#7c723e","#546a89"};QVariantList lines,displayedLines,records;double right=1,upper=60;
    // 两类 FPS 均为实线，每次录制的显示帧率使用独立颜色。
    const QStringList displayedColors={"#9a3679","#147657","#365aa3","#a43f20","#7043a5",
        "#846312","#3d7f44","#a62f54","#70455a","#006d94","#a64c0c","#43548a",
        "#9b3760","#306a4e","#a45b12","#314d70","#9c3d3d","#255d99","#7c4590","#7a5833"};
    std::vector<QVariantMap> reports;
    for(size_t i=0;i<sessions.size();++i) {
        auto report=BenchmarkReport::build(sessions[i],{},from,to);reports.push_back(report);
        const auto label=QString("%1 · %2").arg(i+1).arg(sessions[i].testTime.toLocalTime().toString("MM-dd HH:mm:ss"));
        const auto curve=report.value("curve").toMap();right=std::max(right,curve.value("right").toDouble());upper=std::max(upper,curve.value("upper").toDouble());
        lines.append(QVariantMap{{"label",label},{"color",colors[int(i)%colors.size()]},{"curve",curve},{"sourceIndex",int(i)}});
        const auto displayed=report.value("displayedCurve").toMap();
        const auto displayedStatistics=displayed.value("statistics").toMap();
        if(displayedStatistics.value("available").toBool())
            displayedLines.append(QVariantMap{{"label",label},{"color",displayedColors[int(i)]},{"curve",displayed},{"sourceIndex",int(i)}});
        records.append(QVariantMap{{"label",label},{"color",colors[int(i)%colors.size()]},{"fps",report.value("fps")},{"low",report.value("low")},
            {"configuration",report.value("configuration")},{"duration",report.value("duration")},{"selection",report.value("selection")},
            {"originalStatistics",curve.value("statistics")},{"displayedStatistics",displayedStatistics},
            {"displayedAvailable",report.value("displayedStatistics").toMap().value("available")}});
    }
    auto curve=result.value("curve").toMap();curve["right"]=to>from?to:right;curve["upper"]=upper;result["curve"]=curve;
    // 当前报告始终由用户明确选择，不让参考记录的时长/传感器覆盖当前报告元数据。
    result["primaryReport"]=reports.front();
    result["overlays"]=lines;result["displayedOverlays"]=displayedLines;result["overlayRecords"]=records;
    result["overlayDuration"]=right;
    if(to>from && result.value("selection").toMap().isEmpty())result["selection"]=QVariantMap{{"active",true},{"available",false},{"from",from},{"to",to}};
    QVariantList hardware;
    for(const auto& category:result.value("hardwarePlots").toList()) {
        auto plot=category.toMap();QVariantList combined;QSet<QString> seen;
        for(const auto& report:reports)for(const auto& c:report.value("hardwarePlots").toList()) {
            if(c.toMap().value("group")!=plot.value("group"))continue;
            for(const auto& value:c.toMap().value("series").toList()) {
                const auto row=value.toMap();const auto key=row.value("display").toString()+"|"+row.value("curve").toMap().value("unit").toString();
                if(seen.contains(key))continue;seen.insert(key);QVariantList matched;QVariantMap first;double maximum=1,minimum=0,hardwareRight=right;
                for(size_t i=0;i<reports.size();++i)for(const auto& cc:reports[i].value("hardwarePlots").toList()) {
                    if(cc.toMap().value("group")!=plot.value("group"))continue;
                    for(const auto& vv:cc.toMap().value("series").toList()) {
                        const auto candidate=vv.toMap();const auto cv=candidate.value("curve").toMap();
                        if(candidate.value("display").toString()+"|"+cv.value("unit").toString()!=key)continue;
                        matched.append(QVariantMap{{"label",records[int(i)].toMap().value("label")},{"color",colors[int(i)]},{"curve",cv},{"sourceIndex",int(i)}});
                        if(first.isEmpty())first=candidate;
                        maximum=std::max(maximum,cv.value("upper").toDouble());minimum=std::min(minimum,cv.value("lower").toDouble());
                        hardwareRight=std::max(hardwareRight,cv.value("right").toDouble());
                    }
                }
                if(first.isEmpty())first=row;
                auto base=first.value("curve").toMap();base["right"]=to>from?to:hardwareRight;base["upper"]=maximum;base["lower"]=minimum;
                first["curve"]=base;first["overlays"]=matched;combined.append(first);
            }
        }
        plot["series"]=combined;hardware.append(plot);
    }
    result["hardwarePlots"]=hardware;result["overlayNotice"]="按各次测试起点的经过秒数叠加，场景未同步；短记录结束后留空。虚线统计参考第一条可用曲线。硬件只匹配同设备名称、指标和单位。";
    return result;
}
}
