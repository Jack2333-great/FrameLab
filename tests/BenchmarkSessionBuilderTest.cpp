#include "core/BenchmarkSessionBuilder.h"
#include "core/BenchmarkProtocol.h"

#include <cmath>
#include <iostream>
#include <vector>

#include <QDateTime>

/*
 * 判断两个浮点数是否足够接近。
 */
bool nearlyEqual(
    double left,
    double right,
    double tolerance = 0.0001)
{
    return std::abs(left - right) <= tolerance;
}

int main()
{
    BenchmarkSessionBuilder builder;

    /*
     * 场景一：合法 GameProfile 应该把配置、完整帧和分析结果
     * 一起组装到同一个 BenchmarkSession 中。
     */
    GameProfile validProfile;
    validProfile.gameName = QStringLiteral("测试游戏");
    validProfile.graphicsPresets = {
        QStringLiteral("Low"),
        QStringLiteral("Ultra")
    };
    validProfile.supportsRayTracing = true;
    validProfile.rayTracingPresets = {
        QStringLiteral("Medium"),
        QStringLiteral("High")
    };
    validProfile.upscalingMethods = {
        QStringLiteral("DLSS"),
        QStringLiteral("FSR")
    };
    validProfile.upscalingQualityModes = {
        QStringLiteral("Quality"),
        QStringLiteral("Performance")
    };

    std::vector<FrameData> sourceFrames{
        {1.0, 10.0},
        {2.0, 20.0}
    };

    const QDateTime beforeBuild =
        QDateTime::currentDateTime();

    const BenchmarkSession session =
        builder.build(
            QStringLiteral("Benchmark Game"),
            QStringLiteral("2560x1440"),
            validProfile,
            sourceFrames);

    const QDateTime afterBuild =
        QDateTime::currentDateTime();

    const bool validProfileTestPassed =
        session.gameName == QStringLiteral("Benchmark Game")
        && session.dataSource == BenchmarkDataSource::DevelopmentSimulation
        && session.formatVersion == BenchmarkFormat::CurrentSchemaVersion
        && session.protocolId == BenchmarkProtocol::ProtocolId
        && session.protocolVersion == BenchmarkProtocol::CurrentProtocolVersion
        && session.scoreVersion == BenchmarkProtocol::CurrentScoreVersion
        && !canEnterLeaderboardValidation(session)
        && session.resolution == QStringLiteral("2560x1440")
        && session.graphicsPreset == QStringLiteral("Ultra")
        && session.rayTracingEnabled
        && session.rayTracingPreset == QStringLiteral("High")
        && session.upscalingMethod == QStringLiteral("DLSS")
        && session.upscalingQualityMode == QStringLiteral("Quality")
        && session.cpuName == QStringLiteral("Intel Core i7")
        && session.gpuName == QStringLiteral("NVIDIA GeForce RTX")
        && session.testTime.isValid()
        && session.testTime >= beforeBuild
        && session.testTime <= afterBuild
        && session.frames.size() == 2
        && nearlyEqual(session.frames[0].frameIndex, 1.0)
        && nearlyEqual(session.frames[0].frameTimeMs, 10.0)
        && nearlyEqual(session.frames[1].frameIndex, 2.0)
        && nearlyEqual(session.frames[1].frameTimeMs, 20.0)
        && session.result.frameCount == 2
        && nearlyEqual(session.result.averageFrameTimeMs, 15.0)
        && nearlyEqual(session.result.averageFps, 1000.0 / 15.0)
        && nearlyEqual(session.result.minFps, 50.0)
        && nearlyEqual(session.result.maxFps, 100.0)
        && nearlyEqual(session.result.onePercentLowFps, 50.0)
        && nearlyEqual(
            session.result.zeroPointOnePercentLowFps,
            50.0)
        && nearlyEqual(session.result.p95FrameTimeMs, 20.0)
        && nearlyEqual(session.result.p99FrameTimeMs, 20.0);

    if (!validProfileTestPassed) {
        std::cerr
            << "BenchmarkSessionBuilder valid-profile test failed.\n";
        return 1;
    }

    std::cout
        << "BenchmarkSessionBuilder valid-profile test passed.\n";

    /*
     * 场景二：Session 必须保存自己的帧副本。
     * 构建完成后修改输入数组，不能改变已经生成的 Session。
     */
    sourceFrames[0].frameTimeMs = 999.0;
    sourceFrames.clear();

    if (session.frames.size() != 2
        || !nearlyEqual(session.frames[0].frameTimeMs, 10.0)
        || session.result.frameCount != 2) {
        std::cerr
            << "BenchmarkSessionBuilder frame-copy test failed.\n";
        return 1;
    }

    std::cout
        << "BenchmarkSessionBuilder frame-copy test passed.\n";

    /*
     * 场景三：无效 GameProfile 使用安全的默认画质信息。
     * 空帧输入则生成全部指标为零的结果。
     */
    GameProfile invalidProfile;
    invalidProfile.gameName = QStringLiteral("缺少画质预设");
    invalidProfile.supportsRayTracing = true;

    const BenchmarkSession fallbackSession =
        builder.build(
            QStringLiteral("Fallback Game"),
            QStringLiteral("1920x1080"),
            invalidProfile,
            {});

    const bool fallbackTestPassed =
        fallbackSession.gameName == QStringLiteral("Fallback Game")
        && fallbackSession.resolution == QStringLiteral("1920x1080")
        && fallbackSession.graphicsPreset == QStringLiteral("Unknown")
        && !fallbackSession.rayTracingEnabled
        && fallbackSession.rayTracingPreset.isEmpty()
        && fallbackSession.upscalingMethod.isEmpty()
        && fallbackSession.upscalingQualityMode.isEmpty()
        && fallbackSession.frames.empty()
        && fallbackSession.result.frameCount == 0
        && nearlyEqual(fallbackSession.result.averageFrameTimeMs, 0.0)
        && nearlyEqual(fallbackSession.result.averageFps, 0.0)
        && nearlyEqual(fallbackSession.result.minFps, 0.0)
        && nearlyEqual(fallbackSession.result.maxFps, 0.0)
        && nearlyEqual(fallbackSession.result.onePercentLowFps, 0.0)
        && nearlyEqual(
            fallbackSession.result.zeroPointOnePercentLowFps,
            0.0)
        && nearlyEqual(fallbackSession.result.p95FrameTimeMs, 0.0)
        && nearlyEqual(fallbackSession.result.p99FrameTimeMs, 0.0);

    if (!fallbackTestPassed) {
        std::cerr
            << "BenchmarkSessionBuilder fallback test failed.\n";
        return 1;
    }

    std::cout
        << "BenchmarkSessionBuilder fallback test passed.\n";

    return 0;
}
