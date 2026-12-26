<#
.SYNOPSIS
    Checks for ApexSenseBridge updates from GitHub Releases and downloads/installs the latest setup.
.DESCRIPTION
    Autonomous CLI updater for ApexSenseBridge (Standalone users without Playnite).
.PARAMETER CheckOnly
    Only checks if an update is available without downloading or installing.
.PARAMETER Silent
    Downloads and installs the update silently in the background.
.PARAMETER Force
    Installs even if already on the latest version.
#>

param(
    [switch]$CheckOnly,
    [switch]$Silent,
    [switch]$Force
)

$ErrorActionPreference = "Stop"

function ConvertTo-VersionField($Value) {
    if ($null -eq $Value) { return "" }
    return ([string]$Value).Trim([char[]](0, 9, 10, 11, 12, 13, 32, 133, 160))
}

function Test-SetupProductName($ProductName) {
    return (ConvertTo-VersionField $ProductName) -eq "ApexSenseBridge"
}

$projectTestCertificateSha256 = "1A08B215F38AB47D6363F2F17B44FC671B1E63DC06D15A5D5770E6C30F64A594"

function Test-ProjectTestSignature($Signature) {
    if ($null -eq $Signature -or $null -eq $Signature.SignerCertificate) { return $false }
    if ($Signature.Status -ne [System.Management.Automation.SignatureStatus]::Valid) {
        $untrustedRoot = [System.ComponentModel.Win32Exception]::new(-2146762487).Message
        if ($Signature.Status -ne [System.Management.Automation.SignatureStatus]::UnknownError -or
            $Signature.StatusMessage -cne $untrustedRoot) {
            return $false
        }
    }
    $sha = [System.Security.Cryptography.SHA256]::Create()
    try {
        $hash = [BitConverter]::ToString($sha.ComputeHash($Signature.SignerCertificate.RawData)).Replace("-", "")
    } finally {
        $sha.Dispose()
    }
    return $hash -ceq $projectTestCertificateSha256
}

$repo = "ReynArts/ApexSenseBridge"
$apiUrl = "https://api.github.com/repos/$repo/releases/latest"

Write-Host "=== ApexSenseBridge Updater ===" -ForegroundColor Cyan

# 1. Detect currently installed version
$installedVersion = "0.0.0"
$regPath = "HKLM:\SOFTWARE\ApexSenseBridge"
if (Test-Path $regPath) {
    $v = (Get-ItemProperty -Path $regPath -Name "Version" -ErrorAction SilentlyContinue).Version
    if ($v) { $installedVersion = $v }
}

if ($installedVersion -eq "0.0.0") {
    $localExe = Join-Path $PSScriptRoot "..\build-win\Release\ApexSenseBridge.exe"
    if (Test-Path $localExe) {
        $info = ConvertTo-VersionField (Get-Item $localExe).VersionInfo.ProductVersion
        if ($info) { $installedVersion = $info }
    }
}

if ($installedVersion -eq "0.0.0") {
    $installedVersion = "1.2.0"
}

Write-Host "Installed Version : v$installedVersion"

# 2. Fetch latest release from GitHub API
Write-Host "Checking GitHub Releases for updates..."
$headers = @{ "User-Agent" = "ApexSenseBridge-Updater/1.0" }

try {
    $release = Invoke-RestMethod -Uri $apiUrl -Headers $headers -Method Get
} catch {
    Write-Error "Failed to query GitHub API: $_"
    exit 1
}

$latestTag = $release.tag_name.TrimStart('v', 'V')
$releaseUrl = $release.html_url
$releaseBody = $release.body

Write-Host "Latest Version    : v$latestTag" -ForegroundColor Green

# 3. Version comparison
function Compare-SemVer([string]$v1, [string]$v2) {
    try {
        $a = [System.Version]::Parse($v1)
        $b = [System.Version]::Parse($v2)
        return $a.CompareTo($b)
    } catch {
        return [string]::Compare($v1, $v2)
    }
}

$isNewer = (Compare-SemVer $latestTag $installedVersion) -gt 0

if (-not $isNewer -and -not $Force) {
    Write-Host ""
    Write-Host "[OK] ApexSenseBridge is already up to date (v$installedVersion)." -ForegroundColor Green
    exit 0
}

Write-Host ""
Write-Host "A new version of ApexSenseBridge is available: v$latestTag" -ForegroundColor Yellow

