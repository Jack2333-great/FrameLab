#pragma once

#include <vector>

#include "FrameData.h"

/*
 * BenchmarkRecorder
 *
 * 负责记录一次完整 Benchmark 测试中的所有帧。
 *
 * 它与 RealtimeFrameBuffer 的区别：
 *
 * RealtimeFrameBuffer 只保留最近一段时间的数据，
 * BenchmarkRecorder 会保留从开始记录到停止记录之间的全部数据。
 */

class BenchmarkRecorder
{
public:
    /*
     * 开始一次新的 Benchmark 记录。
     *
     * 开始时会清除上一次测试留下的数据，
     * 避免两次测试的帧混在一起。
     */
    void startRecording();

    /*
     * 停止当前 Benchmark 记录。
     *
     * 已经记录的帧不会被删除，
     * 后续可以用来构建 BenchmarkSession。
     */
    void stopRecording();

    /*
     * 添加一帧数据。
     *
     * 只有处于记录状态时，
     * 这一帧才会被保存。
     */
    void addFrame(const FrameData& frame);

    /*
     * 判断当前是否正在记录。
     */
    bool isRecording() const;

    /*
     * 获取当前已经记录的帧数。
     */
    int frameCount() const;

    /*
     * 获取已经记录的全部帧。
     *
     * 返回一份拷贝，
     * 外部修改返回值不会影响记录器内部的数据。
     */
    std::vector<FrameData> frames() const;
    // 停止后转移所有权；原有 frames() 的拷贝接口继续供教学和只读调用使用。
    std::vector<FrameData> takeFrames();
    bool atCapacity() const;

private:
    /*
     * 当前是否正在记录 Benchmark。
     */
    bool recording = false;

    /*
     * 保存本次测试记录到的所有帧。
     */
    std::vector<FrameData> recordedFrames;
};
