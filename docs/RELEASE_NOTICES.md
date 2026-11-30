# 第三方组件

- [Qt 6.10.1](https://doc.qt.io/qt-6.10/licensing.html) 提供 Widgets、QML、Quick、SQL、Network 与 Charts。Qt Charts 适用商业许可或 GPLv3。仓库保留本地打包工具，公开二进制分发开关仍受许可条件约束。
- [Intel PresentMon](https://github.com/GameTechDev/PresentMon) 提供 ETW 采集。本仓库提供对 v2.5.1 的补丁及构建说明。适用的 [MIT 许可](../tools/PresentMon/LICENSE.txt) 与 [第三方声明](../tools/PresentMon/THIRD_PARTY_NOTICES.txt) 随源码提供。
- 硬件读取由自包含桥接进程完成，使用 LibreHardwareMonitorLib 和 .NET 依赖。参见[硬件桥第三方说明](../tools/HardwareSensorBridge/THIRD_PARTY_NOTICES.md)。
- NVIDIA App 缓存桥的解码依赖见[缓存桥说明](../tools/NvidiaSettingsBridge/README.md)。NVIDIA App 本体、RTSS 本体及 Qt 二进制均由各自来源提供。
