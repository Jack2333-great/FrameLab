#pragma once

#include "RtssSharedMemoryClient.h"

/*
 * 区分客户端发布与目标游戏消费。只观察相同 PID 的只读 OSD 版本变化，
 * 不把全局发布计数、其他进程的更新或一次旧计数当作游戏显示成功。
 * nowMs 由调用者的单调时钟提供，便于无真实游戏/无 RTSS 的隔离回归。
 */
class RtssOutputHealth
{
public:
    enum class State { Untracked, CounterUnavailable, Waiting, Updating, Stalled };
    static constexpr qint64 staleAfterMs = 3000;

    void reset()
    {
        watchedPid = 0;
        sampled = false;
        advanced = false;
        lastCounter = 0;
        lastChangeMs = 0;
        currentState = State::Untracked;
    }

    State observe(quint32 targetPid, const QVector<RtssApplicationInfo>& applications, qint64 nowMs)
    {
        if (targetPid != watchedPid) { reset(); watchedPid = targetPid; }
        const RtssApplicationInfo* target = nullptr;
        for (const auto& application : applications) {
            if (targetPid && application.processId == targetPid
                && !application.graphicsApi.isEmpty()
                && application.graphicsApi != QStringLiteral("未知图形 API")) {
                target = &application;
                break;
            }
        }
        if (!target || !target->osdFrameAvailable) {
            sampled = false;
            advanced = false;
            currentState = target ? State::CounterUnavailable : State::Untracked;
            return currentState;
        }
        if (!sampled || nowMs < lastChangeMs) {
            sampled = true;
            advanced = false;
            lastCounter = target->osdFrame;
            lastChangeMs = nowMs;
        } else if (target->osdFrame != lastCounter) {
            // DWORD 回绕仍是一次变化，不用有溢出风险的相减判断。
            lastCounter = target->osdFrame;
            lastChangeMs = nowMs;
            advanced = true;
        }
        currentState = nowMs - lastChangeMs >= staleAfterMs ? State::Stalled
            : advanced ? State::Updating : State::Waiting;
        return currentState;
    }

    State state() const { return currentState; }
    bool isError() const { return currentState == State::Untracked || currentState == State::Stalled; }
    QString statusText(const QString& processName) const
    {
        switch (currentState) {
        case State::Untracked:
            return QStringLiteral("显示状态：RTSS 尚未接入 %1 的游戏内渲染；文字已发布，游戏内显示未建立").arg(processName);
        case State::CounterUnavailable:
            return QStringLiteral("显示状态：已发布 · %1；此版本不提供游戏端更新计数，尚未验证可见").arg(processName);
        case State::Waiting:
            return QStringLiteral("显示状态：已发布 · %1；等待游戏端更新 OSD").arg(processName);
        case State::Updating:
            return QStringLiteral("显示状态：RTSS 游戏端持续更新 · %1（更新计数不等同肉眼可见）").arg(processName);
        case State::Stalled:
            return QStringLiteral("显示状态：文字已发布，但 %1 的游戏端 OSD 已超过 3 秒未更新").arg(processName);
        }
        return {};
    }

private:
    quint32 watchedPid = 0;
    quint32 lastCounter = 0;
    qint64 lastChangeMs = 0;
    bool sampled = false;
    bool advanced = false;
    State currentState = State::Untracked;
};
