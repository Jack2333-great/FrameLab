# PresentMon 采集组件

`PresentMon-2.5.1-x64.exe` 从 [PresentMon v2.5.1](https://github.com/GameTechDev/PresentMon/releases/tag/v2.5.1) 的 `3e06c7dcb922e411bae38503b51ab501be61c37f` 构建，应用同目录的 `FrameLabReflex-v2.5.1.patch`。

- SHA-256 `C5ECA81838BE78BBC4E3B7CB8974A21805AAF2AB4B8E85D36022D9C4C431A14A`。本地自编译二进制由 Frame Lab 发布清单校验，未使用上游 Authenticode 签名。
- 帧率采集使用独立 ETW 会话。有 Reflex `PresentStart` 时输出 `#FrameLabReflex,<进程 ID>,<帧 ID>,<会话毫秒>`。`DisplayTimeAbs` 使用同一会话时钟。`#FrameLabReflexLost` 表示本次采集发生事件丢失或原始帧缓冲溢出。
- 补充记录需要 `--track_pc_latency --process_id <PID> --output_stdout`。标准帧 CSV 保留 `MsBetweenPresents`、`TimeInMs`、`FrameType` 和 `DisplayTimeAbs` 的原有含义。

## 构建

检出上述版本，在上游仓库根目录运行 `git apply <FrameLabReflex-v2.5.1.patch 路径>`。使用上游 `vcpkg.json` 安装 `x64-windows-static` 依赖。由 VS 2022 x64 Developer Command Prompt 运行以下命令，将两处占位路径替换为本机绝对路径。已用 MSVC 14.44 和 Windows SDK 10.0.26100.0 构建。

```bat
msbuild PresentMon\PresentMon.vcxproj /p:Configuration=Release /p:Platform=x64 /p:PlatformToolset=v143 /p:VcpkgEnabled=false /p:FrameLabVcpkgRoot="<vcpkg 安装目录>\x64-windows-static" /p:ForceImportBeforeCppTargets="<Frame Lab 项目>\tools\PresentMon\BuildDependencies.props" /p:SolutionDir="%CD%/" /m
```

生成文件位于上游仓库的 `build\Release\PresentMon-2.5.1-x64.exe`。再分发许可见同目录 `LICENSE.txt` 和 `THIRD_PARTY_NOTICES.txt`。
