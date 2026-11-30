#pragma once
#include "BenchmarkSession.h"
#include "BenchmarkHistoryPage.h"
#include <optional>
#include <QStringList>

struct BenchmarkMetricComparison
{
    QString name;
    bool higherIsBetter;
    double current, average, previous;
    // 百分比以历史值为分母，零基准不能产生有效百分比。
    static std::optional<double> percent(double current, double baseline);
};
struct BenchmarkConfigComparison
{
    QString name, current, previous;
    QStringList historical;
    bool changedFromHistory = false;
    bool changedFromPrevious = false;
};
struct BenchmarkComparison
{
    int count = 0;
    bool mixedConfiguration = false;
    QDateTime previousTime;
    std::vector<BenchmarkMetricComparison> metrics;
    std::vector<BenchmarkConfigComparison> configurations;
};

// 纯比较逻辑：重复记录、不同游戏、当前及未来记录均不得进入基准。
class BenchmarkSessionComparator
{
public:
    static BenchmarkComparison compare(const BenchmarkSession& current,
                                       const std::vector<BenchmarkSession>& history);
    // 摘要用数据库中的真实指纹去重，不伪造 frames，也不重新计算摘要指纹。
    static BenchmarkComparison compareSummaries(const BenchmarkSession& current,
                                                const BenchmarkSummaryList& history);
};
