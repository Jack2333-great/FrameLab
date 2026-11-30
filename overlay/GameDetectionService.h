#pragma once

#include "GameWindowLocator.h"
#include "RtssSharedMemoryClient.h"

struct GameDetectionResult
{
    GameWindowInfo window;
    quint32 processId = 0;
    QString processName;
    QString graphicsApi;
    QString reason;
    int confidence = 0;
    bool rtssTracked = false;
};

/* 合并 RTSS 3D 应用证据与可见窗口，保守选择最可能的当前游戏。 */
class GameDetectionService
{
public:
    static GameDetectionResult detect(const QString& configuredProcess,
                                      bool automatic,
                                      const QVector<GameWindowInfo>& windows,
                                      const QVector<RtssApplicationInfo>& rtssApplications);
    static bool isExcludedProcess(const QString& processName);
};
