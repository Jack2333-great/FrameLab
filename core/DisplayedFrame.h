#pragma once

#include <cstddef>
#include <cmath>

struct DisplayedFrame
{
    // 采集层使用 PresentMon 会话时间，报告保存相对本次录制起点的时间。
    double timeMs = 0.0;
    bool generated = false;
    double pcLatencyMs = -1.0;
    double presentLatencyMs = -1.0;
};

namespace DisplayFrameLimits {
inline constexpr std::size_t MaximumSamples = 2000000;
inline constexpr double MaximumTimeMs = 86400000.0;
inline constexpr double GapMs = 3000.0;
inline bool usableLatency(double ms) { return std::isfinite(ms) && ms > 0.0 && ms <= MaximumTimeMs; }
}
