#include "BenchmarkResultView.h"
#include "core/DisplayedFrameTrend.h"

#include <QFrame>
#include <QGridLayout>
#include <QLabel>
#include <QStyle>
#include <QVBoxLayout>

namespace {
QLabel* makeLabel(const QString& name, QWidget* parent)
{
    auto* label = new QLabel(parent);
    label->setObjectName(name);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    return label;
}

// 每个指标拥有自己的标题和值，窄窗口下仍可沿右侧结果区滚动阅读。
QFrame* makeMetricCard(const QString& title, const QString& name, QLabel*& value, QWidget* parent)
{
    auto* card = new QFrame(parent);
    card->setProperty("resultMetric", true);
    auto* layout = new QVBoxLayout(card);
    layout->setContentsMargins(10, 8, 10, 8);
    layout->setSpacing(2);
    auto* caption = makeLabel(name + "Caption", card);
    caption->setProperty("resultMetricCaption", true);
    caption->setText(title);
    value = makeLabel(name, card);
    value->setProperty("resultMetricValue", true);
    layout->addWidget(caption);
    layout->addWidget(value);
    return card;
}
}

BenchmarkResultView::BenchmarkResultView(QWidget* parent) : QWidget(parent)
{
    setObjectName("benchmarkResultView");
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(10);

    auto* hero = new QFrame(this);
    hero->setObjectName("resultScoreHero");
    auto* heroLayout = new QVBoxLayout(hero);
    heroLayout->setContentsMargins(14, 11, 14, 11);
    heroLayout->setSpacing(3);
    scoreCaption = makeLabel("resultScoreCaption", hero);
    scoreValue = makeLabel("resultScoreValue", hero);
    heroLayout->addWidget(scoreCaption);
    heroLayout->addWidget(scoreValue);
    root->addWidget(hero);

    auto* rateTitle = makeLabel("resultRateTitle", this);
    rateTitle->setProperty("resultSectionTitle", true);
    rateTitle->setText("帧率表现");
    root->addWidget(rateTitle);
    auto* rateGrid = new QGridLayout;
    rateGrid->setContentsMargins(0, 0, 0, 0);
    rateGrid->setSpacing(7);
    rateGrid->addWidget(makeMetricCard("平均原始 FPS", "resultAverageFpsValue", averageFps, this), 0, 0);
    rateGrid->addWidget(makeMetricCard("平均显示 FPS", "resultDisplayedFpsValue", displayedFps, this), 0, 1);
    rateGrid->addWidget(makeMetricCard("1% Low FPS", "resultOnePercentLowValue", onePercentLow, this), 1, 0);
    rateGrid->addWidget(makeMetricCard("0.1% Low FPS", "resultZeroPointOnePercentLowValue", zeroPointOnePercentLow, this), 1, 1);
    rateGrid->addWidget(makeMetricCard("最低 FPS", "resultMinFpsValue", minFps, this), 2, 0);
    rateGrid->addWidget(makeMetricCard("最高 FPS", "resultMaxFpsValue", maxFps, this), 2, 1);
    rateGrid->addWidget(makeMetricCard("最低显示 FPS", "resultDisplayedMinFpsValue", displayedMinFps, this), 3, 0);
    rateGrid->addWidget(makeMetricCard("最高显示 FPS", "resultDisplayedMaxFpsValue", displayedMaxFps, this), 3, 1);
    rateGrid->setColumnStretch(0, 1);
    rateGrid->setColumnStretch(1, 1);
    root->addLayout(rateGrid);

    auto* timeTitle = makeLabel("resultTimeTitle", this);
    timeTitle->setProperty("resultSectionTitle", true);
    timeTitle->setText("帧时间 · 越低越平稳");
    root->addWidget(timeTitle);
    auto* timeGrid = new QGridLayout;
    timeGrid->setContentsMargins(0, 0, 0, 0);
    timeGrid->setSpacing(7);
    timeGrid->addWidget(makeMetricCard("平均帧时间", "resultAverageFrameTimeValue", averageFrameTime, this), 0, 0);
    timeGrid->addWidget(makeMetricCard("P95 帧时间", "resultP95Value", p95FrameTime, this), 0, 1);
    timeGrid->addWidget(makeMetricCard("P99 帧时间", "resultP99Value", p99FrameTime, this), 1, 0);
    timeGrid->addWidget(makeMetricCard("平均延迟", "resultLatencyValue", latency, this), 1, 1);
    timeGrid->setColumnStretch(0, 1);
    timeGrid->setColumnStretch(1, 1);
    root->addLayout(timeGrid);

    auto* details = new QFrame(this);
    details->setObjectName("resultDetails");
    auto* detailsLayout = new QVBoxLayout(details);
    detailsLayout->setContentsMargins(12, 9, 12, 9);
    detailsLayout->setSpacing(4);
    auto* detailsTitle = makeLabel("resultDetailsTitle", details);
    detailsTitle->setProperty("resultSectionTitle", true);
    detailsTitle->setText("测试依据");
    frameCount = makeLabel("resultFrameCountValue", details);
    duration = makeLabel("resultDurationValue", details);
    trust = makeLabel("resultTrustLabel", details);
    finish = makeLabel("resultFinishReasonLabel", details);
    detailsLayout->addWidget(detailsTitle);
    detailsLayout->addWidget(frameCount);
    detailsLayout->addWidget(duration);
    detailsLayout->addWidget(trust);
    detailsLayout->addWidget(finish);
    root->addWidget(details);
}

