#pragma once

#include <QString>
#include <vector>

#include "BenchmarkSession.h"
#include "GameProfile.h"
#include "FrameData.h"

class BenchmarkSessionBuilder
{
public:
    BenchmarkSessionBuilder() = default;
    // 记录结束时转移帧的所有权，不再复制整场测试数据。
    BenchmarkSession build(BenchmarkSession environment, std::vector<FrameData>&& frames) const;
    // 根据记录开始时冻结的配置构建 Session，不从模拟 Profile 推测实际设置。
    BenchmarkSession build(const BenchmarkSession& environment,
                           const std::vector<FrameData>& frames) const;

    BenchmarkSession build(
        const QString& gameName,
        const QString& resolution,
        const GameProfile& profile,
        const std::vector<FrameData>& frames
        ) const;
};
