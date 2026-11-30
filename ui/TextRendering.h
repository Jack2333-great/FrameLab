#pragma once

#include <QApplication>
#include <QFont>
#include <QQuickWindow>

namespace FrameLab {
inline void configureTextRendering()
{
#ifdef Q_OS_WIN
    // 桌面小字号使用系统字形栅格化，避免距离场在细密中文笔画上显得发软。
    // 必须在加载 QML 前设置；实际 DPI 仍由 Qt 按当前显示器处理。
    QQuickWindow::setTextRenderType(QQuickWindow::NativeTextRendering);
    QFont font = QApplication::font();
    font.setFamily(QStringLiteral("Microsoft YaHei UI"));
    font.setPixelSize(13);
    font.setHintingPreference(QFont::PreferFullHinting);
    QApplication::setFont(font);
#endif
}
}
