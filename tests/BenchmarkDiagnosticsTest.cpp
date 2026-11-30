#include "core/BenchmarkDiagnostics.h"
#include "DiagnosticsFixture.h"
#include <QCoreApplication>
#include <iostream>
#include <limits>

int main(int argc,char** argv)
{
    QCoreApplication app(argc,argv);int failures=0;
    auto check=[&](bool ok,const char* label){std::cout<<(ok?"PASS ":"FAIL ")<<label<<'\n';failures+=!ok;};
    BenchmarkResult result;result.frameCount=1800;result.averageFps=60;result.onePercentLowFps=55;
    auto analyze=[&](const BenchmarkSession& s){return BenchmarkDiagnostics::build(s,result,1,50,180);};
    auto alert=[](const QVariantMap& d,const QString& code){for(const auto& row:d.value("alerts").toList())if(row.toMap().value("code")==code)return row.toMap();return QVariantMap{};};
    auto s=diagnosticsFixture();auto d=analyze(s);
    check(alert(d,"temperature/CPU/benchmark/temperature").value("level")=="warning","sustained CPU temperature produces warning");
    check(alert(d,"temperature/GPU/benchmark/temperature").value("level")=="warning","sustained GPU temperature produces warning");
    check(alert(d,"temperature/CPU/benchmark/temperature").value("longestSeconds").toDouble()==30,"temperature evidence counts adjacent observed seconds");
    check(alert(d,"load/GPU/benchmark/load").value("level")=="info","GPU full utilization is informational rather than a failure");
    check(alert(d,"vram/GPU/benchmark/vram").value("peak").toDouble()>95,"VRAM pressure uses dedicated capacity of the same GPU");
    check(!alert(d,"clock/GPU/benchmark/clock").isEmpty(),"sustained high-load relative clock drop is explained");
    check(d.value("missing").toStringList().isEmpty(),"complete fixture covers all six categories");
    auto spike=s;spike.hardwareSeries.resize(1);for(auto& p:spike.hardwareSeries[0].points)p.value=p.seconds==10?110:60;
    check(alert(analyze(spike),"temperature/CPU/benchmark/temperature").value("level")=="info","isolated hot spike is not sustained overheating");
    auto missing=s;missing.hardwareSeries.resize(1);missing.hardwareSeries[0].points={{0,100},{1,100},{2,std::nullopt},{30,100},{31,100}};
    check(alert(analyze(missing),"temperature/CPU/benchmark/temperature").value("level")=="info","missing sample and long gap cannot fabricate sustained heat");
    missing.hardwareSeries[0].points={{0,100},{10,100},{20,100}};
    check(alert(analyze(missing),"temperature/CPU/benchmark/temperature").value("longestSeconds").toDouble()==0,"sparse readings do not count unobserved gaps");
    check(analyze(missing).value("missing").toStringList().contains("CPU 温度"),"sparse temperature cannot be declared fully checked");
    auto boundary=s;boundary.hardwareSeries.resize(1);boundary.hardwareSeries[0].points.clear();
    for(int i=0;i<=5;++i)boundary.hardwareSeries[0].points.push_back({double(i),90});
    check(alert(analyze(boundary),"temperature/CPU/benchmark/temperature").value("level")=="warning","exactly five observed seconds at threshold is sustained");
    boundary.hardwareSeries[0].points.pop_back();
    check(alert(analyze(boundary),"temperature/CPU/benchmark/temperature").value("level")=="info","four observed seconds remains a short excursion");
    auto noCapacity=s;noCapacity.hardwareSeries.erase(noCapacity.hardwareSeries.begin()+5);
    check(alert(analyze(noCapacity),"vram/GPU/benchmark/vram").isEmpty(),"absolute VRAM MiB alone does not infer pressure");
    auto otherGpu=s;otherGpu.hardwareSeries[5].id="OtherGPU/benchmark/vram-capacity";
    check(alert(analyze(otherGpu),"vram/GPU/benchmark/vram").isEmpty(),"different GPUs cannot share capacity evidence");
    auto unsynced=s;for(auto& p:unsynced.hardwareSeries[5].points)p.seconds+=.2;
    check(alert(analyze(unsynced),"vram/GPU/benchmark/vram").isEmpty(),"VRAM samples must align with capacity samples");
    auto idle=s;for(auto& row:idle.hardwareSeries)if(row.group=="gpuLoad")for(auto& p:row.points)p.value=10;
    check(alert(analyze(idle),"clock/GPU/benchmark/clock").isEmpty(),"idle frequency reduction does not produce a clock warning");
    auto invalid=s;invalid.hardwareSeries.resize(1);for(auto& p:invalid.hardwareSeries[0].points)p.value=std::numeric_limits<double>::quiet_NaN();
    check(alert(analyze(invalid),"temperature/CPU/benchmark/temperature").isEmpty(),"non-finite temperature is unavailable rather than hot");
    for(auto& p:invalid.hardwareSeries[0].points)p.value=500;
    check(alert(analyze(invalid),"temperature/CPU/benchmark/temperature").isEmpty(),"implausible temperature does not create an overheating diagnosis");
    BenchmarkSession old;const auto oldReport=analyze(old);
    check(oldReport.value("missing").toStringList().size()==6 && oldReport.value("summary").toString().contains("异常"),"missing telemetry is explicit even when frame-time warning exists");
    auto normal=s;for(auto& row:normal.hardwareSeries)for(auto& p:row.points) {
        if(row.group=="temperature")p.value=60;if(row.group=="gpuLoad" || row.group=="cpuLoad")p.value=30;
        if(row.id.endsWith("/vram"))p.value=2000;
    }
    const auto healthy=BenchmarkDiagnostics::build(normal,result,0,50,17);
    check(healthy.value("warnings").toInt()==0 && healthy.value("attention").toInt()==0,"ordinary readings do not create thermal/load/VRAM false alarms");
    check(!alert(d,"frames/severe").isEmpty(),"severe long frame is visible independently of telemetry");
    result.onePercentLowFps=20;
    check(!alert(analyze(s),"frames/consistency").isEmpty(),"poor low-FPS consistency is explained");
    return failures?1:0;
}
