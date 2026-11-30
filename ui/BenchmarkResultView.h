#pragma once

#include <QWidget>

#include "core/BenchmarkProtocol.h"

class QLabel;

/*
 * BenchmarkResultView
 *
 * 只负责把一份已完成的 Session 排成易读的结果面板。
 * 组件展示已计算的结果。
 */
class BenchmarkResultView : public QWidget
{
public:
    explicit BenchmarkResultView(QWidget* parent = nullptr);

    // 完成测试与加载历史共用同一入口；结束原因仅在本次录制后显示。
    void setResult(const BenchmarkSession& session, const BenchmarkEvaluation& evaluation,
                   const QString& finishReason = QString());

private:
    QLabel* scoreCaption = nullptr;
    QLabel* scoreValue = nullptr;
    QLabel* averageFps = nullptr;
    QLabel* displayedFps = nullptr;
    QLabel* displayedMinFps = nullptr;
    QLabel* displayedMaxFps = nullptr;
    QLabel* onePercentLow = nullptr;
    QLabel* zeroPointOnePercentLow = nullptr;
    QLabel* minFps = nullptr;
    QLabel* maxFps = nullptr;
    QLabel* averageFrameTime = nullptr;
    QLabel* p95FrameTime = nullptr;
    QLabel* p99FrameTime = nullptr;
    QLabel* latency = nullptr;
    QLabel* frameCount = nullptr;
    QLabel* duration = nullptr;
    QLabel* trust = nullptr;
    QLabel* finish = nullptr;
};
