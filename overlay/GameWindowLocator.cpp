#include "GameWindowLocator.h"

#include <QFileInfo>
#include <QGuiApplication>
#include <QScreen>
#include <algorithm>

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#include <tlhelp32.h>

namespace {
QString processNameFor(DWORD processId)
{
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId);
    if (!process) return {};
    wchar_t path[32768] = {};
    DWORD length = static_cast<DWORD>(std::size(path));
    const bool ok = QueryFullProcessImageNameW(process, 0, path, &length);
    CloseHandle(process);
    return ok ? QFileInfo(QString::fromWCharArray(path, static_cast<int>(length))).fileName() : QString{};
}

QRect logicalClientGeometry(HWND window)
{
    RECT client{};
    POINT origin{};
    if (!GetClientRect(window, &client) || !ClientToScreen(window, &origin)) return {};
    const int nativeWidth = client.right - client.left;
    const int nativeHeight = client.bottom - client.top;
    if (nativeWidth <= 0 || nativeHeight <= 0) return {};

    MONITORINFOEXW monitorInfo{};
    monitorInfo.cbSize = sizeof(monitorInfo);
    GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitorInfo);
    QScreen* matchedScreen = nullptr;
    const QString device = QString::fromWCharArray(monitorInfo.szDevice);
    for (QScreen* screen : QGuiApplication::screens()) {
        if (screen->name().compare(device, Qt::CaseInsensitive) == 0) {
            matchedScreen = screen; break;
        }
    }
    if (!matchedScreen) matchedScreen = QGuiApplication::primaryScreen();
    const QPoint screenOrigin = matchedScreen ? matchedScreen->geometry().topLeft() : QPoint{};
    const qreal scale = matchedScreen ? matchedScreen->devicePixelRatio() : 1.0;
    return GameWindowLocator::toLogicalGeometry(QRect(origin.x, origin.y, nativeWidth, nativeHeight),
        QPoint(monitorInfo.rcMonitor.left, monitorInfo.rcMonitor.top), screenOrigin, scale);
}

QScreen* screenForWindow(HWND window)
{
    MONITORINFOEXW monitorInfo{};
    monitorInfo.cbSize = sizeof(monitorInfo);
    if (!GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitorInfo))
        return QGuiApplication::primaryScreen();
    const QString device = QString::fromWCharArray(monitorInfo.szDevice);
    for (QScreen* screen : QGuiApplication::screens())
        if (screen->name().compare(device, Qt::CaseInsensitive) == 0) return screen;
    return QGuiApplication::primaryScreen();
}

struct EnumerationContext { QVector<GameWindowInfo> windows; DWORD foregroundPid = 0; };

BOOL CALLBACK collectWindow(HWND window, LPARAM value)
{
    auto* context = reinterpret_cast<EnumerationContext*>(value);
    if (!IsWindowVisible(window)) return TRUE;
    const LONG_PTR extended = GetWindowLongPtrW(window, GWL_EXSTYLE);
    if (extended & WS_EX_TOOLWINDOW) return TRUE;
    DWORD processId = 0;
    GetWindowThreadProcessId(window, &processId);
    if (!processId || processId == GetCurrentProcessId()) return TRUE;
    const QRect geometry = logicalClientGeometry(window);
    if (!IsIconic(window) && (geometry.width() < 320 || geometry.height() < 200)) return TRUE;
    wchar_t title[512] = {};
    GetWindowTextW(window, title, static_cast<int>(std::size(title)));
    GameWindowInfo info;
    info.nativeHandle = reinterpret_cast<quintptr>(window);
    info.processId = processId;
    info.processName = processNameFor(processId);
    info.title = QString::fromWCharArray(title).trimmed();
    info.clientGeometry = geometry;
    if (QScreen* screen = screenForWindow(window)) {
        info.screenName = screen->name();
        info.dpiScale = screen->devicePixelRatio();
        // 仅作为大型游戏窗口的识别证据；铺满屏幕不能证明独占，更不能强制改输出通道。
        const QRect available = screen->geometry();
        const int area = geometry.width() * geometry.height();
        const int screenArea = qMax(1, available.width() * available.height());
        info.fullscreenLike = area >= qRound(screenArea * 0.96)
            && qAbs(geometry.center().x() - available.center().x()) <= 8
            && qAbs(geometry.center().y() - available.center().y()) <= 8;
    }
    info.minimized = IsIconic(window);
    info.foreground = processId == context->foregroundPid;
    if (!info.processName.isEmpty()) context->windows.append(info);
    return TRUE;
}
}
#endif

QRect GameWindowLocator::toLogicalGeometry(const QRect& nativeClient, const QPoint& nativeScreenOrigin,
                                          const QPoint& logicalScreenOrigin, qreal screenScale)
{
    const qreal scale = screenScale > 0 ? screenScale : 1.0;
    const QPoint local = nativeClient.topLeft() - nativeScreenOrigin;
    return QRect(logicalScreenOrigin + QPoint(qRound(local.x()/scale), qRound(local.y()/scale)),
                 QSize(qRound(nativeClient.width()/scale), qRound(nativeClient.height()/scale)));
}

QVector<GameWindowInfo> GameWindowLocator::visibleWindows() const
{
#ifdef Q_OS_WIN
    EnumerationContext context;
    DWORD foregroundPid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &foregroundPid);
    context.foregroundPid = foregroundPid;
    EnumWindows(collectWindow, reinterpret_cast<LPARAM>(&context));
    std::sort(context.windows.begin(), context.windows.end(), [](const auto& left, const auto& right) {
        if (left.foreground != right.foreground) return left.foreground;
        return left.clientGeometry.width() * left.clientGeometry.height()
             > right.clientGeometry.width() * right.clientGeometry.height();
    });
    return context.windows;
#else
    return {};
#endif
}

GameWindowInfo GameWindowLocator::findBestMatch(const QString& processName) const
{
    const QString wanted = QFileInfo(processName.trimmed()).fileName();
    if (wanted.isEmpty()) return {};
    for (const GameWindowInfo& candidate : visibleWindows())
        if (candidate.processName.compare(wanted, Qt::CaseInsensitive) == 0) return candidate;
    return {};
}

bool GameWindowLocator::processRunning(quint32 processId)
{
#ifdef Q_OS_WIN
    HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, processId);
    if (!process) return false;
    const bool running = WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
    CloseHandle(process);
    return running;
#else
    Q_UNUSED(processId); return false;
#endif
}

quint32 GameWindowLocator::processIdForName(const QString& processName)
{
#ifdef Q_OS_WIN
    const QString wanted = QFileInfo(processName.trimmed()).fileName();
    if (wanted.isEmpty()) return 0;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W entry{}; entry.dwSize = sizeof(entry);
    quint32 found = 0;
    if (Process32FirstW(snapshot, &entry)) do {
        if (wanted.compare(QString::fromWCharArray(entry.szExeFile), Qt::CaseInsensitive) == 0) {
            // 多实例不猜测，要求用户明确选择。
            if (found) { found = 0; break; }
            found = entry.th32ProcessID;
        }
    } while (Process32NextW(snapshot, &entry));
    CloseHandle(snapshot); return found;
#else
    Q_UNUSED(processName); return 0;
#endif
}
