# Hardware Sensor Bridge 第三方说明

本辅助程序使用 `LibreHardwareMonitorLib` 读取硬件传感器。

- 项目：https://github.com/LibreHardwareMonitor/LibreHardwareMonitor
- NuGet：https://www.nuget.org/packages/LibreHardwareMonitorLib/
- 许可证：Mozilla Public License 2.0

LibreHardwareMonitor 的部分组件具有各自的第三方许可。发布 Frame Lab 时，必须把 NuGet 包附带的许可和 `THIRD-PARTY-LICENSES` 一并保留在程序分发目录中。

硬件桥接通过 Windows 的 System.Management（MIT）读取已安装的 Intel IPF 驱动发布的处理器温度。Intel 驱动由 Windows 或整机厂商提供，独立于 Frame Lab 发布包。