void BenchmarkResultView::setResult(const BenchmarkSession& session,
                                    const BenchmarkEvaluation& evaluation,
                                    const QString& finishReason)
{
    const auto& result = session.result;
    const auto fps = [](double value) { return QString::number(value, 'f', 2); };
    const auto ms = [&](double value) { return fps(value) + " ms"; };
    scoreCaption->setText(session.scoreVersion > 0
        ? QString("综合分数 · v%1").arg(session.scoreVersion)
        : QStringLiteral("综合分数 · 旧版记录"));
    scoreValue->setText(session.scoreVersion > 0
        ? QString::number(evaluation.score) : QStringLiteral("—"));
    averageFps->setText(fps(result.averageFps));
    const auto displayedStats = DisplayedFrameTrend::curve(session.displayFrames, 0, 0, 0)
        .value("statistics").toMap();
    const auto displayedValue = [&](const QString& key) {
        return displayedStats.value("available").toBool() ? fps(displayedStats.value(key).toDouble()) : QStringLiteral("—");
    };
    displayedFps->setText(displayedValue("average"));
    displayedMinFps->setText(displayedValue("minimum"));
    displayedMaxFps->setText(displayedValue("maximum"));
    onePercentLow->setText(fps(result.onePercentLowFps));
    zeroPointOnePercentLow->setText(fps(result.zeroPointOnePercentLowFps));
    minFps->setText(fps(result.minFps));
    maxFps->setText(fps(result.maxFps));
    averageFrameTime->setText(ms(result.averageFrameTimeMs));
    p95FrameTime->setText(ms(result.p95FrameTimeMs));
    p99FrameTime->setText(ms(result.p99FrameTimeMs));
    const auto latencyMetric = DisplayedFrameTrend::preferredLatencyMetric(session.displayFrames);
    const auto latencyStats = DisplayedFrameTrend::latencyCurve(session.displayFrames, latencyMetric, 0, 0, 0)
        .value("statistics").toMap();
    if (auto* caption = latency->parentWidget()->findChild<QLabel*>("resultLatencyValueCaption"))
        caption->setText("平均" + DisplayedFrameTrend::latencyLabel(latencyMetric));
    latency->setText(latencyStats.value("available").toBool() ? ms(latencyStats.value("average").toDouble()) : QStringLiteral("—"));
    latency->parentWidget()->setVisible(latencyStats.value("available").toBool());
    frameCount->setText(QString("有效帧数  ·  %1 帧").arg(result.frameCount));
    duration->setText(QString("测试时长  ·  %1 秒").arg(evaluation.durationMs / 1000.0, 0, 'f', 2));
    trust->setText("来源状态  ·  " + benchmarkTrustLabel(session.dataSource, session.importedRecord));
    finish->setText(finishReason.isEmpty() ? QString() : "结束方式  ·  " + finishReason);
    finish->setVisible(!finishReason.isEmpty());
}
