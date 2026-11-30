#pragma once
#include "core/BenchmarkSession.h"

// 仅用于测试及截图，不写入用户历史；覆盖温度、负载、显存及频率提示。
inline BenchmarkSession diagnosticsFixture()
{
    BenchmarkSession s;s.gameName="模拟测试 · 性能报告";s.resolution="2560x1440";s.graphicsPreset="High";
    s.cpuName="测试 CPU";s.gpuName="测试 GPU";s.testTime=QDateTime::currentDateTime();s.captureWallDurationMs=30000;
    s.rayTracingPreset="Off";s.upscalingMethod="Off";s.upscalingQualityMode="Off";
    for(int i=0;i<1800;++i)s.frames.push_back({double(i),i==1000?180.0:16.7});
    auto series=[&](const QString& id,const QString& device,const QString& label,const QString& group,const QString& unit,double value) {
        BenchmarkHardwareSeries row{id,device,label,group,unit,{}};
        for(int i=0;i<=30;++i)row.points.push_back({double(i),value});
        s.hardwareSeries.push_back(row);
    };
    series("CPU/benchmark/temperature",s.cpuName,"CPU 温度","temperature",QString::fromUtf8("°C"),96);
    series("GPU/benchmark/temperature",s.gpuName,"GPU 核心温度","temperature",QString::fromUtf8("°C"),88);
    series("CPU/benchmark/load",s.cpuName,"CPU 总占用","cpuLoad","%",92);
    series("GPU/benchmark/load",s.gpuName,"GPU 核心占用","gpuLoad","%",98);
    series("GPU/benchmark/vram",s.gpuName,"专用显存占用","vram","MiB",7800);
    series("GPU/benchmark/vram-capacity",s.gpuName,"专用显存容量","vram","MiB",8192);
    series("GPU/benchmark/clock",s.gpuName,"GPU 核心频率","clock","MHz",2100);
    for(auto& row:s.hardwareSeries)if(row.group=="clock")for(auto& p:row.points)if(p.seconds>=18)p.value=1300;
    return s;
}
