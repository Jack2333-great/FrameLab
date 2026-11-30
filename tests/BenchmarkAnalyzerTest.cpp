#include "core/benchmarkanalyzer.h"

#include <cmath>
#include <iostream>
#include <vector>
#include <limits>

/*
 * 判断两个浮点数是否足够接近。
 *
 * 浮点数计算可能存在很小的误差，
 * 因此不直接使用 == 比较。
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
    BenchmarkAnalyzer analyzer;

    /*
     * 所有帧都是 16ms，
     * 因此所有性能指标都应该保持一致。
     */
    const std::vector<double> frameTimesMs {
        16.0,
        16.0,
        16.0,
        16.0
    };

    const BenchmarkResult result =
        analyzer.analyze(frameTimesMs);

    const bool testPassed =
        result.frameCount == 4
        && nearlyEqual(result.averageFrameTimeMs, 16.0)
        && nearlyEqual(result.averageFps, 62.5)
        && nearlyEqual(result.minFps, 62.5)
        && nearlyEqual(result.maxFps, 62.5)
        && nearlyEqual(result.onePercentLowFps, 62.5)
        && nearlyEqual(
            result.zeroPointOnePercentLowFps,
            62.5)
        && nearlyEqual(result.p95FrameTimeMs, 16.0)
        && nearlyEqual(result.p99FrameTimeMs, 16.0);

    if (!testPassed) {
        std::cerr
            << "BenchmarkAnalyzer constant-frame test failed.\n";
        return 1;
    }

    std::cout
        << "BenchmarkAnalyzer constant-frame test passed.\n";

    /*
     * 空输入没有任何可分析的帧。
     *
     * BenchmarkAnalyzer 应该安全返回默认结果，
     * 所有指标都应该保持为 0。
     */
    const std::vector<double> emptyFrameTimesMs;

    const BenchmarkResult emptyResult =
        analyzer.analyze(emptyFrameTimesMs);

    const bool emptyInputTestPassed =
        emptyResult.frameCount == 0
        && nearlyEqual(emptyResult.averageFrameTimeMs, 0.0)
        && nearlyEqual(emptyResult.averageFps, 0.0)
        && nearlyEqual(emptyResult.minFps, 0.0)
        && nearlyEqual(emptyResult.maxFps, 0.0)
        && nearlyEqual(emptyResult.onePercentLowFps, 0.0)
        && nearlyEqual(
            emptyResult.zeroPointOnePercentLowFps,
            0.0)
        && nearlyEqual(emptyResult.p95FrameTimeMs, 0.0)
        && nearlyEqual(emptyResult.p99FrameTimeMs, 0.0);

    if (!emptyInputTestPassed) {
        std::cerr
            << "BenchmarkAnalyzer empty-input test failed.\n";
        return 1;
    }

    std::cout
        << "BenchmarkAnalyzer empty-input test passed.\n";

    /*
     * 混合输入同时包含有效值和异常值。
     *
     * 只有 16ms 和 20ms 是有效帧时间，
     * 0、负数、NaN 和无穷大都应该被过滤。
     */
    const std::vector<double> mixedFrameTimesMs {
        16.0,
        0.0,
        -5.0,
        std::numeric_limits<double>::quiet_NaN(),
        std::numeric_limits<double>::infinity(),
        20.0
    };

    const BenchmarkResult mixedResult =
        analyzer.analyze(mixedFrameTimesMs);

    /*
     * 过滤后只剩 16ms 和 20ms：
     *
     * 平均帧时间 = (16 + 20) / 2 = 18ms
     * 平均 FPS = 1000 / 18
     * 最低 FPS = 1000 / 20 = 50
     * 最高 FPS = 1000 / 16 = 62.5
     */
    const bool mixedInputTestPassed =
        mixedResult.frameCount == 2
        && nearlyEqual(mixedResult.averageFrameTimeMs, 18.0)
        && nearlyEqual(
            mixedResult.averageFps,
            1000.0 / 18.0)
        && nearlyEqual(mixedResult.minFps, 50.0)
        && nearlyEqual(mixedResult.maxFps, 62.5)
        && nearlyEqual(mixedResult.onePercentLowFps, 50.0)
        && nearlyEqual(
            mixedResult.zeroPointOnePercentLowFps,
            50.0)
        && nearlyEqual(mixedResult.p95FrameTimeMs, 20.0)
        && nearlyEqual(mixedResult.p99FrameTimeMs, 20.0);

    if (!mixedInputTestPassed) {
        std::cerr
            << "BenchmarkAnalyzer mixed-input test failed.\n";
        return 1;
    }

    std::cout
        << "BenchmarkAnalyzer mixed-input test passed.\n";

    /*
     * 测试 FrameData 版本的 analyze() 重载。
     *
     * frameIndex 只表示帧序号，不参与性能计算；
     * BenchmarkAnalyzer 应该提取每帧的 frameTimeMs。
     */
    const std::vector<FrameData> frames {
        {100.0, 10.0},
        {101.0, 20.0}
    };

    const BenchmarkResult frameDataResult =
        analyzer.analyze(frames);

    /*
     * 两帧的帧时间分别是 10ms 和 20ms：
     *
     * 平均帧时间 = 15ms
     * 平均 FPS = 1000 / 15
     * 最低 FPS = 1000 / 20 = 50
     * 最高 FPS = 1000 / 10 = 100
     */
    const bool frameDataTestPassed =
        frameDataResult.frameCount == 2
        && nearlyEqual(frameDataResult.averageFrameTimeMs, 15.0)
        && nearlyEqual(
            frameDataResult.averageFps,
            1000.0 / 15.0)
        && nearlyEqual(frameDataResult.minFps, 50.0)
        && nearlyEqual(frameDataResult.maxFps, 100.0)
        && nearlyEqual(frameDataResult.onePercentLowFps, 50.0)
        && nearlyEqual(
            frameDataResult.zeroPointOnePercentLowFps,
            50.0)
        && nearlyEqual(frameDataResult.p95FrameTimeMs, 20.0)
        && nearlyEqual(frameDataResult.p99FrameTimeMs, 20.0);

    if (!frameDataTestPassed) {
        std::cerr
            << "BenchmarkAnalyzer FrameData test failed.\n";
        return 1;
    }

    std::cout
        << "BenchmarkAnalyzer FrameData test passed.\n";































    return 0;
}
