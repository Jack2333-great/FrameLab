#include "core/BenchmarkRecorder.h"

#include <cmath>
#include <iostream>
#include <vector>

/*
 * 判断两个浮点数是否足够接近。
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
    BenchmarkRecorder recorder;

    /*
     * 场景一：记录器刚创建时应该处于停止状态，
     * 此时收到的帧必须被忽略。
     */
    recorder.addFrame({0.0, 16.7});

    if (recorder.isRecording()
        || recorder.frameCount() != 0
        || !recorder.frames().empty()) {
        std::cerr
            << "BenchmarkRecorder initial-state test failed.\n";
        return 1;
    }

    std::cout
        << "BenchmarkRecorder initial-state test passed.\n";

    /*
     * 场景二：开始记录后保存收到的全部帧，
     * 并保持原来的帧序号和帧时间。
     */
    recorder.startRecording();
    recorder.addFrame({10.0, 16.7});
    recorder.addFrame({11.0, 45.0});

    const std::vector<FrameData> recordedFrames =
        recorder.frames();

    if (!recorder.isRecording()
        || recorder.frameCount() != 2
        || recordedFrames.size() != 2
        || !nearlyEqual(recordedFrames[0].frameIndex, 10.0)
        || !nearlyEqual(recordedFrames[0].frameTimeMs, 16.7)
        || !nearlyEqual(recordedFrames[1].frameIndex, 11.0)
        || !nearlyEqual(recordedFrames[1].frameTimeMs, 45.0)) {
        std::cerr
            << "BenchmarkRecorder active-recording test failed.\n";
        return 1;
    }

    std::cout
        << "BenchmarkRecorder active-recording test passed.\n";

    /*
     * 场景三：frames() 返回数据拷贝。
     * 修改外部副本不能改变记录器内部保存的帧。
     */
    std::vector<FrameData> copiedFrames =
        recorder.frames();

    copiedFrames[0].frameTimeMs = 999.0;
    copiedFrames.clear();

    const std::vector<FrameData> framesAfterCopyChange =
        recorder.frames();

    if (recorder.frameCount() != 2
        || framesAfterCopyChange.size() != 2
        || !nearlyEqual(
            framesAfterCopyChange[0].frameTimeMs,
            16.7)) {
        std::cerr
            << "BenchmarkRecorder copy-isolation test failed.\n";
        return 1;
    }

    std::cout
        << "BenchmarkRecorder copy-isolation test passed.\n";

    /*
     * 场景四：停止记录后保留已有帧，
     * 但忽略之后收到的新帧。
     */
    recorder.stopRecording();
    recorder.addFrame({12.0, 20.0});

    if (recorder.isRecording()
        || recorder.frameCount() != 2) {
        std::cerr
            << "BenchmarkRecorder stopped-state test failed.\n";
        return 1;
    }

    std::cout
        << "BenchmarkRecorder stopped-state test passed.\n";

    /*
     * 场景五：再次开始表示一次全新的测试，
     * 上一次记录的帧必须被清空。
     */
    recorder.startRecording();

    if (!recorder.isRecording()
        || recorder.frameCount() != 0
        || !recorder.frames().empty()) {
        std::cerr
            << "BenchmarkRecorder restart-clear test failed.\n";
        return 1;
    }

    recorder.addFrame({100.0, 8.3});

    if (recorder.frameCount() != 1
        || !nearlyEqual(
            recorder.frames().front().frameIndex,
            100.0)) {
        std::cerr
            << "BenchmarkRecorder new-session test failed.\n";
        return 1;
    }

    std::cout
        << "BenchmarkRecorder restart-clear test passed.\n";

    if (!recorder.takeFrames().empty() || recorder.frameCount()!=1) return 1;
    recorder.stopRecording();
    const auto moved=recorder.takeFrames();
    if(moved.size()!=1 || recorder.frameCount()!=0 || moved.front().frameIndex!=100.0)return 1;
    std::cout << "BenchmarkRecorder completed-frame ownership passed.\n";
    return 0;
}
