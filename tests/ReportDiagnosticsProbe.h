#pragma once
#include "DiagnosticsFixture.h"

// 实际 SQLite → 后台报告 → 测试历史详情页签 → 分享图链路，使用临时历史目录。
static int reportDiagnosticsProbe(QuickWorkspaceWindow& window,QStringList& qmlProblems)
{
    int failures=0;
    auto check=[&](bool ok,const char* label){std::cout<<(ok?"PASS ":"FAIL ")<<label<<std::endl;failures+=!ok;};
    auto* experience=qobject_cast<PlayerExperience*>(window.rootObject()->property("playerExperience").value<QObject*>());
    if(!experience){check(false,"report player model exists");return 1;}
    auto wait=[&](const std::function<bool()>& ready){QElapsedTimer timer;timer.start();while(!ready() && timer.elapsed()<10000)pump(50);return ready();};
    QTemporaryDir temporary;QString captures=qEnvironmentVariable("FRAME_LAB_REPORT_CAPTURE_DIR");if(captures.isEmpty())captures=temporary.path();QDir().mkpath(captures);
    auto capture=[&](const QString& name){pump(250);check(window.grabWindow().save(QDir(captures).filePath(name+".png")),qPrintable(name));};
    auto display=[&](BenchmarkSession s){
        s.result=BenchmarkAnalyzer().analyze(s.frames);
        window.businessController()->playerHistory()->save(s);pump(150);experience->showReport(BenchmarkHistoryStore::fingerprint(s));
        const bool ready=wait([&]{return !experience->reportLoading() && experience->report().value("game")==s.gameName;});
        pump(80);if(auto* tab=visual(window.contentItem(),"quickReportTab_3"))QMetaObject::invokeMethod(tab,"clicked");pump(80);return ready;
    };
    auto fixture=diagnosticsFixture();
    const bool ready=display(fixture);check(ready,"frozen hardware fixture round trips through SQLite and report worker");
    if(!ready){window.close();pump(300);return 1;}
    const auto diagnostics=experience->report().value("diagnostics").toMap();
    check(diagnostics.value("warnings").toInt()>=3,"actual report contains CPU/GPU heat and long-frame warnings");
    check(visual(window.contentItem(),"reportDiagnostics")!=nullptr,"real report popup renders diagnostics panel");
    capture("report-diagnostics-alerts");window.resize(1080,800);capture("report-diagnostics-narrow");window.resize(1280,840);
    const auto share=QDir(captures).filePath("report-diagnostics-share.png");
    check(experience->saveReportImage(share) && QImage(share).size()==QSize(1440,900),"share image contains diagnostics in the existing export format");
    experience->zoom(10,12);check(wait([&]{return !experience->reportLoading() && experience->report().value("curve").toMap().value("left").toDouble()==10;}),"report zoom responds asynchronously");
    check(experience->report().value("diagnostics").toMap()==diagnostics,"zoom keeps full-session diagnostic evidence");
    auto noData=fixture;noData.gameName="模拟测试 · 缺失硬件采样";noData.hardwareSeries.clear();
    check(display(noData),"old record without telemetry still opens");capture("report-diagnostics-unavailable");
    auto normal=fixture;normal.gameName="模拟测试 · 常规温度";
    for(auto& row:normal.hardwareSeries)for(auto& p:row.points){if(row.group=="temperature")p.value=60;if(row.group=="cpuLoad" || row.group=="gpuLoad")p.value=35;if(row.id.endsWith("/vram"))p.value=2000;}
    for(auto& frame:normal.frames)frame.frameTimeMs=16.7;
    check(display(normal),"ordinary-temperature fixture opens");
    check(experience->report().value("diagnostics").toMap().value("warnings").toInt()==0,"ordinary hardware and stable frame times avoid warning badges");capture("report-diagnostics-normal");
    check(qmlProblems.isEmpty(),"diagnostic report has no QML binding warnings");window.close();pump(500);return failures?1:0;
}
