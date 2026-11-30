#pragma once
#include "BenchmarkSession.h"
#include <QVariantMap>
#include <QSet>
#include <algorithm>
#include <cmath>

// 只解释冻结记录。参考阈值不是厂商温度上限，读数缺失也不等于硬件正常。
namespace BenchmarkDiagnostics {
struct Statistics {
    int count=0; double sum=0, peak=0, minimum=0, covered=0, longest=0, above=0, first=-1;
};
inline bool usable(const BenchmarkHardwarePoint& p,const QString& unit)
{
    return std::isfinite(p.seconds) && p.seconds>=0 && p.value && BenchmarkHardware::validValue(*p.value,unit)
        && (unit!=QString::fromUtf8("°C") || (*p.value>=0 && *p.value<=150))
        && (unit!="MHz" || (*p.value>0 && *p.value<=20000));
}
inline Statistics statistics(const BenchmarkHardwareSeries& series,double threshold)
{
    Statistics s; bool previousValid=false,previousAbove=false;double previousTime=0,run=0;
    for(const auto& p:series.points) {
        const bool valid=usable(p,series.unit),above=valid && *p.value>=threshold;
        const double delta=p.seconds-previousTime;
        if(valid) {
            const double value=*p.value;
            if(!s.count)s.peak=s.minimum=value;
            ++s.count;s.sum+=value;s.peak=std::max(s.peak,value);s.minimum=std::min(s.minimum,value);
            if(above && s.first<0)s.first=p.seconds;
        }
        // 只累计相邻有效样本的覆盖间隔；失联、空点和大间隔都切断持续时间。
        if(valid && previousValid && delta>0 && delta<=2.5) {
            s.covered+=delta;
            if(above && previousAbove){s.above+=delta;run+=delta;}else run=0;
        } else run=0;
        s.longest=std::max(s.longest,run);previousValid=valid;previousAbove=above;previousTime=p.seconds;
    }
    return s;
}
inline QString deviceKey(const BenchmarkHardwareSeries& s)
{
    return s.id.contains("/benchmark/")?s.id.section("/benchmark/",0,0):s.device;
}
inline QVariantMap build(const BenchmarkSession& session,const BenchmarkResult& result,int slowCount,double slowThreshold,double maximumFrameMs)
{
    QVariantList alerts,sensors;QSet<QString> covered;int unavailable=0,incomplete=0;
    auto add=[&](const QString& code,const QString& level,const QString& title,const QString& device,
                 const QString& evidence,const QString& suggestion,const Statistics& stats=Statistics{},double threshold=0) {
        alerts.append(QVariantMap{{"code",code},{"level",level},{"title",title},{"device",device},
            {"evidence",evidence},{"suggestion",suggestion},{"peak",stats.peak},{"threshold",threshold},
            {"longestSeconds",stats.longest},{"observedSeconds",stats.covered},{"firstSeconds",stats.first}});
    };
    for(const auto& series:session.hardwareSeries) {
        if(series.group=="fan" || series.group=="hotspot")continue;
        const auto s=statistics(series,0);if(!s.count){++unavailable;continue;}
        const bool enough=s.count>=2 && s.covered>=5;
        if(!enough || (session.captureWallDurationMs>10000 && s.covered<session.captureWallDurationMs/1000*.7))++incomplete;
        sensors.append(QVariantMap{{"label",series.label},{"device",series.device},{"unit",series.unit},
            {"average",s.sum/s.count},{"peak",s.peak},{"minimum",s.minimum},{"samples",s.count},{"coveredSeconds",s.covered}});
        if(series.group=="temperature") {
            const bool cpu=series.label.startsWith("CPU"),memory=series.label.contains(QStringLiteral("显存")) || series.id.endsWith("/memory-temperature");
            const bool gpu=series.label.startsWith("GPU") || memory;
            if(!cpu && !gpu)continue;
            if(!memory && enough)covered.insert(cpu?"CPU 温度":"GPU 温度");
            const double threshold=cpu?90:memory?95:85;
            const double elevated=cpu?100:memory?105:90;
            const auto warm=statistics(series,threshold),hot=statistics(series,elevated);
            const QString component=cpu?"CPU":memory?QStringLiteral("显存"):"GPU";
            if(warm.peak>=threshold) {
                const bool sustained=warm.longest>=5;
                add("temperature/"+series.id,sustained?"warning":"info",
                    component+(sustained?(hot.longest>=5?QStringLiteral("持续高温"):QStringLiteral("温度偏高")):QStringLiteral("短时高温峰值")),series.device,
                    QString("峰值 %1 °C；达到参考线 %2 °C 的最长连续采样区间 %3 秒（%4 个有效样本）。")
                        .arg(warm.peak,0,'f',1).arg(threshold,0,'f',0).arg(warm.longest,0,'f',1).arg(warm.count),
                    sustained?QStringLiteral("检查通风与风扇状态，尝试限制帧率并复测；具体温度上限以设备厂商规格为准。当前读数不能单独证明热降频。")
                        :QStringLiteral("短时峰值不等于持续过热；可观察较长测试中的温度趋势。"),warm,threshold);
            }
        } else if(series.group=="cpuLoad" || series.group=="gpuLoad") {
            const bool cpu=series.group=="cpuLoad";if(enough)covered.insert(cpu?"CPU 占用":"GPU 占用");
            const auto busy=statistics(series,cpu?90:95);
            if(busy.longest>=10)add("load/"+series.id,"info",cpu?QStringLiteral("CPU 持续高负载"):QStringLiteral("GPU 持续高负载"),series.device,
                QString("总占用峰值 %1%，连续 %2 秒达到 %3%。").arg(busy.peak,0,'f',1).arg(busy.longest,0,'f',1).arg(cpu?90:95),
                cpu?QStringLiteral("高负载本身不是故障。若伴随长帧，可减少后台任务；CPU 总占用不足以判断单核瓶颈。")
                   :QStringLiteral("游戏中高 GPU 占用很常见。若帧率不足，可尝试降低分辨率、光追或启用超分；不能仅凭占用率确定瓶颈。"),busy,cpu?90:95);
        }
        if(series.group=="vram" && series.id.endsWith("/vram")) {
            const auto capacity=std::find_if(session.hardwareSeries.begin(),session.hardwareSeries.end(),[&](const auto& other){
                return deviceKey(other)==deviceKey(series) && other.group=="vram" && other.id.endsWith("/vram-capacity");});
            if(capacity==session.hardwareSeries.end())continue;
            BenchmarkHardwareSeries ratio;ratio.unit="%";size_t cursor=0;
            for(const auto& point:series.points) {
                while(cursor<capacity->points.size() && capacity->points[cursor].seconds<point.seconds-.05)++cursor;
                std::optional<double> percent;
                if(usable(point,series.unit) && cursor<capacity->points.size()) {
                    const auto& total=capacity->points[cursor];
                    if(std::abs(total.seconds-point.seconds)<=.05 && usable(total,capacity->unit) && *total.value>0 && *point.value<=*total.value)
                        percent=*point.value/ *total.value*100;
                }
                ratio.points.push_back({point.seconds,percent});
            }
            const auto pressure=statistics(ratio,90);if(pressure.count>=2 && pressure.covered>=5)covered.insert("显存容量");
            if(pressure.longest>=5)add("vram/"+series.id,"attention","专用显存接近容量",series.device,
                QString("占用峰值 %1%；连续 %2 秒达到容量的 90%。").arg(pressure.peak,0,'f',1).arg(pressure.longest,0,'f',1),
                QStringLiteral("可尝试降低纹理质量、光追或分辨率后复测。接近容量不代表已发生显存溢出；共享内存不计入专用显存。"),pressure,90);
        }
        if(series.group=="clock" && series.id.endsWith("/clock")) {
            const auto load=std::find_if(session.hardwareSeries.begin(),session.hardwareSeries.end(),[&](const auto& other){
                return deviceKey(other)==deviceKey(series) && (other.group=="cpuLoad" || other.group=="gpuLoad");});
            if(load==session.hardwareSeries.end())continue;
            BenchmarkHardwareSeries busyClocks;busyClocks.unit="MHz";size_t cursor=0;std::vector<double> clocks;
            for(const auto& p:series.points) {
                while(cursor<load->points.size() && load->points[cursor].seconds<p.seconds-.05)++cursor;
                std::optional<double> clock;
                if(usable(p,series.unit) && cursor<load->points.size()) {
                    const auto& l=load->points[cursor];
                    if(std::abs(l.seconds-p.seconds)<=.05 && usable(l,load->unit) && *l.value>=(load->group=="cpuLoad"?80:90)) {clock=p.value;clocks.push_back(*clock);}
                }
                busyClocks.points.push_back({p.seconds,clock});
            }
            if(clocks.size()<10 || statistics(busyClocks,0).covered<10)continue;
            covered.insert("负载与频率");std::sort(clocks.begin(),clocks.end());
            const double baseline=clocks[std::min(clocks.size()-1,size_t(std::ceil(clocks.size()*.9))-1)];
            BenchmarkHardwareSeries drops;drops.unit="%";
            for(const auto& p:busyClocks.points)drops.points.push_back({p.seconds,p.value?std::optional<double>(std::max(0.0,(baseline-*p.value)/baseline*100)):std::nullopt});
            const auto drop=statistics(drops,25);
            if(drop.longest>=5)add("clock/"+series.id,"attention","高负载下频率波动",series.device,
                QString("高负载样本参考频率 P90 为 %1 MHz；连续 %2 秒比该值低至少 25%。").arg(baseline,0,'f',0).arg(drop.longest,0,'f',1),
                QStringLiteral("结合温度、电源模式和功耗限制复查。频率会随负载、调度和节能策略变化，当前数据不能确认热降频。"),drop,25);
        }
    }
    if(maximumFrameMs>=100)add("frames/severe","warning","出现明显长帧",{},
        QString("最长单帧 %1 ms；超过 %2 ms 的长帧共 %3 次。").arg(maximumFrameMs,0,'f',1).arg(slowThreshold,0,'f',1).arg(slowCount),
        QStringLiteral("可点击长帧时间点检查曲线；场景切换、资源加载和着色器编译也可能产生长帧，不能直接归因于硬件。"));
    if(result.frameCount>=300 && result.averageFps>0 && result.onePercentLowFps/result.averageFps<.6)
        add("frames/consistency","attention","低帧与平均帧率差距较大",{},
            QString("平均 %1 FPS，1% Low %2 FPS，仅为平均值的 %3%。").arg(result.averageFps,0,'f',1).arg(result.onePercentLowFps,0,'f',1).arg(result.onePercentLowFps/result.averageFps*100,0,'f',0),
            QStringLiteral("建议在相同路线和设置下复测，观察帧率稳定性；单次结果不能区分后台任务、场景变化或硬件瓶颈。"));
    QStringList missing;
    for(const QString item:{QString("CPU 温度"),QString("GPU 温度"),QString("CPU 占用"),QString("GPU 占用"),QString("显存容量"),QString("负载与频率")})if(!covered.contains(item))missing.append(item);
    if(!missing.isEmpty() || session.hardwareSamplesTruncated || unavailable || incomplete)add("coverage/missing","info","部分项目无法判断",{},
        (missing.isEmpty()?QString():"缺少可用数据或足够采样时长："+missing.join("、")+"。")
            +(unavailable || incomplete?QString(" %1 项传感器无读数，%2 项采样覆盖不足。").arg(unavailable).arg(incomplete):QString())
            +(session.hardwareSamplesTruncated?QStringLiteral("硬件采样达到上限，记录不完整。"):QString()),
        QStringLiteral("缺失数据不会按零处理，也不代表硬件正常；旧记录可重新测试以补充采样。"));
    auto priority=[](const QVariant& row){const auto level=row.toMap().value("level").toString();return level=="warning"?0:level=="attention"?1:2;};
    std::stable_sort(alerts.begin(),alerts.end(),[&](const QVariant& a,const QVariant& b){return priority(a)<priority(b);});
    int warnings=0,attention=0;
    for(const auto& row:alerts){warnings+=row.toMap().value("level")=="warning";attention+=row.toMap().value("level")=="attention";}
    return {{"alerts",alerts},{"sensors",sensors},{"warnings",warnings},{"attention",attention},{"missing",missing},
        {"summary",warnings?QString("发现 %1 项异常提示，建议结合曲线复查。").arg(warnings):attention?QString("有 %1 项表现值得留意。").arg(attention)
            :covered.isEmpty()?QStringLiteral("缺少硬件监测数据，无法评估温度与负载状态。"):QStringLiteral("已覆盖的项目暂未触发持续异常参考线。")},
        {"note",QStringLiteral("全程记录分析 · CPU 90°C / GPU 核心 85°C / 显存 95°C 为参考提醒线，连续达到 5 秒才提示持续高温；并非各型号安全上限。缺值与超过 2.5 秒的采样间隔中断连续计时。频率变化和长帧不作为瓶颈或热降频的确定诊断。")}};
}
}
