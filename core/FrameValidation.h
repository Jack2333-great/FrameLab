#pragma once
#include <cmath>
#include <cstddef>

// 只拒绝不可计算的数值，不裁剪真实长帧，也不改变指标定义。
namespace FrameValidation {
inline bool usableTime(double milliseconds)
{
    return std::isfinite(milliseconds) && milliseconds > 0.0
        && std::isfinite(1000.0 / milliseconds) && 1000.0 / milliseconds > 0.0;
}
inline constexpr std::size_t MaximumFrames = 1000000;
// 带缩进的本地导出比上传 JSON 大；字节预算与帧数预算分别检查。
inline constexpr long long MaximumJsonBytes = 256LL * 1024 * 1024;
}
