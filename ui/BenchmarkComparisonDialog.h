#pragma once
#include <QDialog>
#include "core/BenchmarkSession.h"

// 只展示已完成 Session 与历史基准，不修改记录或实时采集状态。
class BenchmarkComparisonDialog : public QDialog
{
public:
    BenchmarkComparisonDialog(const BenchmarkSession& current,
                              const std::vector<BenchmarkSession>& history, QWidget* parent = nullptr);
};
