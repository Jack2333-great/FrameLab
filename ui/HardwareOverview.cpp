#include "HardwareOverview.h"

#include <QJsonArray>
#include <QLibrary>
#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#include <dxgi.h>
#endif

namespace {
QJsonArray rows(const QJsonObject& object, const char* key)
{
    const auto value = object.value(key);
    if (value.isArray()) return value.toArray();
    return value.isObject() ? QJsonArray{value} : QJsonArray{};
}
QString str(const QJsonObject& object, const char* key)
{
    return object.value(key).toString().trimmed();
}
double number(const QJsonObject& object, const char* key)
{
    return object.value(key).toVariant().toDouble();
}
QString capacity(double bytes, double unit, const QString& suffix)
{
    return bytes > 0 ? QString::number(bytes / unit, 'f', 0) + " " + suffix : "容量未知";
}
}

HardwareOverview HardwareOverview::fromJson(const QJsonObject& object)
{
    HardwareOverview result;
    QStringList details, cpus, memories, networks, disks, graphics;
    for (const auto& value : rows(object, "cpu")) {
        const auto cpu = value.toObject();
        QString text = str(cpu, "Name");
        if (number(cpu, "NumberOfCores") > 0)
            text += QString(" · %1 核 / %2 线程").arg(number(cpu, "NumberOfCores"))
                .arg(number(cpu, "NumberOfLogicalProcessors"));
        if (!text.isEmpty()) cpus << text;
    }
    result.cpu = cpus.join("\n");
    const auto board = object.value("board").toObject();
    result.board = (str(board, "Manufacturer") + " " + str(board, "Product")).trimmed();
    double total = 0;
    QStringList moduleSizes, models, rates, generations;
    for (const auto& value : rows(object, "ram")) {
        const auto ram = value.toObject();
        const double bytes = number(ram, "Capacity"); total += bytes;
        const QString size = capacity(bytes, 1073741824.0, "GiB");
        const QString model = str(ram, "PartNumber");
        // SMBIOS 的配置速率对 DDR 表示有效传输率，显示 MT/s 而不是芯片时钟 MHz。
        const int rate = int(number(ram, "ConfiguredClockSpeed"));
        const int type = int(number(ram, "SMBIOSMemoryType"));
        const QString generation = type == 34 ? "DDR5" : type == 26 ? "DDR4" : type == 24 ? "DDR3" : QString();
        moduleSizes << size;
        if (!model.isEmpty() && !models.contains(model)) models << model;
        if (rate > 0 && !rates.contains(QString::number(rate))) rates << QString::number(rate);
        if (!generation.isEmpty() && !generations.contains(generation)) generations << generation;
        memories << QString("%1 · %2 · %3 · %4%5").arg(str(ram, "DeviceLocator"), size,
            str(ram, "Manufacturer"), model, rate > 0 ? QString(" · %1 MT/s").arg(rate) : QString());
    }
    if (!memories.isEmpty()) {
        result.memory = capacity(total, 1073741824.0, "GiB") + " · " + generations.join("/");
        if (!rates.isEmpty()) result.memory += " · " + rates.join("/") + " MT/s";
        result.memory += "\n" + moduleSizes.join(" + ");
        if (!models.isEmpty()) result.memory += " · " + models.join(" / ");
    }
    for (const auto& value : rows(object, "network")) {
        const auto nic = value.toObject();
        // 命令和解析层双重约束：断开的物理网卡仍展示，虚拟接口不混入概览。
        if (!nic.value("HardwareInterface").toBool() || nic.value("Virtual").toBool()) continue;
        const QString name = str(nic, "InterfaceDescription");
        if (!name.isEmpty() && !networks.contains(name)) networks << name;
    }
    result.network = networks.join("\n");
    for (const auto& value : rows(object, "disk")) {
        const auto disk = value.toObject();
        const QString model = str(disk, "Model");
        if (model.isEmpty()) continue;
        disks << model + " · " + capacity(number(disk, "Size"), 1000000000.0, "GB");
    }
    result.storage = disks.join("\n");
    for (const auto& value : rows(object, "gpu")) {
        const auto gpu = value.toObject();
        if (!str(gpu, "Name").isEmpty()) graphics << str(gpu, "Name");
    }
    result.gpu = graphics.join("\n");
    const auto system = object.value("system").toObject();
    const auto os = object.value("os").toObject();
    details << "电脑型号\n" + str(system, "Manufacturer") + " " + str(system, "Model")
            << "系统\n" + str(os, "Caption") + " · " + str(os, "OSArchitecture") + " · Build " + str(os, "BuildNumber");
    const auto uptime = number(object, "uptimeSeconds");
    if (uptime > 0) details << QString("本次系统运行\n%1 天 %2 小时 %3 分钟（探测时快照）")
        .arg(int(uptime / 86400)).arg(int(uptime / 3600) % 24).arg(int(uptime / 60) % 60);
    details << "处理器\n" + result.cpu << "主板\n" + result.board
            << "内存插槽\n" + memories.join("\n") << "物理网卡（包含未连接）\n" + result.network
            << "物理磁盘（厂商十进制容量）\n" + result.storage;
    QStringList volumes;
    for (const auto& value : rows(object, "volume")) {
        const auto volume = value.toObject();
        volumes << str(volume, "DeviceID") + " " + str(volume, "VolumeName") + " · "
            + capacity(number(volume, "Size"), 1073741824.0, "GiB") + " · 可用 "
            + capacity(number(volume, "FreeSpace"), 1073741824.0, "GiB");
    }
    details << "分区（不是整块磁盘容量）\n" + volumes.join("\n");
    for (const auto& category : {"audio", "npu", "monitor"}) {
        QStringList names;
        for (const auto& value : rows(object, category)) {
            const auto entry = value.toObject();
            if (!str(entry, "Name").isEmpty()) names << str(entry, "Name");
        }
        const QString title = QString(category) == "audio" ? "音频设备" : QString(category) == "npu" ? "NPU / AI 加速设备" : "显示器设备";
        details << title + "\n" + (names.isEmpty() ? "未探测到 / 当前不可用" : names.join("\n"));
    }
    result.details = details.join("\n\n");
    return result;
}

