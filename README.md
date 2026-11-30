# Frame Lab

Frame Lab 是一个 Windows x64 游戏性能监测与评测工具，使用 C++17、Qt 6 和 QML 开发。它能在游戏运行时显示性能数据，通过快捷键录制测试，随后在本机查看报告。

## 下载

从 [GitHub Releases](https://github.com/Jack2333-great/FrameLab/releases/tag/v0.5.1-preview-public.2)下载 Windows x64 Setup。首次安装按 Windows 提示授权。缺少 Visual C++ 运行库或 RTSS 时，安装程序从各自分发源下载并校验原版安装器。

## 功能

- 实时监测 FPS、硬件传感器和可用的延迟数据。
- 通过 PresentMon 采集帧事件。在采集器观测到对应事件时，分别显示应用原始 FPS 和包含生成帧的显示 FPS。
- 保存环境与画质快照、本地测试历史、备注和分组。支持异常长帧定位、选区分析、多次测试曲线叠加及图片导出。
- 通过 RTSS 提供游戏内悬浮窗，以及按游戏设置的帧率上限。
- 本版本的报告保存在本机。无需账号或服务器，不包含排行榜和成绩上传。

## NVIDIA App 和 RTSS

| 组件 | 在 Frame Lab 中的用途 | 使用条件 |
| --- | --- | --- |
| [NVIDIA App][nvidia] | 可选的逐项画质设置来源。Frame Lab 只读匹配游戏的本地缓存，识别失败时尝试用内置规则读取配置文件。 | 需要安装 NVIDIA App 且本机有对应游戏的有效缓存。缓存可能滞后于游戏内设置。该功能使用缓存格式适配，无需调用 NVIDIA App 的在线服务。 |
| [RivaTuner Statistics Server（RTSS）][rtss] | 显示游戏内悬浮窗，支持全屏场景。帧率上限通过 RTSS 的游戏配置生效。 | 使用这两项功能需要独立安装并运行 RTSS。游戏和驱动兼容性会影响显示效果。 |

NVIDIA App 和 RTSS 分别由各自的厂商或作者提供。Frame Lab 的实时采集和本地报告可独立使用。部分游戏、驱动和硬件只提供一部分指标。

## 从源码构建

1. 准备 Windows x64、支持 C++17 的 Visual Studio x64 C++ 工具链、CMake、Ninja、Qt 6.10.1 MSVC 64 位（含 Qt GUI 私有头文件）、.NET 10 SDK 及 Python 3.12 x64。使用 PowerShell 7，从 VS x64 Developer PowerShell 进入仓库。
2. 运行以下命令准备 NVIDIA App 缓存桥的冻结构建环境。构建后的桥自带 Python 运行时。

       pwsh -File tools/NvidiaSettingsBridge/PrepareBuild.ps1

3. 按 [PresentMon 构建说明](tools/PresentMon/README.md) 在本机编译带 Frame Lab Reflex 扩展的采集器。将下方 Qt 与 PresentMon 示例路径替换为本机路径。

       cmake -S . -B build/Release -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=C:/Qt/6.10.1/msvc2022_64" "-DFRAME_LAB_PRESENTMON_EXECUTABLE=C:/path/to/PresentMon-2.5.1-x64.exe"
       cmake --build build/Release --parallel
       ctest --test-dir build/Release --output-on-failure

4. 在构建目录运行 QtRealtimePerformanceMonitor.exe。使用游戏内悬浮窗或限帧时，按上方链接单独安装 RTSS。配置规则和本地报告都可离线使用。

更多实现说明可见[游戏配置规则](docs/GameConfigurationRules.zh-CN.md)和[测试环境快照](docs/BenchmarkEnvironmentSnapshot.zh-CN.md)。

## 分发

Windows 安装包使用 LGPL v3 许可的 Qt 动态库。对应源码、许可证、可替换 Qt 运行库的操作及其它组件说明见[第三方组件说明](docs/RELEASE_NOTICES.md)。 [Qt 6.10 许可文档][qt]

[nvidia]: https://www.nvidia.com/en-us/software/nvidia-app/
[rtss]: https://www.guru3d.com/download/rtss-rivatuner-statistics-server-download/
[qt]: https://doc.qt.io/qt-6.10/licensing.html
