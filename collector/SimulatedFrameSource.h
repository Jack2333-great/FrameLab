#pragma once

#include "core/FrameData.h"

/*
 * SimulatedFrameSource
 *
 * 模拟帧数据源。
 *
 * 作用：
 * 1. 生成连续的 FrameData
 * 2. 管理模拟帧序号
 * 3. 按固定规律制造卡顿帧
 *
 * 这个类只负责生成数据，
 * 不负责定时、分析、记录或更新界面。
 */


class SimulatedFrameSource{
public:
    /*
     * 生成并返回下一帧模拟数据。
     */
    FrameData nextFrame();
private:
    /*
     * 下一次生成的帧序号。
     */
    double nextFrameIndex = 0.0;
};
