#include "GameConfigurationDetector.h"
#include "GameConfigurationRules.h"
#include "NvidiaSettingsCache.h"
#include "DetailedGameSettings.h"
#include <QSettings>
#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#endif

// 保留纯解析入口；路径、白名单和映射统一由声明式规则维护。
DetectedGameConfiguration GameConfigurationDetector::parseCs2(const QByteArray& text)
{
    // 保存原始枚举，不凭硬件档位或一两个选项编造游戏内的总预设名称。
    return GameConfigurationRules::parseBuiltin("cs2", text);
}
DetectedGameConfiguration GameConfigurationDetector::parseUnreal(const QByteArray& text)
{
    // 同名设置段冲突时拒绝；自定义数字枚举不猜测，质量等级保留 UE 前缀。
    return GameConfigurationRules::parseBuiltin("unreal", text);
}
DetectedGameConfiguration GameConfigurationDetector::parseApex(const QByteArray& text)
{
    // Apex 的独立画质开关不能合成一个虚构的 Low/Ultra 总预设。
    return GameConfigurationRules::parseBuiltin("apex", text);
}
DetectedGameConfiguration GameConfigurationDetector::parseSlayTheSpire2(const QByteArray& text)
{
    // 全屏模式下保存的窗口尺寸不是渲染/输出尺寸；不能套用当前显示器尺寸补全。
    return GameConfigurationRules::parseBuiltin("slay-the-spire-2", text);
}
DetectedGameConfiguration GameConfigurationDetector::detect(const QString& executable,
    const QString& localAppData, const QString& homeDirectory, const QString& roamingDirectory,
    const QString& steamDirectory, quint32 activeSteamUser, const QString& rulesFile)
{
    GameConfigurationContext context{executable,localAppData,homeDirectory,roamingDirectory,steamDirectory,activeSteamUser};
#ifdef Q_OS_WIN
    if(context.steamDirectory.isEmpty()) {
        QSettings installation("HKEY_CURRENT_USER\\Software\\Valve\\Steam",QSettings::NativeFormat);
        context.steamDirectory=installation.value("SteamPath").toString();
        QSettings active("HKEY_CURRENT_USER\\Software\\Valve\\Steam\\ActiveProcess",QSettings::NativeFormat);
        context.activeSteamUser=active.value("ActiveUser").toUInt();
    }
#endif
    auto result=GameConfigurationRules::detect(context,rulesFile.isEmpty()?GameConfigurationRules::defaultCatalogPath():rulesFile);
    const auto cached=NvidiaSettingsCache::detect(executable,localAppData);
    result.watchPaths+=cached.watchPaths;result.watchPaths.removeDuplicates();
    if(!DetailedGameSettings::raw(cached.details).isEmpty()) {
        // NvApp 提供完整逐项当前值时优先展示；原文件的可靠公共字段仍可补足测试环境。
        for(auto it=cached.fields.cbegin();it!=cached.fields.cend();++it)result.fields[it.key()]=it.value();
        result.details=cached.details;result.files=cached.files;result.notes=cached.notes;
        result.ruleId=cached.ruleId;result.ruleVersion=cached.ruleVersion;result.ruleOrigin=cached.ruleOrigin;
    } else {
        // 没有 NvApp 缓存时保留文件识别；只把明确读到的值列成详细配置，不推断总档位。
        const auto details=result.details;
        for(auto it=details.cbegin();it!=details.cend();++it)
            if(!DetailedGameSettings::metadata(it.key()))result.details["@game/"+it.key()]=it.value();
        const QMap<QString,QString> labels{{"resolution","分辨率"},{"rayTracing","光线追踪"},
            {"rtPreset","光追设置"},{"upscaling","超分技术"},{"quality","超分质量"}};
        for(auto it=labels.cbegin();it!=labels.cend();++it)if(result.fields.contains(it.key())) {
            const auto value=result.fields[it.key()];
            result.details["@game/"+it.key()]=value;
            result.details[it.value()]=it.key()=="rayTracing"?(value=="true"?"开启":"关闭"):value;
        }
    }
    result.fields.remove("preset");
    return result;
}

QString GameConfigurationDetector::processExecutable(quint32 pid)
{
#ifdef Q_OS_WIN
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return {};
    wchar_t path[32768]; DWORD length = 32768;
    const bool ok = QueryFullProcessImageNameW(process, 0, path, &length);
    CloseHandle(process);
    return ok ? QString::fromWCharArray(path, length) : QString();
#else
    Q_UNUSED(pid); return {};
#endif
}
