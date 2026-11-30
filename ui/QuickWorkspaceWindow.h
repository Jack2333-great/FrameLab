#pragma once

#include <QQuickView>
#include <QPointer>
#include <QElapsedTimer>
#include <QMutex>
#include <QVector>
#include <memory>

class MainWindow;
class QStackedWidget;
class QScreen;
class QuickBusinessBridge;
class PlayerExperience;
class AppSettings;
class RecordingShortcutController;
class QSystemTrayIcon;
class QMenu;

/* 可见外壳只有一个顶层 Quick 场景：地板、导航、圆角工作面和主页同步提交。
 * MainWindow 暂时作为隐藏业务控制器；三页只经值/动作适配器沿用原业务槽。
 */
class QuickWorkspaceWindow : public QQuickView
{
    Q_OBJECT
    Q_PROPERTY(int currentPage READ currentPage NOTIFY navigationChanged)
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY navigationChanged)
    Q_PROPERTY(bool canGoForward READ canGoForward NOTIFY navigationChanged)
    Q_PROPERTY(qreal refreshRate READ refreshRate NOTIFY displayChanged)
    Q_PROPERTY(QString displayName READ displayName NOTIFY displayChanged)
public:
    explicit QuickWorkspaceWindow(const QString& historyDirectory = QString());
    ~QuickWorkspaceWindow() override;
    int currentPage() const;
    bool canGoBack() const;
    bool canGoForward() const;
    qreal refreshRate() const { return currentRefreshRate; }
    QString displayName() const;
    MainWindow* businessController() const { return controller.get(); }
    QWidget* businessHost() const;
    QuickBusinessBridge* businessBridge() const { return bridge.get(); }
    AppSettings* preferences() const { return settings.get(); }
    Q_INVOKABLE void quitApplication();
    Q_INVOKABLE void restoreFromTray();
    Q_INVOKABLE void navigate(int page);
    Q_INVOKABLE QVariantList rtssFrameLimitProfiles() const;
    Q_INVOKABLE QString chooseRtssGameProgram();
    Q_INVOKABLE QVariantMap readRtssFrameLimit(const QString& processName) const;
    Q_INVOKABLE QVariantMap saveRtssFrameLimit(const QString& processName, const QString& fps, int mode = -1) const;
    Q_INVOKABLE QVariantMap removeRtssFrameLimit(const QString& processName) const;
    Q_INVOKABLE QString startRtssForFrameLimit() const;
    Q_INVOKABLE void goBack();
    Q_INVOKABLE void goForward();
    Q_INVOKABLE void toggleMaximized();
    Q_INVOKABLE void showHistory();
    Q_INVOKABLE void showDiagnostics();
    Q_INVOKABLE void syncLayout() { positionBusinessPage(); }
    // 采样仅记录确实提交的帧；静止界面的空闲时间不是掉帧。
    QVariantMap frameStatistics() const;
    void resetFrameStatistics();
    RecordingShortcutController* recordingShortcuts()const{return recordingControls.get();}
signals:
    void navigationChanged();
    void displayChanged();
protected:
    bool event(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    bool nativeEvent(const QByteArray& type, void* message, qintptr* result) override;
private:
    void syncPage();
    void positionBusinessPage();
    void observeScreen(QScreen* screen);
    QString rtssGameIconPath(const QString& processName) const;
    void cacheRtssGameIcon(const QString& executable) const;
    QString rtssIconsDirectory;
    std::unique_ptr<MainWindow> controller;
    std::unique_ptr<QuickBusinessBridge> bridge;
    std::unique_ptr<PlayerExperience> experience;
    QPointer<QScreen> observedScreen;
    QList<QMetaObject::Connection> displayConnections;
    qreal currentRefreshRate = 0;
    std::unique_ptr<AppSettings> settings;
    std::unique_ptr<RecordingShortcutController> recordingControls;
    std::unique_ptr<QSystemTrayIcon> tray;
    std::unique_ptr<QMenu> trayMenu;
    void updateTheme();
    bool quitRequested = false;
    QColor floorColor = QColor("#f8eff3");
    bool closingAccepted = false;
    mutable QMutex frameMutex;
    QElapsedTimer frameClock;
    QVector<qreal> frameIntervals;
    qint64 lastFrameNs = 0;
    int actualGraphicsApi = 0;
    bool resizeFloorReady = false;
    quint32 resizeFloorArgb = 0;
    int resizeFloorScaling = -1;
    qint64 resizeFloorError = 0;
    int resizeFloorUpdates = 0;
};
