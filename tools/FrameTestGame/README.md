# 帧时间测试小游戏

构建目标 `FrameTestGame`，运行构建目录中的 `FrameTestGame.exe`。
方向键移动蓝色方块追逐黄色目标，接触加分。
按 1/2 切换约 30/60 FPS 刷新目标，S 切换每两秒暂停 120ms，Esc 退出。

终端参数：`--fps 30` 或 `--fps 60`，可选 `--stutter`、`--seconds 10`。
可选 `--screenshot 完整PNG路径` 保存一秒后的本窗口图像。
退出时输出 OpenGL 有效性、绘制次数和卡顿注入次数。这些只是游戏内部诊断，不是 PresentMon 实测帧数。

真实集成探针（在项目根目录的 PowerShell 中）：

```powershell
$build = "$PWD/build/Desktop_Qt_6_10_1_MSVC2022_64bit-Debug"
& "$build/PresentMonLiveProbe.exe" "$PWD/tools/PresentMon/PresentMon-2.5.1-x64.exe" "$build/FrameTestGame.exe" 60
```

把 60 换为 30，或在末尾加 `stutter`，即可测试另外两种模式。
探针自动运行约十秒并输出有效帧数量、帧时间中位数和最大值；失败返回非零退出码。
需要允许 ETW 采集的权限；不自动请求管理员权限，也不修改用户组。
2026-09-18 经用户授权以管理员权限实测，本机 OpenGL 呈现可以被 PresentMon 捕获。
游戏退出后探针主动停止本次采集，不单独依赖 `--terminate_on_proc_exit`。
批量验证使用 `tests/RunElevatedLiveProbe.ps1`（需在用户授权的管理员 PowerShell 7 下运行），
运行三种模式并保存测试前后的 ETW 会话清单和退出码。使用 `-RunName` 指定不同的结果目录，避免覆盖旧证据。
