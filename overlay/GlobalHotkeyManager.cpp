#include "GlobalHotkeyManager.h"

#include <QCoreApplication>
#include <QKeySequence>

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#endif

namespace {
constexpr int toggleId = 0x46A1;
constexpr int editId = 0x46A2;
constexpr int recordingId = 0x46A3;
}

GlobalHotkeyManager::GlobalHotkeyManager(QObject* parent) : QObject(parent)
{
    if (QCoreApplication::instance()) QCoreApplication::instance()->installNativeEventFilter(this);
}

GlobalHotkeyManager::~GlobalHotkeyManager()
{
    stop();
    if (QCoreApplication::instance()) QCoreApplication::instance()->removeNativeEventFilter(this);
}

bool GlobalHotkeyManager::toNativeShortcut(const QString& text, quint32* modifiers,
                                           quint32* virtualKey, QString* error)
{
    const QKeySequence sequence = QKeySequence::fromString(text, QKeySequence::PortableText);
    if (sequence.count() != 1) {
        if (error) *error = QStringLiteral("快捷键必须只包含一个组合。");
        return false;
    }
    const QKeyCombination combination = sequence[0];
    const Qt::KeyboardModifiers qtModifiers = combination.keyboardModifiers();
    const int key = static_cast<int>(combination.key());
    quint32 nativeModifiers = 0;
    quint32 nativeKey = 0;
#ifdef Q_OS_WIN
    if (qtModifiers.testFlag(Qt::ControlModifier)) nativeModifiers |= MOD_CONTROL;
    if (qtModifiers.testFlag(Qt::ShiftModifier)) nativeModifiers |= MOD_SHIFT;
    if (qtModifiers.testFlag(Qt::AltModifier)) nativeModifiers |= MOD_ALT;
    if (qtModifiers.testFlag(Qt::MetaModifier)) nativeModifiers |= MOD_WIN;
    nativeModifiers |= MOD_NOREPEAT;
    if (key >= Qt::Key_A && key <= Qt::Key_Z) nativeKey = 'A' + key - Qt::Key_A;
    else if (key >= Qt::Key_0 && key <= Qt::Key_9) nativeKey = '0' + key - Qt::Key_0;
    else if (key >= Qt::Key_F1 && key <= Qt::Key_F24) nativeKey = VK_F1 + key - Qt::Key_F1;
    else {
        switch (key) {
        case Qt::Key_Insert: nativeKey = VK_INSERT; break;
        case Qt::Key_Delete: nativeKey = VK_DELETE; break;
        case Qt::Key_Home: nativeKey = VK_HOME; break;
        case Qt::Key_End: nativeKey = VK_END; break;
        case Qt::Key_PageUp: nativeKey = VK_PRIOR; break;
        case Qt::Key_PageDown: nativeKey = VK_NEXT; break;
        case Qt::Key_Space: nativeKey = VK_SPACE; break;
        default: break;
        }
    }
#else
    Q_UNUSED(qtModifiers)
    Q_UNUSED(key)
#endif
    if (!nativeKey || !(nativeModifiers & ~0x4000u)) {
        if (error) *error = QStringLiteral("请使用 Ctrl/Shift/Alt/Win 加字母、数字或功能键。");
        return false;
    }
    if (modifiers) *modifiers = nativeModifiers;
    if (virtualKey) *virtualKey = nativeKey;
    return true;
}

bool GlobalHotkeyManager::configure(const QString& toggleShortcut,
                                    const QString& editShortcut, QString* error)
{
    stop();
#ifdef Q_OS_WIN
    quint32 toggleModifiers = 0, toggleKey = 0, editModifiers = 0, editKey = 0;
    QString parseError;
    if (!toNativeShortcut(toggleShortcut, &toggleModifiers, &toggleKey, &parseError)
        || !toNativeShortcut(editShortcut, &editModifiers, &editKey, &parseError)) {
        if (error) *error = parseError;
        return false;
    }
    registeredToggle = RegisterHotKey(nullptr, toggleId, toggleModifiers, toggleKey);
    registeredEdit = RegisterHotKey(nullptr, editId, editModifiers, editKey);
    if (!registeredToggle || !registeredEdit) {
        if (error) *error = QStringLiteral("快捷键已被其他程序占用。");
        stop();
        return false;
    }
    return true;
#else
    Q_UNUSED(toggleShortcut)
    Q_UNUSED(editShortcut)
    if (error) *error = QStringLiteral("全局快捷键当前仅支持 Windows。");
    return false;
#endif
}

