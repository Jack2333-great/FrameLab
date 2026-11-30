#pragma once
#include <QApplication>
#include <QElapsedTimer>
#include <QHash>
#include <QVector>
#include <QThread>
#include <algorithm>
#include <iostream>

// 仅测试程序使用：统计事件自身耗时，递归发送子事件的时间不重复计入父事件。
// 不能测到 DWM/GPU 实际显示时刻，因此报告明确区分 CPU 事件与呈现帧率。
class UiEventProfiler : public QApplication
{
public:
    using QApplication::QApplication;
    bool measuring = false;
    struct Sample { qint64 ns = 0; int count = 0; };
    QHash<QString, Sample> samples;
    QVector<qint64> mainUpdateNanoseconds;
    QVector<qint64> resizeIntervalsNanoseconds;
    // 分开的人工拖动可以主动分段，不能靠删除慢样本来美化统计。
    void beginResizeSegment(){lastResizeNs=0;liveClock.restart();}
    bool notify(QObject* receiver, QEvent* event) override
    {
        // Qt 的后台线程也会经由 notify；统计容器只属于 GUI 线程，跨线程写会损坏堆。
        if (!measuring || QThread::currentThread() != thread())
            return QApplication::notify(receiver, event);
        // 实际拖边的节奏只记录在内存中；绘制期间不能输出日志或写盘。
        if (receiver->objectName() == QLatin1String("MainWindow") && event->type() == QEvent::Resize) {
            if (!liveClock.isValid()) liveClock.start();
            const qint64 now = liveClock.nsecsElapsed();
            // 不静默滤掉长间隔：它可能是真实卡顿。不同拖动应由测试段落主动重置。
            if (lastResizeNs)
                resizeIntervalsNanoseconds.push_back(now - lastResizeNs);
            lastResizeNs = now;
        }
        const QString key = QString::number(event->type()) + ":" + receiver->metaObject()->className()
            + ":" + receiver->objectName();
        // DeferredDelete 可在 notify 返回前销毁 receiver；返回后不得再读取它。
        const bool isMainUpdate = receiver->objectName() == QLatin1String("MainWindow")
            && event->type() == QEvent::UpdateRequest;
        const qint64 previousChildren = childTime;
        childTime = 0;
        QElapsedTimer timer; timer.start();
        const bool handled = QApplication::notify(receiver, event);
        const qint64 elapsed = timer.nsecsElapsed();
        if (isMainUpdate)
            mainUpdateNanoseconds.push_back(elapsed);
        auto& sample = samples[key];
        sample.ns += qMax<qint64>(0, elapsed - childTime); ++sample.count;
        childTime = previousChildren + elapsed;
        return handled;
    }
    void report(const char* label)
    {
        QList<QString> keys = samples.keys();
        std::sort(keys.begin(), keys.end(), [this](const QString& a, const QString& b) { return samples[a].ns > samples[b].ns; });
        for (int i = 0; i < qMin(12, keys.size()); ++i) {
            const auto& sample = samples[keys[i]];
            std::cout << "UI_COST " << label << ' ' << keys[i].toStdString()
                      << " total_ms=" << sample.ns / 1000000.0 << " count=" << sample.count << '\n';
        }
    }
    void reportLive()
    {
        auto print = [](const char* name, QVector<qint64> values) {
            if (values.isEmpty()) return;
            std::sort(values.begin(), values.end());
            std::cout << "UI_LIVE " << name << " count=" << values.size()
                      << " p50_ms=" << values[values.size() / 2] / 1000000.0
                      << " p95_ms=" << values[values.size() * 95 / 100] / 1000000.0
                      << " max_ms=" << values.last() / 1000000.0 << '\n';
        };
        // 这里是应用收到 Resize 的间隔，不是 DWM 实际呈现的帧间隔。
        print("resize_event_interval", resizeIntervalsNanoseconds);
        print("update_dispatch", mainUpdateNanoseconds);
    }
private:
    qint64 childTime = 0;
    qint64 lastResizeNs = 0;
    QElapsedTimer liveClock;
};
