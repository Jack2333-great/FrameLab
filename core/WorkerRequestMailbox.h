#pragma once
#include <QMetaObject>
#include <QMutex>
#include <QMutexLocker>
#include <QObject>
#include <functional>
#include <memory>

/* 后台查询邮箱：一个正在运行的任务 + 一个可覆盖的最新请求。
 * 不用于保存：保存是不能被覆盖的操作，必须另行限制容量并明确返回失败。
 */
class WorkerRequestMailbox
{
    struct State {
        QMutex mutex;
        std::function<void()> pending;
        bool scheduled=false;
        bool paused=false;
    };
    std::shared_ptr<State> state=std::make_shared<State>();
    static void run(const std::shared_ptr<State>& state,QObject* target)
    {
        std::function<void()> job;
        {QMutexLocker lock(&state->mutex);job=std::move(state->pending);}
        if(job)job();
        QMutexLocker lock(&state->mutex);
        if(state->pending)QMetaObject::invokeMethod(target,[state,target]{run(state,target);},Qt::QueuedConnection);
        else state->scheduled=false;
    }
public:
    void pause(){QMutexLocker lock(&state->mutex);state->paused=true;}
    void resume(QObject* target){
        QMutexLocker lock(&state->mutex);state->paused=false;
        if(state->pending&&!state->scheduled){
            state->scheduled=true;const auto shared=state;
            QMetaObject::invokeMethod(target,[shared,target]{run(shared,target);},Qt::QueuedConnection);
        }
    }
    void post(QObject* target,std::function<void()> job)
    {
        QMutexLocker lock(&state->mutex);
        state->pending=std::move(job);
        if(!state->scheduled&&!state->paused){
            state->scheduled=true;
            const auto shared=state;
            QMetaObject::invokeMethod(target,[shared,target]{run(shared,target);},Qt::QueuedConnection);
        }
    }
};
