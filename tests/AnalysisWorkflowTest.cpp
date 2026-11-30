#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "core/SqliteHistoryRepository.h"
#include "core/MySqlHistoryWorker.h"
#include "core/BenchmarkHistoryStore.h"
#include "core/BenchmarkOverlayReport.h"
#include "core/BenchmarkOverlaySelection.h"
#include "core/BenchmarkRunContext.h"
#include "overlay/GlobalHotkeyManager.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <QThread>
#include <functional>
#include <iostream>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

static BenchmarkSession fixture(int day,double ms,const QString& game="测试游戏") {
    BenchmarkSession s;s.gameName=game;s.testTime=QDateTime::fromString(QString("2026-10-%1T12:00:00.123Z").arg(day,2,10,QChar('0')),Qt::ISODateWithMs);
    s.resolution="2560x1440";s.graphicsPreset="Ultra";s.cpuName="CPU";s.gpuName="GPU";s.rayTracingPreset="Off";s.upscalingMethod="Off";s.upscalingQualityMode="Off";
    for(int i=0;i<100;++i)s.frames.push_back({double(i),ms});s.result=BenchmarkAnalyzer().analyze(s.frames);
    s.hardwareSeries={{"temperature","Test GPU","GPU温度","temperature",QString::fromUtf8("°C"),{{0,40},{.5,std::nullopt},{1,80}}}};return s;
}
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);std::cout<<std::unitbuf;int failures=0;
    auto check=[&](bool ok,const char* text){std::cout<<(ok?"PASS ":"FAIL ")<<text<<std::endl;failures+=!ok;};
    auto wait=[](const std::function<bool()>& ready){QElapsedTimer t;t.start();while(!ready()&&t.elapsed()<8000){QCoreApplication::processEvents();QThread::msleep(5);}return ready();};
    const auto a=fixture(1,10),b=fixture(2,20),other=fixture(3,15,"其他游戏"),c=fixture(4,40);
    const auto aid=BenchmarkHistoryStore::fingerprint(a),bid=BenchmarkHistoryStore::fingerprint(b),cid=BenchmarkHistoryStore::fingerprint(c);
    QTemporaryDir temporary;const auto path=temporary.filePath("history.sqlite");SqliteHistoryRepository repository;QString error;
    check(repository.open(path,&error),"existing local schema opens with additive context table");
    check(repository.save(a)&&repository.save(b)&&repository.save(other),"fixtures save through strict original session validation");
    const auto original=repository.loadPayload(aid);
    const QString group="驱动对照 %_'";
    check(repository.updateNotes(aid,group,"地图 · 中文备注")&&repository.updateNotes(bid,group,"另一次运行"),"notes and exact group names persist without SQL wildcard semantics");
    check(repository.runContext(aid).value("notes")=="地图 · 中文备注"&&repository.loadPayload(aid)==original,"editing local attachment leaves original payload and fingerprint unchanged");
    BenchmarkHistoryQuery filter;filter.group=group;auto page=repository.page(filter);
    check(page.total==2&&page.contexts.value(aid).toMap().value("group")==group&&page.groups.contains(group),"history group filtering and row context are returned together");
    const auto stats=repository.groupStatistics(a.gameName,group);
    check(stats.value("count").toInt()==2&&stats.value("fps").toDouble()==75&&stats.value("standardDeviation").toDouble()==25,"repeat-run statistics calculate actual group mean and population deviation");
    repository.updateNotes(BenchmarkHistoryStore::fingerprint(other),group,"其他游戏同名分组");
    check(repository.groupStatistics(a.gameName,group).value("count").toInt()==2,"group aggregates never mix different games");
    filter.exactGameKey=BenchmarkHistoryStore::gameKey(a.gameName);
    check(repository.page(filter).total==2,"reference catalog supports exact same-game filtering");
    filter.exactGameKey=BenchmarkHistoryStore::gameKey(other.gameName);
    check(repository.page(filter).total==1,"changing exact game invalidates the cached history count");
    filter.exactGameKey.clear();
    repository.setTrashed(bid,true);
    check(repository.groupStatistics(a.gameName,group).value("count").toInt()==1&&repository.page(filter).total==2,"group count excludes trash while another game's group remains filterable");
    repository.setTrashed(bid,false);
    check(repository.groupStatistics(a.gameName,group).value("count").toInt()==2,"restoring history restores group statistics");
    check(!repository.updateNotes(aid,QString(81,'a'),"bad")&&repository.runContext(aid).value("notes")=="地图 · 中文备注","invalid annotation edit retains saved content");
    repository.close();check(repository.open(path)&&repository.runContext(aid).value("group")==group,"annotations survive database reopen");repository.close();
    const auto report=BenchmarkOverlayReport::build({a,b});
    check(report.value("overlays").toList().size()==2&&report.value("curve").toMap().value("right").toDouble()>1.99,"different-duration runs share a seconds axis without extending the shorter data");
    const auto lines=report.value("overlays").toList();const auto shorter=lines.first().toMap().value("curve").toMap().value("points").toList();
    check(shorter.last().toMap().value("x").toDouble()<1.001,"short curve stops at its actual recorded end");
    const auto plots=report.value("hardwarePlots").toList();QVariantMap temperature;
    for(const auto& plot:plots)if(plot.toMap().value("group")=="temperature")temperature=plot.toMap().value("series").toList().first().toMap();
    check(temperature.value("overlays").toList().size()==2,"matching hardware device metric and unit overlay together");
    const auto hs=temperature.value("curve").toMap().value("statistics").toMap();
    check(hs.value("minimum").toDouble()==40&&hs.value("maximum").toDouble()==80&&hs.value("average").toDouble()==60,"hardware reference lines use actual valid samples and ignore missing values");
    auto different=b;different.hardwareSeries.front().device="Different GPU";
    const auto deviceReport=BenchmarkOverlayReport::build({a,different});
    for(const auto& plot:deviceReport.value("hardwarePlots").toList())if(plot.toMap().value("group")=="temperature")check(plot.toMap().value("series").toList().size()==2,"different hardware is not silently merged into one sensor curve");
    auto withIds=[](QVariantMap raw) {auto rows=raw.value("overlayRecords").toList();for(int i=0;i<rows.size();++i){auto row=rows[i].toMap();row["id"]=QString::number(i);rows[i]=row;}raw["overlayRecords"]=rows;return raw;};
    auto temperatureRow=[](const QVariantMap& raw) {for(const auto& v:raw.value("hardwarePlots").toList())if(v.toMap().value("group")=="temperature")return v.toMap().value("series").toList().first().toMap();return QVariantMap{};};
    const QVariantMap temperatureChoice{{"temperature|temperature",QStringList{"1"}}};
    auto noHardware=b;noHardware.hardwareSeries.clear();
    const auto missing=temperatureRow(BenchmarkOverlaySelection::display(withIds(BenchmarkOverlayReport::build({a,noHardware})),temperatureChoice));
    check(missing.value("overlays").toList().isEmpty()&&!missing.value("overlayNotice").toString().isEmpty(),"missing hardware reference keeps the original single curve and explains why no overlay is available");
    const auto collided=temperatureRow(BenchmarkOverlaySelection::display(withIds(deviceReport),temperatureChoice));
    check(collided.value("overlays").toList().isEmpty()&&!collided.value("overlayNotice").toString().isEmpty(),"reused sensor ID on a different device cannot replace the primary metric with a foreign single curve");
    auto variable=a;for(int i=0;i<100;++i)variable.frames[i].frameTimeMs=i%2?30:10;
    const auto refs=BenchmarkReport::build(variable).value("curve").toMap().value("statistics").toMap();
    check(std::abs(refs.value("average").toDouble()-50)<1e-8&&refs.value("minimum").toDouble()>33&&refs.value("maximum").toDouble()==100,"FPS average reference is frame-count over duration rather than arithmetic mean of FPS points");
    MySqlHistoryWorker worker(false,nullptr,path);check(wait([&]{return worker.isLocalReady();}),"background worker initializes migrated local storage");
    QVariantList events={QVariantMap{{"seconds",0.0},{"frameSeconds",0.0},{"kind","record_start"},{"label","开始"}},QVariantMap{{"seconds",1.0},{"frameSeconds",.8},{"kind","focus_lost"},{"label","切出游戏"}}};
    bool saved=false,saveOk=false;QObject::connect(&worker,&MySqlHistoryWorker::saveFinished,&app,[&](bool ok,const QString&){saved=true;saveOk=ok;});
    worker.save(c,{{"group",group},{"notes","快捷录制备注"},{"events",events}});
    check(wait([&]{return saved;})&&saveOk,"capture snapshot and event attachment save in the background transaction");
    saved=false;worker.save(fixture(5,25),BenchmarkRunContext::normalized({}));
    check(wait([&]{return saved;})&&saveOk,"recording with no optional note or group stores empty strings rather than SQL NULL");
    quint64 request=0,received=0;QVariantMap actual;QString reportError;
    QObject::connect(&worker,&MySqlHistoryWorker::reportReady,&app,[&](quint64 id,const QVariantMap& value,const QString& error){received=id;actual=value;reportError=error;});
    request=worker.report({cid});check(wait([&]{return received==request;})&&reportError.isEmpty()&&actual.value("context").toMap().value("events").toList().size()==2,"saved event timeline reopens with both wall and frame clocks");
    check(actual.value("groupStatistics").toMap().value("count").toInt()==3,"fresh raw history report includes full same-game group statistics");
    bool annotated=false;QObject::connect(&worker,&MySqlHistoryWorker::contextSaved,&app,[&](const QString& id,bool ok,const QString&){annotated=id==cid&&ok;});
    worker.annotate(cid,group,"更新后的备注");check(wait([&]{return annotated;}),"background annotation update completes");
    request=worker.report({cid});check(wait([&]{return received==request;})&&actual.value("context").toMap().value("notes")=="更新后的备注"&&actual.value("context").toMap().value("events").toList().size()==2,"editing notes preserves automatically captured timeline");
    request=worker.report({aid,bid,cid});check(wait([&]{return received==request;})&&reportError.isEmpty()&&actual.value("overlays").toList().size()==3,"real background history path loads and validates three full curves");
    check(actual.value("id")==aid && actual.value("primaryReport").toMap().value("id")==aid && actual.value("primaryReport").toMap().value("fps").toDouble()==100,"explicitly selected older primary keeps its metadata before newer references");
    const auto did=BenchmarkHistoryStore::fingerprint(fixture(5,25));
    request=worker.report({aid,bid,cid,did});check(wait([&]{return received==request;})&&reportError.isEmpty()&&actual.value("overlays").toList().size()==4,"background comparison supports more than two reference reports");
    const QVariantMap choices{{"temperature|temperature",QStringList{bid,did}}};
    const auto filtered=BenchmarkOverlaySelection::display(actual,choices);
    const auto selectedSeries=filtered.value("hardwarePlots").toList()[3].toMap().value("series").toList().first().toMap();
    const auto selectedLines=selectedSeries.value("overlays").toList();
    check(filtered.value("overlays").toList().isEmpty()&&selectedLines.size()==3&&selectedLines[1].toMap().value("sourceIndex").toInt()==1&&selectedLines[2].toMap().value("sourceIndex").toInt()==3,"metric selection keeps the exact requested source identities and leaves FPS untouched");
    check(filtered.value("fps").toDouble()==100&&filtered.value("id")==aid,"independent selections retain primary report metadata");
    request=worker.report({aid,BenchmarkHistoryStore::fingerprint(other)});check(wait([&]{return received==request;})&&!reportError.isEmpty(),"different-game overlay request reports a clear error");
    worker.shutdown();check(wait([&]{return worker.isStopped();}),"background report tasks and database shut down cleanly");
    check(!GlobalHotkeyManager::reservedRecordingShortcut("Meta+L").isEmpty()&&!GlobalHotkeyManager::reservedRecordingShortcut("Ctrl+Alt+Del").isEmpty()&&!GlobalHotkeyManager::reservedRecordingShortcut("Ctrl+F12").isEmpty(),"system-reserved and debugger combinations are detected before registration");
#ifdef Q_OS_WIN
    const bool held=RegisterHotKey(nullptr,0x46AF,MOD_CONTROL|MOD_ALT|MOD_SHIFT|MOD_NOREPEAT,VK_F8);
    check(held&&!GlobalHotkeyManager::probeRecordingShortcut("Ctrl+Alt+Shift+F8",&error)&&error.contains("占用"),"native registration probe detects an already-held key combination");
    if(held)UnregisterHotKey(nullptr,0x46AF);
    check(GlobalHotkeyManager::probeRecordingShortcut("Ctrl+Alt+Shift+F8",&error),"availability probe releases its temporary registration");
#endif
    return failures?1:0;
}
