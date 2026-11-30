#pragma once

struct BenchmarkResult
{
    //帧数量
    int frameCount = 0;
    //平均帧时间
    double averageFrameTimeMs = 0.0;
    //平均帧数
    double averageFps = 0.0;
    //最小帧
    double minFps = 0.0;
    //最大帧
    double maxFps = 0.0;
    //1%Low帧
    double onePercentLowFps = 0.0;
    //0.1%Low帧
    double zeroPointOnePercentLowFps = 0.0;
    //第 95 百分位帧生成时间
    double p95FrameTimeMs = 0.0;
    //第 99 百分位帧生成时间
    double p99FrameTimeMs = 0.0;
};
