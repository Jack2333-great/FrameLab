param(
    [string]$BuildDirectory = 'build/Release',
    [string]$Destination = '',
    [string]$QtDirectory = '',
    [string]$QtSourceDirectory = ''
)

$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$versionSource = Get-Content -LiteralPath (Join-Path $root 'core/AppVersion.h') -Raw
if ($versionSource -notmatch 'char Application\[\] = "([^"]+)"') { throw 'Missing shared application version.' }
$version = $Matches[1]
if (!$Destination) { $Destination = "build/Packages/FrameLab-$version" }

$build = [IO.Path]::GetFullPath($BuildDirectory, $root)
if (!$QtDirectory) {
    $entry = Get-Content -LiteralPath (Join-Path $build 'CMakeCache.txt') |
        Where-Object { $_ -match '^Qt6_DIR:PATH=' } | Select-Object -First 1
    if (!$entry) { throw 'Qt path not configured in build cache.' }
    $QtDirectory = [IO.Path]::GetFullPath((Join-Path ($entry -replace '^Qt6_DIR:PATH=', '') '../../..'))
}
$QtDirectory = (Resolve-Path -LiteralPath $QtDirectory).ProviderPath
if (!$QtSourceDirectory) { $QtSourceDirectory = Join-Path (Split-Path $QtDirectory -Parent) 'Src' }

$output = [IO.Path]::GetFullPath($Destination, $root)
$packageRoot = [IO.Path]::GetFullPath('build/Packages', $root) + [IO.Path]::DirectorySeparatorChar
if (!$output.StartsWith($packageRoot, [StringComparison]::OrdinalIgnoreCase) -or (Test-Path -LiteralPath $output)) {
    throw 'Choose a new directory under build/Packages.'
}
[void][IO.Directory]::CreateDirectory($output)
@{version=$version;distribution='standalone-preview';qt='6.10.1'} |
    ConvertTo-Json | Set-Content -LiteralPath (Join-Path $output 'release.json') -Encoding utf8
foreach ($exe in @('QtRealtimePerformanceMonitor.exe', 'FrameLabCaptureHost.exe', 'FrameLabPermissionHost.exe')) {
    Copy-Item -LiteralPath (Join-Path $build $exe) -Destination $output
}

# 仅部署应用用到的 Qt 运行库。Windows ICU、D3D 编译器和 VC++ 运行库均由系统或厂商提供。
$deploy = Join-Path $QtDirectory 'bin/windeployqt.exe'
$flags = @('--release', '--no-translations', '--no-patchqt', '--no-compiler-runtime',
    '--no-system-d3d-compiler', '--no-system-dxc-compiler', '--no-opengl-sw',
    '--qmldir', (Join-Path $root 'ui/qml'), '--dry-run', '--list', 'mapping',
    (Join-Path $build 'QtRealtimePerformanceMonitor.exe'))
$plan = & $deploy @flags
if ($LASTEXITCODE -ne 0) { throw 'Qt deployment scan failed.' }
$qtPrefix = $QtDirectory + [IO.Path]::DirectorySeparatorChar
foreach ($entry in $plan) {
    if ($entry -notmatch '^"([^"]+)" "([^"]+)"$') { throw "Unexpected Qt deployment entry: $entry" }
    $sourceFile = $Matches[1]
    $relative = $Matches[2].Replace('\', '/')
    if ($relative -match '^(platforminputcontexts|qmltooling)/|^(Qt6Quick3DUtils|Qt6VirtualKeyboard|icuuc)\.dll$' -or
        $relative -match '^sqldrivers/(?!qsqlite\.dll$)' -or $relative -eq 'tls/qopensslbackend.dll') {
        continue
    }
    $target = [IO.Path]::GetFullPath($relative, $output)
    if (!$sourceFile.StartsWith($qtPrefix, [StringComparison]::OrdinalIgnoreCase) -or
        !$target.StartsWith($output + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) {
        throw "Unexpected runtime source or destination: $relative"
    }
    [void][IO.Directory]::CreateDirectory((Split-Path $target -Parent))
    Copy-Item -LiteralPath $sourceFile -Destination $target
}

# qt.conf 指向随包提供的动态库、平台插件和 QML 目录，保留 Qt DLL 的原始文件。
@('[Paths]', 'Prefix=.', 'Plugins=.', 'QmlImports=qml') |
    Set-Content -LiteralPath (Join-Path $output 'qt.conf') -Encoding ascii
foreach ($name in @('capture', 'hardware', 'nvapp')) {
    $from = Join-Path $build $name
    foreach ($file in Get-ChildItem -LiteralPath $from -Recurse -File) {
        if ($file.Extension -eq '.pdb') { continue }
        $relative = [IO.Path]::GetRelativePath($from, $file.FullName)
        $target = Join-Path $output "$name/$relative"
        [void][IO.Directory]::CreateDirectory((Split-Path $target -Parent))
        Copy-Item -LiteralPath $file.FullName -Destination $target
    }
}

Copy-Item -LiteralPath (Join-Path $root 'tools/PermissionHost/README.zh-CN.md') -Destination (Join-Path $output '首次授权说明.md')
$rules = Join-Path $output 'game-rules'
[void][IO.Directory]::CreateDirectory($rules)
Copy-Item -LiteralPath (Join-Path $root 'resources/game-config-rules.json') -Destination (Join-Path $rules 'builtin-reference.json')
Copy-Item -LiteralPath (Join-Path $root 'docs/GameConfigurationRules.zh-CN.md') -Destination (Join-Path $rules '规则库说明.md')
Copy-Item -LiteralPath (Join-Path $root 'docs/RELEASE_NOTICES.md') -Destination $output
$licenses = Join-Path $output 'licenses'
[void][IO.Directory]::CreateDirectory($licenses)
Copy-Item -LiteralPath (Join-Path $root 'docs/vendor-notices') -Destination $licenses -Recurse
Copy-Item -LiteralPath (Join-Path $root 'tools/PresentMon/LICENSE.txt') -Destination (Join-Path $licenses 'PresentMon.txt')
Copy-Item -LiteralPath (Join-Path $root 'tools/PresentMon/THIRD_PARTY_NOTICES.txt') -Destination (Join-Path $licenses 'PresentMon-third-party.txt')
foreach ($module in @('qtbase', 'qtdeclarative', 'qtsvg')) {
    $target = Join-Path $licenses "qt/$module"
    [void][IO.Directory]::CreateDirectory($target)
    Copy-Item -LiteralPath (Join-Path $QtSourceDirectory "$module/LICENSES") -Destination $target -Recurse
    foreach ($ext in @('spdx', 'source.spdx')) {
        Copy-Item -LiteralPath (Join-Path $QtDirectory "sbom/$module-6.10.1.$ext") -Destination $target
    }
}
Copy-Item -LiteralPath (Join-Path $root 'docs/QtSources-6.10.1.md') -Destination (Join-Path $licenses 'qt')
Copy-Item -LiteralPath (Join-Path $root 'docs/QtSources-6.10.1.md') -Destination $output

$manifest = Get-ChildItem -LiteralPath $output -Recurse -File | Sort-Object FullName | ForEach-Object {
    [PSCustomObject]@{path=$_.FullName.Substring($output.Length+1);sha256=(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash}
}
$manifest | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $output 'manifest.json') -Encoding utf8
& (Join-Path $root 'tools/VerifyPackage.ps1') -Directory $output
"Package created: $output"
