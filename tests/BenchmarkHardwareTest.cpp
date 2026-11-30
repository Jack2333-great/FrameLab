#include "overlay/BenchmarkHardwareRecorder.h"
#include "core/BenchmarkJsonExporter.h"
#include "core/BenchmarkJsonLoader.h"
#include "core/BenchmarkHistoryPage.h"
#include "core/BenchmarkHistoryStore.h"
#include "core/BenchmarkReport.h"
#include "core/BenchmarkProtocol.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <iostream>

int main(int argc,char** argv)
{
    QCoreApplication app(argc,argv);int failures=0;
    auto check=[&](bool ok,const char* message){std::cout<<(ok?"PASS ":"FAIL ")<<message<<'\n';if(!ok)++failures;};
    HardwareSensorSnapshot snapshot;
    auto sensor=[&](QString device,QString type,QString name,QString kind,double value,bool available=true) {
        HardwareSensorValue s;s.hardwareId=device;s.hardwareName=device;s.hardwareType=type;
        s.id=device+'/'+name;s.name=name;s.sensorType=kind;s.value=value;s.available=available;snapshot.sensors.append(s);
    };
    sensor("CPU","Cpu","CPU Total","Load",42);
    sensor("CPU","Cpu","CPU Package","Temperature",75);
    sensor("CPU","Cpu","CPU Core #1","Clock",3000);sensor("CPU","Cpu","CPU Core #2","Clock",5000);
    sensor("GPU0","GpuNvidia","GPU Core","Load",80);
    sensor("GPU0","GpuNvidia","GPU Memory Used","SmallData",4096);
    sensor("GPU0","GpuNvidia","D3D Shared Memory Used","SmallData",9000);
    sensor("GPU0","GpuNvidia","GPU Core","Temperature",65);sensor("GPU0","GpuNvidia","GPU Core","Clock",2100);
    sensor("GPU1","GpuIntel","GPU Core","Load",15);
    BenchmarkHardwareRecorder recorder;recorder.accept(snapshot,0);recorder.accept(snapshot,.2);
    check(recorder.data().size()==17 && recorder.data().front().points.size()==1,"one-second bounded sampling and distinct GPU devices");
    bool average=false,vram=false;
    for(const auto& s:recorder.data()) {
        if(s.id=="CPU/benchmark/clock")average=s.points.front().value==4000;
        if(s.id=="GPU0/benchmark/vram")vram=s.points.front().value==4096;
    }
    check(average && vram,"CPU average clocks and dedicated VRAM exclude shared memory");
    const auto baselineSnapshot=snapshot;
    sensor("CPU","Cpu","CPU Package","Power",0);sensor("CPU","Cpu","CPU Core","Voltage",1.07);
    sensor("board","SuperIO","CPU Fan","Fan",1800);sensor("board","SuperIO","Fan #2","Fan",900);
    sensor("GPU0","GpuNvidia","GPU Package","Power",91.3);sensor("GPU0","GpuNvidia","GPU Core Voltage","Voltage",0.73);
    sensor("GPU0","GpuNvidia","GPU Fan 1","Fan",0);sensor("GPU0","GpuNvidia","GPU Fan 2","Fan",1200);
    sensor("GPU0","GpuNvidia","GPU Hot Spot","Temperature",82);sensor("GPU0","GpuNvidia","GPU Memory Junction","Temperature",70);
    BenchmarkHardwareRecorder electrical;electrical.accept(snapshot,0);
    std::vector<BenchmarkHardwareSeries> electricalRoundTrip;bool electricalTruncated=false;
    const bool validElectrical=BenchmarkHardware::parse(BenchmarkHardware::serialize(electrical.data(),false),electricalRoundTrip,electricalTruncated);
    auto reading=[&](const QString& key)->std::optional<double> {
        for(const auto& row:electricalRoundTrip)if(row.id==key)return row.points.front().value;
        return std::nullopt;
    };
    check(validElectrical && !reading("CPU/benchmark/power") && reading("CPU/benchmark/voltage")==1.07
        && !reading("CPU/benchmark/fan/board/CPU Fan") && !reading("CPU/benchmark/fan/board/Fan #2")
        && reading("GPU0/benchmark/power")==91.3 && reading("GPU0/benchmark/voltage")==.73
        && !reading("GPU0/benchmark/fan/GPU0/GPU Fan 1") && !reading("GPU0/benchmark/fan/GPU0/GPU Fan 2")
        && !reading("GPU0/benchmark/hotspot") && reading("GPU0/benchmark/memory-temperature")==70,
        "power and voltage retain their values, while retired fan and hotspot channels are not recorded");
    snapshot=baselineSnapshot;
    auto withCapacity=snapshot;sensor("GPU0","GpuNvidia","GPU Memory Total","SmallData",8192);
    BenchmarkHardwareRecorder capacityRecorder;capacityRecorder.accept(snapshot,0);bool capacity=false;
    for(const auto& row:capacityRecorder.data())if(row.id=="GPU0/benchmark/vram-capacity")capacity=row.points.front().value==8192;
    check(capacity,"dedicated VRAM capacity is recorded without counting shared memory");
    snapshot=withCapacity;
    auto missing=snapshot;for(auto& s:missing.sensors)if(s.hardwareId=="CPU")s.available=false;
    HardwareSensorSnapshot fallback=missing;
    auto clock=missing.sensors[2];clock.name="CPU Actual Frequency";clock.available=true;clock.value=4321;
    auto coreTemperature=missing.sensors[1];coreTemperature.name="Core Max";coreTemperature.available=true;coreTemperature.value=78;
    fallback.sensors.append(clock);fallback.sensors.append(coreTemperature);
    BenchmarkHardwareRecorder fallbackRecorder;fallbackRecorder.accept(fallback,0);
    bool fallbackClock=false,fallbackTemperature=false;
    for(const auto& row:fallbackRecorder.data()) {
        if(row.id=="CPU/benchmark/clock")fallbackClock=row.points.front().value==4321;
        if(row.id=="CPU/benchmark/temperature")fallbackTemperature=row.points.front().value==78;
    }
    check(fallbackClock && fallbackTemperature,"actual frequency and real temperature may fall back when preferred sensors are unavailable");
    auto platformTemperature=coreTemperature;
    platformTemperature.name="CPU Temperature (Intel IPF)";platformTemperature.value=81;
    fallback.sensors.append(platformTemperature);
    BenchmarkHardwareRecorder platformRecorder;platformRecorder.accept(fallback,0);
    platformTemperature=missing.sensors[1];platformTemperature.available=true;
    fallback.sensors[1]=platformTemperature;
    platformRecorder.accept(fallback,1);
    bool platformTemperatureOrder=false;
    for(const auto& series:platformRecorder.data())if(series.id=="CPU/benchmark/temperature")
        platformTemperatureOrder=series.points[0].value==81 && series.points[1].value==75;
    check(platformTemperatureOrder,"use Intel IPF when CPU Package is missing and prefer valid CPU Package when it returns");
    recorder.accept(missing,1);recorder.accept(snapshot,2);recorder.accept(snapshot,12);
    BenchmarkSession session;session.gameName="Hardware fixture";session.testTime=QDateTime::currentDateTime();
    session.frames={{0,10},{1,20},{2,450}};session.result=BenchmarkAnalyzer().analyze(session.frames);
    session.dataSource=BenchmarkDataSource::PresentMon;session.formatVersion=BenchmarkFormat::CurrentSchemaVersion;
    session.clientVersion=BenchmarkFormat::ClientVersion;session.analyzerVersion=BenchmarkFormat::AnalyzerVersion;
    BenchmarkProtocol::stampCurrent(session);session.captureWallDurationMs=12000;session.hardwareSeries=recorder.take();
    const auto bytes=BenchmarkJsonExporter().serialize(session);BenchmarkSession loaded;
    check(BenchmarkJsonLoader().parse(bytes,loaded) && loaded.hardwareSeries.size()==session.hardwareSeries.size(),"hardware JSON round trip");
    check(!loaded.hardwareSeries.front().points[1].value,"missing values survive save/load without becoming zero");
    const auto report=BenchmarkReport::build(loaded);const auto fps=report.value("curve").toMap();
    check(fps.value("unit")=="FPS" && fps.value("points").toList().front().toMap().value("y").toDouble()==100,"FPS conversion uses original frame intervals");
    const auto plots=report.value("hardwarePlots").toList();
    const auto cpuCurve=plots.front().toMap().value("series").toList().front().toMap().value("curve").toMap();
    int gaps=0;for(const auto& p:cpuCurve.value("points").toList())if(!p.toMap().value("y").isValid())++gaps;
    check(plots.size()==7 && plots.last().toMap().value("group")==QStringLiteral("voltage") && gaps>=2,
        "hardware report exposes all groups, preserves missing readings and keeps six-second outages");
    const auto zoom=BenchmarkReport::build(loaded,{},1,2).value("hardwarePlots").toList().front().toMap().value("series").toList().front().toMap().value("curve").toMap();
    bool bounded=true;for(const auto& p:zoom.value("points").toList())bounded&=p.toMap().value("x").toDouble()>=1 && p.toMap().value("x").toDouble()<=2;
    check(bounded && zoom.value("right").toDouble()==2,"hardware zoom retains sample time and bounds");
    auto root=QJsonDocument::fromJson(bytes).object();root.remove("hardware");
    check(BenchmarkJsonLoader().parse(QJsonDocument(root).toJson(),loaded) && loaded.hardwareSeries.empty(),"old files remain readable with empty hardware charts");
    check(!QJsonDocument::fromJson(BenchmarkSummary::metadata(bytes)).object().contains("hardware"),"history summaries never copy full telemetry arrays");
    auto baseline=session;baseline.hardwareSeries.clear();
    check(BenchmarkHistoryStore::fingerprint(session)==BenchmarkHistoryStore::fingerprint(baseline),"optional telemetry preserves old frame-based history identities");
    auto bad=BenchmarkHardware::serialize(session.hardwareSeries,false);auto rows=bad.value("series").toArray();
    rows.append(rows.first());bad["series"]=rows;std::vector<BenchmarkHardwareSeries> output;bool truncated=false;
    check(!BenchmarkHardware::parse(bad,output,truncated),"duplicate sensor identities rejected");
    bad=BenchmarkHardware::serialize(session.hardwareSeries,false);rows=bad.value("series").toArray();
    auto row=rows[0].toObject();row["points"]=QJsonArray{QJsonArray{2,50},QJsonArray{1,60}};rows[0]=row;bad["series"]=rows;
    check(!BenchmarkHardware::parse(bad,output,truncated),"out-of-order sample timestamps rejected");
    row["points"]=QJsonArray{QJsonArray{0,101}};rows[0]=row;bad["series"]=rows;
    check(!BenchmarkHardware::parse(bad,output,truncated),"invalid load percentage rejected");
    root=QJsonDocument::fromJson(bytes).object();root["hardware"]=bad;loaded.gameName="unchanged";
    check(!BenchmarkJsonLoader().parse(QJsonDocument(root).toJson(),loaded) && loaded.gameName=="unchanged","invalid telemetry cannot partially overwrite caller session");
    BenchmarkHardwareRecorder limited;HardwareSensorSnapshot many;
    for(int i=0;i<40;++i){auto s=snapshot.sensors.front();s.hardwareId=QString::number(i);many.sensors.append(s);}
    limited.accept(many,0);
    check(limited.isTruncated() && limited.data().size()<=BenchmarkHardware::MaximumSeries,"sensor count is bounded and truncation is explicit");
    return failures?1:0;
}
