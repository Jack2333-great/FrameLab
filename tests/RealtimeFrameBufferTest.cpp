#include "core/RealtimeFrameBuffer.h"

#include <cmath>
#include <iostream>
#include <limits>
#include <vector>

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
    /*
     * 缓冲区最大时长为 25ms。
     *
     * 加入三帧 10ms 数据后累计时长为 30ms，
     * 因此最旧的第一帧应该被自动删除。
     */
    RealtimeFrameBuffer buffer(25.0);

    buffer.addFrame({1.0, 10.0});
    buffer.addFrame({2.0, 10.0});
    buffer.addFrame({3.0, 10.0});

    const std::vector<FrameData> retainedFrames =
        buffer.frames();

    const bool evictionTestPassed =
        buffer.frameCount() == 2
        && retainedFrames.size() == 2
        && nearlyEqual(retainedFrames[0].frameIndex, 2.0)
        && nearlyEqual(retainedFrames[0].frameTimeMs, 10.0)
        && nearlyEqual(retainedFrames[1].frameIndex, 3.0)
        && nearlyEqual(retainedFrames[1].frameTimeMs, 10.0);

    if (!evictionTestPassed) {
        std::cerr
            << "RealtimeFrameBuffer eviction test failed.\n";
        return 1;
    }

    std::cout
        << "RealtimeFrameBuffer eviction test passed.\n";

    /*
     * 0、负数、NaN 和无穷大都不是有效帧时间。
     *
     * addFrame() 应该直接忽略这些帧，
     * 不能改变当前缓冲区内容。
     */
    buffer.addFrame({4.0, 0.0});
    buffer.addFrame({5.0, -1.0});
    buffer.addFrame({
        6.0,
        std::numeric_limits<double>::quiet_NaN()
    });
    buffer.addFrame({
        7.0,
        std::numeric_limits<double>::infinity()
    });

    if (buffer.frameCount() != 2) {
        std::cerr
            << "RealtimeFrameBuffer invalid-frame test failed.\n";
        return 1;
    }

    std::cout
        << "RealtimeFrameBuffer invalid-frame test passed.\n";

    /*
     * clear() 应该同时清空帧数据和累计时长。
     *
     * 清空后再次加入一帧，
     * 可以确认缓冲区能够正常继续使用。
     */
    buffer.clear();

    if (buffer.frameCount() != 0
        || !buffer.frames().empty()) {
        std::cerr
            << "RealtimeFrameBuffer clear test failed.\n";
        return 1;
    }

    buffer.addFrame({8.0, 16.0});

    const std::vector<FrameData> framesAfterClear =
        buffer.frames();

    const bool reuseTestPassed =
        buffer.frameCount() == 1
        && framesAfterClear.size() == 1
        && nearlyEqual(framesAfterClear[0].frameIndex, 8.0)
        && nearlyEqual(framesAfterClear[0].frameTimeMs, 16.0);

    if (!reuseTestPassed) {
        std::cerr
            << "RealtimeFrameBuffer reuse test failed.\n";
        return 1;
    }

    std::cout
        << "RealtimeFrameBuffer clear-and-reuse test passed.\n";

    /*
     * 非法的最大时长应该恢复为默认的 5000ms。
     *
     * 连续加入两帧 1000ms 数据后，
     * 默认缓冲区仍应保留这两帧。
     */
    RealtimeFrameBuffer fallbackBuffer(0.0);

    fallbackBuffer.addFrame({1.0, 1000.0});
    fallbackBuffer.addFrame({2.0, 1000.0});

    if (fallbackBuffer.frameCount() != 2) {
        std::cerr
            << "RealtimeFrameBuffer fallback-duration test failed.\n";
        return 1;
    }

    std::cout
        << "RealtimeFrameBuffer fallback-duration test passed.\n";

    return 0;
}
