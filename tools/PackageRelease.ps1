param([string]$BuildDirectory="build/PerformanceRelease",[string]$Destination="",[string]$QtDirectory="",[switch]$PublicDistribution)
$ErrorActionPreference="Stop"
$root=Split-Path $PSScriptRoot -Parent
# Qt Charts 许可尚未由项目所有者确定；内部包不等于获准公开商业发行。
if($PublicDistribution){throw "Public release blocked: resolve Qt Charts licensing and distribution obligations first."}
$versionSource=Get-Content -LiteralPath (Join-Path $root 'core/AppVersion.h') -Raw
if($versionSource -notmatch 'char Application\[\] = "([^"]+)"'){throw "Missing shared application version."}
$version=$Matches[1]
if(-not $Destination){$Destination="build/Packages/FrameLab-$version"}
$build=[IO.Path]::GetFullPath((Join-Path $root $BuildDirectory))
if(-not $QtDirectory){
    $cache=Get-Content -LiteralPath (Join-Path $build 'CMakeCache.txt')
    $entry=$cache | Where-Object {$_ -match '^Qt6_DIR:PATH='} | Select-Object -First 1
    if(-not $entry){throw "Qt path not configured in build cache."}
    $QtDirectory=[IO.Path]::GetFullPath((Join-Path ($entry -replace '^Qt6_DIR:PATH=','') '../../..'))
}
$output=[IO.Path]::GetFullPath((Join-Path $root $Destination))
# 发布是新建目录，不覆盖旧包；失败保留上一版，避免更新中途损坏用户程序。
if(Test-Path -LiteralPath $output){throw "Destination exists; choose a new versioned staging directory."}
if(-not $output.StartsWith([IO.Path]::GetFullPath((Join-Path $root 'build/Packages'))+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase)){throw "Package must stay inside build/Packages."}
New-Item -ItemType Directory -Path $output | Out-Null
@{version=$version;distribution='internal-preview';qt='6.10.1'} | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $output 'release.json') -Encoding utf8
Copy-Item -LiteralPath (Join-Path $build 'QtRealtimePerformanceMonitor.exe') -Destination $output
Copy-Item -LiteralPath (Join-Path $build 'FrameLabCaptureHost.exe') -Destination $output
Copy-Item -LiteralPath (Join-Path $build 'FrameLabPermissionHost.exe') -Destination $output
Copy-Item -LiteralPath (Join-Path $root 'tools/PermissionHost/README.zh-CN.md') -Destination (Join-Path $output '首次授权说明.md')
New-Item -ItemType Directory -Path (Join-Path $output 'game-rules') | Out-Null
Copy-Item -LiteralPath (Join-Path $root 'resources/game-config-rules.json') -Destination (Join-Path $output 'game-rules/builtin-reference.json')
Copy-Item -LiteralPath (Join-Path $root 'docs/GameConfigurationRules.zh-CN.md') -Destination (Join-Path $output 'game-rules/规则库说明.md')
& (Join-Path $QtDirectory 'bin/windeployqt.exe') --release --no-translations --skip-plugin-types platforminputcontexts,qmltooling --qmldir (Join-Path $root 'ui/qml') (Join-Path $output 'QtRealtimePerformanceMonitor.exe')
if($LASTEXITCODE -ne 0){throw "Qt deployment failed; previous release unchanged."}
foreach($name in @('capture','hardware','nvapp')){Copy-Item -LiteralPath (Join-Path $build $name) -Destination $output -Recurse}
# 不复制测试程序、截图、MySQL 插件/凭据或项目数据库。
$mysqlPlugin=Join-Path $output 'sqldrivers/qsqlmysql.dll'
if(Test-Path -LiteralPath $mysqlPlugin){Remove-Item -LiteralPath $mysqlPlugin}
Copy-Item -LiteralPath (Join-Path $root 'docs/RELEASE_NOTICES.md') -Destination $output
New-Item -ItemType Directory -Path (Join-Path $output 'licenses') | Out-Null
Copy-Item -LiteralPath (Join-Path $root 'tools/PresentMon/LICENSE.txt') -Destination (Join-Path $output 'licenses/PresentMon.txt')
Copy-Item -LiteralPath (Join-Path $root 'tools/PresentMon/THIRD_PARTY_NOTICES.txt') -Destination (Join-Path $output 'licenses/PresentMon-third-party.txt')
Copy-Item -LiteralPath (Join-Path $root 'tools/HardwareSensorBridge/THIRD_PARTY_NOTICES.md') -Destination (Join-Path $output 'licenses/HardwareSensorBridge.md')
Copy-Item -LiteralPath (Join-Path $QtDirectory 'sbom') -Destination (Join-Path $output 'licenses') -Recurse
# 清单供离线完整性校验，不从服务器拉取和执行不受信任更新。
$manifest=Get-ChildItem -LiteralPath $output -Recurse -File | Sort-Object FullName | ForEach-Object {
    [PSCustomObject]@{path=$_.FullName.Substring($output.Length+1);sha256=(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash}
}
$manifest | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $output 'manifest.json') -Encoding utf8
Write-Output "Package created: $output"
