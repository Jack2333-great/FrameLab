#include "core/BenchmarkReport.h"
#include "core/BenchmarkOverlayReport.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <iostream>
#include <limits>
int main(int argc,char**argv)
{
    QCoreApplication app(argc,argv); int failures=0;
    auto check=[&](bool ok,const char* name){std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';if(!ok)++failures;};
    BenchmarkSession s; s.gameName="Report game";s.testTime=QDateTime::currentDateTime();s.resolution="1440p";s.graphicsPreset="Ultra";
    s.savedGameSettings={{"MSAA","4×"},{"来源文件","cs2_video.txt"},
        {"识别规则","cs2"},{"规则库版本","1"},{"读取时间","2026-10-19"}};
    for(int i=0;i<120000;++i)s.frames.push_back({double(i),i==60000?450.0:16.7});
    s.frames.push_back({120000,std::numeric_limits<double>::quiet_NaN()});
    QElapsedTimer clock;clock.start(); auto report=BenchmarkReport::build(s);
    check(report.value("frames").toInt()==120000,"invalid frame excluded consistently");
    check(report.value("savedGameSettings").toList().size()==1
        && report.value("savedGameSettings").toList().first().toMap().value("value")=="4×",
        "report exposes frozen graphics without internal file and rule metadata");
    check(report.value("slowCount").toInt()==1,"long frame located");
    auto curve=report.value("curve").toMap();auto points=curve.value("points").toList();bool peak=false;
    for(const auto& p:points)if(std::abs(p.toMap().value("y").toDouble()-1000.0/450)<1e-9)peak=true;
    check(points.size()<=2000&&peak&&curve.value("unit")=="FPS","bounded FPS curve retains slow-frame trough");
    auto previous=s;previous.testTime=s.testTime.addDays(-1);previous.graphicsPreset="High";previous.result=BenchmarkAnalyzer().analyze(previous.frames);
    s.result=BenchmarkAnalyzer().analyze(s.frames);auto other=previous;other.gameName="Different game";
    report=BenchmarkReport::build(s,{previous,other});check(report.value("comparisonCount").toInt()==1,"different games cannot compare");
    bool changed=false;for(const auto& c:report.value("configurations").toList())changed|=c.toMap().value("changed").toBool();
    check(changed,"configuration difference highlighted");
    previous.savedGameSettings={{"MSAA","8×"},{"来源文件","cs2_video.txt"}};
    report=BenchmarkReport::build(s,{previous});
    check(report.value("configurations").toList().last().toMap().value("changed").toBool(),
          "independent saved graphics options participate in historical configuration comparison");
    previous.savedGameSettings=s.savedGameSettings;
    previous.savedGameSettings["读取时间"]="old read";s.savedGameSettings["读取时间"]="new read";
    report=BenchmarkReport::build(s,{previous});
    check(!report.value("configurations").toList().last().toMap().value("changed").toBool(),
          "file read timestamps do not create false graphics configuration differences");
    auto detailed=s;detailed.savedGameSettings={{"模型细节","非常高"},{"@game/Model Detail","Very High"},{"@cacheTime","2026-10-30"}};
    auto detailedHistory=detailed;detailedHistory.testTime=detailed.testTime.addSecs(-10);
    detailedHistory.savedGameSettings={{"Model Detail","Very High"},{"@game/Model Detail","Very High"},{"@cacheTime","old"}};
    const auto detailedReport=BenchmarkReport::build(detailed,{detailedHistory});
    check(detailedReport["savedGameSettings"].toList().size()==1
        && !detailedReport["configurations"].toList().last().toMap()["changed"].toBool(),
        "detailed report hides metadata and comparison ignores display language and cache age");
    auto zoom=BenchmarkReport::build(s,{},999,1005).value("curve").toMap();check(zoom.value("left").toDouble()==999&&zoom.value("right").toDouble()==1005,"segment range preserves seconds");
    check(report.value("notice").toString().contains("长帧指标使用应用提交帧"),"long-frame measurement source is explicit");
    check(report.value("diagnostics").toMap().value("alerts").toList().size()>0,"report includes long-frame observations and unavailable hardware coverage");
    check(BenchmarkReport::build(s,{},999,1005).value("diagnostics")==report.value("diagnostics"),"curve zoom never turns whole-session diagnostics into a partial diagnosis");
    BenchmarkHardwareSeries integrated;integrated.id="integrated-load";integrated.device="Integrated GPU";
    integrated.group="gpuLoad";integrated.label="GPU load";integrated.unit="%";integrated.points={{0,0},{1,0}};
    auto discrete=integrated;discrete.id="discrete-load";discrete.device="Discrete GPU";discrete.points={{0,45},{1,55}};
    auto hardware=s;hardware.hardwareSeries={integrated,discrete};hardware.gpuName=discrete.device;
    auto gpuPlot=BenchmarkReport::hardwarePlots(hardware,0,0,2)[1].toMap();
    check(gpuPlot.value("preferredId")==discrete.id && gpuPlot.value("series").toList().size()==2,
        "hardware default follows the frozen selected GPU while retaining both real adapters");
    hardware.hardwareSeries[1].points={{0,std::nullopt},{1,std::nullopt}};
    check(BenchmarkReport::hardwarePlots(hardware,0,0,2)[1].toMap().value("preferredId").toString().isEmpty(),
        "a selected GPU without readings never suppresses an available fallback device");
    BenchmarkSession latency;
    latency.frames = {{0, 1000}, {1, 1000}};
    latency.displayFrames = {{100, false, 20, 5}, {500, false, -1, 8}, {1200, false, 40, 10}};
    const auto latencyRange = BenchmarkReport::build(latency, {}, 0.6, 1.3);
    check(latencyRange.value("latencyLabel") == "PC 延迟"
          && latencyRange.value("latencyStatistics").toMap().value("average").toDouble() == 30.0
          && latencyRange.value("latencyCurve").toMap().value("statistics").toMap().value("average").toDouble() == 40.0,
          "PC latency ignores missing values and selection retains the same measurement source");
    latency.displayFrames = {{100, false, -1, 12}, {200, false, -1, 16}};
    const auto fallback = BenchmarkReport::build(latency);
    check(fallback.value("latencyLabel") == "提交到显示延迟"
          && fallback.value("latencyStatistics").toMap().value("average").toDouble() == 14.0,
          "report labels present-to-display fallback separately");
    const auto dualOverlay = BenchmarkOverlayReport::build({latency, latency});
    const auto originalLines = dualOverlay.value("overlays").toList();
    const auto displayedLines = dualOverlay.value("displayedOverlays").toList();
    QSet<QString> lineColors;
    for (const auto& line : originalLines + displayedLines) lineColors.insert(line.toMap().value("color").toString());
    check(originalLines.size() == 2 && displayedLines.size() == 2 && lineColors.size() == 4,
          "overlay reports give original and displayed FPS independent colors");
    BenchmarkSession generated;
    generated.frames={{0,20},{1,20},{2,20},{3,20}};
    generated.displayFrames={{0,false},{5,true},{15,false},{35,true}};
    const auto selectedDisplay=BenchmarkReport::build(generated,{},0.005,0.035);
    const auto fullDisplay=selectedDisplay.value("displayedStatistics").toMap();
    const auto rangeDisplay=selectedDisplay.value("displayedCurve").toMap().value("statistics").toMap();
    check(fullDisplay.value("maximum").toDouble()==200 && fullDisplay.value("minimum").toDouble()==50
        && std::abs(fullDisplay.value("average").toDouble()-3000.0/35)<1e-6
        && rangeDisplay.value("maximum").toDouble()==100 && rangeDisplay.value("minimum").toDouble()==50
        && std::abs(rangeDisplay.value("average").toDouble()-2000.0/30)<1e-6,
        "displayed stats use selected valid intervals while the whole-session summary stays stable");
    auto legacy=generated;legacy.displayFrames.clear();
    const auto mixed=BenchmarkOverlayReport::build({legacy,generated},{},0.035);
    const auto mixedRecords=mixed.value("overlayRecords").toList();
    check(mixed.value("displayedOverlays").toList().size()==1
        && !mixedRecords[0].toMap().value("displayedStatistics").toMap().value("available").toBool()
        && mixedRecords[1].toMap().value("displayedStatistics").toMap().value("maximum").toDouble()==200,
        "mixed legacy and frame-generated comparison preserves availability per recording");
    std::cout<<"120000 frame report batch ms: "<<clock.elapsed()<<'\n';return failures?1:0;
}
