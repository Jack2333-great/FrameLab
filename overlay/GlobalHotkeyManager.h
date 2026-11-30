#pragma once

#include <QAbstractNativeEventFilter>
#include <QObject>
#include <QString>

/* Windows 全局快捷键管理器：即使游戏位于前台，也能切换悬浮窗和编辑模式。 */
class GlobalHotkeyManager : public QObject, public QAbstractNativeEventFilter
{
    Q_OBJECT
public:
    explicit GlobalHotkeyManager(QObject* parent = nullptr);
    ~GlobalHotkeyManager() override;

    bool configure(const QString& toggleShortcut, const QString& editShortcut,
                   QString* error = nullptr);
    void stop();
    bool configureRecording(const QString& shortcut,QString* error=nullptr);
    static QString reservedRecordingShortcut(const QString& shortcut);
    static bool probeRecordingShortcut(const QString& shortcut,QString* error=nullptr);
    static bool toNativeShortcut(const QString& text, quint32* modifiers,
                                 quint32* virtualKey, QString* error = nullptr);
    bool nativeEventFilter(const QByteArray& eventType, void* message,
                           qintptr* result) override;

signals:
    void toggleOverlayRequested();
    void toggleEditModeRequested();
    void toggleRecordingRequested();

private:
    bool registeredToggle = false;
    bool registeredEdit = false;
    bool registeredRecording = false;
};
