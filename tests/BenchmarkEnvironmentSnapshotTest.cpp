#include "core/BenchmarkEnvironmentSnapshot.h"
#include "core/BenchmarkJsonExporter.h"
#include "core/BenchmarkJsonLoader.h"
#include "core/BenchmarkHistoryPage.h"
#include "core/BenchmarkSessionComparator.h"
#include "core/BenchmarkReport.h"
#include "core/BenchmarkHistoryStore.h"
#include "core/GraphicsAdapterCatalog.h"
#include "core/benchmarkanalyzer.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QtEndian>
#include <QFile>
#include <iostream>

int main(int argc,char** argv)
{
    QCoreApplication app(argc,argv);int failures=0;
    auto check=[&](bool ok,const char* text){std::cout<<(ok?"PASS ":"FAIL ")<<text<<std::endl;failures+=!ok;};
    BenchmarkSession session;session.cpuName="Snapshot CPU";
    session.resolution="Unknown";session.graphicsPreset="Unknown";session.rayTracingPreset="Unknown";
    session.upscalingMethod="Unknown";session.upscalingQualityMode="Unknown";
    const auto adapters=GraphicsAdapterCatalog::detect();session.gpuName=adapters.isEmpty()?"Unknown":adapters.front().name;
    session.gameName="Environment snapshot fixture";session.testTime=QDateTime::currentDateTimeUtc();
    session.savedGameSettings={{"@game/Frame Generation","On"},{"@source","NVIDIA App 本地缓存"},{"@cacheTime","2026-10-30T13:43:30.000Z"}};
    QElapsedTimer clock;clock.start();session.environmentSnapshot=BenchmarkEnvironmentSnapshot::capture(session);
    std::cout<<"Native snapshot elapsed ms "<<clock.elapsed()<<'\n';
    check(!session.environmentSnapshot.value("system").isEmpty() && !session.environmentSnapshot.value("capturedAt").isEmpty(),"native snapshot contains frozen operating system and timestamp");
#ifdef Q_OS_WIN
    check(!session.environmentSnapshot.value("memoryInstalled").isEmpty() && !session.environmentSnapshot.value("physicalCores").isEmpty()
        && !session.environmentSnapshot.value("refreshRate").isEmpty(),"real Windows memory core count and display data read successfully");
    if(!adapters.isEmpty())check(!session.environmentSnapshot.value("gpuDriver").isEmpty(),"driver version belongs to the selected real GPU");
#endif
    check(session.environmentSnapshot.value("frameGeneration")=="Frame Generation = On","only explicit saved frame-generation configuration is recorded");
    const auto native=session.environmentSnapshot;
    session.savedGameSettings.clear();check(BenchmarkEnvironmentSnapshot::capture(session).value("frameGeneration").isEmpty(),"GPU model never invents frame-generation support or active status");
    QByteArray module(34,0);module[0]=17;module[1]=34;qToLittleEndian<quint16>(16384,reinterpret_cast<uchar*>(module.data()+12));
    qToLittleEndian<quint16>(5600,reinterpret_cast<uchar*>(module.data()+32));module+=QByteArray(2,0);
    QByteArray smbios(8,0);qToLittleEndian<quint32>(module.size(),reinterpret_cast<uchar*>(smbios.data()+4));smbios+=module;
    auto memory=BenchmarkEnvironmentSnapshot::memoryConfiguration(smbios);
    check(memory.value("memoryModules")=="1" && memory.value("memoryRate")=="5600 MT/s","SMBIOS configured DDR transfer rate uses MT/s");
    check(BenchmarkEnvironmentSnapshot::memoryConfiguration(smbios.left(20)).isEmpty(),"incomplete firmware data does not produce guessed memory values");
    session.environmentSnapshot=native;session.frames={{0,16},{1,17}};session.result=BenchmarkAnalyzer().analyze(session.frames);
    const auto bytes=BenchmarkJsonExporter().serialize(session);BenchmarkSession loaded;
    check(BenchmarkJsonLoader().parse(bytes,loaded) && loaded.environmentSnapshot==native,"full frozen environment survives JSON roundtrip");
    check(BenchmarkHistoryStore::fingerprint(session)==BenchmarkHistoryStore::fingerprint(loaded),"unavailable nullable readings keep the same record identity after serialization");
    check(BenchmarkSummary::decode(BenchmarkSummary::metadata(bytes)).environmentSnapshot==native,"SQLite history summaries retain frozen environment for comparisons");
    check(BenchmarkReport::build(session).value("environmentSnapshot").toList().size()==native.size(),"report exposes every environment field with readable labels");
    auto older=session;older.testTime=older.testTime.addSecs(-60);older.environmentSnapshot["gpuDriver"]="previous-driver";
    auto comparison=BenchmarkSessionComparator::compare(session,{older});bool driverChange=false;
    for(const auto& row:comparison.configurations)if(row.name.contains("驱动版本"))driverChange=row.changedFromPrevious;
    check(driverChange,"same-game comparison identifies a frozen driver change");
    auto same=older;same.environmentSnapshot=native;same.environmentSnapshot["capturedAt"]="different time";same.environmentSnapshot["memoryAvailable"]="different free RAM";
    comparison=BenchmarkSessionComparator::compare(session,{same});bool spurious=false;
    for(const auto& row:comparison.configurations)spurious|=row.changedFromPrevious;
    check(!spurious,"timestamp and free-memory fluctuations do not produce configuration changes");
    auto legacy=session;legacy.environmentSnapshot.clear();
    check(BenchmarkHistoryStore::fingerprint(legacy)!=BenchmarkHistoryStore::fingerprint(session),"snapshot content participates in deduplication while empty legacy attachment stays compatible");
    if(argc==2){QFile file(QString::fromLocal8Bit(argv[1]));if(file.open(QIODevice::WriteOnly))file.write(QJsonDocument(BenchmarkEnvironmentSnapshot::json(native)).toJson());}
    return failures?1:0;
}
