#include "BenchmarkRecorder.h"
#include "FrameValidation.h"

void BenchmarkRecorder::startRecording(){

    /*
     * 每次开始都代表一次新的测试，
     * 因此先清除上一次记录的数据。
     */

    recordedFrames.clear();

    recording = true;
}

void BenchmarkRecorder::stopRecording(){

    /*
     * 停止后不清除 recordedFrames，
     * 因为这些数据还要用于分析和导出。
     */
    recording = false;
}

void BenchmarkRecorder::addFrame(const FrameData& frame){

    /*
     * 没有开始记录时忽略收到的帧。
     */
    if(!recording){
        return;
    }

    // 记录器自身也守住数据边界，不能只依赖当前采集器替它过滤。
    if (!std::isfinite(frame.frameIndex) || !FrameValidation::usableTime(frame.frameTimeMs)) return;

    if(!atCapacity()) recordedFrames.push_back(frame);
}

bool BenchmarkRecorder::isRecording()const{
    return recording;
}

int BenchmarkRecorder::frameCount()const{
    return static_cast<int>(recordedFrames.size());
}


std::vector<FrameData> BenchmarkRecorder::frames() const{
    return recordedFrames;
}

bool BenchmarkRecorder::atCapacity() const { return recordedFrames.size()>=FrameValidation::MaximumFrames; }
std::vector<FrameData> BenchmarkRecorder::takeFrames()
{
    if(recording) return {}; // 不能搬走正在变化的记录。
    auto result=std::move(recordedFrames);recordedFrames.clear();return result;
}
