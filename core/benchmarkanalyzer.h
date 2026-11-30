#pragma once

#include "BenchmarkResult.h"

#include <vector>

#include "FrameData.h"

class BenchmarkAnalyzer
{
public:
    //构造函数默认初始化
    BenchmarkAnalyzer() = default;
    //analyze函数，返回BenchmarkResult类，作为外部接口
    BenchmarkResult analyze(const std::vector<double>& frameTimesMs) const;
    //重载函数
    BenchmarkResult analyze(const std::vector<FrameData>& frames) const;

private:
    // 两个输入重载共用已过滤数组，只排序一次。
    BenchmarkResult analyzeValidated(std::vector<double> values) const;
    //计算平均帧
    static double calculateAverage(const std::vector<double>& values);
    //计算帧时间的百分位数，用于分析卡顿情况
    static double calculatePercentile(const std::vector<double>& values, double percentile);
    //计算低帧率指标，例如 1% Low FPS 或 0.1% Low FPS
    static double calculateLowFps(const std::vector<double>& frameTimesMs, double ratio);
};
