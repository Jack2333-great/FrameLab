#include "ui/HardwareOverview.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <QProcess>
#include <iostream>

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    int failures = 0;
    auto check = [&](bool ok, const char* name) {
        std::cout << (ok ? "PASS " : "FAIL ") << name << '\n';
        if (!ok) ++failures;
    };
    QJsonObject data;
    data["ram"] = QJsonArray{
        QJsonObject{{"Capacity", 17179869184.0}, {"PartNumber", "RAM-A"}, {"ConfiguredClockSpeed", 5600}, {"SMBIOSMemoryType", 34}},
        QJsonObject{{"Capacity", 17179869184.0}, {"PartNumber", "RAM-B"}, {"ConfiguredClockSpeed", 5200}, {"SMBIOSMemoryType", 34}}};
    data["network"] = QJsonArray{
        QJsonObject{{"InterfaceDescription", "Realtek 2.5GbE"}, {"HardwareInterface", true}, {"Virtual", false}},
        QJsonObject{{"InterfaceDescription", "Intel Wi-Fi"}, {"HardwareInterface", true}, {"Virtual", false}},
        QJsonObject{{"InterfaceDescription", "vEthernet WSL"}, {"HardwareInterface", false}, {"Virtual", true}}};
    data["disk"] = QJsonArray{QJsonObject{{"Model", "Disk-A"}, {"Size", 1024000000000.0}},
                              QJsonObject{{"Model", "Disk-B"}, {"Size", 2000000000000.0}}};
    data["volume"] = QJsonArray{QJsonObject{{"DeviceID", "C:"}, {"Size", 322122547200.0}}};
    data["cpu"] = QJsonObject{{"Name", "Test CPU"}, {"NumberOfCores", 24}, {"NumberOfLogicalProcessors", 24}};
    const auto info = HardwareOverview::fromJson(data);
    check(info.memory.contains("32 GiB") && info.memory.contains("16 GiB + 16 GiB")
          && info.memory.contains("RAM-A / RAM-B") && info.memory.contains("5600/5200 MT/s"), "all memory modules and configured transfer rates");
    check(info.network.contains("Realtek") && info.network.contains("Intel") && !info.network.contains("WSL"), "physical adapters only");
    check(info.storage.contains("Disk-A") && info.storage.contains("1024 GB") && info.storage.contains("Disk-B")
          && !info.storage.contains("C:"), "physical models and capacity independent of partitions");
    check(info.details.contains("C:") && info.cpu.contains("24"), "partition details and core topology");
    check(HardwareOverview::fromJson({}).memory.isEmpty(), "missing data is not fabricated");
    data["ram"] = QJsonArray{};
    check(HardwareOverview::fromJson(data).memory.isEmpty(), "empty ram array safe");
#ifdef Q_OS_WIN
    // 只读本机验证可单独启用；普通 CTest 使用固定样本，不依赖设备配置和 WMI 时延。
    if (app.arguments().contains("--live")) {
        QProcess probe;
        probe.start("powershell.exe", {"-NoProfile", "-NonInteractive", "-Command", HardwareOverview::windowsProbeCommand()});
        const bool done = probe.waitForFinished(25000);
        const auto bytes = probe.readAllStandardOutput();
        check(done && probe.exitCode() == 0 && bytes.contains("\"network\""), "live read-only probe returns JSON");
        std::cout << bytes.constData() << '\n' << HardwareOverview::graphicsAdapters().toUtf8().constData() << '\n';
    }
#endif
    return failures ? 1 : 0;
}
