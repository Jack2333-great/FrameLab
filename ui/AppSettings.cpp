#include "AppSettings.h"
#include <QCoreApplication>
#include <QStandardPaths>
#include <QDir>
#include <QFileInfo>
#include <algorithm>
#include <QKeySequence>

namespace { constexpr auto runKey = "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"; }
AppSettings::AppSettings(const QString& isolatedDirectory, QObject* parent) : QObject(parent), isolated(!isolatedDirectory.isEmpty())
{
    const QString directory = isolated ? isolatedDirectory : QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    QDir().mkpath(directory);
    settings = std::make_unique<QSettings>(directory + "/frame-lab-settings.ini", QSettings::IniFormat);
}
bool AppSettings::closeToTray() const { return settings->value("general/closeToTray", false).toBool(); }
bool AppSettings::darkMode() const { return settings->value("appearance/darkMode", false).toBool(); }
QString AppSettings::recordingShortcut() const {return settings->value("recording/shortcut","Ctrl+Shift+F9").toString();}
int AppSettings::recordingCountdown() const {return qBound(0,settings->value("recording/countdown",3).toInt(),10);}
bool AppSettings::recordingSounds() const {return settings->value("recording/sounds",true).toBool();}
void AppSettings::beginRecordingBinding() {
    binding=true;draft.clear();draftValid=false;draftStatus="请按下一个组合键，Esc取消。";emit recordingBindingChanged();emit shortcutDraftChanged();
}
void AppSettings::cancelRecordingBinding(){if(binding){binding=false;emit recordingBindingChanged();}}
void AppSettings::captureRecordingKey(int key,int modifiers) {
    if(!binding || key==Qt::Key_Control || key==Qt::Key_Shift || key==Qt::Key_Alt || key==Qt::Key_Meta)return;
    if(key==Qt::Key_Escape && modifiers==0){cancelRecordingBinding();return;}
    const auto mods=Qt::KeyboardModifiers::fromInt(modifiers)&(Qt::ControlModifier|Qt::ShiftModifier|Qt::AltModifier|Qt::MetaModifier);
    previewRecordingShortcut(QKeySequence(QKeyCombination(mods,Qt::Key(key))).toString(QKeySequence::PortableText));
}
void AppSettings::previewRecordingShortcut(const QString& value) {
    draft=QKeySequence::fromString(value,QKeySequence::PortableText).toString(QKeySequence::PortableText);
    draftValid=false;draftStatus="正在检查…";emit shortcutDraftChanged();emit recordingShortcutCheckRequested(draft);
}
void AppSettings::setShortcutDraftResult(bool valid,const QString& text){draftValid=valid;draftStatus=text;emit shortcutDraftChanged();}
void AppSettings::applyRecordingBinding(){if(!binding||!draftValid)return;const auto value=draft;cancelRecordingBinding();setRecordingShortcut(value);}
void AppSettings::setRecordingShortcut(const QString& value) {
    const auto key=QKeySequence::fromString(value,QKeySequence::PortableText);
    if(key.count()!=1 || key[0].keyboardModifiers()==Qt::NoModifier){emit message("录制快捷键请使用Ctrl/Shift/Alt/Win与一个按键的组合。");emit changed();return;}
    const auto normalized=key.toString(QKeySequence::PortableText);
    if(normalized!=recordingShortcut())store("recording/shortcut",normalized);
}
void AppSettings::setRecordingCountdown(int seconds){if(seconds>=0 && seconds<=10 && seconds!=recordingCountdown())store("recording/countdown",seconds);}
void AppSettings::setRecordingSounds(bool enabled){if(enabled!=recordingSounds())store("recording/sounds",enabled);}
void AppSettings::setRecordingStatus(const QString& status,const QString& hint,bool pending) {
    if(shortcutStatus==status && recordHint==hint && preparing==pending)return;shortcutStatus=status;recordHint=hint;preparing=pending;emit recordingStatusChanged();
}
QColor AppSettings::accentColor() const {
    QColor value(settings->value("appearance/accent", "#916acb").toString());
    return value.isValid() ? value : QColor("#916acb");
}
bool AppSettings::autoStartAvailable() const {
#ifdef Q_OS_WIN
    return !isolated && QFileInfo::exists(QCoreApplication::applicationDirPath()+"/manifest.json")
        && QFileInfo::exists(QCoreApplication::applicationDirPath()+"/FrameLabPermissionHost.exe");
#else
    return false;
#endif
}
bool AppSettings::autoStart() const {
    if (isolated) return false;
#ifdef Q_OS_WIN
    QSettings startup(runKey,QSettings::NativeFormat);
    return startup.contains("FrameLabStandalone");
#else
    return false;
#endif
}
void AppSettings::store(const QString& key, const QVariant& value) {
    settings->setValue(key,value); settings->sync();
    if(settings->status()!=QSettings::NoError) emit message(QStringLiteral("设置保存失败，请检查配置目录权限。"));
    emit changed();
}
void AppSettings::setCloseToTray(bool value) { if(value!=closeToTray()) store("general/closeToTray",value); }
void AppSettings::setDarkMode(bool value) { if(value!=darkMode()) store("appearance/darkMode",value); }
void AppSettings::setAccentColor(const QColor& value) {
    // 固定饱和度/明度保留组件对比度，主题色只决定色相。
    if(!value.isValid() || value.alpha()!=255 || value.hslSaturationF()<.15) return;
    const QColor normalized=QColor::fromHslF(value.hslHueF(),.48,.606);
    if(normalized!=accentColor()) store("appearance/accent",normalized.name());
}
void AppSettings::setAutoStart(bool value) {
    if(!autoStartAvailable()) { emit message(QStringLiteral("开机自启动仅在正式安装版可用。")); emit changed(); return; }
#ifdef Q_OS_WIN
    QSettings startup(runKey,QSettings::NativeFormat);
    if(value) startup.setValue("FrameLabStandalone",'"'+QDir::toNativeSeparators(QCoreApplication::applicationDirPath()+"/FrameLabPermissionHost.exe")+"\" --launch");
    else startup.remove("FrameLabStandalone");
    startup.sync();
    if(startup.status()!=QSettings::NoError || autoStart()!=value) emit message(QStringLiteral("无法更新开机自启，请检查 Windows 启动应用权限。"));
    emit changed();
#endif
}
QColor AppSettings::themeColor(const QString& original, bool foreground, bool dark, const QColor& accent) const {
    QColor color(original); if(!color.isValid() || color.alpha()==0) return color;
    qreal hue=color.hslHueF(), saturation=color.hslSaturationF(), light=color.lightnessF();
    // 只替换界面紫色系，硬件曲线的红/绿/蓝和预览用户配色保持原意。
    if((hue>=.69 && hue<=.86 && saturation>.12) || (light>.90 && saturation>.08 && saturation<.6)) hue=accent.hslHueF();
    if(dark) {
        if(foreground) { if(light<.77) light=.91-light*.18; saturation=qMin(saturation,.42); }
        else if(light>.70) { light=.11+(1-light)*.72; saturation=qMin(saturation,.23); }
    }
    return QColor::fromHslF(hue,saturation,light,color.alphaF()).toRgb();
}
