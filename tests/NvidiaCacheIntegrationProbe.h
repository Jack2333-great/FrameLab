#pragma once
#include "core/BenchmarkJsonExporter.h"
#include "core/BenchmarkJsonLoader.h"
#include "core/BenchmarkProtocol.h"
#include "core/BenchmarkHistoryStore.h"
#include "core/benchmarkanalyzer.h"
#include "core/DetailedGameSettings.h"
#include "core/BenchmarkEnvironmentSnapshot.h"
#include "ui/PlayerExperience.h"

// 显式手工验收入口：真实 NvApp 缓存 → 正式界面 → 临时历史/报告；帧数据明确标记为模拟。
static int nvidiaCacheIntegrationProbe(QuickWorkspaceWindow& workspace,const QString& target,const QString& captures)
{
    int failures=0;
    auto check=[&](bool ok,const char* message){std::cout<<(ok?"PASS ":"FAIL ")<<message<<std::endl;failures+=!ok;};
    auto wait=[&](const std::function<bool()>& ready){QElapsedTimer clock;clock.start();while(!ready() && clock.elapsed()<15000){QApplication::processEvents();QThread::msleep(10);}return ready();};
    auto* controller=workspace.businessController();
    auto* environment=controller->findChild<BenchmarkEnvironmentWidget*>();
    auto* experience=qobject_cast<PlayerExperience*>(workspace.rootObject()->property("playerExperience").value<QObject*>());
    if(!environment || !experience)return 1;
    auto starting=environment->snapshot();starting.gameName="Unknown";starting.resolution="Unknown";
    starting.graphicsPreset="Unknown";starting.savedGameSettings.clear();
    environment->setSession(starting);environment->detectGameConfiguration(target);
    check(wait([&]{return !environment->isConfigurationPending();}),"real NVIDIA App cache read completes asynchronously");
    const auto frozen=environment->snapshot();const auto raw=DetailedGameSettings::raw(frozen.savedGameSettings);
    check(raw.size()>=13 && frozen.savedGameSettings.value("@source")=="NVIDIA App 本地缓存",
          "production detector obtains real per-option NVIDIA cache values");
    const auto configuration=environment->configurationSnapshot();
    check(configuration.value("detailed").toBool() && configuration.value("rows").toList().size()==raw.size()
          && environment->findChild<QLineEdit*>("environmentPresetEdit")->isHidden(),
          "production configuration displays detailed rows and hides the aggregate preset input");
    QDir().mkpath(captures);
    std::function<QQuickItem*(QQuickItem*)> page=[&](QQuickItem* item)->QQuickItem* {
        if(item->objectName()=="workspaceGameTestContent")return item;
        for(auto* child:item->childItems())if(auto* found=page(child))return found;
        return nullptr;
    };
    if(auto* content=page(workspace.contentItem()))content->setProperty("currentTab",2);
    workspace.businessBridge()->refresh();
    QEventLoop settle;QTimer::singleShot(800,&settle,&QEventLoop::quit);settle.exec();
    check(workspace.grabWindow().save(QDir(captures).filePath("nvapp-configuration-wide.png")),"real cache configuration screenshot saved");
    workspace.resize(1080,800);QEventLoop narrow;QTimer::singleShot(400,&narrow,&QEventLoop::quit);narrow.exec();
    check(workspace.grabWindow().save(QDir(captures).filePath("nvapp-configuration-narrow.png")),"narrow detailed settings screenshot saved");
    auto record=frozen;record.gameName+=" · 配置读取验证（模拟帧）";
    record.environmentSnapshot=BenchmarkEnvironmentSnapshot::capture(record);
    record.dataSource=BenchmarkDataSource::DevelopmentSimulation;
    record.formatVersion=BenchmarkFormat::CurrentSchemaVersion;record.clientVersion=BenchmarkFormat::ClientVersion;
    record.analyzerVersion=BenchmarkFormat::AnalyzerVersion;BenchmarkProtocol::stampCurrent(record);
    for(int i=0;i<1200;++i)record.frames.push_back({double(i),16.7});
    record.result=BenchmarkAnalyzer().analyze(record.frames);
    QTemporaryDir roundtrip;const auto json=roundtrip.filePath("snapshot.json");BenchmarkSession loaded;
    check(BenchmarkJsonExporter().exportSession(record,json) && BenchmarkJsonLoader().loadSession(json,loaded)
          && loaded.savedGameSettings==frozen.savedGameSettings && loaded.environmentSnapshot==record.environmentSnapshot,"full detailed configuration and system environment survive JSON roundtrip");
    check(BenchmarkHistoryStore::fingerprint(record)==BenchmarkHistoryStore::fingerprint(loaded),"frozen environment preserves record identity after export and load");
    bool saved=false,saveOk=false;
    auto* history=controller->playerHistory();
    const auto connection=QObject::connect(history,&MySqlHistoryWorker::saveFinished,history,[&](bool ok,const QString&){saved=true;saveOk=ok;});
    history->save(record);check(wait([&]{return saved;}) && saveOk,"detailed configuration saves through actual SQLite worker");
    QObject::disconnect(connection);
    experience->showReport(BenchmarkHistoryStore::fingerprint(record));
    check(wait([&]{return !experience->reportLoading() && experience->report().value("game")==record.gameName;})
          && experience->report().value("savedGameSettings").toList().size()>=raw.size(),
          "frozen detailed configuration reopens in the actual report");
    check(experience->report().value("environmentSnapshot").toList().size()==record.environmentSnapshot.size(),"all frozen environment fields reopen from actual SQLite history");
    auto* reportSheet=workspace.rootObject()->findChild<QObject*>("quickPlayerSheet");
    if(reportSheet)reportSheet->setProperty("environmentExpanded",true);
    QEventLoop expanded;QTimer::singleShot(250,&expanded,&QEventLoop::quit);expanded.exec();
    if(auto* scroll=workspace.rootObject()->findChild<QObject*>("playerReportScroll")) {
        if(auto* flick=qobject_cast<QQuickItem*>(scroll->property("contentItem").value<QObject*>())) {
            auto* card=workspace.rootObject()->findChild<QQuickItem*>("quickReportEnvironmentSnapshot");
            const double maximum=qMax(0.0,flick->property("contentHeight").toDouble()-flick->property("height").toDouble());
            if(card)flick->setProperty("contentY",qBound(0.0,card->mapToItem(flick,QPointF()).y()+flick->property("contentY").toDouble(),maximum));
        }
    }
    QEventLoop reportWait;QTimer::singleShot(400,&reportWait,&QEventLoop::quit);reportWait.exec();
    check(workspace.grabWindow().save(QDir(captures).filePath("nvapp-report.png")),"detailed report screenshot saved");
    const auto share=QDir(captures).filePath("nvapp-share.png");
    check(experience->saveReportImage(share) && QImage(share).height()>900,"share export includes the full detailed settings table");
    environment->setSession(BenchmarkSession{});
    check(frozen.savedGameSettings==loaded.savedGameSettings && environment->snapshot().savedGameSettings.isEmpty(),
          "later editor changes do not modify the frozen stored configuration");
    return failures?1:0;
}
