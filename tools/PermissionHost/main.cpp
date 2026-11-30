#include "Authorization.h"
#include "../../ui/WorkspaceActivation.h"
#include <QDirIterator>
#include <QJsonParseError>
#include <QSaveFile>
#include <QSettings>
#include <QUuid>
#include <QTemporaryDir>
#include <cstdio>
#include <taskschd.h>
#include <wrl/client.h>
#include <comdef.h>

using Microsoft::WRL::ComPtr;
using namespace FrameLabAuthorization;
namespace {
constexpr auto mainExecutable = "QtRealtimePerformanceMonitor.exe";
constexpr auto hostExecutable = "FrameLabPermissionHost.exe";
constexpr auto launchArgument = "--frame-lab-authorized";
QString lastError;
bool require(HRESULT result, const QString& operation)
{
    if (SUCCEEDED(result)) return true;
    lastError = operation + QString(" (0x%1)").arg(quint32(result), 8, 16, QChar('0')); return false;
}
_bstr_t wide(const QString& text) { return _bstr_t(reinterpret_cast<const wchar_t*>(text.utf16())); }
struct Scheduler {
    ComPtr<ITaskService> service;
    ComPtr<ITaskFolder> root, folder;
    bool connect(bool create = false)
    {
        if (!require(CoCreateInstance(CLSID_TaskScheduler, nullptr, CLSCTX_INPROC_SERVER,
                IID_PPV_ARGS(&service)), "连接 Windows 计划任务")
            || !require(service->Connect(_variant_t(), _variant_t(), _variant_t(), _variant_t()), "连接计划任务服务")
            || !require(service->GetFolder(_bstr_t(L"\\"), &root), "读取计划任务根目录")) return false;
        const HRESULT found = service->GetFolder(_bstr_t(L"\\FrameLabStandalone"), &folder);
        if (SUCCEEDED(found)) {
            if (!create) return true;
            return require(folder->SetSecurityDescriptor(_bstr_t(L"O:BAG:BAD:P(A;;FA;;;SY)(A;;FA;;;BA)(A;;FRFX;;;BU)"),
                TASK_DONT_ADD_PRINCIPAL_ACE), "保护 FrameLab 任务目录");
        }
        if (!create) return false;
        return require(root->CreateFolder(_bstr_t(L"FrameLabStandalone"),
            _variant_t(L"O:BAG:BAD:P(A;;FA;;;SY)(A;;FA;;;BA)(A;;FRFX;;;BU)"), &folder), "创建 FrameLab 任务目录");
    }
    ComPtr<IRegisteredTask> task()
    {
        ComPtr<IRegisteredTask> result;
        if (folder) folder->GetTask(wide(taskName()), &result);
        return result;
    }
};
QString taskDirectory(IRegisteredTask* task, const QString& hash)
{
    // 不接受同名但被改写的任务：动作、工作目录、账户、登录方式和权限必须全部匹配。
    if (!task) return {};
    ComPtr<ITaskDefinition> definition; ComPtr<IPrincipal> principal;
    ComPtr<IActionCollection> actions; ComPtr<IAction> action; ComPtr<IExecAction> exec;
    if (FAILED(task->get_Definition(&definition)) || FAILED(definition->get_Principal(&principal))
        || FAILED(definition->get_Actions(&actions))) return {};
    LONG count = 0; TASK_RUNLEVEL_TYPE level; TASK_LOGON_TYPE logon;
    _bstr_t account, path, arguments, directory;
    if (FAILED(actions->get_Count(&count)) || count != 1
        || FAILED(principal->get_RunLevel(&level)) || level != TASK_RUNLEVEL_HIGHEST
        || FAILED(principal->get_LogonType(&logon)) || logon != TASK_LOGON_INTERACTIVE_TOKEN
        || FAILED(principal->get_UserId(account.GetAddress())) || !isCurrentAccount(QString::fromWCharArray(account))
        || FAILED(actions->get_Item(1, &action)) || FAILED(action.As(&exec))
        || FAILED(exec->get_Path(path.GetAddress())) || FAILED(exec->get_Arguments(arguments.GetAddress()))
        || FAILED(exec->get_WorkingDirectory(directory.GetAddress()))) return {};
    const QString installed = QDir::fromNativeSeparators(QString::fromWCharArray(directory));
    if (QString::fromWCharArray(arguments) != launchArgument || !expectedInstallPath(installed, hash)
        || QDir::fromNativeSeparators(QString::fromWCharArray(path)) != installed + '/' + mainExecutable
        || manifestHash(installed) != hash.toLatin1()) return {};
    return installed;
}
bool registerTask(Scheduler& scheduler, const QString& directory)
{
    ComPtr<ITaskDefinition> definition; ComPtr<IPrincipal> principal; ComPtr<ITaskSettings> settings;
    ComPtr<IActionCollection> actions; ComPtr<IAction> action; ComPtr<IExecAction> exec;
    if (!require(scheduler.service->NewTask(0, &definition), "创建任务定义")
        || !require(definition->get_Principal(&principal), "读取任务账户")
        || !require(principal->put_UserId(wide(userSid())), "设置当前账户")
        || !require(principal->put_LogonType(TASK_LOGON_INTERACTIVE_TOKEN), "设置交互登录")
        || !require(principal->put_RunLevel(TASK_RUNLEVEL_HIGHEST), "设置已授权权限")
        || !require(definition->get_Settings(&settings), "读取任务设置")
        || !require(settings->put_DisallowStartIfOnBatteries(VARIANT_FALSE), "允许电池供电")
        || !require(settings->put_StopIfGoingOnBatteries(VARIANT_FALSE), "电源变化不中断")
        || !require(settings->put_ExecutionTimeLimit(_bstr_t(L"PT0S")), "移除运行时限")
        || !require(settings->put_MultipleInstances(TASK_INSTANCES_IGNORE_NEW), "限制重复启动")
        || !require(definition->get_Actions(&actions), "读取任务动作")
        || !require(actions->Create(TASK_ACTION_EXEC, &action), "创建固定启动动作")
        || !require(action.As(&exec), "读取启动动作")
        || !require(exec->put_Path(wide(QDir::toNativeSeparators(directory + '/' + mainExecutable))), "设置程序路径")
        || !require(exec->put_Arguments(_bstr_t(launchArgument)), "设置固定启动标记")
        || !require(exec->put_WorkingDirectory(wide(QDir::toNativeSeparators(directory))), "设置受保护工作目录")) return false;
    // 管理员组拥有任务；普通令牌仅有读取/执行权，不能改动作或修改授权 ACL。
    const QString acl = "O:BAG:BAD:P(A;;FA;;;SY)(A;;FA;;;BA)(A;;FRFX;;;" + userSid() + ')';
    ComPtr<IRegisteredTask> registered;
    return require(scheduler.folder->RegisterTaskDefinition(wide(taskName()), definition.Get(),
        TASK_CREATE_OR_UPDATE | TASK_DONT_ADD_PRINCIPAL_ACE, _variant_t(wide(userSid())), _variant_t(),
        TASK_LOGON_INTERACTIVE_TOKEN, _variant_t(wide(acl)), &registered), "保存一次性授权任务");
}
bool deploy(const QString& source, QString& installed, bool verifyOnly = false)
{
    QFile manifest(source + "/manifest.json");
    if (!noReparse(source) || !manifest.open(QIODevice::ReadOnly) || manifest.size() > 8 * 1024 * 1024) {
        lastError = "找不到有效的正式发布清单，请使用完整发布包。"; return false;
    }
    const QByteArray bytes = manifest.readAll();
    const auto document = QJsonDocument::fromJson(bytes);
    const auto entries = document.array();
    if (!document.isArray() || entries.isEmpty() || entries.size() > 10000) {
        lastError = "发布清单格式错误。"; return false;
    }
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
    const QString root = installRoot();
    // 每层先检查链接再收紧 ACL，副本只能在新建的受保护目录内创建。
    if (!verifyOnly) for (const auto& directory : {QFileInfo(root).absolutePath(), root, root + '/' + userDirectory()}) {
        if ((!QFileInfo::exists(directory) && !QDir().mkdir(directory)) || !noReparse(directory) || !protectDirectory(directory)) {
            lastError = "无法创建受保护的安装目录。"; return false;
        }
    }
    if (!verifyOnly) {
        installed = root + '/' + userDirectory() + '/' + hash.left(16) + '-' + QUuid::createUuid().toString(QUuid::WithoutBraces);
        if (!QDir().mkdir(installed) || !protectDirectory(installed)) return false;
    }
    QSet<QString> listed; qint64 total = 0;
    for (const auto& value : entries) {
        const auto item = value.toObject(); const QString relative = item.value("path").toString();
        const QString normalized = QDir::fromNativeSeparators(relative);
        const QString key = normalized.toLower(); const QString digest = item.value("sha256").toString();
        if (!safeRelative(relative) || key == "manifest.json" || listed.contains(key)
            || !QRegularExpression("^[0-9a-fA-F]{64}$").match(digest).hasMatch()
            || !noReparse(source + '/' + normalized)) { lastError = "清单含重复、链接或非法路径。"; return false; }
        listed.insert(key);
        QFile input(source + '/' + normalized);
        if (!input.open(QIODevice::ReadOnly) || input.size() > 256LL * 1024 * 1024
            || (total += input.size()) > 1024LL * 1024 * 1024) { lastError = "无法读取发布文件或发布包过大。"; return false; }
        const auto data = input.readAll();
        if (data.size() != input.size() || QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex().toLower() != digest.toLatin1().toLower()) {
            lastError = "发布文件校验失败：" + relative; return false;
        }
        if (verifyOnly) continue;
        const QString destination = installed + '/' + normalized;
        if (!QDir().mkpath(QFileInfo(destination).absolutePath())) return false;
        QSaveFile output(destination);
        if (!output.open(QIODevice::WriteOnly) || output.write(data) != data.size() || !output.commit()) {
            lastError = "安装文件写入失败：" + relative; return false;
        }
    }
    for (const auto& required : {mainExecutable, hostExecutable, "Qt6Core.dll", "platforms/qwindows.dll",
             "capture/PresentMon-2.5.1-x64.exe", "hardware/HardwareSensorBridge.exe"}) {
        if (!listed.contains(QString::fromLatin1(required).toLower())) { lastError = "发布包缺少必需组件。"; return false; }
    }
    QDirIterator iterator(source, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    while (iterator.hasNext()) {
        const QString file = iterator.next(); const QString relative = QDir(source).relativeFilePath(file).toLower();
        if (!noReparse(file) || (relative != "manifest.json" && !listed.contains(relative))) {
            lastError = "发布包包含清单以外的文件。"; return false;
        }
    }
    if (verifyOnly) return true;
    QSaveFile output(installed + "/manifest.json");
    return output.open(QIODevice::WriteOnly) && output.write(bytes) == bytes.size() && output.commit();
}
bool shortcut(const QString& path, const QString& host, const QString& argument)
{
    ComPtr<IShellLinkW> link; ComPtr<IPersistFile> file;
    // 快捷方式仍由权限启动器启动，图标统一使用主程序的 Windows 资源。
    const QString icon = QDir::toNativeSeparators(QFileInfo(host).absolutePath() + "/" + mainExecutable);
    return SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link)))
        && SUCCEEDED(link->SetPath(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(host).utf16())))
        && SUCCEEDED(link->SetArguments(reinterpret_cast<LPCWSTR>(argument.utf16())))
        && SUCCEEDED(link->SetIconLocation(reinterpret_cast<LPCWSTR>(icon.utf16()), 0))
        && SUCCEEDED(link->SetWorkingDirectory(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(QFileInfo(host).absolutePath()).utf16())))
        && SUCCEEDED(link.As(&file)) && SUCCEEDED(file->Save(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(path).utf16()), TRUE));
}
int elevate(const QString& operation)
{
    // SID 只用于拒绝切换账户的授权：交互令牌任务不能替其他标准账户持久提权。
    const QString arguments = operation + " --user " + userSid();
    const std::wstring executable = QDir::toNativeSeparators(QCoreApplication::applicationFilePath()).toStdWString();
    const std::wstring parameters = arguments.toStdWString();
    SHELLEXECUTEINFOW launch{}; launch.cbSize = sizeof(launch);
    launch.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC; launch.lpVerb = L"runas";
    launch.lpFile = executable.c_str(); launch.lpParameters = parameters.c_str(); launch.nShow = SW_HIDE;
    if (!ShellExecuteExW(&launch)) return GetLastError() == ERROR_CANCELLED ? 10 : 11;
    WaitForSingleObject(launch.hProcess, INFINITE); DWORD code = 11;
    GetExitCodeProcess(launch.hProcess, &code); CloseHandle(launch.hProcess); return int(code);
}
bool runTask(Scheduler& scheduler, const QString& hash)
{
    const auto task = scheduler.task();
    const QString authorizedDirectory=taskDirectory(task.Get(),hash);
    if (authorizedDirectory.isEmpty()) { lastError = "已保存的启动任务未通过账户/路径/版本校验。"; return false; }
    ComPtr<IRunningTask> running;
    const bool started=require(task->Run(_variant_t(), &running), "启动已授权程序");
    if(started) SendNotifyMessageW(HWND_BROADCAST,FrameLab::workspaceRestoreMessage(authorizedDirectory),0,0);
    return started;
}
int selfTest()
{
    const QStringList invalid{"../a.exe", "..\\a.exe", "C:\\app.exe", "/app.exe", "a:stream", "a//b", "a/./b", "CON.txt", "aux", "a./x", "a /x", "a?x", "a\n"};
    for (const auto& path : invalid) if (safeRelative(path)) return 1;
    for (const auto& path : {"Qt6Core.dll", "capture\\PresentMon-2.5.1-x64.exe", "qml/QtQuick/Main.qml"}) if (!safeRelative(path)) return 2;
    if (userSid().isEmpty() || installRoot().isEmpty() || expectedInstallPath(QDir::tempPath(), "bad")) return 3;
    WCHAR account[512]; DWORD accountLength = 512;
    if (!GetUserNameW(account, &accountLength) || !isCurrentAccount(QString::fromWCharArray(account))
        || !isCurrentAccount(userSid()) || isCurrentAccount("S-1-5-18")) return 12;
    // 使用本进程的普通令牌检查实际安全描述符：可读/执行，不可写/改ACL。
    if (!elevated()) {
        PSECURITY_DESCRIPTOR descriptor = nullptr;
        const auto acl = "O:BAG:BAD:P(A;;FA;;;SY)(A;;FA;;;BA)(A;;FRFX;;;" + userSid() + ')';
        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(wide(acl), SDDL_REVISION_1, &descriptor, nullptr)) return 4;
        HANDLE primary = nullptr, token = nullptr;
        OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE, &primary);
        DuplicateToken(primary, SecurityImpersonation, &token); CloseHandle(primary);
        GENERIC_MAPPING mapping{FILE_GENERIC_READ, FILE_GENERIC_WRITE, FILE_GENERIC_EXECUTE, FILE_ALL_ACCESS};
        for (const DWORD access : {DWORD(GENERIC_READ | GENERIC_EXECUTE), DWORD(GENERIC_WRITE), DWORD(WRITE_DAC), DWORD(WRITE_OWNER)}) {
            DWORD desired = access; MapGenericMask(&desired, &mapping); DWORD granted = 0, size = sizeof(PRIVILEGE_SET) + 1024;
            QByteArray privileges(size, '\0'); BOOL allowed = FALSE;
            const BOOL checked = AccessCheck(descriptor, token, desired, &mapping,
                reinterpret_cast<PRIVILEGE_SET*>(privileges.data()), &size, &granted, &allowed);
            if (!checked || bool(allowed) != (access == (GENERIC_READ | GENERIC_EXECUTE))) {
                fprintf(stderr, "ACL check requested=%lx checked=%d allowed=%d error=%lu\n", access, checked, allowed, GetLastError());
                CloseHandle(token); LocalFree(descriptor); return 5;
            }
        }
        CloseHandle(token); LocalFree(descriptor);
    }
    QTemporaryDir package;
    QJsonArray entries;
    auto write = [](const QString& path, const QByteArray& bytes) {
        QDir().mkpath(QFileInfo(path).absolutePath()); QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
    };
    for (const auto& path : {mainExecutable, hostExecutable, "Qt6Core.dll", "platforms/qwindows.dll",
             "capture/PresentMon-2.5.1-x64.exe", "hardware/HardwareSensorBridge.exe"}) {
        if (!write(package.filePath(path), "fixture")) return 6;
        entries.append(QJsonObject{{"path", path}, {"sha256", QString::fromLatin1(QCryptographicHash::hash("fixture", QCryptographicHash::Sha256).toHex())}});
    }
    auto saveManifest = [&] { return write(package.filePath("manifest.json"), QJsonDocument(entries).toJson()); };
    QString unused;
    if (!saveManifest() || !deploy(package.path(), unused, true)) return 7;
    write(package.filePath(mainExecutable), "tampered");
    if (deploy(package.path(), unused, true)) return 8;
    write(package.filePath(mainExecutable), "fixture");
    write(package.filePath("unexpected.dll"), "unexpected");
    if (deploy(package.path(), unused, true)) return 9;
    QFile::remove(package.filePath("unexpected.dll"));
    entries.append(entries.first()); saveManifest();
    if (deploy(package.path(), unused, true)) return 10;
    entries.removeLast(); entries.append(QJsonObject{{"path", "../escape.dll"}, {"sha256", QString(64, 'a')}}); saveManifest();
    if (deploy(package.path(), unused, true)) return 11;
    puts("PASS package tampering, extra DLL, duplicate/path traversal and ordinary-token ACL; no UAC/task/account changes."); return 0;
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    if (args.size() == 2 && args[1] == "--self-test") return selfTest();
    const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(initialized)) return 11;
    int result = 2; bool delegatedMessage = false;
    const QString source = app.applicationDirPath();
    const QString hash = QString::fromLatin1(manifestHash(source));
    if (args.size() == 2 && args[1] == "--verify-package") {
        QString unused; result = deploy(source, unused, true) ? 0 : 1;
        if (result) fprintf(stderr, "%s\n", lastError.toUtf8().constData());
    } else if (args.size() == 2 && args[1] == "--status") {
        Scheduler scheduler; scheduler.connect(); const auto task = scheduler.task();
        const QString directory = taskDirectory(task.Get(), hash);
        const auto json = QJsonDocument(QJsonObject{{"elevated", elevated()}, {"authorized", !directory.isEmpty()},
            {"directory", directory}, {"sid", userSid()}, {"task", "\\FrameLabStandalone\\" + taskName()}}).toJson(QJsonDocument::Compact);
        fwrite(json.constData(), 1, json.size(), stdout); result = 0;
    } else if (args.size() == 2 && args[1] == "--launch") {
        Scheduler scheduler;
        if (scheduler.connect() && runTask(scheduler, hash)) result = 0;
        else if (hash.isEmpty()) { lastError = "请从完整发布包启动 Frame Lab。"; result = 11; }
        else { delegatedMessage = true; result = elevate("--install"); }
    } else if (args.size() == 2 && args[1] == "--remove") { delegatedMessage = true; result = elevate("--uninstall"); }
    else if (args.size() == 4 && args[2] == "--user" && elevated() && args[3] == userSid()) {
        Scheduler scheduler;
        if (args[1] == "--install") {
            QString installed;
            if (deploy(source, installed) && scheduler.connect(true) && registerTask(scheduler, installed)) {
                const QString host = installed + '/' + hostExecutable;
                const QString programs = knownFolder(FOLDERID_Programs) + "/FrameLabStandalone";
                QDir().mkpath(programs);
                shortcut(knownFolder(FOLDERID_Desktop) + "/Frame Lab 本地版.lnk", host, "--launch");
                shortcut(programs + "/Frame Lab 本地版.lnk", host, "--launch");
                shortcut(programs + "/移除长期授权.lnk", host, "--remove");
                QSettings startup("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run",QSettings::NativeFormat);
                if(startup.contains("FrameLabStandalone")) { startup.setValue("FrameLabStandalone",'"'+QDir::toNativeSeparators(host)+"\" --launch"); startup.sync(); }
                result = runTask(scheduler, hash) ? 0 : 11;
            } else result = 11;
        } else if (args[1] == "--uninstall") {
            if (scheduler.connect() && require(scheduler.folder->DeleteTask(wide(taskName()), 0), "移除长期授权")) {
                QSettings startup("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run",QSettings::NativeFormat);
                startup.remove("FrameLabStandalone"); startup.sync();
                QFile::remove(knownFolder(FOLDERID_Desktop) + "/Frame Lab 本地版.lnk");
                const QString programs = knownFolder(FOLDERID_Programs) + "/FrameLabStandalone";
                QFile::remove(programs + "/Frame Lab 本地版.lnk"); QFile::remove(programs + "/移除长期授权.lnk");
                result = 0;
            } else result = 11;
        }
    } else if (args.size() == 4 && (args[1] == "--install" || args[1] == "--uninstall")
        && args[2] == "--user" && QRegularExpression("^S-1-[0-9-]+$").match(args[3]).hasMatch()) {
        lastError = "授权账户与当前登录账户不一致，或未取得 Windows 管理员令牌。"; result = 11;
    }
    if (result != 0 && result != 10) {
        const QString message = "Frame Lab 自动授权未完成。\n" + lastError
            + "\n请使用当前管理员账户同意 Windows 授权；标准账户不支持一次授权长期提权。\n可继续使用普通权限启动。";
        // 非法参数测试不弹窗；只有实际安装/启动错误才向最终用户解释。
        if (result == 11 && !delegatedMessage) MessageBoxW(nullptr, reinterpret_cast<LPCWSTR>(message.utf16()), L"Frame Lab", MB_OK | MB_ICONINFORMATION);
    }
    CoUninitialize(); return result;
}

// 辅助程序不显示控制台；QProcess 仍可重定向 --status/--self-test 的标准输出。
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) { return main(__argc, __argv); }
