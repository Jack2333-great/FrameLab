#include "BenchmarkEnvironmentSnapshot.h"
#include "DetailedGameSettings.h"
#include "GameConfigurationDetector.h"
#include <QDateTime>
#include <QFileInfo>
#include <QLibrary>
#include <QSettings>
#include <QSysInfo>
#include <QThread>
#include <QSet>
#include <algorithm>
#include <QtEndian>
#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#include <dxgi.h>
#include <powrprof.h>
#include <wrl/client.h>
#endif

namespace BenchmarkEnvironmentSnapshot {
QMap<QString,QString> labels()
{
    return {{"capturedAt","冻结时间"},{"system","操作系统"},{"osBuild","系统版本"},
        {"architecture","系统架构"},{"cpu","处理器"},{"physicalCores","物理核心"},{"logicalProcessors","逻辑处理器"},
        {"memoryInstalled","安装内存"},{"memoryUsable","可用物理内存总量"},{"memoryAvailable","开始时剩余内存"},
        {"memoryModules","已安装内存条"},{"memoryRate","内存配置速率"},
        {"selectedGpu","所选测试显卡"},{"gpuDriver","所选显卡驱动版本"},{"dedicatedVram","驱动报告专用显存"},
        {"sharedGpuMemory","共享显存上限"},{"gpuIds","显卡型号ID"},
        {"display","显示器"},{"displaySelection","显示器定位"},{"desktopResolution","显示器输出尺寸"},
        {"refreshRate","当前刷新率"},{"displayScale","窗口缩放比例"},{"colorDepth","输出色深"},
        {"advancedColor","高级色彩状态"},{"powerSource","供电状态"},{"battery","开始时电池电量"},
        {"powerPlan","电源计划"},{"gameExecutable","游戏程序"},{"gameVersion","游戏文件版本"},
        {"frameGeneration","帧生成配置"},{"graphicsSource","画质配置来源"},{"graphicsCacheTime","画质缓存时间"}};
}
bool decode(const QJsonValue& input,QMap<QString,QString>& output)
{
    output.clear();if(!input.isObject() || input.toObject().size()>48)return false;
    const auto allowed=labels();const auto object=input.toObject();
    for(auto it=object.begin();it!=object.end();++it) {
        if(!allowed.contains(it.key()) || !it.value().isString() || it.value().toString().size()>512
            || it.value().toString().contains(QChar::Null))return false;
        output[it.key()]=it.value().toString();
    }
    return true;
}
QJsonObject json(const QMap<QString,QString>& snapshot)
{
    QJsonObject result;for(auto it=snapshot.cbegin();it!=snapshot.cend();++it)result[it.key()]=it.value();return result;
}
QVariantList rows(const QMap<QString,QString>& snapshot)
{
    QVariantList result;const auto names=labels();
    const QStringList order{"capturedAt","system","osBuild","architecture","cpu","physicalCores","logicalProcessors",
        "memoryInstalled","memoryUsable","memoryAvailable","memoryModules","memoryRate","selectedGpu","gpuDriver",
        "dedicatedVram","sharedGpuMemory","gpuIds","display","displaySelection","desktopResolution","refreshRate",
        "displayScale","colorDepth","advancedColor","powerSource","battery","powerPlan","gameExecutable","gameVersion",
        "frameGeneration","graphicsSource","graphicsCacheTime"};
    for(const auto& key:order)if(snapshot.contains(key)) {
        QString value=snapshot.value(key);if(value.isEmpty())value="未获取";
        if(key=="capturedAt" || key=="graphicsCacheTime") {
            const auto date=QDateTime::fromString(value,Qt::ISODateWithMs);
            if(date.isValid())value=date.toLocalTime().toString("yyyy-MM-dd HH:mm:ss");
        }
        result.append(QVariantMap{{"key",key},{"label",names.value(key)},{"value",value}});
    }
    return result;
}
QMap<QString,QString> memoryConfiguration(const QByteArray& raw)
{
    QMap<QString,QString> result;if(raw.size()<8)return result;
    const auto* bytes=reinterpret_cast<const uchar*>(raw.constData());
    const auto length=qFromLittleEndian<quint32>(bytes+4);
    if(length>quint32(raw.size()-8))return result;
    const int end=8+int(length);int modules=0;QSet<int> rates;
    for(int offset=8;offset+4<=end;) {
        const int type=bytes[offset],size=bytes[offset+1];if(size<4 || offset+size>end)return {};
        if(type==17 && size>=23) {
            const auto capacity=qFromLittleEndian<quint16>(bytes+offset+12);
            if(capacity && capacity!=0xffff) {
                ++modules;
                // SMBIOS type17 configured speed 为 DDR 有效传输率，不能标成芯片频率 MHz。
                int rate=size>=34?qFromLittleEndian<quint16>(bytes+offset+32):0;
                if(rate>0 && rate<0xffff)rates.insert(rate);
            }
        }
        int next=offset+size;
        while(next+1<end && (bytes[next] || bytes[next+1]))++next;
        if(next+1>=end)return {};
        offset=next+2;if(type==127)break;
    }
    if(modules)result["memoryModules"]=QString::number(modules);
    QList<int> ordered=rates.values();std::sort(ordered.begin(),ordered.end());QStringList values;
    for(int rate:ordered)values<<QString::number(rate);
    if(!values.isEmpty())result["memoryRate"]=values.join(" / ")+" MT/s";
    return result;
}
namespace {
QString gib(quint64 bytes){return bytes?QString::number(bytes/1073741824.0,'f',1)+" GiB":QString();}
#ifdef Q_OS_WIN
void graphics(QMap<QString,QString>& result,const QString& selected)
{
    QLibrary library("dxgi");using Create=HRESULT(WINAPI*)(REFIID,void**);
    auto create=reinterpret_cast<Create>(library.resolve("CreateDXGIFactory1"));
    Microsoft::WRL::ComPtr<IDXGIFactory1> factory;
    if(!create || FAILED(create(IID_PPV_ARGS(&factory))))return;
    for(UINT i=0;;++i) {
        Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
        if(FAILED(factory->EnumAdapters1(i,&adapter)))break;
        DXGI_ADAPTER_DESC1 description{};
        if(FAILED(adapter->GetDesc1(&description)) || description.Flags&(DXGI_ADAPTER_FLAG_SOFTWARE|DXGI_ADAPTER_FLAG_REMOTE)
            || selected.compare(QString::fromWCharArray(description.Description),Qt::CaseInsensitive))continue;
        result["dedicatedVram"]=gib(description.DedicatedVideoMemory);
        result["sharedGpuMemory"]=gib(description.SharedSystemMemory);
        result["gpuIds"]=QString("VEN_%1 DEV_%2").arg(description.VendorId,4,16,QChar('0')).arg(description.DeviceId,4,16,QChar('0')).toUpper();
        LARGE_INTEGER version{};
        if(SUCCEEDED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice),&version))) {
            const auto number=quint64(version.QuadPart);
            result["gpuDriver"]=QString("%1.%2.%3.%4").arg((number>>48)&65535).arg((number>>32)&65535).arg((number>>16)&65535).arg(number&65535);
        }
        return;
    }
}
void display(QMap<QString,QString>& result,quint32 pid)
{
    struct Search {DWORD pid;HWND window=nullptr;} search{pid};
    if(pid)EnumWindows([](HWND window,LPARAM argument)->BOOL {
        auto* search=reinterpret_cast<Search*>(argument);DWORD owner=0;GetWindowThreadProcessId(window,&owner);
        RECT rect{};
        if(owner==search->pid && IsWindowVisible(window) && !GetWindow(window,GW_OWNER) && GetWindowRect(window,&rect)
            && rect.right-rect.left>200 && rect.bottom-rect.top>100){search->window=window;return FALSE;}
        return TRUE;
    },reinterpret_cast<LPARAM>(&search));
    const auto monitor=search.window?MonitorFromWindow(search.window,MONITOR_DEFAULTTONEAREST):MonitorFromPoint({0,0},MONITOR_DEFAULTTOPRIMARY);
    MONITORINFOEXW info{};info.cbSize=sizeof(info);if(!GetMonitorInfoW(monitor,&info))return;
    result["displaySelection"]=search.window?"已定位游戏窗口所在显示器":"未定位游戏窗口，记录主显示器";
    DEVMODEW mode{};mode.dmSize=sizeof(mode);
    if(EnumDisplaySettingsW(info.szDevice,ENUM_CURRENT_SETTINGS,&mode)) {
        result["desktopResolution"]=QString("%1x%2").arg(mode.dmPelsWidth).arg(mode.dmPelsHeight);
        if(mode.dmDisplayFrequency>1)result["refreshRate"]=QString::number(mode.dmDisplayFrequency)+" Hz";
    }
    if(search.window)result["displayScale"]=QString::number(GetDpiForWindow(search.window)*100.0/96.0,'f',0)+"%";
    UINT32 pathsCount=0,modesCount=0;
    if(GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS,&pathsCount,&modesCount)!=ERROR_SUCCESS || pathsCount>64 || modesCount>256)return;
    std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathsCount);std::vector<DISPLAYCONFIG_MODE_INFO> modes(modesCount);
    if(QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS,&pathsCount,paths.data(),&modesCount,modes.data(),nullptr)!=ERROR_SUCCESS)return;
    for(UINT32 i=0;i<pathsCount;++i) {
        const auto& path=paths[i];DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
        source.header={DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME,sizeof(source),path.sourceInfo.adapterId,path.sourceInfo.id};
        if(DisplayConfigGetDeviceInfo(&source.header)!=ERROR_SUCCESS || wcscmp(source.viewGdiDeviceName,info.szDevice))continue;
        DISPLAYCONFIG_TARGET_DEVICE_NAME target{};
        target.header={DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME,sizeof(target),path.targetInfo.adapterId,path.targetInfo.id};
        if(DisplayConfigGetDeviceInfo(&target.header)==ERROR_SUCCESS)result["display"]=QString::fromWCharArray(target.monitorFriendlyDeviceName);
        const auto refresh=path.targetInfo.refreshRate;
        if(refresh.Denominator)result["refreshRate"]=QString::number(double(refresh.Numerator)/refresh.Denominator,'f',2)+" Hz";
        DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO color{};
        color.header={DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO,sizeof(color),path.targetInfo.adapterId,path.targetInfo.id};
        if(DisplayConfigGetDeviceInfo(&color.header)==ERROR_SUCCESS) {
            result["colorDepth"]=QString::number(color.bitsPerColorChannel)+" bit/通道";
            // 旧接口只证明高级色彩（HDR/WCG）开启，不能仅据此声称 HDR 开启。
            result["advancedColor"]=color.advancedColorEnabled?"开启（HDR/WCG）":"关闭";
        }
        break;
    }
}
QString fileVersion(const QString& path)
{
    DWORD handle=0;const auto* name=reinterpret_cast<const wchar_t*>(path.utf16());
    const DWORD size=GetFileVersionInfoSizeW(name,&handle);if(!size || size>1024*1024)return {};
    QByteArray bytes(size,0);if(!GetFileVersionInfoW(name,0,size,bytes.data()))return {};
    VS_FIXEDFILEINFO* info=nullptr;UINT length=0;
    if(!VerQueryValueW(bytes.data(),L"\\",reinterpret_cast<void**>(&info),&length) || length<sizeof(*info))return {};
    return QString("%1.%2.%3.%4").arg(HIWORD(info->dwFileVersionMS)).arg(LOWORD(info->dwFileVersionMS)).arg(HIWORD(info->dwFileVersionLS)).arg(LOWORD(info->dwFileVersionLS));
}
#endif
}
QMap<QString,QString> capture(const BenchmarkSession& environment,quint32 pid)
{
    QMap<QString,QString> result;const auto names=labels();
    for(auto it=names.cbegin();it!=names.cend();++it)result[it.key()]={};
    result["capturedAt"]=QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    result["system"]=QSysInfo::prettyProductName();result["architecture"]=QSysInfo::currentCpuArchitecture();
    result["osBuild"]=QSysInfo::kernelVersion();result["cpu"]=environment.cpuName;result["selectedGpu"]=environment.gpuName;
    result["logicalProcessors"]=QString::number(QThread::idealThreadCount());
    result["graphicsSource"]=environment.savedGameSettings.value("@source",environment.savedGameSettings.isEmpty()?"未获取":"游戏保存配置");
    result["graphicsCacheTime"]=environment.savedGameSettings.value("@cacheTime");
    const auto details=DetailedGameSettings::raw(environment.savedGameSettings);
    QStringList frameGeneration;
    const QStringList generationNames{"Frame Generation","DLSS Frame Generation","NVIDIA DLSS Frame Generation","FSR Frame Generation","AMD FSR Frame Generation","Multi Frame Generation","帧生成","多帧生成"};
    for(auto it=details.cbegin();it!=details.cend();++it)if(generationNames.contains(it.key(),Qt::CaseInsensitive))frameGeneration<<it.key()+" = "+it.value();
    if(!frameGeneration.isEmpty())result["frameGeneration"]=frameGeneration.join(" · ").left(512);
#ifdef Q_OS_WIN
    QSettings os("HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",QSettings::NativeFormat);
    result["osBuild"]=os.value("CurrentBuildNumber").toString()+"."+os.value("UBR").toString()+" · "+os.value("DisplayVersion").toString();
    MEMORYSTATUSEX memory{};memory.dwLength=sizeof(memory);
    if(GlobalMemoryStatusEx(&memory)){result["memoryUsable"]=gib(memory.ullTotalPhys);result["memoryAvailable"]=gib(memory.ullAvailPhys);}
    ULONGLONG installed=0;if(GetPhysicallyInstalledSystemMemory(&installed))result["memoryInstalled"]=gib(installed*1024);
    DWORD length=0;GetLogicalProcessorInformationEx(RelationProcessorCore,nullptr,&length);
    if(length && length<1024*1024) {
        QByteArray bytes(length,0);
        if(GetLogicalProcessorInformationEx(RelationProcessorCore,reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(bytes.data()),&length)) {
            int cores=0;for(DWORD offset=0;offset+sizeof(DWORD)*2<=length;) {
                const auto* entry=reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(bytes.constData()+offset);
                if(entry->Size<sizeof(DWORD)*2 || entry->Size>length-offset)break;
                if(entry->Relationship==RelationProcessorCore)++cores;offset+=entry->Size;
            }
            if(cores)result["physicalCores"]=QString::number(cores);
        }
    }
    const UINT size=GetSystemFirmwareTable('RSMB',0,nullptr,0);
    if(size>=8 && size<=1024*1024) {
        QByteArray bytes(size,0);
        if(GetSystemFirmwareTable('RSMB',0,bytes.data(),size)==size) {
            const auto ram=memoryConfiguration(bytes);for(auto it=ram.cbegin();it!=ram.cend();++it)result[it.key()]=it.value();
        }
    }
    graphics(result,environment.gpuName);display(result,pid);
    SYSTEM_POWER_STATUS power{};
    if(GetSystemPowerStatus(&power)) {
        result["powerSource"]=power.ACLineStatus==1?"外接电源":power.ACLineStatus==0?"电池供电":QString();
        if(power.BatteryLifePercent<=100)result["battery"]=QString::number(power.BatteryLifePercent)+"%";
    }
    GUID* plan=nullptr;
    if(PowerGetActiveScheme(nullptr,&plan)==ERROR_SUCCESS && plan) {
        BYTE bytes[1024]{};DWORD size=sizeof(bytes);
        if(PowerReadFriendlyName(nullptr,plan,nullptr,nullptr,bytes,&size)==ERROR_SUCCESS)
            result["powerPlan"]=QString::fromWCharArray(reinterpret_cast<wchar_t*>(bytes));
        LocalFree(plan);
    }
    const auto path=GameConfigurationDetector::processExecutable(pid);
    if(!path.isEmpty()){result["gameExecutable"]=QFileInfo(path).fileName();result["gameVersion"]=fileVersion(path);}
#endif
    return result;
}
}
