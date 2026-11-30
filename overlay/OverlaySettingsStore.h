#pragma once

#include "OverlayTypes.h"

#include <QString>

/* 使用原子 JSON 保存悬浮窗偏好；设置损坏时返回安全默认值。 */
class OverlaySettingsStore
{
public:
    explicit OverlaySettingsStore(const QString& filePath = QString());
    OverlaySettings load(QStringList* warnings = nullptr) const;
    bool save(const OverlaySettings& settings, QString* error = nullptr) const;
    OverlaySettings loadForProcess(const QString& processName,
                                   QStringList* warnings = nullptr) const;
    bool saveForProcess(const QString& processName, const OverlaySettings& settings,
                        QString* error = nullptr) const;
    QStringList profileProcessNames() const;
    bool removeProfile(const QString& processName, QString* error = nullptr) const;
    QString filePath() const { return settingsPath; }

private:
    QString settingsPath;
};
