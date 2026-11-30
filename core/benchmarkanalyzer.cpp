#include "BenchmarkAnalyzer.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include "FrameValidation.h"

//完善分析函数
BenchmarkResult BenchmarkAnalyzer::analyze(const std::vector<double>& frameTimesMs) const
{
    /*
     * 保存过滤后的有效帧时间。
     *
     * 合法帧时间必须：
     * 1. 是有限数字，不能是 NaN 或无穷大
     * 2. 大于 0，避免计算 FPS 时除以 0
     * 3. 倒数可以计算有限 FPS，排除极小的异常正数
     */
    std::vector<double> validFrameTimesMs;
    validFrameTimesMs.reserve(frameTimesMs.size());
    for (double frameTimeMs : frameTimesMs) {
        if (FrameValidation::usableTime(frameTimeMs)) {
            validFrameTimesMs.push_back(frameTimeMs);
        }
    }

    return analyzeValidated(std::move(validFrameTimesMs));
}

BenchmarkResult BenchmarkAnalyzer::analyzeValidated(std::vector<double> validFrameTimesMs) const
{
    BenchmarkResult result;
    /*
     * 如果过滤后没有任何有效数据，
     * 返回全部字段为 0 的默认结果。
     */
    if (validFrameTimesMs.empty()) {
        return result;
    }
    std::sort(validFrameTimesMs.begin(),validFrameTimesMs.end());

    //1.获取帧总量，即framTimesMs数组的大小，static_cast<int>用于显式转换为int类型
    result.frameCount = static_cast<int>(validFrameTimesMs.size());

    //2.计算平均帧时间
    result.averageFrameTimeMs = calculateAverage(validFrameTimesMs);

    //3.Fps = 1000/frametimes(ms) 计算平均帧
    if (result.averageFrameTimeMs > 0.0) {
        result.averageFps = 1000.0 / result.averageFrameTimeMs;
    }

    //4.5.获取最短和最长帧时间
    const auto [minIt,maxIt] = std::minmax_element(
        validFrameTimesMs.begin(),
        validFrameTimesMs.end()
    );
        //计算得出峰值谷值
    result.minFps = 1000.0/ *maxIt;
    result.maxFps = 1000.0/ *minIt;

    //6.计算1%Low帧
    result.onePercentLowFps = calculateLowFps(validFrameTimesMs, 0.01);

    //7.计算0.1%Low帧
    result.zeroPointOnePercentLowFps = calculateLowFps(validFrameTimesMs, 0.001);

    //8.获取第 95 百分位帧生成时间
    result.p95FrameTimeMs = calculatePercentile(validFrameTimesMs,0.95);

    //9.获取第 99 百分位帧生成时间
    result.p99FrameTimeMs = calculatePercentile(validFrameTimesMs,0.99);

    //返回分析结果
    return result;
}

BenchmarkResult BenchmarkAnalyzer::analyze(const std::vector<FrameData>& frames) const
{
    std::vector<double> frameTimesMs;

    frameTimesMs.reserve(frames.size());

    for (const FrameData& frame : frames) {
        if(FrameValidation::usableTime(frame.frameTimeMs)) frameTimesMs.push_back(frame.frameTimeMs);
    }

    return analyzeValidated(std::move(frameTimesMs));
}

//完善求平均值函数
double BenchmarkAnalyzer::calculateAverage(const std::vector<double>& values){
    //如果获取值为空，返回0.0
    if(values.empty()){
        return 0.0;
    }

    //计算平均值
    // 正数在线均值避免“每个输入有限，但直接求和溢出”的情况。
    double mean = 0.0;
    std::size_t count = 0;
    for (double value : values) mean += (value - mean) / static_cast<double>(++count);

    //返回平均值
    return mean;
}

//完善求百分位函数
double BenchmarkAnalyzer::calculatePercentile(const std::vector<double>& values, double percentile)
{
    if(values.empty()){
        return 0.0;
    }

    //防止越界
    percentile = std::clamp(percentile, 0.0, 1.0);

    // values 已由公共分析入口升序排列，不为每个百分位重新复制/排序。
    const double rawIndex = std::ceil(percentile * values.size())-1.0;

    //防止越界
    const int index = std::clamp(
        static_cast<int>(rawIndex),
        0,
        static_cast<int>(values.size()) - 1
        );

    //返回结果
    return values[index];
}


double BenchmarkAnalyzer::calculateLowFps(const std::vector<double>& frameTimesMs, double ratio)
{
    if(frameTimesMs.empty()){
        return 0.0;
    }

    // 升序数组的末尾就是最慢的一组帧，不再另外降序排序。

    const int sampleCount = std::max( //防止取到0帧
        1,
        static_cast<int>(std::ceil(frameTimesMs.size()*ratio))
    );

    //创建low帧数组
    const std::vector<double> slowestFrames(
        frameTimesMs.end()-sampleCount,frameTimesMs.end()
    );

    //求平均low帧
    const double averageSlowFrameTimeMs = calculateAverage(slowestFrames);

    if (averageSlowFrameTimeMs <= 0.0) {
        return 0.0;
    }

    //返回结果
    return 1000.0 / averageSlowFrameTimeMs;
}
