#pragma once
#include "BenchmarkSession.h"
#include "BenchmarkDiagnostics.h"
#include "BenchmarkAnalyzer.h"
#include "FrameValidation.h"
#include <QVariantMap>

// 区间是完整记录的派生视图：按帧结束时刻 (from,to] 选取整帧，不拆帧、不改原记录。
namespace BenchmarkSelection {
inline QVariantMap analyze(const BenchmarkSession& session,double from,double to)
{
    if(!std::isfinite(from) || !std::isfinite(to) || from<0 || to<=from)return {};
    std::vector<FrameData> selected;double elapsed=0;
    for(const auto& frame:session.frames)if(FrameValidation::usableTime(frame.frameTimeMs)) {
        elapsed+=frame.frameTimeMs/1000.0;
        // 仅容忍累加浮点误差；边界上的结束帧归到左侧区间，避免相邻区间重复计帧。
        if(elapsed>from+1e-9 && elapsed<=to+1e-9)selected.push_back(frame);
    }
    from=std::min(from,elapsed);to=std::min(to,elapsed);
    if(to<=from)return {};
    const auto result=BenchmarkAnalyzer().analyze(selected);
    QVariantList hardware;
    for(const auto& series:session.hardwareSeries) {
        if(series.group=="fan" || series.group=="hotspot")continue;
        BenchmarkHardwareSeries clipped;clipped.unit=series.unit;
        for(const auto& point:series.points)if(point.seconds>=from-1e-9 && point.seconds<=to+1e-9)clipped.points.push_back(point);
        const auto stats=BenchmarkDiagnostics::statistics(clipped,0);
        hardware.append(QVariantMap{{"device",series.device},{"label",series.label},{"unit",series.unit},
            {"available",stats.count>0},{"count",stats.count},{"mean",stats.count?QVariant(stats.sum/stats.count):QVariant()},
            {"minimum",stats.count?QVariant(stats.minimum):QVariant()},{"maximum",stats.count?QVariant(stats.peak):QVariant()},
            {"covered",stats.covered},{"coverage",std::min(1.0,stats.covered/(to-from))}});
    }
    const auto clockNote=session.captureWallDurationMs<0?QString("硬件按录制经过秒数筛选；此记录未保存两种时钟的偏差，不能保证逐帧对齐。")
        :QString("硬件按录制经过秒数筛选；全场录制时钟与呈现间隔累计相差 %1 秒，区间对应可能存在偏移。")
            .arg(std::abs(session.captureWallDurationMs/1000.0-elapsed),0,'f',3);
    return {{"active",true},{"available",result.frameCount>0},{"from",from},{"to",to},{"windowDuration",to-from},
        {"frames",result.frameCount},{"frameDuration",result.frameCount*result.averageFrameTimeMs/1000.0},
        {"fps",result.averageFps},{"low",result.onePercentLowFps},{"zeroLow",result.zeroPointOnePercentLowFps},
        {"minimumFps",result.minFps},{"maximumFps",result.maxFps},
        {"p95",result.p95FrameTimeMs},{"p99",result.p99FrameTimeMs},{"hardware",hardware},{"clockNote",clockNote},
        {"notice",QStringLiteral("区间派生结果，完整原始记录保留。按帧结束时间选取整帧；硬件为有效样本均值，缺值不补零。")}};
}
}
