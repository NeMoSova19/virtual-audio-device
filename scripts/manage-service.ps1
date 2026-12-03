#Requires -RunAsAdministrator

param(
    [Parameter(Mandatory = $true)]
    [ValidateSet("Install", "Start", "Stop", "Status", "Uninstall")]
    [string]$Action,
    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Release"
)

$ErrorActionPreference = "Stop"
$serviceName = "VirtualAudioService"
$displayName = "Virtual Audio Device Service"
$repositoryRoot = Split-Path -Parent $PSScriptRoot
$sourceExecutable = Join-Path $repositoryRoot "out\$Configuration\x64\VirtualAudioService.exe"
$installDirectory = Join-Path $env:ProgramFiles "Virtual Audio Device\Service"
$installedExecutable = Join-Path $installDirectory "VirtualAudioService.exe"

function Get-VadService {
    Get-Service -Name $serviceName -ErrorAction SilentlyContinue
}

function Assert-VadServiceRegistration {
    $registeredService = Get-CimInstance -ClassName Win32_Service -Filter "Name='$serviceName'"
    $expectedPath = '"' + $installedExecutable + '"'

    if ($registeredService.PathName -ne $expectedPath) {
        throw "Unexpected BinaryPathName: $($registeredService.PathName)"
    }
    if ($registeredService.StartName -ne "LocalSystem") {
        throw "Unexpected service account: $($registeredService.StartName)"
    }
    if ($registeredService.StartMode -ne "Manual") {
        throw "Unexpected service start mode: $($registeredService.StartMode)"
    }
}

function Assert-VadInstallPath {
    foreach ($path in @((Split-Path -Parent $installDirectory), $installDirectory, $installedExecutable)) {
        $item = Get-Item -LiteralPath $path -Force -ErrorAction SilentlyContinue
        if ($item -and ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            throw "Refusing to use a redirected service install path."
        }
    }
}

function Wait-VadServiceStatus {
    param(
        [Parameter(Mandatory = $true)]
        [System.ServiceProcess.ServiceControllerStatus]$Status
    )

    $service = Get-Service -Name $serviceName
    $service.WaitForStatus($Status, [TimeSpan]::FromSeconds(15))
    $service.Refresh()
    return $service
}

switch ($Action) {
    "Install" {
        Assert-VadInstallPath
        if (-not (Test-Path -LiteralPath $sourceExecutable -PathType Leaf)) {
            throw "Build the service first. File not found: $sourceExecutable"
        }

        $existingService = Get-CimInstance -ClassName Win32_Service -Filter "Name='$serviceName'" -ErrorAction SilentlyContinue
        if ($existingService) {
            Assert-VadServiceRegistration

            $service = Get-VadService
            if ($service.Status -ne [System.ServiceProcess.ServiceControllerStatus]::Stopped) {
                Stop-Service -Name $serviceName
                Wait-VadServiceStatus -Status Stopped | Out-Null
            }
        }

        New-Item -ItemType Directory -Path $installDirectory -Force | Out-Null
        # Replace the directory entry instead of overwriting an existing file
        # that could have another hard link.
        $stagedExecutable = Join-Path $installDirectory ([IO.Path]::GetRandomFileName())
        try {
            [IO.File]::Copy($sourceExecutable, $stagedExecutable, $false)
            if ([IO.File]::Exists($installedExecutable)) {
                [IO.File]::Replace($stagedExecutable, $installedExecutable, $null)
            } else {
                [IO.File]::Move($stagedExecutable, $installedExecutable)
            }
        } finally {
            [IO.File]::Delete($stagedExecutable)
        }

        if (-not $existingService) {
            New-Service `
                -Name $serviceName `
                -BinaryPathName ('"' + $installedExecutable + '"') `
                -DisplayName $displayName `
                -Description "Local privileged lifecycle service for Virtual Headphones." `
                -StartupType Manual | Out-Null
        }

        Assert-VadServiceRegistration
        Start-Service -Name $serviceName
        $service = Wait-VadServiceStatus -Status Running
        Write-Host "Installed and started $($service.Name): $($service.Status)"
        Write-Host "No driver, certificate, BitLocker, BCD or PnP settings were changed."
    }

    "Start" {
        Assert-VadInstallPath
        Assert-VadServiceRegistration
        Start-Service -Name $serviceName
        $service = Wait-VadServiceStatus -Status Running
        Write-Host "$($service.Name): $($service.Status)"
    }

    "Stop" {
        $service = Get-VadService
        if (-not $service) {
            throw "Service is not installed: $serviceName"
        }
        Assert-VadServiceRegistration
        if ($service.Status -ne [System.ServiceProcess.ServiceControllerStatus]::Stopped) {
            Stop-Service -Name $serviceName
            $service = Wait-VadServiceStatus -Status Stopped
        }
        Write-Host "$($service.Name): $($service.Status)"
    }

    "Status" {
        $service = Get-VadService
        if (-not $service) {
            Write-Host "${serviceName}: not installed"
            exit 2
        }

        $serviceDetails = Get-CimInstance -ClassName Win32_Service -Filter "Name='$serviceName'"
        [pscustomobject]@{
            Name = $service.Name
            Status = $service.Status
            StartType = $service.StartType
            StartName = $serviceDetails.StartName
            BinaryPathName = $serviceDetails.PathName
        } | Format-List
    }

    "Uninstall" {
        Assert-VadInstallPath
        $service = Get-VadService
        if ($service) {
            Assert-VadServiceRegistration
        }
        if ($service -and $service.Status -ne [System.ServiceProcess.ServiceControllerStatus]::Stopped) {
            Stop-Service -Name $serviceName
            Wait-VadServiceStatus -Status Stopped | Out-Null
        }

        if ($service) {
            & sc.exe delete $serviceName | Out-Host
            if ($LASTEXITCODE -ne 0) {
                throw "sc.exe delete failed with exit code $LASTEXITCODE."
            }
        }

        if (Test-Path -LiteralPath $installedExecutable -PathType Leaf) {
            Remove-Item -LiteralPath $installedExecutable
        }
        if ((Test-Path -LiteralPath $installDirectory -PathType Container) -and
            -not (Get-ChildItem -LiteralPath $installDirectory -Force)) {
            Remove-Item -LiteralPath $installDirectory
        }

        Write-Host "Removed $serviceName registration and its installed executable."
        Write-Host "Driver, certificates, BitLocker, BCD and PnP settings were not changed."
    }
}
