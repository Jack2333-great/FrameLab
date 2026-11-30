#pragma once

#include <QIcon>
#include <QSize>

namespace FrameLab {

// 使用相同母版生成的小图，避免 Qt 将 256 像素图标缩成 16 像素时模糊。
inline QIcon appIcon()
{
    QIcon icon;
    icon.addFile(":/ui/icons/frame-lab-app-16.png", QSize(16, 16));
    icon.addFile(":/ui/icons/frame-lab-app-32.png", QSize(32, 32));
    icon.addFile(":/ui/icons/frame-lab-app-48.png", QSize(48, 48));
    icon.addFile(":/ui/icons/frame-lab-app-256.png", QSize(256, 256));
    return icon;
}

} // namespace FrameLab
