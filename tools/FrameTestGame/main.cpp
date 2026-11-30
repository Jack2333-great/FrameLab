#include <QGuiApplication>
#include <QOpenGLWindow>
#include <QOpenGLPaintDevice>
#include <QPainter>
#include <QTimer>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QThread>
#include <QSurfaceFormat>
#include <QImage>
#include <iostream>
#include <cmath>

// 独立的 OpenGL 小游戏窗口：真实交换缓冲区，供外部 PresentMon 观察。
// 与分析器隔离，不将自身绘制次数冒充采集结果。
class FrameTestGame : public QOpenGLWindow
{
public:
    FrameTestGame(int fps, bool stutter) : targetFps(fps), injectStutter(stutter)
    {
        resize(800, 500);
        setMinimumSize(QSize(320, 200));
        setTitle(QStringLiteral("FrameTestGame | arrows: move | 1:30 2:60 S:stutter Esc:quit"));
        clock.start();
        timer.setTimerType(Qt::PreciseTimer);
        connect(&timer, &QTimer::timeout, this, [this] {
            // 有意阻塞渲染线程，制造可观察的长帧；仅测试程序这样做。
            if (injectStutter && clock.elapsed() - lastStutter >= 2000) {
                lastStutter = clock.elapsed();
                ++stutterCount;
                QThread::msleep(120);
            }
            update();
        });
        timer.start(qRound(1000.0 / targetFps));
    }
    // 仅用于冒烟测试：绘制次数不是 PresentMon 呈现事件数。
    int renderedFrames() const { return paintCount; }
    int injectedStutters() const { return stutterCount; }
protected:
    void paintGL() override
    {
        ++paintCount;
        QOpenGLPaintDevice device(size() * devicePixelRatio());
        device.setDevicePixelRatio(devicePixelRatio());
        QPainter painter(&device);
        painter.fillRect(0, 0, width(), height(), QColor(18, 25, 40));
        const double seconds = clock.elapsed() / 1000.0;
        // 移动背景柱与自动移动的目标，保证不操作键盘时画面也持续变化。
        painter.setPen(QColor(45, 65, 90));
        for (int i = -1; i < 22; ++i) {
            const int x = i * 40 + static_cast<int>(seconds * 30) % 40;
            painter.drawLine(x, 0, x, height());
        }
        const QPointF target(width()/2.0 + std::sin(seconds)*220,
                             height()/2.0 + std::cos(seconds*0.7)*130);
        painter.setBrush(QColor(255, 185, 70));
        painter.drawEllipse(target, 18, 18);
        painter.fillRect(QRectF(player, QSizeF(28, 28)), QColor(70, 210, 240));
        if (QLineF(player + QPointF(14,14), target).length() < 35
            && clock.elapsed() - lastScore > 500) {
            ++score;
            lastScore = clock.elapsed();
        }
        painter.setPen(Qt::white);
        painter.drawText(20, 30, QStringLiteral("Target: %1 FPS | Stutter: %2 | Score: %3")
                         .arg(targetFps).arg(injectStutter ? "ON" : "OFF").arg(score));
        painter.drawText(20, 55, QStringLiteral("Move the blue square to catch the yellow target"));
    }
    void keyPressEvent(QKeyEvent* event) override
    {
        switch (event->key()) {
        case Qt::Key_Left: player.rx() -= 15; break;
        case Qt::Key_Right: player.rx() += 15; break;
        case Qt::Key_Up: player.ry() -= 15; break;
        case Qt::Key_Down: player.ry() += 15; break;
        case Qt::Key_1: targetFps = 30; break;
        case Qt::Key_2: targetFps = 60; break;
        case Qt::Key_S: injectStutter = !injectStutter; break;
        case Qt::Key_Escape: close(); return;
        default: QOpenGLWindow::keyPressEvent(event); return;
        }
        player.setX(qBound(0.0, player.x(), double(width()-28)));
        player.setY(qBound(65.0, player.y(), double(height()-28)));
        timer.setInterval(qRound(1000.0 / targetFps));
    }
private:
    QTimer timer;
    QElapsedTimer clock;
    int targetFps, score = 0, paintCount = 0, stutterCount = 0;
    bool injectStutter;
    qint64 lastStutter = 0, lastScore = 0;
    QPointF player{100, 200};
};

int main(int argc, char** argv)
{
    QGuiApplication app(argc, argv);
    // 请求不等待垂直同步；驱动仍可能覆盖设置，所以目标不代表实际帧率。
    QSurfaceFormat format;
    format.setSwapInterval(0);
    QSurfaceFormat::setDefaultFormat(format);
    const QStringList args = app.arguments();
    auto value = [&](const QString& key, int fallback) {
        const int index = args.indexOf(key);
        return index >= 0 && index + 1 < args.size() ? args[index+1].toInt() : fallback;
    };
    FrameTestGame window(value("--fps", 60) == 30 ? 30 : 60, args.contains("--stutter"));
    window.show();
    // 可选截图只保存测试窗口内容，不截取用户桌面或其他应用。
    const int screenshotIndex = args.indexOf("--screenshot");
    bool screenshotOk = screenshotIndex < 0;
    if (screenshotIndex >= 0 && screenshotIndex + 1 < args.size()) {
        QTimer::singleShot(1000, &app, [&] {
            screenshotOk = window.grabFramebuffer().save(args[screenshotIndex + 1]);
        });
    }
    const int seconds = value("--seconds", 0);
    if (seconds > 0) QTimer::singleShot(seconds * 1000, &app, &QCoreApplication::quit);
    const int result = app.exec();
    std::cout << "OpenGL valid=" << window.isValid()
              << " paint_calls=" << window.renderedFrames()
              << " injected_stutters=" << window.injectedStutters()
              << " screenshot_ok=" << screenshotOk << '\n';
    return window.isValid() && window.renderedFrames() > 0 && screenshotOk ? result : 1;
}
