#pragma once
#include <QVariantMap>
#include <QStringList>
#include <QSet>
#include <algorithm>
#include <cmath>

// 每个具体指标拥有独立的报告名单；整份报告叠加只是批量编辑这些名单。
namespace BenchmarkOverlaySelection {
inline QString key(const QString& group,const QVariantMap& series) { return group+"|"+series.value("id").toString(); }
inline QStringList keys(const QVariantMap& primary) {
    QStringList result{"fps"};
    for(const auto& value:primary.value("hardwarePlots").toList()) {
        const auto plot=value.toMap();
        for(const auto& row:plot.value("series").toList())result.append(key(plot.value("group").toString(),row.toMap()));
    }
    return result;
}
inline QStringList references(const QVariantMap& choices) {
    QSet<QString> ids;for(const auto& value:choices)for(const auto& id:value.toStringList())ids.insert(id);
    auto result=ids.values();result.sort();return result;
}
inline QVariantMap display(const QVariantMap& raw,const QVariantMap& choices) {
    if(!raw.contains("primaryReport"))return raw;
    auto result=raw.value("primaryReport").toMap();
    if(raw.value("rangeActive").toBool() && result.value("selection").toMap().isEmpty())result["selection"]=raw.value("selection");
    const auto records=raw.value("overlayRecords").toList();
    auto selectedLines=[&](const QVariantList& lines,const QStringList& wanted) {
        QVariantList selected;
        for(const auto& value:lines) {
            const auto line=value.toMap();const int index=line.value("sourceIndex").toInt();
            if(index>=0 && index<records.size() && (index==0 || wanted.contains(records[index].toMap().value("id").toString())))selected.append(line);
        }
        return selected;
    };
    auto scaled=[](QVariantMap curve,const QVariantList& lines) {
        double lower=0,upper=1,right=curve.value("right").toDouble();
        for(const auto& line:lines){const auto c=line.toMap().value("curve").toMap();lower=std::min(lower,c.value("lower").toDouble());upper=std::max(upper,c.value("upper").toDouble());right=std::max(right,c.value("right").toDouble());}
        curve["lower"]=lower;curve["upper"]=upper;curve["right"]=right;return curve;
    };
    const auto fps=choices.value("fps").toStringList();
    if(!fps.isEmpty()) {
        const auto lines=selectedLines(raw.value("overlays").toList(),fps);
        result["overlays"]=lines;
        result["displayedOverlays"]=selectedLines(raw.value("displayedOverlays").toList(),fps);
        // 选区内临时没有显示帧时，全程有显示数据的参考报告仍能保留显示开关。
        result["referenceDisplayedFpsAvailable"]=std::any_of(records.cbegin(),records.cend(),[&](const QVariant& value) {
            const auto record=value.toMap();
            return record.value("displayedAvailable").toBool() && fps.contains(record.value("id").toString());
        });
        result["curve"]=scaled(result.value("curve").toMap(),lines);
    }
    auto plots=result.value("hardwarePlots").toList();
    for(int i=0;i<plots.size();++i) {
        auto plot=plots[i].toMap();auto rows=plot.value("series").toList();
        for(int j=0;j<rows.size();++j) {
            auto row=rows[j].toMap();const auto wanted=choices.value(key(plot.value("group").toString(),row)).toStringList();
            if(wanted.isEmpty())continue;
            for(const auto& cv:raw.value("hardwarePlots").toList())if(cv.toMap().value("group")==plot.value("group"))
                for(const auto& sv:cv.toMap().value("series").toList())if(sv.toMap().value("id")==row.value("id")) {
                    // 相同底层ID在不同设备/旧版本里可能复用，不能用参考设备覆盖当前指标。
                    if(sv.toMap().value("display")!=row.value("display") || sv.toMap().value("curve").toMap().value("unit")!=row.value("curve").toMap().value("unit"))continue;
                    QVariantList lines;QStringList applied;
                    for(const auto& candidate:selectedLines(sv.toMap().value("overlays").toList(),wanted)) {
                        bool valid=false;
                        for(const auto& point:candidate.toMap().value("curve").toMap().value("points").toList()) {
                            const auto y=point.toMap().value("y");if(!y.isNull() && y.isValid() && std::isfinite(y.toDouble())){valid=true;break;}
                        }
                        if(!valid)continue;
                        lines.append(candidate);const int index=candidate.toMap().value("sourceIndex").toInt();
                        if(index>0)applied.append(records[index].toMap().value("id").toString());
                    }
                    QStringList missing,names;
                    for(const auto& id:wanted)if(!applied.contains(id)) {
                        missing.append(id);QString name=id;
                        for(const auto& record:records)if(record.toMap().value("id")==id){name=record.toMap().value("label").toString();break;}
                        names.append(name);
                    }
                    // 没有有效参考采样时保持原曲线和颜色，不能把单条当前曲线冒充叠加结果。
                    row["overlays"]=applied.isEmpty()?QVariantList{}:lines;
                    if(!applied.isEmpty())row["curve"]=scaled(row.value("curve").toMap(),lines);
                    row["overlayAppliedCount"]=applied.size();row["overlayMissingIds"]=missing;
                    row["overlayNotice"]=names.isEmpty()?QString():QStringLiteral("以下参考报告在当前范围内没有此设备指标的有效采样，未叠加：")+names.join(QStringLiteral("、"));
                }
            rows[j]=row;
        }
        plot["series"]=rows;plots[i]=plot;
    }
    result["hardwarePlots"]=plots;result["rangeActive"]=raw.value("rangeActive");
    const auto active=references(choices);QVariantList legend;
    if(!active.isEmpty())for(int i=0;i<records.size();++i)if(i==0 || active.contains(records[i].toMap().value("id").toString()))legend.append(records[i]);
    result["overlayRecords"]=legend;result["overlayNotice"]=raw.value("overlayNotice");
    double duration=result.value("duration").toDouble();for(const auto& row:legend)duration=std::max(duration,row.toMap().value("duration").toDouble());result["overlayDuration"]=duration;
    return result;
}
}
