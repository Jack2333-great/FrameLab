#pragma once

#include "BenchmarkSessionBuilder.h"
#include "BenchmarkProtocol.h"
#include <QMetaObject>
#include <QRunnable>
#include <QThreadPool>
#include <functional>
#include <memory>

/* 完整测试收尾的 CPU 工作独立于界面和数据库线程。
 * 帧向量移动到任务中；回调回到所有者线程，只更新显示与发起保存。
 * 所有者析构前必须销毁本对象，等待任务结束后才能释放回调接收者。
 */
class BenchmarkFinalizer
{
public:
    struct Result {
        BenchmarkSession session;
        BenchmarkEvaluation evaluation;
        QString error;
    };
    BenchmarkFinalizer() { pool.setMaxThreadCount(1); }
    ~BenchmarkFinalizer() { pool.waitForDone(); }
    void waitForDone() { pool.waitForDone(); }
    void finish(QObject* owner, BenchmarkSession environment,
                std::vector<FrameData> frames,
                std::function<void(std::shared_ptr<Result>)> completed)
    {
        pool.start(QRunnable::create([owner, environment = std::move(environment),
                                     frames = std::move(frames), completed = std::move(completed)]() mutable {
            auto result = std::make_shared<Result>();
            try {
                BenchmarkSessionBuilder builder;
                result->session = builder.build(std::move(environment), std::move(frames));
                result->evaluation = BenchmarkProtocol::evaluate(result->session);
            } catch (const std::exception&) {
                result->error = QStringLiteral("测试结果分析失败，内存不足或内部异常。请缩短测试后重试。");
            }
            QMetaObject::invokeMethod(owner, [result, completed = std::move(completed)] {
                completed(result);
            }, Qt::QueuedConnection);
        }));
    }
private:
    QThreadPool pool;
};
