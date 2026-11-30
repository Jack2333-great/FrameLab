param([Parameter(Mandatory=$true)][string]$Directory)
$ErrorActionPreference="Stop"
$root=[IO.Path]::GetFullPath($Directory)
$manifest=Get-Content -LiteralPath (Join-Path $root 'manifest.json') -Raw | ConvertFrom-Json
$listed=@{}
foreach($entry in $manifest){
    $path=[IO.Path]::GetFullPath((Join-Path $root $entry.path))
    if(-not $path.StartsWith($root+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase)){throw "Unsafe manifest path."}
    if($listed.ContainsKey($path)){throw "Duplicate manifest entry."}
    $listed[$path]=$true
    if(-not (Test-Path -LiteralPath $path) -or (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -ne $entry.sha256){throw "Package verification failed; keep previous version: $($entry.path)"}
}
# 哈希正确但目录被额外植入 DLL 仍不可接受；校验必须覆盖整个包。
foreach($file in Get-ChildItem -LiteralPath $root -Recurse -File){
    if($file.FullName -ne (Join-Path $root 'manifest.json') -and -not $listed.ContainsKey($file.FullName)){throw "Unlisted package file: $($file.Name)"}
}
foreach($file in @('QtRealtimePerformanceMonitor.exe','FrameLabCaptureHost.exe','FrameLabPermissionHost.exe','platforms/qwindows.dll','sqldrivers/qsqlite.dll','capture/PresentMon-2.5.1-x64.exe','hardware/HardwareSensorBridge.exe','nvapp/FrameLabNvidiaSettingsBridge/FrameLabNvidiaSettingsBridge.exe','game-rules/builtin-reference.json','game-rules/规则库说明.md')){
    if(-not(Test-Path -LiteralPath (Join-Path $root $file))){throw "Required dependency missing: $file"}
}
if(Get-ChildItem -LiteralPath $root -Recurse -File | Where-Object {$_.Name -match '\.sqlite$|mysql-connection|\.dat$|Test\.exe$'}){throw "Unexpected data or test executable in package."}
if (Get-ChildItem -LiteralPath $root -Recurse -File | Where-Object {
    $_.Name -match '^(Qt6(Charts|VirtualKeyboard|Quick3D.*)|icuuc|d3dcompiler_47|dxil|dxcompiler)\.dll$|^vc_redist.*\.exe$|^community-service\.json$'
}) { throw 'Unexpected optional module, system binary or service configuration in package.' }
foreach ($required in @('qt.conf', 'RELEASE_NOTICES.md', 'licenses/qt/QtSources-6.10.1.md',
    'licenses/qt/qtbase/LICENSES/LGPL-3.0-only.txt', 'licenses/qt/qtbase/LICENSES/GPL-3.0-only.txt')) {
    if (!(Test-Path -LiteralPath (Join-Path $root $required) -PathType Leaf)) { throw "Missing $required." }
}
Write-Output "PASS package hashes, runtime dependencies and no user database/credentials."
