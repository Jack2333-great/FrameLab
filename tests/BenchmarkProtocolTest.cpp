#include "core/BenchmarkProtocol.h"
#include "core/benchmarkanalyzer.h"

#include <iostream>

BenchmarkSession validSession(int frameCount=1200,double frameTimeMs=100.0)
{
    BenchmarkSession session;
    session.dataSource=BenchmarkDataSource::PresentMon;
    session.formatVersion=BenchmarkFormat::CurrentSchemaVersion;
    session.clientVersion=BenchmarkFormat::ClientVersion;
    session.analyzerVersion=BenchmarkFormat::AnalyzerVersion;
    BenchmarkProtocol::stampCurrent(session);
    session.gameName="Protocol Test Game";
    session.resolution="2560x1440";
    session.graphicsPreset="Ultra";
    session.rayTracingKnown=true;
    session.rayTracingEnabled=false;
    session.rayTracingPreset="Off";
    session.upscalingMethod="Off";
    session.upscalingQualityMode="Off";
    session.cpuName="Test CPU";
    session.gpuName="Test GPU";
    session.testTime=QDateTime::currentDateTime();
    for(int i=0;i<frameCount;++i)session.frames.push_back({static_cast<double>(i),frameTimeMs});
    session.result=BenchmarkAnalyzer().analyze(session.frames);
    return session;
}

int main()
{
    int failures=0;
    auto check=[&](bool condition,const char* name) {
        std::cout<<(condition?"PASS ":"FAIL ")<<name<<'\n';
        if(!condition)++failures;
    };

    const auto valid=validSession();
    const auto evaluation=BenchmarkProtocol::evaluate(valid);
    check(evaluation.candidate && evaluation.issues.isEmpty(),"valid two-minute PresentMon session is candidate");
    check(evaluation.durationMs==120000.0 && evaluation.score==1000,"duration and constant-FPS score");

    BenchmarkResult weighted;
    weighted.averageFps=100.0;
    weighted.onePercentLowFps=50.0;
    weighted.zeroPointOnePercentLowFps=10.0;
    check(BenchmarkProtocol::calculateScore(weighted)==7600,"version-one weighted score formula");

    auto shortDuration=validSession(1200,99.0);
    auto shortEvaluation=BenchmarkProtocol::evaluate(shortDuration);
    check(!shortEvaluation.candidate && shortEvaluation.issues.join('|').contains("时长不足"),"duration below boundary rejected");

    auto tooFewFrames=validSession(1199,101.0);
    auto frameEvaluation=BenchmarkProtocol::evaluate(tooFewFrames);
    check(!frameEvaluation.candidate && frameEvaluation.durationMs>=120000.0
          && frameEvaluation.issues.join('|').contains("帧数不足"),"frame threshold independent from duration");

    auto simulated=valid; simulated.dataSource=BenchmarkDataSource::DevelopmentSimulation;
    check(!BenchmarkProtocol::evaluate(simulated).candidate,"development simulation rejected");
    auto imported=valid; imported.importedRecord=true;
    check(!BenchmarkProtocol::evaluate(imported).candidate,"imported result rejected");

    auto unknown=valid; unknown.gpuName="Unknown"; unknown.rayTracingKnown=false;
    const auto unknownEvaluation=BenchmarkProtocol::evaluate(unknown);
    check(!unknownEvaluation.candidate && unknownEvaluation.issues.size()>=2,"incomplete environment reports all relevant issues");

    auto detailed=valid;
    detailed.graphicsPreset="Unknown";
    detailed.savedGameSettings.insert("@game/Texture Detail", "High");
    check(BenchmarkProtocol::evaluate(detailed).candidate,"detailed settings can replace the preset");
    detailed.resolution="Unknown";
    check(!BenchmarkProtocol::evaluate(detailed).candidate,"detailed settings cannot replace the resolution");

    auto tampered=valid; tampered.result.averageFps+=1.0;
    check(!BenchmarkProtocol::evaluate(tampered).candidate
          && !BenchmarkProtocol::evaluate(tampered).resultMatchesFrames
          && BenchmarkProtocol::evaluate(tampered).issues.join('|').contains("重新计算"),"stored result must match raw frames");

    auto oldProtocol=valid; oldProtocol.protocolVersion=0;
    check(!BenchmarkProtocol::evaluate(oldProtocol).candidate
          && BenchmarkProtocol::evaluate(oldProtocol).score==1000,
          "older protocol keeps score formula but loses current eligibility");

    auto compatible=valid;compatible.clientVersion="0.5.0-dev";
    check(BenchmarkProtocol::evaluate(compatible).candidate,"previous v2 client remains compatible after application version update");
    return failures?1:0;
}
