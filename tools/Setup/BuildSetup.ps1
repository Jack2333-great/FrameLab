param(
    [Parameter(Mandatory)][string]$PackageDirectory,
    [Parameter(Mandatory)][string]$Compiler,
    [Parameter(Mandatory)][string]$VisualCppRedist,
    [Parameter(Mandatory)][uri]$VisualCppRedistUrl,
    [string]$OutputDirectory = 'build/Setup'
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../..')).ProviderPath
$package = (Resolve-Path -LiteralPath $PackageDirectory).ProviderPath
$compilerExe = (Resolve-Path -LiteralPath $Compiler).ProviderPath
$vcRedistExe = (Resolve-Path -LiteralPath $VisualCppRedist).ProviderPath
$release = Get-Content -LiteralPath (Join-Path $package 'release.json') -Raw | ConvertFrom-Json
if ($release.distribution -ne 'standalone-preview' -or $release.version -notmatch '^\d+\.\d+\.\d+-preview$') {
    throw 'Only a verified Frame Lab standalone preview package can be used.'
}
& (Join-Path $root 'tools/VerifyPackage.ps1') -Directory $package

$redist = Get-Item -LiteralPath $vcRedistExe
$signature = Get-AuthenticodeSignature -LiteralPath $vcRedistExe
if ($redist.Name -ne 'vc_redist.x64.exe' -or $signature.Status -ne 'Valid' -or
    $signature.SignerCertificate.Subject -notmatch '(^|, )O=Microsoft Corporation(,|$)') {
    throw 'Use a valid Microsoft-signed Visual C++ x64 redistributable.'
}
$version = $redist.VersionInfo.FileVersionRaw
if ($version.Major -ne 14) { throw 'Use the Visual C++ v14 x64 runtime for this package.' }

if ($VisualCppRedistUrl.Scheme -ne 'https' -or $VisualCppRedistUrl.Host -ne 'download.visualstudio.microsoft.com' -or
    $VisualCppRedistUrl.UserInfo -or $VisualCppRedistUrl.Query -or $VisualCppRedistUrl.Fragment) {
    throw 'Use a version-specific Microsoft Visual Studio Download URL.'
}
$redistHash = (Get-FileHash -LiteralPath $vcRedistExe -Algorithm SHA256).Hash
if ($VisualCppRedistUrl.AbsolutePath -notmatch ('/' + $redistHash + '/VC_redist\.x64\.exe$')) {
    throw 'The Microsoft download URL must identify the exact SHA-256 of the verified package.'
}
$notice = Join-Path $PSScriptRoot 'QtNotice.txt'

$output = [IO.Path]::GetFullPath($OutputDirectory, $root)
$build = Join-Path $root 'build'
if (!$output.StartsWith($build + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Setup output must be under the project build directory.'
}
[void][IO.Directory]::CreateDirectory($output)
$payload = Join-Path $output ('FrameLab-payload-' + [guid]::NewGuid().ToString('N') + '.zip')

try {
    [IO.Compression.ZipFile]::CreateFromDirectory($package, $payload, [IO.Compression.CompressionLevel]::Optimal, $false)
    $setupScript = Join-Path $PSScriptRoot 'FrameLabSetup.iss'
    & $compilerExe "/DPayloadPath=$payload" "/DVcRedistUrl=$VisualCppRedistUrl" "/DVcRedistSha256=$redistHash" "/DNoticePath=$notice" "/DVcRedistVersion=$version" `
        "/DFrameLabVersion=$($release.version)" "/O$output" $setupScript
    if ($LASTEXITCODE -ne 0) { throw "Inno Setup compiler returned $LASTEXITCODE." }
    Get-FileHash -LiteralPath (Join-Path $output "FrameLab-$($release.version)-Setup-x64.exe") -Algorithm SHA256
} finally {
    if (Test-Path -LiteralPath $payload) { Remove-Item -LiteralPath $payload }
}
