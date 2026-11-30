#include "RealtimeFrameBuffer.h"
#include <cmath>
#include "FrameValidation.h"

RealtimeFrameBuffer::RealtimeFrameBuffer(double maxDurationMs)
    : maxDurationMs(maxDurationMs)
{
/*
     * 最大持续时间必须是大于 0 的有限数字。
     *
     * 如果传入 0、负数、NaN 或无穷大，
     * 就恢复为默认的 5000ms。
     */
    if (!std::isfinite(maxDurationMs)
        || maxDurationMs <= 0.0) {
        this->maxDurationMs = 5000.0;
    }
}

void RealtimeFrameBuffer::addFrame(const FrameData& frame)
{
    /*
     * 帧时间必须是大于 0 的有限数字。
     *
     * 如果收到 0、负数、NaN 或无穷大，
     * 就直接忽略这一帧，避免破坏 currentDurationMs。
     */
    if (!FrameValidation::usableTime(frame.frameTimeMs) || !std::isfinite(frame.frameIndex)) {
        return;
    }

    // 超长帧单独保留；下一帧到来先淘汰它，避免大数相减丢掉新帧时长。
    if (frame.frameTimeMs >= maxDurationMs || !std::isfinite(currentDurationMs + frame.frameTimeMs)
        || (frameCount() && frameBuffer[firstFrame].frameTimeMs >= maxDurationMs)) clear();
    frameBuffer.push_back(frame);

    currentDurationMs += frame.frameTimeMs;

    removeOldFrames();
}

std::vector<FrameData> RealtimeFrameBuffer::frames() const
{
    return {frameBuffer.begin()+firstFrame,frameBuffer.end()};
}

void RealtimeFrameBuffer::clear()
{
    frameBuffer.clear();
    firstFrame = 0;
    currentDurationMs = 0.0;
}

int RealtimeFrameBuffer::frameCount() const
{
    return static_cast<int>(frameBuffer.size()-firstFrame);
}

void RealtimeFrameBuffer::removeOldFrames()
{
    /*
     * 只要当前累计时长超过最大允许时长，
     * 就删除最旧的一帧。
     */
    while (frameCount() > 1
       && (currentDurationMs > maxDurationMs || frameCount() > 50000)) {
        /*
         * 最旧的一帧由逻辑队首 firstFrame 指向。
         * 删除它之前，先从 currentDurationMs 里减掉它的帧时间。
         */
        currentDurationMs -= frameBuffer[firstFrame].frameTimeMs;

        /*
         * 淘汰最前面的旧帧，不立即搬移后面的元素。
         */
        ++firstFrame;
    }
    // 达到批量阈值后压缩，摊销移动成本；极小异常间隔也不能无限增长内存。
    if(firstFrame>=4096 && firstFrame*2>=frameBuffer.size()) {
        frameBuffer.erase(frameBuffer.begin(),frameBuffer.begin()+firstFrame);firstFrame=0;
    }
}
