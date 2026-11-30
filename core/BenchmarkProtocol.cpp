#include "BenchmarkProtocol.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "benchmarkanalyzer.h"
#include "FrameValidation.h"
#include "DetailedGameSettings.h"

const QString BenchmarkProtocol::ProtocolId = "frame-lab-standard";

namespace
{
bool isUnknown(const QString& value)
{
    const QString normalized=value.trimmed();
    return normalized.isEmpty() || normalized.compare("Unknown",Qt::CaseInsensitive)==0;
}

bool isDisabled(const QString& value)
{
    const QString normalized=value.trimmed();
    return normalized.compare("Off",Qt::CaseInsensitive)==0
        || normalized.compare("None",Qt::CaseInsensitive)==0
        || normalized==QStringLiteral("关闭");
}

bool nearlyEqual(double left,double right)
{
    const double scale=std::max({1.0,std::abs(left),std::abs(right)});
    return std::abs(left-right)<=scale*1e-9;
}

bool sameResult(const BenchmarkResult& left,const BenchmarkResult& right)
{
    return left.frameCount==right.frameCount
        && nearlyEqual(left.averageFrameTimeMs,right.averageFrameTimeMs)
        && nearlyEqual(left.averageFps,right.averageFps)
        && nearlyEqual(left.minFps,right.minFps)
        && nearlyEqual(left.maxFps,right.maxFps)
        && nearlyEqual(left.onePercentLowFps,right.onePercentLowFps)
        && nearlyEqual(left.zeroPointOnePercentLowFps,right.zeroPointOnePercentLowFps)
        && nearlyEqual(left.p95FrameTimeMs,right.p95FrameTimeMs)
        && nearlyEqual(left.p99FrameTimeMs,right.p99FrameTimeMs);
}
}

void BenchmarkProtocol::stampCurrent(BenchmarkSession& session)
{
    session.protocolId=ProtocolId;
    session.protocolVersion=CurrentProtocolVersion;
    session.scoreVersion=CurrentScoreVersion;
}

int BenchmarkProtocol::calculateScore(const BenchmarkResult& result)
{
    const double weightedFps=result.averageFps*0.60
        + result.onePercentLowFps*0.30
        + result.zeroPointOnePercentLowFps*0.10;
    if(!std::isfinite(weightedFps) || weightedFps<=0.0)return 0;
    const double points=std::round(weightedFps*100.0);
    return static_cast<int>(std::min(points,static_cast<double>(std::numeric_limits<int>::max())));
}

BenchmarkEvaluation BenchmarkProtocol::evaluate(const BenchmarkSession& session)
{
    BenchmarkEvaluation evaluation;
    bool numericValid=true;
    for(const auto& frame:session.frames) {
        if(std::isfinite(frame.frameIndex) && FrameValidation::usableTime(frame.frameTimeMs)
            && std::isfinite(evaluation.durationMs+frame.frameTimeMs)) evaluation.durationMs+=frame.frameTimeMs;
        else numericValid=false;
    }
    if(!numericValid) evaluation.issues.append("原始帧存在不可计算的数值或总时长溢出");

    const BenchmarkResult recalculated=BenchmarkAnalyzer().analyze(session.frames);
    const bool currentScore=session.scoreVersion==CurrentScoreVersion;
    const bool currentProtocol=session.protocolId==ProtocolId
        && session.protocolVersion==CurrentProtocolVersion
        && currentScore;
    // 测试时长规则升级不改变 v1 评分公式；旧协议记录仍可显示原分数，但不能按新协议参榜。
    evaluation.score=currentScore?calculateScore(recalculated):0;

    if(!currentProtocol)
        evaluation.issues.append("测试协议或评分版本不是当前标准版本");
    if(!canEnterLeaderboardValidation(session))
        evaluation.issues.append(session.importedRecord
            ? "外部导入记录不参与本机标准样本验证"
            : session.dataSource==BenchmarkDataSource::DevelopmentSimulation
                ? "开发模拟数据不参与本机标准样本验证"
                : "采集来源或客户端版本不满足当前要求");
    evaluation.resultMatchesFrames=session.result.frameCount==static_cast<int>(session.frames.size())
        && sameResult(session.result,recalculated);
    if(!evaluation.resultMatchesFrames)
        evaluation.issues.append("保存的分析结果与原始帧重新计算结果不一致");
    if(evaluation.durationMs<MinimumDurationMs)
        evaluation.issues.append(QString("测试时长不足 %1 秒").arg(MinimumDurationMs/1000.0,0,'f',0));
    if(static_cast<int>(session.frames.size())<MinimumFrameCount)
        evaluation.issues.append(QString("有效帧数不足 %1 帧").arg(MinimumFrameCount));
    const bool detailed=!DetailedGameSettings::raw(session.savedGameSettings).isEmpty();
    if(isUnknown(session.gameName) || isUnknown(session.resolution) || (!detailed && isUnknown(session.graphicsPreset))
        || isUnknown(session.cpuName) || isUnknown(session.gpuName))
        evaluation.issues.append("游戏、分辨率、画质、CPU 或 GPU 信息不完整");
    if(!detailed && (!session.rayTracingKnown || (session.rayTracingEnabled && isUnknown(session.rayTracingPreset))))
        evaluation.issues.append("光线追踪配置未明确记录");
    if(!detailed && (isUnknown(session.upscalingMethod)
        || (!isDisabled(session.upscalingMethod) && isUnknown(session.upscalingQualityMode))))
        evaluation.issues.append("超分配置未明确记录");

    evaluation.candidate=evaluation.issues.isEmpty();
    return evaluation;
}
