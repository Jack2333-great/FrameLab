#include "ui/FrameTimeChartWidget.h"

#include <cmath>
#include <iostream>
#include <limits>
#include <vector>

#include <QApplication>
#include <QChart>
#include <QLineSeries>
#include <QValueAxis>

/*
 * 判断两个浮点数是否足够接近。
 *
 * 坐标轴范围和曲线点使用 double，
 * 因此不直接使用 == 比较。
 */
bool nearlyEqual(
    double left,
    double right,
    double tolerance = 0.0001)
{
    return std::abs(left - right) <= tolerance;
}

/*
 * FrameTimeChartWidget 内部只创建一条折线。
 * 测试通过 QChart 的公开接口找到这条折线，
 * 不需要破坏控件的 private 封装。
 */
QLineSeries* findFrameTimeSeries(
    FrameTimeChartWidget& widget)
{
    const QList<QAbstractSeries*> seriesList =
        widget.chart()->series();

    if (seriesList.size() != 1) {
        return nullptr;
    }

    return qobject_cast<QLineSeries*>(
        seriesList.constFirst());
}

QValueAxis* findValueAxis(
    FrameTimeChartWidget& widget,
    QLineSeries* series,
    Qt::Orientation orientation)
{
    const QList<QAbstractAxis*> axes =
        widget.chart()->axes(
            orientation,
            series);

    if (axes.size() != 1) {
        return nullptr;
    }

    return qobject_cast<QValueAxis*>(
        axes.constFirst());
}

int main(
    int argc,
    char* argv[])
{
    QApplication application(argc, argv);

    /*
     * 场景一：控件刚创建时没有曲线点，
     * 横轴和纵轴应该使用构造函数设置的初始范围。
     */
    FrameTimeChartWidget initialWidget;

    QLineSeries* initialSeries =
        findFrameTimeSeries(initialWidget);

    if (initialSeries == nullptr) {
        std::cerr
            << "FrameTimeChartWidget series lookup failed.\n";
        return 1;
    }

    QValueAxis* initialFrameIndexAxis =
        findValueAxis(
            initialWidget,
            initialSeries,
            Qt::Horizontal);

    QValueAxis* initialFrameTimeAxis =
        findValueAxis(
            initialWidget,
            initialSeries,
            Qt::Vertical);

    if (initialFrameIndexAxis == nullptr
        || initialFrameTimeAxis == nullptr
        || initialSeries->count() != 0
        || !nearlyEqual(initialFrameIndexAxis->min(), 0.0)
        || !nearlyEqual(initialFrameIndexAxis->max(), 120.0)
        || !nearlyEqual(initialFrameTimeAxis->min(), 0.0)
        || !nearlyEqual(initialFrameTimeAxis->max(), 60.0)) {
        std::cerr
            << "FrameTimeChartWidget initial-state test failed.\n";
        return 1;
    }

    std::cout
        << "FrameTimeChartWidget initial-state test passed.\n";

    /*
     * 场景二：只有一个有效点时，横轴不能使用相同的最小值和最大值。
     * 当前实现会显示从 frameIndex 到 frameIndex + 1 的范围。
     */
    initialWidget.addFrame({42.0, 16.7});

    if (initialSeries->count() != 1
        || !nearlyEqual(initialSeries->at(0).x(), 42.0)
        || !nearlyEqual(initialSeries->at(0).y(), 1000.0/16.7)
        || !nearlyEqual(initialFrameIndexAxis->min(), 42.0)
        || !nearlyEqual(initialFrameIndexAxis->max(), 43.0)) {
        std::cerr
            << "FrameTimeChartWidget single-point test failed.\n";
        return 1;
    }

    std::cout
        << "FrameTimeChartWidget single-point test passed.\n";

    /*
     * 场景三：无效帧序号、非有限帧时间、零值和负值
     * 都不应该进入曲线，也不应该改变横轴范围。
     */
    const double notANumber =
        std::numeric_limits<double>::quiet_NaN();

    const double infinity =
        std::numeric_limits<double>::infinity();

    const std::vector<FrameData> invalidFrames{
        {notANumber, 16.7},
        {infinity, 16.7},
        {43.0, notANumber},
        {44.0, infinity},
        {45.0, 0.0},
        {46.0, -1.0}
    };

    for (const FrameData& frame : invalidFrames) {
        initialWidget.addFrame(frame);
    }

    if (initialSeries->count() != 1
        || !nearlyEqual(initialFrameIndexAxis->min(), 42.0)
        || !nearlyEqual(initialFrameIndexAxis->max(), 43.0)) {
        std::cerr
            << "FrameTimeChartWidget invalid-frame test failed.\n";
        return 1;
    }

    std::cout
        << "FrameTimeChartWidget invalid-frame test passed.\n";

    /*
     * 场景四：连续加入 150 帧后只能保留最近 120 帧。
     * 因此第一个点应该是第 30 帧，最后一个点应该是第 149 帧。
     */
    FrameTimeChartWidget rollingWidget;

    QLineSeries* rollingSeries =
        findFrameTimeSeries(rollingWidget);

    if (rollingSeries == nullptr) {
        std::cerr
            << "FrameTimeChartWidget rolling series lookup failed.\n";
        return 1;
    }

    QValueAxis* rollingFrameIndexAxis =
        findValueAxis(
            rollingWidget,
            rollingSeries,
            Qt::Horizontal);

    if (rollingFrameIndexAxis == nullptr) {
        std::cerr
            << "FrameTimeChartWidget rolling axis lookup failed.\n";
        return 1;
    }

    for (int frameIndex = 0;
         frameIndex < 150;
         ++frameIndex) {
        rollingWidget.addFrame({
            static_cast<double>(frameIndex),
            16.7
        });
    }

    if (rollingSeries->count() != 120
        || !nearlyEqual(rollingSeries->at(0).x(), 30.0)
        || !nearlyEqual(rollingSeries->at(119).x(), 149.0)
        || !nearlyEqual(rollingFrameIndexAxis->min(), 30.0)
        || !nearlyEqual(rollingFrameIndexAxis->max(), 149.0)) {
        std::cerr
            << "FrameTimeChartWidget rolling-window test failed.\n";
        return 1;
    }

    std::cout
        << "FrameTimeChartWidget rolling-window test passed.\n";

    return 0;
}
