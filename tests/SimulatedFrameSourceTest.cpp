#include "collector/SimulatedFrameSource.h"

#include <cmath>
#include <iostream>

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
    SimulatedFrameSource frameSource;

    /*
     * 连续生成第 0 到第 20 帧。
     *
     * 普通帧应该是 16.7ms，
     * 第 10 帧和第 20 帧应该是 45ms 卡顿帧。
     */
    for (int expectedIndex = 0;
         expectedIndex <= 20;
         ++expectedIndex) {
        const FrameData frame =
            frameSource.nextFrame();

        const bool shouldBeStutterFrame =
            expectedIndex > 0
            && expectedIndex % 10 == 0;

        const double expectedFrameTimeMs =
            shouldBeStutterFrame ? 45.0 : 16.7;

        if (!nearlyEqual(
                frame.frameIndex,
                static_cast<double>(expectedIndex))
            || !nearlyEqual(
                frame.frameTimeMs,
                expectedFrameTimeMs)) {
            std::cerr
                << "SimulatedFrameSource sequence test failed at frame "
                << expectedIndex
                << ".\n";
            return 1;
        }
    }

    std::cout
        << "SimulatedFrameSource sequence test passed.\n";

    /*
     * 每个数据源对象都应该从第 0 帧开始。
     * 这可以确认帧序号属于对象自身，而不是全局状态。
     */
    SimulatedFrameSource secondFrameSource;

    const FrameData firstFrameFromSecondSource =
        secondFrameSource.nextFrame();

    if (!nearlyEqual(
            firstFrameFromSecondSource.frameIndex,
            0.0)
        || !nearlyEqual(
            firstFrameFromSecondSource.frameTimeMs,
            16.7)) {
        std::cerr
            << "SimulatedFrameSource independent-state test failed.\n";
        return 1;
    }

    std::cout
        << "SimulatedFrameSource independent-state test passed.\n";

    return 0;
}
