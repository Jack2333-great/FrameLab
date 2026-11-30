#include <QGuiApplication>
#include <QQuickView>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QDebug>
#include <QIcon>
#include <QLibrary>
#include <QSize>
#include <QUrl>

#include <cstdlib>
#include "ui/QuickHomeSnapshot.h"
#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#endif

// 与正式 MainWindow 使用同一套非客户区策略；否则系统标题栏会污染缩放对照。
class ComparableQuickView : public QQuickView
{
    Q_OBJECT
public:
    Q_INVOKABLE void toggleMaximized()
    {
        // 使用与原生非客户区一致的最大化状态；QML visibility 不反映此路径的全部时序。
#ifdef Q_OS_WIN
        if (IsZoomed(reinterpret_cast<HWND>(winId()))) showNormal(); else showMaximized();
#else
        if (windowState() == Qt::WindowMaximized) showNormal(); else showMaximized();
#endif
    }
protected:
    bool nativeEvent(const QByteArray& eventType, void* message, qintptr* result) override
    {
#ifdef Q_OS_WIN
        auto* msg = static_cast<MSG*>(message);
        if (msg->message == WM_NCCALCSIZE && msg->wParam) {
            if (IsZoomed(msg->hwnd)) {
                MONITORINFO info{}; info.cbSize = sizeof(info);
                if (GetMonitorInfoW(MonitorFromWindow(msg->hwnd, MONITOR_DEFAULTTONEAREST), &info))
                    reinterpret_cast<NCCALCSIZE_PARAMS*>(msg->lParam)->rgrc[0] = info.rcWork;
            }
            *result = WVR_REDRAW;
            return true;
        }
        if (msg->message == WM_NCACTIVATE) {
            *result = DefWindowProcW(msg->hwnd, msg->message, msg->wParam, -1);
            return true;
        }
        if (msg->message == WM_NCHITTEST) {
            RECT rect{}; GetWindowRect(msg->hwnd, &rect);
            const POINT screen{GET_X_LPARAM(msg->lParam), GET_Y_LPARAM(msg->lParam)};
            const int border = qRound(7 * devicePixelRatio());
            if (windowState() != Qt::WindowMaximized) {
                const bool left = screen.x < rect.left + border, right = screen.x >= rect.right - border;
                const bool top = screen.y < rect.top + border, bottom = screen.y >= rect.bottom - border;
                const int edge = top ? (left ? HTTOPLEFT : right ? HTTOPRIGHT : HTTOP)
                               : bottom ? (left ? HTBOTTOMLEFT : right ? HTBOTTOMRIGHT : HTBOTTOM)
                               : left ? HTLEFT : right ? HTRIGHT : HTCLIENT;
                if (edge != HTCLIENT) { *result = edge; return true; }
            }
            POINT client = screen; ScreenToClient(msg->hwnd, &client);
            const QPoint point(qRound(client.x / devicePixelRatio()), qRound(client.y / devicePixelRatio()));
            // 标题栏右侧三个 46px 按钮及间距仍由 QML 处理；空白处交还 Windows 拖动/双击。
            if (point.y() >= 0 && point.y() < 44 && point.x() >= 0 && point.x() < width() - 156) {
                *result = HTCAPTION;
                return true;
            }
        }
#else
        Q_UNUSED(eventType)
        Q_UNUSED(message)
        Q_UNUSED(result)
#endif
        return QQuickView::nativeEvent(eventType, message, result);
    }
};

int main(int argc, char* argv[])
{
    QGuiApplication app(argc, argv);
    // 只读读取正式程序的 AppLocalDataLocation；窗口仍明确标成架构对照原型。
    app.setApplicationName(QStringLiteral("QtRealtimePerformanceMonitor"));

    // 仅供 QWidget / Qt Quick 拖拽呈现架构 A/B；不是准备交付的业务界面。
#ifdef Q_OS_WIN
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Direct3D11);
#endif
    // 数据快照使用正式应用的本地目录，但读取路径与界面渲染彼此独立。
    QuickHomeSnapshot homeSnapshot;
    homeSnapshot.refreshHistory();
    homeSnapshot.startHardwareProbe();
    ComparableQuickView view;
    view.setTitle(QStringLiteral("Frame Lab · Qt Quick 缩放对照原型"));
    view.setIcon(QIcon(QStringLiteral(":/ui/icons/frame-lab-app-32.png")));
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setMinimumSize(QSize(1080, 800));
    view.resize(1280, 840);
    view.setSource(QUrl(QStringLiteral("qrc:/ui/qml/HomeScene.qml")));
    if (view.status() == QQuickView::Error)
        return EXIT_FAILURE;
    view.rootObject()->setProperty("windowController", QVariant::fromValue(static_cast<QObject*>(&view)));
    view.rootObject()->setProperty("homeSnapshot", QVariant::fromValue(static_cast<QObject*>(&homeSnapshot)));

#ifdef Q_OS_WIN
    // 完全复用正式窗的可缩放原生边框及 DWM 小圆角；不启用分层透明窗。
    const HWND hwnd = reinterpret_cast<HWND>(view.winId());
    const auto style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    SetWindowLongPtrW(hwnd, GWL_STYLE,
                     style | WS_THICKFRAME | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    using SetDwmAttribute = HRESULT (WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    static QLibrary dwm(QStringLiteral("dwmapi"));
    if (auto setAttribute = reinterpret_cast<SetDwmAttribute>(dwm.resolve("DwmSetWindowAttribute"))) {
        const DWORD roundSmall = 3;
        setAttribute(hwnd, 33, &roundSmall, sizeof(roundSmall));
    }
#endif

    QObject::connect(&view, &QQuickWindow::sceneGraphInitialized, &view, [&view] {
        // 实验必须确认实际渲染后端，不能只凭 setGraphicsApi() 的请求推断已使用 GPU。
        const auto actualApi = view.rendererInterface()->graphicsApi();
        qInfo() << "QUICK_BACKEND" << static_cast<int>(actualApi);
        QMetaObject::invokeMethod(&view, [&view, actualApi] {
            // 图形线程不直接修改窗口标题；标题显示实际后端，便于对照截图核验。
            view.setTitle(QStringLiteral("Frame Lab · Qt Quick 缩放对照原型 [%1]")
                              .arg(actualApi == QSGRendererInterface::Direct3D11
                                       ? QStringLiteral("D3D11") : QStringLiteral("其他后端")));
        }, Qt::QueuedConnection);
    }, Qt::DirectConnection);

    view.show();
    return app.exec();
}

#include "main.moc"
