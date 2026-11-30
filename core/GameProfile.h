#pragma once

#include <QString>
#include <QStringList>

//Ai自动检索游戏预设
struct GameProfile
{
    QString gameName;

    QStringList graphicsPresets;

    bool supportsRayTracing = false;
    QStringList rayTracingPresets;

    QStringList upscalingMethods;//采样模型 如Dlss Fsr Xess
    QStringList upscalingQualityModes;//采样挡位

    QString source;

    bool isValid() const
    {
        return !gameName.isEmpty() && !graphicsPresets.isEmpty();
    }
};
