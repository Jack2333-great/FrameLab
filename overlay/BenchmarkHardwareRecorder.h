#pragma once
#include "OverlayTypes.h"
#include "core/BenchmarkHardwareData.h"
#include <QMap>
#include <algorithm>

// 共用现有只读传感器快照；独立于用户在悬浮窗勾选了哪些显示项。
class BenchmarkHardwareRecorder {
public:
    void clear() { series.clear();lastSeconds=-1;pointCount=0;truncated=false; }
    void accept(const HardwareSensorSnapshot& snapshot,double seconds)
    {
        if(!std::isfinite(seconds) || seconds<0 || seconds>86400 || (lastSeconds>=0 && seconds-lastSeconds<1))return;
        lastSeconds=seconds;
        QMap<QString,QVector<HardwareSensorValue>> devices;
        for(const auto& s:snapshot.sensors) if(s.hardwareType=="Cpu" || s.hardwareType.startsWith("Gpu"))devices[s.hardwareId].append(s);
        QSet<QString> touched;
        auto add=[&](const QString& id,const QString& device,const QString& label,const QString& group,const QString& unit,std::optional<double> value) {
            auto found=std::find_if(series.begin(),series.end(),[&](const auto& s){return s.id==id;});
            if(found==series.end()) {
                if(series.size()>=BenchmarkHardware::MaximumSeries){truncated=true;return;}
                series.push_back({id,device,label,group,unit,{}});found=std::prev(series.end());
            }
            touched.insert(id);
            if(pointCount>=BenchmarkHardware::MaximumPoints){truncated=true;return;}
            if(value && !BenchmarkHardware::validValue(*value,unit))value.reset();
            found->points.push_back({seconds,value});++pointCount;
        };
        for(auto it=devices.cbegin();it!=devices.cend();++it) {
            const auto& values=it.value();if(values.isEmpty())continue;
            const bool cpu=values.front().hardwareType=="Cpu";
            const QString device=values.front().hardwareName;
            auto find=[&](const QString& type,const QStringList& names,bool positive=false)->const HardwareSensorValue* {
                const HardwareSensorValue* first=nullptr;
                for(const auto& name:names)for(const auto& s:values) if(s.sensorType==type && s.name.compare(name,Qt::CaseInsensitive)==0) {
                    if(s.available && std::isfinite(s.value) && (!positive || s.value>0))return &s;
                    if(!positive && !first)first=&s;
                }
                return first;
            };
            auto metric=[&](const QString& key,const QString& label,const QString& group,const QString& unit,const HardwareSensorValue* value) {
                add(it.key()+"/benchmark/"+key,device,label,group,unit,
                    value && value->available ? std::optional<double>(value->value) : std::nullopt);
            };
            const QString component=cpu?QStringLiteral("CPU"):QStringLiteral("GPU");
            // 功耗或电压的零值可能来自尚未初始化的通道。
            const auto* power=cpu?find("Power",{"CPU Package"},true)
                :find("Power",{"GPU Total Board Power","GPU Package","GPU Power","GPU PPT","GPU ASIC"},true);
            const auto* voltage=cpu?find("Voltage",{"CPU Core","CPU Core Voltage","CPU Core (SVI2 TFN)","CPU Core (SVI3 TFN)"},true)
                :find("Voltage",{"GPU Core Voltage","GPU Core"},true);
            metric("power",component+QStringLiteral(" 功耗"),"power","W",power);
            // VID 属于目标电压。只从标明核心电压的传感器取样。
            metric("voltage",component+QStringLiteral(" 核心电压"),"voltage","V",voltage);
            if(cpu) {
                metric("load","CPU 总占用","cpuLoad","%",find("Load",{"CPU Total"}));
                metric("temperature","CPU 温度","temperature",QString::fromUtf8("°C"),
                    find("Temperature",{"CPU Package","CPU Temperature (Intel IPF)","Core Max","Core Average"}));
                double sum=0;int count=0;
                for(const auto& s:values) if(s.sensorType=="Clock" && s.name.contains("Core",Qt::CaseInsensitive)
                    && s.available && std::isfinite(s.value) && s.value>0){sum+=s.value;++count;}
                const auto* systemClock=find("Clock",{"CPU Actual Frequency"});
                const auto actualClock=count ? std::optional<double>(sum/count)
                    : systemClock && systemClock->available ? std::optional<double>(systemClock->value) : std::nullopt;
                add(it.key()+"/benchmark/clock",device,"CPU 实际频率","clock","MHz",actualClock);
            } else {
                metric("load","GPU 核心占用","gpuLoad","%",find("Load",{"GPU Core","D3D 3D"}));
                const auto* used=find("SmallData",{"GPU Memory Used","D3D Dedicated Memory Used"});
                metric("vram","专用显存占用","vram","MiB",used);
                // 容量来自同一设备的专用显存传感器；没有容量就不计算占用比例。
                if(const auto* capacity=find("SmallData",{"GPU Memory Total","D3D Dedicated Memory Total"}))
                    metric("vram-capacity","专用显存容量","vram","MiB",capacity);
                metric("temperature","GPU 核心温度","temperature",QString::fromUtf8("°C"),find("Temperature",{"GPU Core"}));
                metric("clock","GPU 核心频率","clock","MHz",find("Clock",{"GPU Core"}));
                if(const auto* memory=find("Temperature",{"GPU Memory Junction"}))metric("memory-temperature","显存温度","temperature",QString::fromUtf8("°C"),memory);
                if(const auto* memory=find("Clock",{"GPU Memory"}))metric("memory-clock","显存频率","clock","MHz",memory);
            }
        }
        // 传感器/设备消失也留下空点，避免把失联两侧的读数连成虚假的连续线。
        for(auto& s:series)if(!touched.contains(s.id)) {
            if(pointCount>=BenchmarkHardware::MaximumPoints){truncated=true;break;}
            s.points.push_back({seconds,std::nullopt});++pointCount;
        }
    }
    std::vector<BenchmarkHardwareSeries> take() { return std::move(series); }
    bool isTruncated() const { return truncated; }
    double lastSampleSeconds() const { return lastSeconds; }
    const std::vector<BenchmarkHardwareSeries>& data() const { return series; }
private:
    std::vector<BenchmarkHardwareSeries> series;
    double lastSeconds=-1;size_t pointCount=0;bool truncated=false;
};
