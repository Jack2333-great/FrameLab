#pragma once

#include "DisplayedFrame.h"
#include "FrameValidation.h"
#include <QVariantMap>
#include <algorithm>
#include <limits>
#include <vector>

namespace DisplayedFrameTrend {
inline QVariantMap curve(const std::vector<DisplayedFrame>& frames, double from, double to, double right)
{
    QVariantList points;
    double upper = 60.0, minimum = std::numeric_limits<double>::infinity(), maximum = 0.0, coveredMs = 0.0;
    int intervals = 0;
    int generated = 0;
    const auto begin = std::lower_bound(frames.cbegin(), frames.cend(), from * 1000.0,
        [](const DisplayedFrame& frame, double time) { return frame.timeMs < time; });
    const auto end = to > from ? std::upper_bound(begin, frames.cend(), to * 1000.0,
        [](double time, const DisplayedFrame& frame) { return time < frame.timeMs; }) : frames.cend();
    const auto step = std::max<std::ptrdiff_t>(1, (end - begin + 999) / 1000);
    for (auto cursor = begin; cursor != end;) {
        const auto bucketBegin = cursor;
        const auto bucketEnd = cursor + std::min(step, end - cursor);
        auto low = end, high = end;
        double lowFps = 0.0, highFps = 0.0;
        bool gap = false;
        for (; cursor != bucketEnd; ++cursor) {
            if (cursor->generated) ++generated;
            if (cursor == begin) continue;
            const double delta = cursor->timeMs - (cursor - 1)->timeMs;
            if (!FrameValidation::usableTime(delta) || delta > DisplayFrameLimits::GapMs) {
                gap = true;
                continue;
            }
            const double fps = 1000.0 / delta;
            if (low == end || fps < lowFps) { low = cursor; lowFps = fps; }
            if (high == end || fps > highFps) { high = cursor; highFps = fps; }
            minimum = std::min(minimum, fps);
            maximum = std::max(maximum, fps);
            coveredMs += delta;
            ++intervals;
        }
        if (gap) points.append(QVariantMap{{"x",bucketBegin->timeMs / 1000.0},{"y",QVariant()}});
        if (low != end) {
            if (high < low) { std::swap(low, high); std::swap(lowFps, highFps); }
            points.append(QVariantMap{{"x",low->timeMs / 1000.0},{"y",lowFps}});
            if (low != high) {
                if (gap) points.append(QVariantMap{{"x",high->timeMs / 1000.0},{"y",QVariant()}});
                points.append(QVariantMap{{"x",high->timeMs / 1000.0},{"y",highFps}});
            }
        }
    }
    upper = std::max(upper, maximum * 1.1);
    const QVariant average = intervals > 0 ? QVariant(intervals * 1000.0 / coveredMs) : QVariant();
    return {{"statistics",QVariantMap{{"available",intervals > 0},{"minimum",intervals > 0 ? minimum : 0.0},
        {"maximum",maximum},{"average",average},{"generated",generated}}},{"points",points},{"left",from},{"right",right},
        {"upper",upper},{"unit","FPS"},{"xUnit",QStringLiteral("秒")}};
}

inline double DisplayedFrame::* preferredLatencyMetric(const std::vector<DisplayedFrame>& frames)
{
    return std::any_of(frames.cbegin(),frames.cend(),[](const auto& frame) {
        return DisplayFrameLimits::usableLatency(frame.pcLatencyMs);
    }) ? &DisplayedFrame::pcLatencyMs : &DisplayedFrame::presentLatencyMs;
}

inline QString latencyLabel(double DisplayedFrame::*metric)
{
    return metric == &DisplayedFrame::pcLatencyMs ? QStringLiteral("PC 延迟") : QStringLiteral("提交到显示延迟");
}

inline QVariantMap latencyCurve(const std::vector<DisplayedFrame>& frames, double DisplayedFrame::*metric,
                               double from, double to, double right)
{
    const auto begin = std::lower_bound(frames.cbegin(), frames.cend(), from * 1000.0,
        [](const DisplayedFrame& frame, double time) { return frame.timeMs < time; });
    const auto end = to > from ? std::upper_bound(begin, frames.cend(), to * 1000.0,
        [](double time, const DisplayedFrame& frame) { return time < frame.timeMs; }) : frames.cend();
    const auto step = std::max<std::ptrdiff_t>(1, (end - begin + 599) / 600);
    QVariantList points;
    double minimum = std::numeric_limits<double>::infinity(), maximum = 0.0, total = 0.0;
    int count = 0;
    bool lastPointValid = false;
    for (auto bucket = begin; bucket != end;) {
        const auto bucketEnd = bucket + std::min(step, end - bucket);
        auto low = end, high = end;
        bool gap = false;
        for (auto frame = bucket; frame != bucketEnd; ++frame) {
            const double latency = (*frame).*metric;
            if (frame != begin && frame->timeMs - (frame - 1)->timeMs > DisplayFrameLimits::GapMs) gap = true;
            if (!DisplayFrameLimits::usableLatency(latency)) { gap = true; continue; }
            if (low == end || latency < (*low).*metric) low = frame;
            if (high == end || latency > (*high).*metric) high = frame;
            minimum = std::min(minimum, latency);
            maximum = std::max(maximum, latency);
            total += latency;
            ++count;
        }
        if (gap && lastPointValid) {
            points.append(QVariantMap{{"x",bucket->timeMs / 1000.0},{"y",QVariant()}});
            lastPointValid = false;
        }
        if (low != end) {
            if (high < low) std::swap(low, high);
            points.append(QVariantMap{{"x",low->timeMs / 1000.0},{"y",(*low).*metric}});
            if (low != high) {
                if (gap) points.append(QVariantMap{{"x",high->timeMs / 1000.0},{"y",QVariant()}});
                points.append(QVariantMap{{"x",high->timeMs / 1000.0},{"y",(*high).*metric}});
            }
            lastPointValid = true;
        }
        bucket = bucketEnd;
    }
    return {{"statistics",QVariantMap{{"available",count > 0},{"count",count},{"minimum",count ? minimum : 0.0},
        {"maximum",maximum},{"average",count ? QVariant(total / count) : QVariant()}}},
        {"points",points},{"left",from},{"right",right},{"upper",std::max(5.0, maximum * 1.1)},
        {"unit","ms"},{"xUnit",QStringLiteral("秒")}};
}
}
