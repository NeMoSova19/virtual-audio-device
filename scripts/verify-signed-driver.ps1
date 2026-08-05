param(
    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Release",
    [string]$PackageDirectory
)

$ErrorActionPreference = "Stop"
$repositoryRoot = Split-Path -Parent $PSScriptRoot
if (-not $PackageDirectory) {
    $PackageDirectory = Join-Path $repositoryRoot "x64\$Configuration\package"
}

$resolvedPackage = (Resolve-Path -LiteralPath $PackageDirectory).Path
$infPath = Join-Path $resolvedPackage "VirtualAudioDriver.inf"
$sysPath = Join-Path $resolvedPackage "VirtualAudioDriver.sys"
$catPath = Join-Path $resolvedPackage "virtualaudiodriver.cat"

foreach ($artifactPath in @($infPath, $sysPath, $catPath)) {
    if (-not (Test-Path -LiteralPath $artifactPath -PathType Leaf)) {
        throw "Required driver artifact was not found: $artifactPath"
    }
}

$infText = Get-Content -LiteralPath $infPath -Raw
if ($infText -notmatch [regex]::Escape("ROOT\VirtualAudioDevice")) {
    throw "The INF does not contain the expected hardware ID ROOT\VirtualAudioDevice."
}
if ($infText -notmatch [regex]::Escape('VAD.DeviceDesc="Virtual Headphones"')) {
    throw "The INF does not contain the expected Virtual Headphones device description."
}

$windowsKitsBin = Join-Path ${env:ProgramFiles(x86)} "Windows Kits\10\bin"
$signTool = Get-ChildItem -LiteralPath $windowsKitsBin -Directory |
    Where-Object { $_.Name -match '^\d+\.\d+\.\d+\.\d+$' } |
    Sort-Object { [version]$_.Name } -Descending |
    ForEach-Object { Join-Path $_.FullName "x64\signtool.exe" } |
    Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } |
    Select-Object -First 1

if (-not $signTool) {
    throw "The x64 WDK signtool.exe was not found under $windowsKitsBin."
}

Write-Host "Checking the catalog against the Windows kernel-mode signing policy..."
& $signTool verify /kp /v $catPath
if ($LASTEXITCODE -ne 0) {
    throw "The catalog is not trusted by the Windows kernel-mode signing policy. A Microsoft dashboard-signed package is required. No system settings were changed."
}

foreach ($packageMember in @($infPath, $sysPath)) {
    Write-Host "Checking catalog membership: $([IO.Path]::GetFileName($packageMember))"
    & $signTool verify /kp /v /c $catPath $packageMember
    if ($LASTEXITCODE -ne 0) {
        throw "Catalog membership verification failed: $packageMember"
    }
}

Write-Host "Trusted driver package verified: $resolvedPackage"
Write-Host "Hardware ID: ROOT\VirtualAudioDevice"
Write-Host "BitLocker, Secure Boot, BCD and certificate stores were not changed."
