#pragma once

#include <vector>

#include "FrameData.h"

/*
 * RealtimeFrameBuffer
 *
 * 实时帧数据缓冲区。
 *
 * 作用：
 * 1. 不断接收新的 FrameData
 * 2. 根据 frameTimeMs 统计当前缓冲区覆盖了多少毫秒
 * 3. 只保留最近 maxDurationMs 毫秒左右的帧数据
 *
 * 注意：
 * 你的 FrameData 里没有 timestampMs。
 * 所以这里不是根据“时间戳”删除旧帧，
 * 而是根据 frameTimeMs 的累计总时长来删除旧帧。
 */
class RealtimeFrameBuffer
{
public:
    /*
     * 构造函数
     *
     * maxDurationMs：
     * 缓冲区最多保留多少毫秒的帧数据。
     *
     * 默认 5000.0：
     * 表示默认保留最近大约 5 秒的数据。
     */
    explicit RealtimeFrameBuffer(double maxDurationMs = 5000.0);

    /*
     * 添加一帧数据。
     *
     * frame：
     * 新加入的一帧。
     *
     * 加入后：
     * 1. 保存到 frameBuffer
     * 2. 把这一帧的 frameTimeMs 加到 currentDurationMs
     * 3. 删除太旧的帧
     */
    void addFrame(const FrameData& frame);

    /*
     * 获取当前缓冲区里的所有帧数据。
     *
     * 返回的是一份拷贝。
     */
    std::vector<FrameData> frames() const;

    /*
     * 清空所有帧数据。
     */
    void clear();

    /*
     * 获取当前缓冲区里保存了多少帧。
     */
    int frameCount() const;

private:
    /*
     * 最多保留多少毫秒的帧数据。
     */
    double maxDurationMs;

    /*
     * 当前缓冲区里所有 frameTimeMs 加起来的总时长。
     *
     * 例如缓冲区里有：
     * 16ms, 17ms, 18ms
     *
     * 那么 currentDurationMs = 51ms。
     */
    double currentDurationMs = 0.0;

    /*
     * 真正保存帧数据的容器。
     */
    std::vector<FrameData> frameBuffer;
    // 逻辑队首前移，不在每帧到来时搬移整个 vector。
    std::size_t firstFrame = 0;

    /*
     * 删除过旧的帧。
     *
     * 判断标准：
     * 如果 currentDurationMs 超过 maxDurationMs，
     * 就从最前面删除旧帧，并减掉它的 frameTimeMs。
     */
    void removeOldFrames();
};
