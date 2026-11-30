#include "core/BenchmarkReport.h"
#include "core/BenchmarkHistoryStore.h"
#include <QCoreApplication>
#include <iostream>
#include <limits>

int main(int argc,char** argv)
{
    QCoreApplication app(argc,argv);int failures=0;
    auto check=[&](bool ok,const char* message){std::cout<<(ok?"PASS ":"FAIL ")<<message<<'\n';failures+=!ok;};
    BenchmarkSession session;session.gameName="Selection fixture";session.testTime=QDateTime::currentDateTime();
    for(int i=0;i<200;++i)session.frames.push_back({double(i),i<100?10.0:50.0});
    session.result=BenchmarkAnalyzer().analyze(session.frames);session.captureWallDurationMs=6100;
    BenchmarkHardwareSeries temp{"gpu-temp","Test GPU","GPU温度","temperature",QString::fromUtf8("°C"),{{0,40},{1,50},{2,std::nullopt},{3,70},{4,80},{5,90},{6,100},{7,110}}};
    session.hardwareSeries={temp};const auto fingerprint=BenchmarkHistoryStore::fingerprint(session);
    const auto first=BenchmarkSelection::analyze(session,0,1),second=BenchmarkSelection::analyze(session,1,6);
    check(first["frames"].toInt()==100 && second["frames"].toInt()==100,"adjacent time selections never double-count boundary frames");
    check(std::abs(first["fps"].toDouble()-100)<1e-9 && std::abs(second["fps"].toDouble()-20)<1e-9
        && second["low"].toDouble()==20 && second["zeroLow"].toDouble()==20 && second["p99"].toDouble()==50,
        "FPS lows and percentiles are recalculated using only selected original frames");
    const auto hardware=second["hardware"].toList().first().toMap();
    check(hardware["count"].toInt()==5 && hardware["mean"].toDouble()==78 && hardware["minimum"].toDouble()==50
        && hardware["maximum"].toDouble()==100 && std::abs(hardware["coverage"].toDouble()-.6)<1e-9,
        "hardware range ignores missing values and reports actual coverage without interpolation");
    const auto empty=BenchmarkSelection::analyze(session,0,.001);
    check(empty["active"].toBool() && !empty["available"].toBool(),"short selection with no complete end-frame is explicitly unavailable");
    check(BenchmarkSelection::analyze(session,8,9).isEmpty()
        && BenchmarkSelection::analyze(session,-1,1).isEmpty()
        && BenchmarkSelection::analyze(session,1,std::numeric_limits<double>::infinity()).isEmpty(),"invalid or out-of-record selections are rejected");
    const auto clamped=BenchmarkSelection::analyze(session,1,99);
    check(std::abs(clamped["to"].toDouble()-6)<1e-9 && clamped["frames"].toInt()==100,"selection end is bounded by original frame duration");
    const auto full=BenchmarkReport::build(session),range=BenchmarkReport::build(session,{},1,6);
    check(range["fps"]==full["fps"] && range["diagnostics"]==full["diagnostics"]
        && range["selection"].toMap()["fps"].toDouble()==20,"selected metrics remain separate from whole-session metrics and diagnostics");
    check(session.frames.size()==200 && BenchmarkHistoryStore::fingerprint(session)==fingerprint,"range analysis preserves complete original record and identity");
    check(!second["clockNote"].toString().isEmpty(),"hardware clock alignment limitation is included in selection results");
    return failures?1:0;
}
