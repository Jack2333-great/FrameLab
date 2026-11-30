param([string]$BuildDirectory="build/PerformanceRelease",[int]$Seconds=30,[string]$Output="build/overhead.json")
$ErrorActionPreference="Stop"
$root=Split-Path $PSScriptRoot -Parent
$build=[IO.Path]::GetFullPath((Join-Path $root $BuildDirectory))
$results=@()
# 仅启动项目自己的测试游戏/应用，测量自己的 PID；不会采集其它程序或上传日志。
foreach($withApp in @($false,$true)) {
    $app=$null
    try {
        # 交互式渲染测试必须可见；隐藏窗口会停止呈现，使开销结论失真。
        if($withApp){$app=Start-Process -FilePath (Join-Path $build 'QtRealtimePerformanceMonitor.exe') -PassThru -WindowStyle Normal}
        $start=[Diagnostics.Stopwatch]::StartNew()
        $game=Start-Process -FilePath (Join-Path $build 'FrameTestGame.exe') -ArgumentList @('--fps','60','--seconds',"$Seconds") -PassThru -WindowStyle Normal -RedirectStandardOutput (Join-Path $root "build/overhead-game-$withApp.log")
        $peak=0L;$cpuStart=0.0;$cpuLast=0.0;$samples=0
        while(-not $game.HasExited) {
            if($app -and -not $app.HasExited){$app.Refresh();$peak=[Math]::Max($peak,$app.WorkingSet64);$cpuLast=$app.TotalProcessorTime.TotalSeconds;++$samples}
            Start-Sleep -Milliseconds 200
        }
        $start.Stop()
        $game.WaitForExit();$game.Refresh()
        $text=Get-Content -LiteralPath (Join-Path $root "build/overhead-game-$withApp.log") -Raw
        $paint=if($text -match 'paint_calls=(\d+)'){[int]$Matches[1]}else{0}
        if($paint -eq 0 -or ($null -ne $game.ExitCode -and $game.ExitCode -ne 0)){throw "Invalid render baseline; no performance conclusion."}
        $results+= [PSCustomObject]@{mode=if($withApp){'workspace-open'}else{'game-only'};seconds=$start.Elapsed.TotalSeconds;paintCalls=$paint;appCpuPercentOneCore=100*$cpuLast/[Math]::Max(1,$start.Elapsed.TotalSeconds);appPeakWorkingSetMiB=$peak/1MB;samples=$samples;limitation='OpenGL render-call baseline only; not ETW capture or commercial-game GPU overhead.'}
    } finally {
        if($app -and -not $app.HasExited){[void]$app.CloseMainWindow();if(-not $app.WaitForExit(10000)){throw "App did not close normally; no forced termination."}}
    }
}
$results | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $root $Output) -Encoding utf8
$results | Format-Table
