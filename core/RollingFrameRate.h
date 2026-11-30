#pragma once

#include <algorithm>
#include <cmath>
#include <deque>
#include <optional>

// 两个计数器可以共用一个采集时钟终点，且各自保留自己的帧事件。
class RollingFrameRate {
public:
    void clear() { times.clear(); start = -1.0; }

    void accept(double timeMs)
    {
        if (!std::isfinite(timeMs) || timeMs < 0.0 || (!times.empty() && timeMs <= times.back())) return;
        if (!times.empty() && timeMs - times.back() > WindowMs) clear();
        if (times.empty()) start = timeMs;
        times.push_back(timeMs);
        while (times.front() <= timeMs - WindowMs || times.size() > 10000) times.pop_front();
    }

    std::optional<double> fps(double windowEndMs) const
    {
        if (times.size() < 2 || windowEndMs < times.back() || windowEndMs - times.back() >= WindowMs)
            return std::nullopt;
        if (windowEndMs - start < WindowMs)
            return (times.size() - 1) * WindowMs / (times.back() - times.front());
        const auto first = std::upper_bound(times.begin(), times.end(), windowEndMs - WindowMs);
        return static_cast<double>(times.end() - first);
    }

private:
    static constexpr double WindowMs = 1000.0;
    std::deque<double> times;
    double start = -1.0;
};
