#pragma once

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <windows.h>
#include <sddl.h>
#include <shlobj.h>
#include <aclapi.h>

// 长期授权仅允许启动安装在 Program Files 内的固定版本。
// 不保存密码、不关闭 UAC，也不把开发目录/用户可写目录加入管理员白名单。
namespace FrameLabAuthorization {
inline bool elevated()
{
    HANDLE token = nullptr; TOKEN_ELEVATION value{}; DWORD size = 0;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    const bool ok = GetTokenInformation(token, TokenElevation, &value, sizeof(value), &size);
    CloseHandle(token); return ok && value.TokenIsElevated;
}
inline QString userSid()
{
    HANDLE token = nullptr; DWORD size = 0;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return {};
    GetTokenInformation(token, TokenUser, nullptr, 0, &size);
    QByteArray data(size, '\0');
    const bool ok = GetTokenInformation(token, TokenUser, data.data(), size, &size);
    CloseHandle(token);
    LPWSTR value = nullptr;
    if (!ok || !ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(data.data())->User.Sid, &value)) return {};
    const QString sid = QString::fromWCharArray(value); LocalFree(value); return sid;
}
inline QString knownFolder(REFKNOWNFOLDERID id)
{
    PWSTR value = nullptr;
    if (FAILED(SHGetKnownFolderPath(id, 0, nullptr, &value))) return {};
    const QString path = QDir::fromNativeSeparators(QString::fromWCharArray(value));
    CoTaskMemFree(value); return path;
}
inline bool isCurrentAccount(const QString& account)
{
    if (account == userSid()) return true;
    DWORD sidSize = 0, domainSize = 0; SID_NAME_USE use;
    const auto name = account.toStdWString();
    LookupAccountNameW(nullptr, name.c_str(), nullptr, &sidSize, nullptr, &domainSize, &use);
    if (!sidSize || sidSize > 65536 || domainSize > 65536) return false;
    QByteArray sid(sidSize, '\0'); std::wstring domain(domainSize, '\0');
    if (!LookupAccountNameW(nullptr, name.c_str(), sid.data(), &sidSize, domain.data(), &domainSize, &use)) return false;
    LPWSTR value = nullptr;
    if (!ConvertSidToStringSidW(sid.data(), &value)) return false;
    const bool matches = QString::fromWCharArray(value) == userSid(); LocalFree(value); return matches;
}
inline QString installRoot() { return knownFolder(FOLDERID_ProgramFiles) + "/FrameLabStandalone/Authorized"; }
inline QString userDirectory() { return QString::fromLatin1(QCryptographicHash::hash(userSid().toUtf8(), QCryptographicHash::Sha256).toHex().left(12)); }
inline QString taskName() { return "Authorized-" + userSid(); }
inline QByteArray manifestHash(const QString& directory)
{
    QFile file(directory + "/manifest.json");
    if (!file.open(QIODevice::ReadOnly) || file.size() > 8 * 1024 * 1024) return {};
    return QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256).toHex();
}
inline bool safeRelative(const QString& path)
{
    // Windows 同时接受两种分隔符；拒绝 ADS、设备名、规范化歧义和路径穿越。
    if (path.isEmpty() || path.size() > 230 || path.contains(':') || path.contains(QChar('\0'))) return false;
    const QString normalized = QDir::fromNativeSeparators(path);
    if (QDir::isAbsolutePath(normalized)) return false;
    const QRegularExpression reserved("^(CON|PRN|AUX|NUL|COM[0-9]|LPT[0-9])(\\..*)?$", QRegularExpression::CaseInsensitiveOption);
    for (const auto& part : normalized.split('/')) {
        if (part.isEmpty() || part == "." || part == ".." || part.endsWith('.') || part.endsWith(' ')
            || part.contains(QRegularExpression("[<>\"|?*\\x00-\\x1f]")) || reserved.match(part).hasMatch()) return false;
    }
    return true;
}
inline bool noReparse(const QString& path)
{
    QString current = QDir::fromNativeSeparators(QFileInfo(path).absoluteFilePath());
    for (;;) {
        const DWORD attributes = GetFileAttributesW(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(current).utf16()));
        if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
        const QString parent = QFileInfo(current).absolutePath();
        if (parent == current) break;
        current = parent;
    }
    return true;
}
inline bool protectDirectory(const QString& path)
{
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
        L"O:BAG:BAD:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FRFX;;;BU)", SDDL_REVISION_1, &descriptor, nullptr)) return false;
    BOOL present = FALSE, defaulted = FALSE; PACL acl = nullptr; PSID owner = nullptr;
    GetSecurityDescriptorDacl(descriptor, &present, &acl, &defaulted);
    GetSecurityDescriptorOwner(descriptor, &owner, &defaulted);
    const DWORD result = SetNamedSecurityInfoW(
        const_cast<LPWSTR>(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(path).utf16())), SE_FILE_OBJECT,
        DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION | OWNER_SECURITY_INFORMATION,
        owner, nullptr, acl, nullptr);
    LocalFree(descriptor); return result == ERROR_SUCCESS;
}
inline bool expectedInstallPath(const QString& path, const QString& hash)
{
    if (!QRegularExpression("^[0-9a-f]{64}$").match(hash).hasMatch()) return false;
    const QString prefix = installRoot() + '/' + userDirectory() + '/' + hash.left(16) + '-';
    const QString canonical = QFileInfo(path).canonicalFilePath();
    return !canonical.isEmpty() && canonical.startsWith(prefix, Qt::CaseInsensitive)
        && QRegularExpression("^[0-9a-f-]{36}$").match(canonical.mid(prefix.size())).hasMatch()
        && noReparse(canonical);
}
}
