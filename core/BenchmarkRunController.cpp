#include "BenchmarkRunController.h"
#include "FrameValidation.h"

#include <algorithm>
#include <cmath>

BenchmarkRunController::BenchmarkRunController(
    double requestedDurationMs,
    int requestedFrameCount)
    // 非有限目标（例如正无穷）无法达标，统一回退到协议默认门槛。
    : targetDurationMs(std::isfinite(requestedDurationMs) && requestedDurationMs > 0.0
          ? requestedDurationMs
          : BenchmarkProtocol::MinimumDurationMs)
    , minimumFrameCount(requestedFrameCount > 0
          ? requestedFrameCount
          : BenchmarkProtocol::MinimumFrameCount)
{
}

void BenchmarkRunController::start()
{
    durationMs = 0.0;
    validFrameCount = 0;
    running = true;
}

void BenchmarkRunController::stop()
{
    running = false;
}

BenchmarkRunProgress BenchmarkRunController::observeFrame(const FrameData& frame)
{
    if (running && FrameValidation::usableTime(frame.frameTimeMs)
        && std::isfinite(frame.frameIndex)
        && std::isfinite(durationMs + frame.frameTimeMs)) {
        durationMs += frame.frameTimeMs;
        ++validFrameCount;
    }
    return progress();
}

bool BenchmarkRunController::isRunning() const
{
    return running;
}

BenchmarkRunProgress BenchmarkRunController::progress() const
{
    BenchmarkRunProgress current;
    current.durationMs = durationMs;
    current.validFrameCount = validFrameCount;
    current.remainingDurationMs = std::max(0.0, targetDurationMs - durationMs);
    current.remainingFrameCount = std::max(0, minimumFrameCount - validFrameCount);

    const double durationRatio = std::min(1.0, durationMs / targetDurationMs);
    const double frameRatio = std::min(1.0,
        static_cast<double>(validFrameCount) / static_cast<double>(minimumFrameCount));
    current.progressPercent = static_cast<int>(std::floor(std::min(durationRatio, frameRatio) * 100.0));
    current.readyToComplete = running
        && current.remainingDurationMs <= 0.0
        && current.remainingFrameCount == 0;
    return current;
}
