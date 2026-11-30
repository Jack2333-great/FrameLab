#include "FrameTimeChartWidget.h"
#include "core/FrameValidation.h"

#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>

FrameTimeChartWidget::FrameTimeChartWidget(QWidget* parent) : QWidget(parent)
{
    setMinimumHeight(160);
}

void FrameTimeChartWidget::clearFrames()
{
    curveFrames.clear();
    update();
}

void FrameTimeChartWidget::addFrame(const FrameData& frame, bool updateChart)
{
    if (!std::isfinite(frame.frameIndex) || !FrameValidation::usableTime(frame.frameTimeMs))
        return;

    curveFrames.push_back(frame);
    if (curveFrames.size() > maxPointCount)
        curveFrames.pop_front();
    if (updateChart)
        update();
}

void FrameTimeChartWidget::paintEvent(QPaintEvent*)
{
    // Widgets 和 Quick 共用同一份滚动快照。隐藏控制器无需每帧重绘。
    const auto curve = curveSnapshot();
    const QRectF plot = QRectF(rect()).adjusted(53, 26, -18, -43);
    QPainter painter(this);
    painter.fillRect(rect(), QColor("#ffffff"));
    if (plot.isEmpty()) return;

    painter.setRenderHint(QPainter::Antialiasing);
    const double minimum = curve.value("left").toDouble();
    const double maximum = curve.value("right").toDouble();
    const double upper = curve.value("upper").toDouble();
    const double range = maximum - minimum;
    const bool timed = curve.value("xUnit").toString() == QStringLiteral("秒");
    const int xTicks = timed || range >= 4 ? 5 : std::max(2, static_cast<int>(range + 1));
    const QColor grid("#eee9f6"), label("#817895");

    for (int i = 0; i < 5; ++i) {
        const double fraction = i / 4.0;
        const double y = plot.bottom() - plot.height() * fraction;
        painter.setPen(grid);
        painter.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        painter.setPen(label);
        painter.drawText(QRectF(0, y - 9, plot.left() - 6, 18), Qt::AlignRight | Qt::AlignVCenter,
                         QString::number(upper * fraction, 'f', 1));
    }
    for (int i = 0; i < xTicks; ++i) {
        const double fraction = double(i) / (xTicks - 1);
        const double x = plot.left() + plot.width() * fraction;
        painter.setPen(grid);
        painter.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
        painter.setPen(label);
        const int digits = timed ? (range < .01 ? 3 : 2) : 0;
        painter.drawText(QRectF(x - 20, plot.bottom() + 5, 40, 16), Qt::AlignCenter,
                         QString::number(minimum + range * fraction, 'f', digits));
    }
    painter.setPen(label);
    painter.drawText(QRectF(plot.left(), 2, 55, 18), Qt::AlignVCenter, QStringLiteral("FPS"));
    painter.drawText(QRectF(plot.left(), plot.bottom() + 23, plot.width(), 16), Qt::AlignCenter,
                     curve.value("xUnit").toString());

    const auto points = curve.value("points").toList();
    QPainterPath line;
    for (const auto& sample : points) {
        const auto value = sample.toMap();
        const QPointF point(plot.left() + plot.width() * (value.value("x").toDouble() - minimum) / range,
                            plot.bottom() - plot.height() * value.value("y").toDouble() / upper);
        if (line.elementCount() == 0)
            line.moveTo(point);
        else
            line.lineTo(point);
    }
    painter.setClipRect(plot.adjusted(-1, -1, 1, 1));
    painter.setPen(QPen(QColor("#8761d6"), 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    if (points.size() == 1)
        painter.drawPoint(line.currentPosition());
    else
        painter.drawPath(line);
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
