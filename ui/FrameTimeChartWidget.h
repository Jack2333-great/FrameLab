#pragma once

#include <QChartView>
#include <QVariantMap>
#include <deque>

#include "core/FrameData.h"

class QLineSeries;
class QValueAxis;

/*
 * FrameTimeChartWidget
 *
 * 实时曲线控件：接收帧时间，显示换算后的帧率。
 *
 * 作用：
 * 1. 接收新的 FrameData
 * 2. 保存最近一部分曲线点
 * 3. 使用横轴显示帧序号
 * 4. 使用纵轴显示帧率（FPS）
 */

class FrameTimeChartWidget : public QChartView{
public:
    explicit FrameTimeChartWidget(
        QWidget* parent = nullptr);

    /*
     * 向曲线中加入一帧数据。
     */
    void addFrame(const FrameData& frame, bool updateChart = true);
    // Quick 直接读业务曲线值，不驱动隐藏的 QChart 场景更新。
    QVariantMap curveSnapshot() const;
    // 切换来源/开始新采集时清空，避免不同来源的帧序号连成一条线。
    void clearFrames();

private:
    std::deque<FrameData> curveFrames;
    /*
     * 曲线最多显示最近 120 帧。
     */
    static constexpr int maxPointCount = 120;

    QLineSeries* frameTimeSeries = nullptr;
    QValueAxis* frameIndexAxis = nullptr;
    QValueAxis* frameTimeAxis = nullptr;
};
