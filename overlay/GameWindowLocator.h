#pragma once

#include <QRect>
#include <QString>
#include <QVector>

struct GameWindowInfo
{
    quintptr nativeHandle = 0;
    quint32 processId = 0;
    QString processName;
    QString title;
    QRect clientGeometry;
    QString screenName;
    qreal dpiScale = 1.0;
    bool minimized = false;
    bool foreground = false;
    bool fullscreenLike = false;
};

/* Windows 顶层窗口定位器：只读取窗口和进程信息，不注入目标进程。 */
class GameWindowLocator
{
public:
    QVector<GameWindowInfo> visibleWindows() const;
    GameWindowInfo findBestMatch(const QString& processName) const;
    // 进程存活与窗口是否可见分开判断，切出游戏不能当作游戏退出。
    static bool processRunning(quint32 processId);
    static quint32 processIdForName(const QString& processName);
    // Win32物理客户区转Qt屏幕逻辑坐标，不能用目标应用的DPI感知模式代替屏幕缩放。
    static QRect toLogicalGeometry(const QRect& nativeClient, const QPoint& nativeScreenOrigin,
                                   const QPoint& logicalScreenOrigin, qreal screenScale);
};
