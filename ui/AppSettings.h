#pragma once
#include <QObject>
#include <QColor>
#include <QSettings>
#include <memory>

// 客户端偏好与监测配置分开保存；隔离历史目录的测试不会写真实自启项。
class AppSettings : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool closeToTray READ closeToTray WRITE setCloseToTray NOTIFY changed)
    Q_PROPERTY(bool autoStart READ autoStart WRITE setAutoStart NOTIFY changed)
    Q_PROPERTY(bool autoStartAvailable READ autoStartAvailable CONSTANT)
    Q_PROPERTY(bool darkMode READ darkMode WRITE setDarkMode NOTIFY changed)
    Q_PROPERTY(QColor accentColor READ accentColor WRITE setAccentColor NOTIFY changed)
    Q_PROPERTY(QString recordingShortcut READ recordingShortcut WRITE setRecordingShortcut NOTIFY changed)
    Q_PROPERTY(int recordingCountdown READ recordingCountdown WRITE setRecordingCountdown NOTIFY changed)
    Q_PROPERTY(bool recordingSounds READ recordingSounds WRITE setRecordingSounds NOTIFY changed)
    Q_PROPERTY(QString recordingShortcutStatus READ recordingShortcutStatus NOTIFY recordingStatusChanged)
    Q_PROPERTY(QString recordingHint READ recordingHint NOTIFY recordingStatusChanged)
    Q_PROPERTY(bool recordingPreparing READ recordingPreparing NOTIFY recordingStatusChanged)
    Q_PROPERTY(bool recordingBinding READ recordingBinding NOTIFY recordingBindingChanged)
    Q_PROPERTY(QString shortcutDraft READ shortcutDraft NOTIFY shortcutDraftChanged)
    Q_PROPERTY(QString shortcutDraftStatus READ shortcutDraftStatus NOTIFY shortcutDraftChanged)
    Q_PROPERTY(bool shortcutDraftValid READ shortcutDraftValid NOTIFY shortcutDraftChanged)
public:
    explicit AppSettings(const QString& isolatedDirectory = {}, QObject* parent = nullptr);
    bool closeToTray() const;
    bool autoStart() const;
    bool autoStartAvailable() const;
    bool darkMode() const;
    QColor accentColor() const;
    void setCloseToTray(bool value);
    void setAutoStart(bool value);
    void setDarkMode(bool value);
    void setAccentColor(const QColor& value);
    QString recordingShortcut() const;
    int recordingCountdown() const;
    bool recordingSounds() const;
    QString recordingShortcutStatus() const {return shortcutStatus;}
    QString recordingHint() const {return recordHint;}
    bool recordingPreparing() const {return preparing;}
    Q_INVOKABLE void cancelRecordingPreparation(){emit recordingCancelRequested();}
    void setRecordingShortcut(const QString& value);
    void setRecordingCountdown(int seconds);
    void setRecordingSounds(bool enabled);
    void setRecordingStatus(const QString& status,const QString& hint,bool preparing=false);
    bool recordingBinding()const{return binding;}
    QString shortcutDraft()const{return draft;}
    QString shortcutDraftStatus()const{return draftStatus;}
    bool shortcutDraftValid()const{return draftValid;}
    Q_INVOKABLE void beginRecordingBinding();
    Q_INVOKABLE void cancelRecordingBinding();
    Q_INVOKABLE void captureRecordingKey(int key,int modifiers);
    Q_INVOKABLE void previewRecordingShortcut(const QString& shortcut);
    Q_INVOKABLE void applyRecordingBinding();
    void setShortcutDraftResult(bool valid,const QString& text);
    Q_INVOKABLE QColor themeColor(const QString& original, bool foreground, bool dark, const QColor& accent) const;
signals:
    void changed();
    void message(const QString& text);
    void recordingStatusChanged();
    void recordingCancelRequested();
    void recordingBindingChanged();
    void shortcutDraftChanged();
    void recordingShortcutCheckRequested(const QString& shortcut);
private:
    void store(const QString& key, const QVariant& value);
    std::unique_ptr<QSettings> settings;
    bool isolated = false;
    QString shortcutStatus,recordHint;
    bool preparing=false;
    bool binding=false,draftValid=false;
    QString draft,draftStatus;
};
