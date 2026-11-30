#pragma once
#include "RtssSharedMemoryClient.h"

// RTSS 的区间统计只补充实时 FPS/帧时间，不能送入 Recorder 或计算 Low。
// 至少观察到一次采样区间前进，才把共享内存里的数值视为实时数据。
class RtssFrameTelemetry
{
public:
    void reset() { *this = RtssFrameTelemetry{}; }
    void observe(quint32 targetPid, const QVector<RtssApplicationInfo>& applications, qint64 nowMs)
    {
        if (pid != targetPid) { reset(); pid = targetPid; }
        const RtssApplicationInfo* found = nullptr;
        for (const auto& app : applications) if (targetPid && app.processId == targetPid) { found = &app; break; }
        if (!found || !found->sampleStartMs || !found->sampleFrames || !found->frameTimeMicroseconds
            || quint32(found->sampleEndMs - found->sampleStartMs) == 0
            || quint32(found->sampleEndMs - found->sampleStartMs) > 60000) {
            reset(); pid = targetPid; return;
        }
        if (observed && found->sampleEndMs != sample.sampleEndMs) updatedAt = nowMs;
        observed = true;
        sample = *found;
    }
    bool fresh(qint64 nowMs) const { return updatedAt >= 0 && nowMs >= updatedAt && nowMs - updatedAt <= 3000; }
    double fps() const {
        const quint32 duration = sample.sampleEndMs - sample.sampleStartMs;
        return duration ? 1000.0 * sample.sampleFrames / duration : 0.0;
    }
    double frameTimeMs() const { return sample.frameTimeMicroseconds / 1000.0; }
private:
    quint32 pid = 0;
    bool observed = false;
    qint64 updatedAt = -1;
    RtssApplicationInfo sample;
};
