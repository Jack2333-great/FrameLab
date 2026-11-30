#pragma once

#include <QIcon>
#include <QImage>
#include <QHash>
#include <QLibrary>
#include <QTemporaryDir>
#include <QUrl>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

namespace FrameLab {
// 扫描时读取真实窗口图标；跨进程消息必须有超时，不能被无响应窗口拖住。
inline QImage windowIcon(quintptr handle, quint32 pid)
{
#ifdef Q_OS_WIN
    const HWND hwnd = reinterpret_cast<HWND>(handle);
    DWORD_PTR value = 0;
    SendMessageTimeoutW(hwnd, WM_GETICON, ICON_SMALL2, 0, SMTO_ABORTIFHUNG, 30, &value);
    if (!value) value = GetClassLongPtrW(hwnd, GCLP_HICONSM);
    if (!value) value = GetClassLongPtrW(hwnd, GCLP_HICON);
    if (value) return QImage::fromHICON(reinterpret_cast<HICON>(value)); // 借用句柄，不能销毁。
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return {};
    wchar_t path[32768]{};
    DWORD length = 32768;
    const bool found = QueryFullProcessImageNameW(process, 0, path, &length);
    CloseHandle(process);
    if (!found) return {};
    using FileInfo = DWORD_PTR (WINAPI*)(LPCWSTR, DWORD, SHFILEINFOW*, UINT, UINT);
    static QLibrary shell("shell32");
    auto lookup = reinterpret_cast<FileInfo>(shell.resolve("SHGetFileInfoW"));
    SHFILEINFOW info{};
    if (lookup && lookup(path, 0, &info, sizeof(info), SHGFI_ICON | SHGFI_SMALLICON)) {
        const auto image = QImage::fromHICON(info.hIcon);
        DestroyIcon(info.hIcon); // Shell 创建的图标由调用方回收。
        return image;
    }
#else
    Q_UNUSED(handle); Q_UNUSED(pid);
#endif
    return {};
}

inline QString windowIconUrl(const QImage& image)
{
    // 临时目录随进程退出清理；只有用户扫描窗口时写入，不在业务采样/拉伸中重复编码。
    static QTemporaryDir directory;
    static quint64 sequence = 0;
    if (image.isNull() || !directory.isValid()) return {};
    const QString path = directory.filePath(QString::number(++sequence) + ".png");
    return image.save(path) ? QUrl::fromLocalFile(path).toString() : QString();
}
}
