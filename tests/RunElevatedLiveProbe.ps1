# 只运行本项目小游戏的真实采集验证；不修改权限或用户组。
param([string]$RunName = 'live-probe-results')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$build = Join-Path $root 'build/Desktop_Qt_6_10_1_MSVC2022_64bit-Debug'
$output = Join-Path $build $RunName
New-Item -ItemType Directory -Force $output | Out-Null
Set-Location $root
& logman.exe query -ets 2>&1 | Out-File (Join-Path $output 'sessions-before.txt')
foreach ($mode in @('30', '60', 'stutter')) {
    $arguments = @((Join-Path $root 'tools/PresentMon/PresentMon-2.5.1-x64.exe'),
                   (Join-Path $build 'FrameTestGame.exe'))
    if ($mode -eq 'stutter') { $arguments += @('60', 'stutter') }
    else { $arguments += $mode }
    # 子进程 stderr 也是诊断日志，不让 PowerShell 将其当作脚本异常。
    $ErrorActionPreference = 'Continue'
    & (Join-Path $build 'PresentMonLiveProbe.exe') @arguments 2>&1 |
        Out-File (Join-Path $output "$mode.txt") -Encoding utf8
    $code = $LASTEXITCODE
    "exit_code=$code" | Add-Content (Join-Path $output "$mode.txt")
    $ErrorActionPreference = 'Stop'
}
& logman.exe query -ets 2>&1 | Out-File (Join-Path $output 'sessions-after.txt')
'completed' | Out-File (Join-Path $output 'completed.txt')
