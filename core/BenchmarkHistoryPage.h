#pragma once
#include "BenchmarkSession.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <QVariantMap>
#include "BenchmarkEnvironmentSnapshot.h"

// 摘要只含配置和指标；frames 始终为空，不能把它当作可导出/可上传的完整记录。
struct BenchmarkHistorySummary { QString id; BenchmarkSession session; bool eligible=false; };
using BenchmarkSummaryList = std::vector<BenchmarkHistorySummary>;
struct BenchmarkHistoryPage { BenchmarkSummaryList rows; int total=0; int page=0; QStringList warnings; bool usedCursor=false,usedCachedCount=false,usedPageAnchor=false; int cachedPositions=0; QVariantMap contexts;QStringList groups; };
struct BenchmarkHistoryQuery { QString game, configuration; qint64 sinceMs=0; int page=0; bool trash=false; bool oldestFirst=false,eligibleOnly=false; QString group; QString exactGameKey; };

namespace BenchmarkSummary {
inline QByteArray metadata(const QByteArray& payload) {
    auto root=QJsonDocument::fromJson(payload).object(); root.remove("frames");root.remove("hardware");root.remove("displayFrames");
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}
inline BenchmarkSession decode(const QByteArray& bytes) {
    const auto root=QJsonDocument::fromJson(bytes).object();
    const auto env=root.value("session").toObject(), result=root.value("result").toObject();
    BenchmarkSession s;
    s.gameName=env.value("gameName").toString(); s.testTime=QDateTime::fromString(env.value("testTime").toString(),Qt::ISODateWithMs);
    s.resolution=env.value("resolution").toString();s.graphicsPreset=env.value("graphicsPreset").toString();
    s.cpuName=env.value("cpuName").toString();s.gpuName=env.value("gpuName").toString();
    s.rayTracingKnown=env.value("rayTracingKnown").toBool(true);s.rayTracingEnabled=env.value("rayTracingEnabled").toBool();
    s.rayTracingPreset=env.value("rayTracingPreset").toString();s.upscalingMethod=env.value("upscalingMethod").toString();s.upscalingQualityMode=env.value("upscalingQualityMode").toString();
    const auto saved=env.value("savedGameSettings").toObject();
    if(saved.size()<=512)for(auto it=saved.begin();it!=saved.end();++it)
        if(!it.key().isEmpty() && it.key().size()<=240 && it.value().isString() && it.value().toString().size()<=512)
            s.savedGameSettings[it.key()]=it.value().toString();
    if(env.contains("environmentSnapshot"))BenchmarkEnvironmentSnapshot::decode(env["environmentSnapshot"],s.environmentSnapshot);
    auto& r=s.result;r.frameCount=result.value("frameCount").toInt();r.averageFps=result.value("averageFps").toDouble();r.averageFrameTimeMs=result.value("averageFrameTimeMs").toDouble();
    r.minFps=result.value("minFps").toDouble();r.maxFps=result.value("maxFps").toDouble();r.onePercentLowFps=result.value("onePercentLowFps").toDouble();
    r.zeroPointOnePercentLowFps=result.value("zeroPointOnePercentLowFps").toDouble();r.p95FrameTimeMs=result.value("p95FrameTimeMs").toDouble();r.p99FrameTimeMs=result.value("p99FrameTimeMs").toDouble();
    const auto format=root.value("format").toObject();s.importedRecord=format.value("importedRecord").toBool();
    s.captureWallDurationMs=format.value("captureWallDurationMs").toDouble(-1.0);
    s.maximumFrameGapMs=format.value("maximumFrameGapMs").toDouble();
    const auto source=format.value("dataSource").toString();
    s.dataSource=source==benchmarkDataSourceKey(BenchmarkDataSource::PresentMon)?BenchmarkDataSource::PresentMon:source==benchmarkDataSourceKey(BenchmarkDataSource::DevelopmentSimulation)?BenchmarkDataSource::DevelopmentSimulation:BenchmarkDataSource::LegacyUnverified;
    s.formatVersion=format.value("schemaVersion").toInt();s.clientVersion=format.value("clientVersion").toString();s.analyzerVersion=format.value("analyzerVersion").toString();
    const auto benchmark=root.value("benchmark").toObject();s.protocolId=benchmark.value("protocolId").toString();s.protocolVersion=benchmark.value("protocolVersion").toInt();s.scoreVersion=benchmark.value("scoreVersion").toInt();return s;
}
inline BenchmarkHistorySummary row(const QString& id,const QByteArray& bytes) {return {id,decode(bytes),QJsonDocument::fromJson(bytes).object().value("benchmark").toObject().value("leaderboardCandidate").toBool()};}
inline QString configuration(const BenchmarkSession& s) { return s.resolution+" · "+s.graphicsPreset+" · "+s.upscalingMethod+" "+s.upscalingQualityMode; }
}
