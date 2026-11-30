#include "BenchmarkSessionBuilder.h"

#include <QDateTime>

#include "BenchmarkAnalyzer.h"
#include "BenchmarkProtocol.h"

BenchmarkSession BenchmarkSessionBuilder::build(
    BenchmarkSession environment, std::vector<FrameData>&& frames) const
{
    environment.frames = std::move(frames);
    BenchmarkAnalyzer analyzer;
    environment.result = analyzer.analyze(environment.frames);
    return environment;
}

BenchmarkSession BenchmarkSessionBuilder::build(
    const BenchmarkSession& environment, const std::vector<FrameData>& frames) const
{
    BenchmarkSession session = environment;
    session.frames = frames;
    BenchmarkAnalyzer analyzer;
    session.result = analyzer.analyze(session.frames);
    return session;
}

BenchmarkSession BenchmarkSessionBuilder::build(
    const QString& gameName,
    const QString& resolution,
    const GameProfile& profile,
    const std::vector<FrameData>& frames
    ) const
{
    BenchmarkSession session;

    // 旧的 Profile 重载仅用于教学和测试数据构造，不能伪装成真实采集。
    session.dataSource = BenchmarkDataSource::DevelopmentSimulation;
    session.formatVersion = BenchmarkFormat::CurrentSchemaVersion;
    session.clientVersion = BenchmarkFormat::ClientVersion;
    session.analyzerVersion = BenchmarkFormat::AnalyzerVersion;
    BenchmarkProtocol::stampCurrent(session);

    session.gameName = gameName;
    session.resolution = resolution;

    if (profile.isValid()) {
        session.graphicsPreset = profile.graphicsPresets.last();

        session.rayTracingEnabled = profile.supportsRayTracing;

        if (session.rayTracingEnabled && !profile.rayTracingPresets.isEmpty()) {
            session.rayTracingPreset = profile.rayTracingPresets.last();
        }

        if (!profile.upscalingMethods.isEmpty()) {
            session.upscalingMethod = profile.upscalingMethods.first();
        }

        if (!profile.upscalingQualityModes.isEmpty()) {
            session.upscalingQualityMode = profile.upscalingQualityModes.first();
        }
    } else {
        session.graphicsPreset = "Unknown";
        session.rayTracingEnabled = false;
    }

    session.cpuName = "Intel Core i7";
    session.gpuName = "NVIDIA GeForce RTX";

    session.testTime = QDateTime::currentDateTime();
    session.frames = frames;

    BenchmarkAnalyzer analyzer;
    session.result = analyzer.analyze(session.frames);

    return session;
}
