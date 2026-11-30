#include "SimulatedFrameSource.h"

FrameData SimulatedFrameSource::nextFrame(){
    /*
     * 大多数模拟帧使用 16.7ms，
     * 大约相当于 60 FPS。
     */

    double frameTimeMs = 16.7;

    /*
     * 每第 10 帧制造一次 45ms 卡顿。
     *
     * 第 0 帧不作为卡顿帧，
     * 因此先判断 nextFrameIndex > 0。
     */

    if(nextFrameIndex > 0
        && static_cast<int>(nextFrameIndex)%10==0){
        frameTimeMs = 45.0;
    }

    /*
     * 使用当前序号和计算出的帧时间
     * 创建一帧模拟数据。
     */

    const FrameData frame{
        nextFrameIndex,
        frameTimeMs
    };

    /*
     * 为下一次生成帧数据准备序号。
     */

    nextFrameIndex +=1.0;

    return frame;
}
