
#include "FrameTimeChartWidget.h"
#include "core/FrameValidation.h"

#include <cmath>
#include <algorithm>

#include <QChart>
#include <QLineSeries>
#include <QPainter>
#include <QValueAxis>

FrameTimeChartWidget::FrameTimeChartWidget(
    QWidget* parent):QChartView(parent)
    ,frameTimeSeries(new QLineSeries)
    , frameIndexAxis(new QValueAxis)
    , frameTimeAxis(new QValueAxis)
{

    /*
     * QChart 负责组织曲线、坐标轴和标题。
     */

    QChart* frameTimeChart = new QChart;

    // 面板本身已有标题，曲线不再重复占一行，给真实数据更多空间。
    frameTimeChart->setTitle(QString());
    frameTimeChart->legend()->hide();
    frameTimeChart->addSeries(frameTimeSeries);

    /*
     * 横轴显示帧序号。
     */
    frameIndexAxis->setTitleText("帧序号");
    frameIndexAxis->setLabelFormat("%.0f");
    frameIndexAxis->setRange(0.0, 120.0);

    /*
     * 纵轴显示由帧时间换算的帧率。
     *
     * 初始使用 0 到 60 FPS 的范围，
     * 后续根据当前可见数据自动扩展。
     */

    // 保留控件与成员名称；显示值换算为FPS，原始帧时间仍由记录器保存。
    frameTimeAxis->setTitleText("帧率（FPS）");
    frameTimeAxis->setLabelFormat("%.1f");
    frameTimeAxis->setRange(0.0, 60.0);

    frameTimeChart->addAxis(
        frameIndexAxis,
        Qt::AlignBottom);

    frameTimeChart->addAxis(
        frameTimeAxis,
        Qt::AlignLeft);

    frameTimeSeries->attachAxis(frameIndexAxis);
    frameTimeSeries->attachAxis(frameTimeAxis);

    /*
     * 让折线边缘显示得更平滑。
     */
    setRenderHint(QPainter::Antialiasing);

    setChart(frameTimeChart);
    // 与浅色内容面统一；关闭动画，避免高频采集产生动画排队。
    frameTimeChart->setAnimationOptions(QChart::NoAnimation);
    frameTimeChart->setBackgroundBrush(QColor("#ffffff"));
    frameTimeChart->setTitleBrush(QColor("#493471"));
    frameTimeChart->setMargins(QMargins(4, 4, 4, 4));
    setBackgroundBrush(QColor("#ffffff"));
    setFrameShape(QFrame::NoFrame);
    frameTimeSeries->setPen(QPen(QColor("#8761d6"), 1.2));
    for (auto* axis : {frameIndexAxis, frameTimeAxis}) {
        axis->setLabelsColor(QColor("#817895"));
        axis->setTitleBrush(QColor("#817895"));
        axis->setGridLinePen(QPen(QColor("#eee9f6")));
        axis->setLinePen(QPen(QColor("#d9cee9")));
    }
}

void FrameTimeChartWidget::clearFrames()
{
    frameTimeSeries->clear();
    curveFrames.clear();
    frameIndexAxis->setRange(0, 120);
    frameTimeAxis->setRange(0, 60);
}

void FrameTimeChartWidget::addFrame(
    const FrameData& frame, bool updateChart)
{
    /*
     * 无效数据不应该进入曲线。
     */
    if (!std::isfinite(frame.frameIndex)
        || !FrameValidation::usableTime(frame.frameTimeMs)) {
        return;
    }

    curveFrames.push_back(frame);
    if(curveFrames.size()>maxPointCount)curveFrames.pop_front();
    if(!updateChart)return;
    frameTimeSeries->append(
        frame.frameIndex,
        1000.0 / frame.frameTimeMs);
    /*
     * 曲线超过 120 个点时，
     * 删除最早的点，只显示最近的数据。
     */
    const qsizetype excessPointCount =
        frameTimeSeries->count() - maxPointCount;

    if (excessPointCount > 0) {
        frameTimeSeries->removePoints(
            0,
            excessPointCount);
    }

    // 保留 60 FPS 基线，同时只根据当前可见点调整真实采集的纵轴。
    double upper = 60.0;
    for (const auto& point : frameTimeSeries->points()) {
        upper = std::max(upper, point.y() * 1.15);
    }
    frameTimeAxis->setRange(0, upper);

    /*
     * 根据当前保留的第一个点和最后一个点
     * 更新横轴显示范围。
     */
    const double firstFrameIndex =
        frameTimeSeries->at(0).x();

    const double lastFrameIndex =
        frameTimeSeries->at(
            frameTimeSeries->count()-1).x();
    // 数据不足五帧时减少刻度，避免整数标签重复显示 0、1、1、2、2。
    frameIndexAxis->setTickCount(static_cast<int>(std::clamp(lastFrameIndex - firstFrameIndex + 1.0, 2.0, 5.0)));

    if(firstFrameIndex == lastFrameIndex){
        frameIndexAxis->setRange(
            firstFrameIndex,
            firstFrameIndex + 1.0);
    }
    else {
        frameIndexAxis->setRange(
            firstFrameIndex,
            lastFrameIndex);
    }

}

QVariantMap FrameTimeChartWidget::curveSnapshot() const
{
    QVariantList points;double upper=60;
    const bool timed = !curveFrames.empty() && std::all_of(curveFrames.cbegin(),curveFrames.cend(),
        [](const FrameData& frame){return frame.presentTimeMs >= 0;});
    const auto x = [timed](const FrameData& frame){return timed ? frame.presentTimeMs / 1000.0 : frame.frameIndex;};
    for(const auto& frame:curveFrames) {
        points.append(QVariantMap{{"x",x(frame)},{"y",1000.0/frame.frameTimeMs}});
        upper=std::max(upper,1000.0/frame.frameTimeMs*1.15);
    }
    const double left=curveFrames.empty()?0:x(curveFrames.front());
    double right=curveFrames.empty()?120:x(curveFrames.back());
    if(right==left)right=left+(timed ? .001 : 1.0);
    double duration=0,minimum=0,maximum=0;
    for(const auto& f:curveFrames){const double fps=1000.0/f.frameTimeMs;duration+=f.frameTimeMs;if(!maximum)minimum=fps;minimum=std::min(minimum,fps);maximum=std::max(maximum,fps);}
    return {{"statistics",QVariantMap{{"available",!curveFrames.empty()},{"minimum",minimum},{"maximum",maximum},{"average",duration>0?1000*curveFrames.size()/duration:0}}},{"points",points},{"left",left},{"right",right},{"upper",upper},{"unit","FPS"},{"xUnit",timed?QStringLiteral("秒"):QStringLiteral("帧序号")}};
}
