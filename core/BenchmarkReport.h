#pragma once
#include "BenchmarkEnvironmentSnapshot.h"
#include "BenchmarkSessionComparator.h"
#include "BenchmarkAnalyzer.h"
#include "FrameValidation.h"
#include "BenchmarkDiagnostics.h"
#include "DetailedGameSettings.h"
#include "BenchmarkSelection.h"
#include "DisplayedFrameTrend.h"
#include <QVariantMap>
#include <algorithm>
#include <cmath>

// 报告解释已冻结的 Session 与异常线索，不断言 CPU/GPU 瓶颈，也不修改原始数据。
namespace BenchmarkReport {
inline QVariantList hardwarePlots(const std::vector<BenchmarkHardwareSeries>& series,double from,double to,double frameDuration,double wallDurationMs,const QString& preferredGpu = {})
{
    QVariantList plots;
    const struct { QString key,title,unit; double initialUpper; } groups[] = {
        {"cpuLoad",QStringLiteral("CPU 占用率"),"%",100}, {"gpuLoad",QStringLiteral("GPU 占用率"),"%",100},
        {"vram",QStringLiteral("专用显存占用"),"MiB",1}, {"temperature",QStringLiteral("温度"),QStringLiteral("°C"),100},
        {"clock",QStringLiteral("频率"),"MHz",1000}, {"power",QStringLiteral("功耗"),"W",10},
        {"voltage",QStringLiteral("核心电压"),"V",1}
    };
    for(const auto& group: groups) {
        QVariantList rows;QString preferredId;
        for(const auto& s:series) {
            if(s.group!=group.key)continue;
            QVariantList points;double upper=group.initialUpper;
            double lower=0;bool available=false;std::vector<BenchmarkHardwarePoint> selected;
            for(const auto& p:s.points)if(p.seconds>=from-1e-9 && (to<=from || p.seconds<=to+1e-9))selected.push_back(p);
            const size_t step=std::max<size_t>(1,(selected.size()+599)/600);
            double previous=-1;
            for(size_t i=0;i<selected.size();i+=step) {
                size_t low=i,high=i;bool valid=false,gap=false;
                for(size_t j=i;j<std::min(selected.size(),i+step);++j) {
                    const auto& p=selected[j];
                    if(previous>=0 && p.seconds-previous>6)gap=true;
                    previous=p.seconds;
                    if(!p.value){gap=true;continue;}
                    if(!valid){low=high=j;valid=true;}
                    if(*p.value<*selected[low].value)low=j;
                    if(*p.value>*selected[high].value)high=j;
                    upper=std::max(upper,*p.value*1.1);lower=std::min(lower,*p.value*1.1);
                }
                // 缺值桶在连线前断开；不插值，不用零填补失联区间。
                if(gap)points.append(QVariantMap{{"x",selected[i].seconds},{"y",QVariant()}});
                if(valid) {
                    available=true;if(low>high)std::swap(low,high);
                    for(size_t j:{low,high}){if(gap && j==high && low!=high)points.append(QVariantMap{{"x",selected[j].seconds},{"y",QVariant()}});points.append(QVariantMap{{"x",selected[j].seconds},{"y",*selected[j].value}});if(low==high)break;}
                }
            }
            BenchmarkHardwareSeries clipped;clipped.unit=s.unit;clipped.points=selected;
            const auto stats=BenchmarkDiagnostics::statistics(clipped,0);
            // 多显卡机器优先显示测试快照选择的真实 GPU；历史未知设备仍走有效采样回退。
            if(preferredId.isEmpty() && available && !preferredGpu.isEmpty()
                && s.device.compare(preferredGpu,Qt::CaseInsensitive)==0)preferredId=s.id;
            const double right=to>from?to:std::max({1.0,frameDuration,wallDurationMs/1000});
            rows.append(QVariantMap{{"id",s.id},{"display",s.device+" · "+s.label},{"available",available},
                {"curve",QVariantMap{{"statistics",QVariantMap{{"available",stats.count>0},{"maximum",stats.peak},{"minimum",stats.minimum},{"average",stats.count?stats.sum/stats.count:0}}},{"points",points},{"left",from},{"right",right},{"lower",lower},{"upper",upper},{"unit",s.unit},{"xUnit",QStringLiteral("秒")}}}});
        }
        plots.append(QVariantMap{{"group",group.key},{"title",group.title},{"unit",group.unit},{"series",rows},{"preferredId",preferredId}});
    }
    return plots;
}
inline QVariantList hardwarePlots(const BenchmarkSession& session,double from,double to,double frameDuration)
{
    return hardwarePlots(session.hardwareSeries,from,to,frameDuration,session.captureWallDurationMs,session.gpuName);
}
inline QVariantMap build(const BenchmarkSession& session, const std::vector<BenchmarkSession>& history = {},
                         double fromSeconds = 0, double toSeconds = 0,
                         const BenchmarkComparison* summaryComparison = nullptr)
{
    const auto result = BenchmarkAnalyzer().analyze(session.frames);
    QVariantList points, slow, changes, comparisons, savedSettings;
    // 玩家报告只显示画质；规则与文件溯源仍由原始 Session 保存。
    for(auto it=session.savedGameSettings.cbegin();it!=session.savedGameSettings.cend();++it) {
        if(DetailedGameSettings::metadata(it.key()))continue;
        savedSettings.append(QVariantMap{{"label",it.key()},{"value",it.value()}});
    }
    std::vector<double> times;
    for (const auto& f : session.frames) if (FrameValidation::usableTime(f.frameTimeMs)) times.push_back(f.frameTimeMs);
    auto sorted = times; std::sort(sorted.begin(), sorted.end());
    const double median = sorted.empty() ? 0 : sorted[sorted.size()/2];
    const double threshold = std::max(33.333, median*3);
    double elapsed = 0, upper = 60;
    struct Point { double x, y; };
    std::vector<Point> range;
    for (double t : times) {
        elapsed += t/1000;
        if (elapsed > fromSeconds+1e-9 && (toSeconds <= fromSeconds || elapsed <= toSeconds+1e-9)) range.push_back({elapsed,1000.0/t});
        if (t >= threshold) slow.append(QVariantMap{{"time",elapsed},{"ms",t}});
    }
    // 每个桶保留最高与最低点：长测试缩略图不能因抽样漏掉尖峰。
    const size_t step = std::max<size_t>(1,(range.size()+999)/1000);
    for(size_t i=0;i<range.size();i+=step) {
        const size_t end=std::min(range.size(),i+step);
        size_t low=i,high=i;
        for(size_t j=i;j<end;++j){if(range[j].y<range[low].y)low=j;if(range[j].y>range[high].y)high=j;}
        if(low>high)std::swap(low,high);
        for(size_t j : {low,high}) { points.append(QVariantMap{{"x",range[j].x},{"y",range[j].y}}); upper=std::max(upper,range[j].y*1.1); if(low==high)break; }
    }
    std::sort(slow.begin(),slow.end(),[](const QVariant& a,const QVariant& b){return a.toMap().value("ms").toDouble()>b.toMap().value("ms").toDouble();});
    const int longCount=slow.size(); while(slow.size()>10)slow.removeLast();
    const auto comparison=summaryComparison ? *summaryComparison : BenchmarkSessionComparator::compare(session,history);
    for(const auto& m:comparison.metrics) comparisons.append(QVariantMap{{"name",m.name},{"current",m.current},{"average",m.average},{"previous",m.previous}});
    for(const auto& c:comparison.configurations) changes.append(QVariantMap{{"name",c.name},{"current",c.current},{"previous",c.previous},{"changed",c.changedFromPrevious||c.changedFromHistory}});
    const auto selected=BenchmarkSelection::analyze(session,fromSeconds,toSeconds);
    const auto statistics=selected.isEmpty()?QVariantMap{{"available",toSeconds<=fromSeconds && result.frameCount>0},{"minimum",result.minFps},{"maximum",result.maxFps},{"average",result.averageFps}}
        :QVariantMap{{"available",selected.value("available")},{"minimum",selected.value("minimumFps")},{"maximum",selected.value("maximumFps")},{"average",selected.value("fps")}};
    const double displayEnd = session.displayFrames.empty() ? 0.0 : session.displayFrames.back().timeMs / 1000.0;
    const double right = toSeconds > fromSeconds ? toSeconds : std::max({1.0, elapsed, displayEnd});
    const auto display = DisplayedFrameTrend::curve(session.displayFrames, fromSeconds, toSeconds, right);
    const auto displayStats = (toSeconds > fromSeconds ? DisplayedFrameTrend::curve(session.displayFrames, 0, 0, right) : display)
        .value("statistics").toMap();
    const auto latencyMetric = DisplayedFrameTrend::preferredLatencyMetric(session.displayFrames);
    const auto fullLatency = DisplayedFrameTrend::latencyCurve(session.displayFrames, latencyMetric, 0, 0, right);
    const auto latency = toSeconds > fromSeconds
        ? DisplayedFrameTrend::latencyCurve(session.displayFrames, latencyMetric, fromSeconds, toSeconds, right) : fullLatency;
    return {{"game",session.gameName},{"when",session.testTime.toLocalTime().toString("yyyy-MM-dd HH:mm:ss")},
        {"selection",selected},{"rangeActive",toSeconds>fromSeconds},
        {"fps",result.averageFps},
        {"displayedCurve",display},{"displayedStatistics",displayStats},{"displaySamplesTruncated",session.displaySamplesTruncated},
        {"latencyCurve",latency},{"latencyStatistics",fullLatency.value("statistics")},
        {"latencyLabel",DisplayedFrameTrend::latencyLabel(latencyMetric)},
        {"low",result.onePercentLowFps},{"p99",result.p99FrameTimeMs},
        {"duration",elapsed},{"frames",static_cast<int>(times.size())},{"slowCount",longCount},{"threshold",threshold},
        {"slow",slow},{"comparisonCount",comparison.count},{"comparisons",comparisons},{"configurations",changes},
        {"configuration",DetailedGameSettings::raw(session.savedGameSettings).isEmpty()
            ?session.resolution+" · "+session.graphicsPreset+" · "+session.upscalingMethod+" "+session.upscalingQualityMode
            :DetailedGameSettings::description(session.savedGameSettings)},
        {"hardware",session.cpuName+"\n"+session.gpuName},{"savedGameSettings",savedSettings},
        {"environmentSnapshot",BenchmarkEnvironmentSnapshot::rows(session.environmentSnapshot)},
        {"environmentSummary",session.environmentSnapshot.isEmpty()?QString():QString("内存 %1 · 驱动 %2 · %3 · %4")
            .arg(session.environmentSnapshot.value("memoryInstalled","未获取"),session.environmentSnapshot.value("gpuDriver","未获取"),
                 session.environmentSnapshot.value("refreshRate","未获取"),session.environmentSnapshot.value("powerSource","未获取"))},
        {"detailedConfiguration",!DetailedGameSettings::raw(session.savedGameSettings).isEmpty()},
        {"hardwarePlots",hardwarePlots(session,fromSeconds,toSeconds,elapsed)},
        {"diagnostics",BenchmarkDiagnostics::build(session,result,longCount,threshold,sorted.empty()?0:sorted.back())},
        {"hardwareTruncated",session.hardwareSamplesTruncated},
        {"measurement",(session.dataSource==BenchmarkDataSource::PresentMon?QStringLiteral("呈现间隔 · MsBetweenPresents"):QStringLiteral("帧时间记录 · 非真实采集口径"))+QStringLiteral(" · 分析器 ")+session.analyzerVersion+QStringLiteral(" · ")+benchmarkTrustLabel(session.dataSource,session.importedRecord)},
        {"notice",QStringLiteral("长帧指标使用应用提交帧。显示 FPS 包含采集器观测到的生成帧。")},
        {"curve",QVariantMap{{"statistics",statistics},{"points",points},{"left",fromSeconds},{"right",right},{"upper",upper},{"unit","FPS"},{"xUnit",QStringLiteral("秒")}}}};
}
}
