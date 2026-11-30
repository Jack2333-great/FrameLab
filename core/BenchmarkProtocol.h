#pragma once

#include <QString>
#include <QStringList>

#include "BenchmarkSession.h"

/*
 * BenchmarkEvaluation
 *
 * 描述一份测试在当前标准协议下的计算结果。
 * candidate 只表示可以交给未来服务端继续验证，不代表已经上榜。
 */
struct BenchmarkEvaluation
{
    double durationMs = 0.0;
    int score = 0;
    bool candidate = false;
    bool resultMatchesFrames = true;
    QStringList issues;
};

/*
 * BenchmarkProtocol
 *
 * 集中管理标准测试时长、最低帧数、评分公式和候选资格。
 * 将来修改公式时必须增加版本，不能悄悄改变旧成绩的含义。
 */
class BenchmarkProtocol
{
public:
    static constexpr int CurrentProtocolVersion = 2;
    static constexpr int CurrentScoreVersion = 1;
    static constexpr double MinimumDurationMs = 120000.0;
    static constexpr int MinimumFrameCount = 1200;

    static const QString ProtocolId;

    // 开始一次新测试时由程序写入，用户界面不能编辑这些字段。
    static void stampCurrent(BenchmarkSession& session);

    // 使用原始帧重新分析并检查规则，避免只信任 Session 中保存的结果。
    static BenchmarkEvaluation evaluate(const BenchmarkSession& session);

    // v1 分数：平均 FPS 60% + 1% Low 30% + 0.1% Low 10%，再乘 100。
    static int calculateScore(const BenchmarkResult& result);
};
