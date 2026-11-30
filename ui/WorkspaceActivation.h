#pragma once
#ifdef Q_OS_WIN
#include <QCryptographicHash>
#include <QDir>
#include <windows.h>
namespace FrameLab {
// 固定消息只允许唤起窗口，无路径/命令载荷；安装目录本身区分账户和版本。
inline UINT workspaceRestoreMessage(const QString& directory)
{
    const QString identity=QDir::cleanPath(QDir::fromNativeSeparators(directory)).toLower();
    const QString name="FrameLab.Restore."+QString::fromLatin1(QCryptographicHash::hash(identity.toUtf8(),QCryptographicHash::Sha256).toHex());
    return RegisterWindowMessageW(reinterpret_cast<LPCWSTR>(name.utf16()));
}
}
#endif
