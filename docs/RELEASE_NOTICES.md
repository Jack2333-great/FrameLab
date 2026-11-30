# 第三方组件及用户替换说明

## Qt 运行库

本安装包含 Qt Company 及贡献者提供的 Qt 6.10.1 LGPL v3 动态库。安装目录的 licenses/qt 提供 Qt Base、Qt Declarative、Qt SVG 的 SPDX 清单和完整许可文本。对应版本的源码可直接下载。 [Qt 源码索引](QtSources-6.10.1.md) · [GitHub Releases](https://github.com/Jack2333-great/FrameLab/releases/tag/v0.5.1-preview-public.2)

### 使用不同的兼容 Qt 库

1. 通过「Frame Lab 本地版」快捷方式的属性找到 FrameLabPermissionHost.exe，复制同目录内容到你有写入权限的新文件夹。
2. 在新副本中移除 manifest.json。由受保护路径启动的原版仍采用清单校验。除非你在 Windows 中主动选择以管理员权限运行副本，否则新副本以普通权限运行。
3. 使用 ABI 兼容的 MSVC x64 Qt 6.10.1 动态库替换副本中的对应 Qt DLL 和插件，保留 qt.conf 和目录结构。直接运行 QtRealtimePerformanceMonitor.exe。使用了 Qt 私有图形接口时，应使用同补丁版本的兼容构建。用户有权就修改的 Qt 库进行调试和为此所需的逆向工程。

## 其它组件

- Intel PresentMon v2.5.1 的 MIT 许可和第三方声明随安装包提供。公开源码含 [Reflex 采集补丁与复现说明](https://github.com/Jack2333-great/FrameLab/tree/v0.5.1-preview-public.2/tools/PresentMon)，基于 [PresentMon v2.5.1](https://github.com/GameTechDev/PresentMon/releases/tag/v2.5.1)。
- 硬件辅助程序使用 LibreHardwareMonitorLib 0.9.6、DiskInfoToolkit 1.1.2、RAMSPDToolkit-NDD 1.4.2 和 BlackSharp.Core 1.0.7 的原始 NuGet 二进制，均按 MPL 2.0 提供。对应源码为下表的精确修订版。安装包保留原始许可与第三方声明。
- 硬件辅助程序也包含 .NET 10.0.2 Windows x64 运行时、HidSharp 2.6.4 和 Mono.Posix.NETStandard 1.0.0。原始许可和第三方声明见 licenses/vendor-notices。硬件桥各依赖版本见公开源代码中的 packages.lock.json。
- NVIDIA App 缓存桥携带 Python 3.12 和冻结的依赖，其 LICENSE 和 THIRD_PARTY_NOTICES 位于 nvapp/FrameLabNvidiaSettingsBridge。PyInstaller 6.16.0 启动器的许可包含分发例外。 [PyInstaller 源码](https://github.com/pyinstaller/pyinstaller/tree/v6.16.0)
- 安装包根据需要从厂商分发源下载 Microsoft Visual C++ x64 运行库及 RTSS 的原版安装器。NVIDIA App 来自 NVIDIA，用于可选的本地缓存识别。

| MPL 组件 | 对应源码 |
| --- | --- |
| LibreHardwareMonitorLib 0.9.6 | [3d331e3](https://github.com/LibreHardwareMonitor/LibreHardwareMonitor/tree/3d331e3370efb858411f19511373eff65a218701) |
| DiskInfoToolkit 1.1.2 | [25319ea](https://github.com/Blacktempel/DiskInfoToolkit/tree/25319eae5781e75bcf141e844ceab2afe94d40ea) |
| RAMSPDToolkit-NDD 1.4.2 | [3b47b96](https://github.com/Blacktempel/RAMSPDToolkit/tree/3b47b960e0830fef344624ad5e389675d5f0a1ce) |
| BlackSharp.Core 1.0.7 | [c70b735](https://github.com/Blacktempel/BlackSharp/tree/c70b735c6cec123ee8a046ac4a0bc6c606f52cf0) |
