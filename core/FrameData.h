#pragma once

struct FrameData
{
    //第几帧
    double frameIndex = 0;
    //帧时间
    double frameTimeMs = 0.0;
    // PresentMon 会话时间，用于把屏幕显示事件对齐到录制起点；旧报告与模拟帧没有此值。
    double presentTimeMs = -1.0;
};