if ($CheckOnly) {
    Write-Host "Release URL: $releaseUrl"
    exit 0
}

# 4. Find installer asset in the release
$installerAsset = $release.assets | Where-Object {
    $_.name -eq "ApexSenseBridge-Setup.exe" -and
    $_.browser_download_url -match '^https://github\.com/ReynArts/ApexSenseBridge/releases/download/'
} | Select-Object -First 1

if (-not $installerAsset) {
    Write-Warning "No installer .exe found in the latest release assets."
    Write-Host "Opening release page in default browser..."
    Start-Process $releaseUrl
    exit 0
}

$downloadUrl = $installerAsset.browser_download_url
$tempInstaller = Join-Path $env:TEMP `
    ("ApexSenseBridge-Setup-{0}-{1}.exe" -f $latestTag, [Guid]::NewGuid().ToString("N"))

Write-Host "Downloading $downloadUrl..." -ForegroundColor Cyan
Invoke-WebRequest -Uri $downloadUrl -OutFile $tempInstaller -Headers $headers -UseBasicParsing
Write-Host "Download complete: $tempInstaller" -ForegroundColor Green

$signature = Get-AuthenticodeSignature -LiteralPath $tempInstaller
if ($signature.Status -ne [System.Management.Automation.SignatureStatus]::Valid -and
    -not (Test-ProjectTestSignature $signature)) {
    Remove-Item -LiteralPath $tempInstaller -Force -ErrorAction SilentlyContinue
    throw "Downloaded setup has no valid trusted Authenticode signature ($($signature.Status))."
}

function Test-SameReleaseVersion([string]$v1, [string]$v2) {
    try {
        $a = [System.Version]::Parse((ConvertTo-VersionField $v1).TrimStart('v', 'V'))
        $b = [System.Version]::Parse((ConvertTo-VersionField $v2).TrimStart('v', 'V'))
        return $a.Major -eq $b.Major -and
               $a.Minor -eq $b.Minor -and
               $a.Build -eq $b.Build
    } catch {
        return $false
    }
}
$setupInfo = (Get-Item -LiteralPath $tempInstaller).VersionInfo
$setupVersion = ConvertTo-VersionField $setupInfo.ProductVersion
if (-not (Test-SetupProductName $setupInfo.ProductName)) {
    Remove-Item -LiteralPath $tempInstaller -Force -ErrorAction SilentlyContinue
    throw "Downloaded executable is not an ApexSenseBridge setup."
}
if (-not (Test-SameReleaseVersion $setupVersion $latestTag)) {
    Remove-Item -LiteralPath $tempInstaller -Force -ErrorAction SilentlyContinue
    throw "Downloaded setup version '$setupVersion' does not match release '$latestTag'."
}

$installedExecutable = Join-Path ${env:ProgramFiles} "ApexSenseBridge\ApexSenseBridge.exe"
if (Test-Path -LiteralPath $installedExecutable) {
    $installedSignature = Get-AuthenticodeSignature -LiteralPath $installedExecutable
    $installedIsTrusted = $installedSignature.Status -eq [System.Management.Automation.SignatureStatus]::Valid -and
        -not (Test-ProjectTestSignature $installedSignature)
    $publisherAccepted = if (-not $installedIsTrusted) {
        -not [string]::IsNullOrEmpty($signature.SignerCertificate.Subject)
    } else {
        $installedSignature.SignerCertificate.Subject -eq $signature.SignerCertificate.Subject
    }
    if (-not $publisherAccepted) {
        Remove-Item -LiteralPath $tempInstaller -Force -ErrorAction SilentlyContinue
        throw "Downloaded setup publisher differs from the installed ApexSenseBridge publisher."
    }
}

# 5. Execute installer
Write-Host "Launching installer..." -ForegroundColor Cyan

if ($Silent) {
    $p = Start-Process -FilePath $tempInstaller -ArgumentList "/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /SP-" -Wait -PassThru
    if ($p.ExitCode -eq 0) {
        Write-Host "Update installed successfully!" -ForegroundColor Green
    } else {
        Write-Warning "Installer exited with code $($p.ExitCode)"
    }
} else {
    Start-Process -FilePath $tempInstaller
    Write-Host "Installer launched. Complete the setup wizard to finish updating." -ForegroundColor Green
}
