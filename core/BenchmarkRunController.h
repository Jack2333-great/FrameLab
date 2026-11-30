#pragma once

#include "BenchmarkProtocol.h"
#include "FrameData.h"

/*
 * BenchmarkRunProgress
 *
 * 保存标准测试当前已经完成的有效数据量。
 * 进度由“有效帧累计时长”和“有效帧数”中较慢的一项决定。
 */
struct BenchmarkRunProgress
{
    double durationMs = 0.0;
    int validFrameCount = 0;
    int progressPercent = 0;
    double remainingDurationMs = 0.0;
    int remainingFrameCount = 0;
    bool readyToComplete = false;
};

/*
 * BenchmarkRunController
 *
 * 管理一次标准 Benchmark 的实时门槛状态。
 * 它不保存全部帧、不分析 FPS，也不操作界面；完整帧仍由
 * BenchmarkRecorder 保存，最终资格仍由 BenchmarkProtocol 重新验证。
 */
class BenchmarkRunController
{
public:
    explicit BenchmarkRunController(
        double targetDurationMs = BenchmarkProtocol::MinimumDurationMs,
        int minimumFrameCount = BenchmarkProtocol::MinimumFrameCount);

    // 开始新测试并清空上一次的实时进度。
    void start();

    // 停止接收进度，但保留最后状态供界面显示。
    void stop();

    // 只累计有限且大于零的帧时间；返回更新后的进度。
    BenchmarkRunProgress observeFrame(const FrameData& frame);

    bool isRunning() const;
    BenchmarkRunProgress progress() const;

private:
    double targetDurationMs;
    int minimumFrameCount;
    double durationMs = 0.0;
    int validFrameCount = 0;
    bool running = false;
};