void GlobalHotkeyManager::stop()
{
#ifdef Q_OS_WIN
    if (registeredToggle) UnregisterHotKey(nullptr, toggleId);
    if (registeredEdit) UnregisterHotKey(nullptr, editId);
    if (registeredRecording) UnregisterHotKey(nullptr,recordingId);
#endif
    registeredToggle = false;
    registeredEdit = false;
    registeredRecording = false;
}
bool GlobalHotkeyManager::configureRecording(const QString& shortcut,QString* error)
{
    const auto reserved=reservedRecordingShortcut(shortcut);
    if(!reserved.isEmpty()){if(error)*error=reserved;return false;}
    quint32 modifiers=0,key=0;
    if(!toNativeShortcut(shortcut,&modifiers,&key,error))return false;
#ifdef Q_OS_WIN
    if(registeredRecording)UnregisterHotKey(nullptr,recordingId);
    registeredRecording=RegisterHotKey(nullptr,recordingId,modifiers,key);
    if(!registeredRecording && error)*error="录制快捷键已被其他程序占用，请换一个组合。";
    return registeredRecording;
#else
    return false;
#endif
}

QString GlobalHotkeyManager::reservedRecordingShortcut(const QString& shortcut)
{
    const auto sequence=QKeySequence::fromString(shortcut,QKeySequence::PortableText);
    if(sequence.count()!=1)return {};
    const auto key=sequence[0];const auto mods=key.keyboardModifiers();
    // Microsoft RegisterHotKey文档：Windows组合留给系统，F12始终留给调试器。
    if(mods.testFlag(Qt::MetaModifier))return "与系统保留快捷键冲突：Win组合由Windows使用。";
    if(key.key()==Qt::Key_F12)return "与系统保留快捷键冲突：F12保留给调试器。";
    if((mods==Qt::AltModifier && (key.key()==Qt::Key_Tab || key.key()==Qt::Key_F4 || key.key()==Qt::Key_Escape))
        || (mods==Qt::ControlModifier && key.key()==Qt::Key_Escape)
        || (mods==(Qt::ControlModifier|Qt::ShiftModifier) && key.key()==Qt::Key_Escape)
        || (mods==(Qt::ControlModifier|Qt::AltModifier) && (key.key()==Qt::Key_Delete || key.key()==Qt::Key_Tab)))
        return "与Windows系统操作快捷键冲突，请更换组合。";
    return {};
}
bool GlobalHotkeyManager::probeRecordingShortcut(const QString& shortcut,QString* error)
{
    const auto reserved=reservedRecordingShortcut(shortcut);
    if(!reserved.isEmpty()){if(error)*error=reserved;return false;}
    quint32 modifiers=0,key=0;if(!toNativeShortcut(shortcut,&modifiers,&key,error))return false;
#ifdef Q_OS_WIN
    if(!RegisterHotKey(nullptr,0x46A5,modifiers,key)){if(error)*error="系统或其他程序已占用该组合，不能绑定。";return false;}
    UnregisterHotKey(nullptr,0x46A5);return true;
#else
    if(error)*error="全局快捷键仅支持Windows。";return false;
#endif
}

bool GlobalHotkeyManager::nativeEventFilter(const QByteArray& eventType, void* message,
                                            qintptr* result)
{
    Q_UNUSED(eventType)
    Q_UNUSED(result)
#ifdef Q_OS_WIN
    const MSG* nativeMessage = static_cast<const MSG*>(message);
    if (nativeMessage && nativeMessage->message == WM_HOTKEY) {
        if (nativeMessage->wParam == toggleId && registeredToggle) emit toggleOverlayRequested();
        else if (nativeMessage->wParam == editId && registeredEdit) emit toggleEditModeRequested();
        else if (nativeMessage->wParam == recordingId && registeredRecording) emit toggleRecordingRequested();
    }
#else
    Q_UNUSED(message)
#endif
    return false;
}
