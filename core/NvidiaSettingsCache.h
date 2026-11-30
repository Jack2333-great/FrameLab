#pragma once
#include "GameConfigurationDetector.h"
#include <QJsonObject>

// 独立只读桥解析 NvApp 缓存；主线程不启动辅助程序，调用者应放在既有配置检测工作线程。
class NvidiaSettingsCache
{
public:
    static QString bridgePath();
    static DetectedGameConfiguration detect(const QString& executable,const QString& localAppData);
    // 纯响应解析用于回归；绝不从推荐值推断当前画质。
    static DetectedGameConfiguration parse(const QJsonObject& response,const QString& root);
};
