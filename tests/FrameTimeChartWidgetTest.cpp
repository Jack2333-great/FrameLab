#include "ui/FrameTimeChartWidget.h"
#include <QApplication>
#include <QImage>
#include <cmath>
#include <iostream>
#include <limits>

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    int failures = 0;
    const auto check = [&](bool value, const char* description) {
        std::cout << (value ? "PASS " : "FAIL ") << description << '\n';
        if (!value) ++failures;
    };

    FrameTimeChartWidget chart;
    auto data = chart.curveSnapshot();
    check(data.value("points").toList().isEmpty() && data.value("left").toDouble() == 0
          && data.value("right").toDouble() == 120 && data.value("upper").toDouble() == 60,
          "empty chart has default frame and FPS axes");

    chart.addFrame({42, 16.7});
    chart.addFrame({44, 0});
    chart.addFrame({43, std::numeric_limits<double>::infinity()});
    chart.addFrame({std::numeric_limits<double>::quiet_NaN(), 16.7});
    chart.addFrame({45, -1});
    data = chart.curveSnapshot();
    const auto single = data.value("points").toList();
    check(single.size() == 1 && single.front().toMap().value("x").toDouble() == 42
          && std::abs(single.front().toMap().value("y").toDouble() - 1000 / 16.7) < .0001
          && data.value("left").toDouble() == 42 && data.value("right").toDouble() == 43,
          "valid frame becomes one FPS point and invalid frames do not alter the axes");

    chart.clearFrames();
    for (int i = 0; i < 150; ++i)
        chart.addFrame({double(i), i % 2 ? 16.7 : 12.0}, false);
    data = chart.curveSnapshot();
    check(data.value("points").toList().size() == 120
          && data.value("left").toDouble() == 30 && data.value("right").toDouble() == 149
          && data.value("upper").toDouble() >= 1000 / 12.0,
          "hidden consumer retains exactly 120 recent samples and expands the FPS axis");

    chart.resize(740, 225);
    QImage image(chart.size(), QImage::Format_RGB32);
    chart.render(&image);
    int ink = 0;
    for (int y = 26; y < image.height() - 43; ++y) {
        for (int x = 53; x < image.width() - 18; ++x) {
            const QColor color = image.pixelColor(x, y);
            if (color.blue() > 170 && color.blue() - color.green() > 65)
                ++ink;
        }
    }
    check(ink > 300, "Widgets renders the rolling FPS data trace");

    chart.clearFrames();
    check(chart.curveSnapshot().value("points").toList().isEmpty(),
          "source reset clears the shared rolling data");
    return failures ? 1 : 0;
}