QString HardwareOverview::windowsProbeCommand()
{
    // 每类查询独立，某个设备提供程序不可用不应阻止其余信息返回。不读取序列号/MAC。
    return QString::fromUtf8(R"PS(
$ErrorActionPreference='SilentlyContinue'
[Console]::OutputEncoding=[System.Text.UTF8Encoding]::new($false)
$os=Get-CimInstance Win32_OperatingSystem
$r=@{
 board=(Get-CimInstance Win32_BaseBoard|Select-Object -First 1 Manufacturer,Product)
 cpu=@(Get-CimInstance Win32_Processor|Select-Object Name,NumberOfCores,NumberOfLogicalProcessors)
 ram=@(Get-CimInstance Win32_PhysicalMemory|Select-Object Capacity,Manufacturer,PartNumber,DeviceLocator,ConfiguredClockSpeed,SMBIOSMemoryType)
 network=@(Get-NetAdapter -Physical|Select-Object InterfaceDescription,HardwareInterface,Virtual)
 disk=@(Get-CimInstance Win32_DiskDrive|Select-Object Model,Size)
 volume=@(Get-CimInstance Win32_LogicalDisk -Filter 'DriveType=3'|Select-Object DeviceID,VolumeName,Size,FreeSpace)
 gpu=@(Get-CimInstance Win32_VideoController|Select-Object Name)
 system=(Get-CimInstance Win32_ComputerSystem|Select-Object Manufacturer,Model)
 os=($os|Select-Object Caption,OSArchitecture,BuildNumber)
 uptimeSeconds=if($os.LastBootUpTime){[int]((Get-Date)-$os.LastBootUpTime).TotalSeconds}else{0}
 audio=@(Get-CimInstance Win32_SoundDevice|Select-Object Name)
 npu=@(Get-CimInstance Win32_PnPEntity|Where-Object {$_.Name -match 'Intel.*AI Boost|AMD.*IPU|Neural.*Processor|\bNPU\b'}|Select-Object Name)
 monitor=@(Get-CimInstance -Namespace root/wmi WmiMonitorID|ForEach-Object {@{Name= -join ($_.UserFriendlyName|Where-Object {$_ -gt 0}|ForEach-Object {[char]$_})}})
}
$r|ConvertTo-Json -Depth 5 -Compress
)PS");
}

QString HardwareOverview::graphicsAdapters()
{
    QStringList names;
#ifdef Q_OS_WIN
    QLibrary library(QStringLiteral("dxgi"));
    using CreateFactory = HRESULT (WINAPI*)(REFIID, void**);
    auto create = reinterpret_cast<CreateFactory>(library.resolve("CreateDXGIFactory1"));
    IDXGIFactory1* factory = nullptr;
    if (create && SUCCEEDED(create(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory)))) {
        IDXGIAdapter1* adapter = nullptr;
        for (UINT i = 0; factory->EnumAdapters1(i, &adapter) == S_OK; ++i) {
            DXGI_ADAPTER_DESC1 description{};
            if (SUCCEEDED(adapter->GetDesc1(&description)) && !(description.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
                QString text = QString::fromWCharArray(description.Description);
                if (description.DedicatedVideoMemory > 0)
                    text += " · 驱动报告专用显存 " + QString::number(description.DedicatedVideoMemory / 1073741824.0, 'f', 1) + " GiB";
                else text += " · 共享内存";
                // 混合显卡驱动有时多次枚举同一显示适配器，概览不重复列出。
                if (!names.contains(text)) names << text;
            }
            adapter->Release();
        }
        factory->Release();
    }
#endif
    return names.join("\n");
}
