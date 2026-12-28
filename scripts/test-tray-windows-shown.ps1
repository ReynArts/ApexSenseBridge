param(
    [string]$TrayAssembly = (Join-Path (Split-Path -Parent $PSScriptRoot) "build-win\Release\ApexSenseBridgeTray.exe"),
    [ValidateSet("", "main", "reopen", "language", "diagnostic", "bugreport")]
    [string]$Window = ""
)

# Shows each Tray window off-screen (one process per window) and fails on any dispatcher exception.
$ErrorActionPreference = "Stop"
$TrayAssembly = (Resolve-Path -LiteralPath $TrayAssembly).Path
if (-not $Window) {
    foreach ($name in "main", "reopen", "language", "diagnostic", "bugreport") {
        & powershell.exe -NoProfile -STA -ExecutionPolicy Bypass -File $PSCommandPath -TrayAssembly $TrayAssembly -Window $name
        if ($LASTEXITCODE -ne 0) { exit 1 }
    }
    exit 0
}
if ([Threading.Thread]::CurrentThread.ApartmentState -ne "STA") {
    throw "Run this WPF regression test with Windows PowerShell -STA."
}
Add-Type -AssemblyName PresentationFramework, PresentationCore, WindowsBase
[Threading.SynchronizationContext]::SetSynchronizationContext(
    (New-Object Windows.Threading.DispatcherSynchronizationContext([Windows.Threading.Dispatcher]::CurrentDispatcher)))
$trayResourceAssembly = [Reflection.Assembly]::LoadFrom($TrayAssembly)
[System.Windows.Application]::ResourceAssembly = $trayResourceAssembly
$startupOperations = New-Object System.Collections.ArrayList
$startupHook = [Windows.Threading.DispatcherHookEventHandler]{ param($s, $e) [void]$startupOperations.Add($e.Operation) }
[Windows.Threading.Dispatcher]::CurrentDispatcher.Hooks.add_OperationPosted($startupHook)
$app = New-Object ApexSenseBridgeTray.App
[Windows.Threading.Dispatcher]::CurrentDispatcher.Hooks.remove_OperationPosted($startupHook)
if ($startupOperations.Count -eq 0) { throw "The application startup operation was not found." }
foreach ($operation in $startupOperations) {
    if (-not $operation.Abort()) { throw "The application startup could not be cancelled." }
}
$app.InitializeComponent()
$errors = New-Object System.Collections.ArrayList
$app.add_DispatcherUnhandledException({ param($s, $e) [void]$errors.Add($e.Exception.ToString()); $e.Handled = $true })
[ApexSenseBridgeTray.Common.LocalizationManager]::Initialize("en")
[ApexSenseBridgeTray.Common.ThemeManager]::Initialize()
$flags = [Reflection.BindingFlags]"Instance,NonPublic"

function Pump([int]$frames = 10) {
    for ($k = 0; $k -lt $frames; $k++) {
        $frame = New-Object Windows.Threading.DispatcherFrame
        [void][Windows.Threading.Dispatcher]::CurrentDispatcher.BeginInvoke(
            [Windows.Threading.DispatcherPriority]::Background, [Action]{ $frame.Continue = $false })
        [Windows.Threading.Dispatcher]::PushFrame($frame)
    }
}
function Show-OffScreen($target) {
    $target.WindowStartupLocation = "Manual"; $target.Left = -5000; $target.Top = 0; $target.ShowActivated = $false
    $target.Show(); Pump 15
}

# Never show the support callout: it saves the real user settings.
$settings = New-Object ApexSenseBridgeTray.Models.TraySettings
$settings.SupportHintShown = $true
$manager = $null
$target = $null
$scenarios = 0
try {
    if ($Window -eq "main") {
        $windowType = [ApexSenseBridgeTray.GameListWindow]
        $manager = New-Object ApexSenseBridgeTray.Services.EngineSessionManager
        $service = New-Object ApexSenseBridgeTray.Services.CloudGameListService
        [ApexSenseBridgeTray.Services.CloudGameListService].GetMethod("LoadEmbeddedDatabase", $flags).Invoke($service, $null)
        if (-not $settings.SaveCustomGame($null, "Zz Added Game", "C:\Fake\Added\added.exe")) { throw "The added game was not prepared." }
        $service.SetCustomGames($settings.GetCustomGameTitles())
        $target = New-Object ApexSenseBridgeTray.GameListWindow -ArgumentList @($service, $settings, $null, $manager, $null, $null, "dashboard")
        $windowType.GetField("controllerDetection", $flags).GetValue($target).Dispose()
        Show-OffScreen $target
        $windowType.GetField("gamepadNav", $flags).GetValue($target).Stop()
        $windowType.GetField("isGamepadMode", $flags).SetValue($target, $true)
        foreach ($status in @("apex4", "apex5", "apex6", "disconnected")) {
            $windowType.GetMethod("UpdateControllerStatus", $flags).Invoke($target, @($status))
            foreach ($tab in 1, 0, 3, 2, 0) {
                $windowType.GetMethod("SetCurrentTab", $flags).Invoke($target, @([int]$tab))
                if ($tab -eq 0) { $windowType.GetMethod("SetDashboardNav", $flags).Invoke($target, @([int]1, [int]2)) }
                if ($tab -eq 1) { $windowType.GetMethod("SelectGame", $flags).Invoke($target, @([int]3)) }
                if ($tab -eq 3) { $windowType.GetMethod("SetSettingsNav", $flags).Invoke($target, @([int]1, [int]1)) }
                Pump
            }
            $scenarios++
        }
        $windowType.GetMethod("SetCurrentTab", $flags).Invoke($target, @([int]1))
        $pad = $windowType.GetField("RowGamePad", $flags).GetValue($target)
        $shown = @{}
        $games = $windowType.GetField("filteredGames", $flags).GetValue($target)
        for ($index = 0; $index -lt $games.Count; $index++) {
            if ($index -ne 3 -and -not $games[$index].IsCustom) { continue }
            $windowType.GetMethod("SelectGame", $flags).Invoke($target, @([int]$index)); Pump 5
            $shown[[bool]$games[$index].IsCustom] = "$($pad.Visibility)"
        }
        if ($shown[$false] -ne "Collapsed" -or $shown[$true] -ne "Visible") { throw "The virtual controller choice is not limited to added games ($($shown[$false]), $($shown[$true]))." }
        $scenarios++
        # Stick touchpad list: Select opens, down previews, Back restores the choice, so nothing is saved.
        $call = { param($name, $arguments) $windowType.GetMethod($name, $flags).Invoke($target, [object[]]$arguments) }
        $combo = $windowType.GetField("CmbStickTouchpadMode", $flags).GetValue($target)
        & $call "UpdateControllerStatus" @("apex6")
        & $call "SetCurrentTab" @([int]3)
        $windowType.GetField("NavSettingsController", $flags).GetValue($target).IsChecked = $true
        Pump
        $names = @($windowType.GetMethod("GetSettingsCol1Items", $flags).Invoke($target, @($true)) | ForEach-Object { $_.Name })
        & $call "SetSettingsNav" @([int]1, [int][Array]::IndexOf($names, "TileStickTouchpadMode"))
        & $call "ActivateCurrentItem" @()
        Pump 5
        if (-not $combo.IsDropDownOpen) { throw "Select did not open the stick touchpad list." }
        & $call "OnGamepadDown" @()
        if ($combo.SelectedIndex -ne 1 -or $settings.StickTouchpadMode -ne "off") { throw "Down did not preview the next choice." }
        & $call "OnGamepadAction" @([Enum]::Parse($windowType.Assembly.GetType("ApexSenseBridgeTray.Common.GamepadButtonAction"), "Back"))
        Pump 5
        if ($combo.IsDropDownOpen -or $combo.SelectedIndex -ne 0 -or $settings.StickTouchpadMode -ne "off") { throw "Back did not restore the stick touchpad choice." }
        if ($windowType.GetField("settingsCol", $flags).GetValue($target) -ne 1) { throw "Back left the page while a list was open." }
        $scenarios++
    } elseif ($Window -eq "reopen") {
        $appType = [ApexSenseBridgeTray.App]
        $show = $appType.GetMethod("ShowMainWindow", $flags)
        $service = New-Object ApexSenseBridgeTray.Services.CloudGameListService
        $manager = New-Object ApexSenseBridgeTray.Services.EngineSessionManager
        $target = New-Object ApexSenseBridgeTray.GameListWindow -ArgumentList @($service, $settings, $null, $manager, $null, $null, "dashboard")
        [ApexSenseBridgeTray.GameListWindow].GetField("controllerDetection", $flags).GetValue($target).Dispose()
        $target.WindowStartupLocation = "Manual"; $target.Left = -5000; $target.Top = 0; $target.ShowActivated = $false
        $appType.GetField("dashboardWindow", $flags).SetValue($app, $target)
        $opening = $appType.GetField("isOpeningDashboard", $flags)
        $seen = New-Object System.Collections.ArrayList
        $target.add_IsVisibleChanged({
            for ($click = 0; $click -lt 3; $click++) {
                $show.Invoke($app, $null)
                [void]$seen.Add([bool]$opening.GetValue($app))
            }
        })
        $show.Invoke($app, $null)
        Pump 15
        if ($seen.Count -ne 3) { throw "The repeated clicks were not simulated ($($seen.Count))." }
        if ($seen -contains $false) { throw "A repeated click released the opening guard." }
        if ($opening.GetValue($app)) { throw "The opening guard was not released." }
        if (-not $target.IsVisible) { throw "The window is not visible after repeated clicks." }
        if (-not [object]::ReferenceEquals($appType.GetField("dashboardWindow", $flags).GetValue($app), $target)) { throw "The window was replaced." }
        $scenarios++
    } elseif ($Window -eq "language") {
        $target = New-Object ApexSenseBridgeTray.LanguagePickerWindow -ArgumentList @("fr")
        Show-OffScreen $target
        $move = [ApexSenseBridgeTray.LanguagePickerWindow].GetMethod("Move", $flags)
        foreach ($step in 1, 1, 1, 1, 1, 1, 1, 1, -8) { $move.Invoke($target, @([int]$step)); Pump 3 }
        $scenarios++
    } elseif ($Window -eq "bugreport") {
        $target = New-Object ApexSenseBridgeTray.BugReportWindow -ArgumentList @($settings, $null, "apex5")
        Show-OffScreen $target
        $target.FindName("TxtReportTitle").Text = "Test"; $target.FindName("ChkConsent").IsChecked = $true; Pump
        $scenarios++
    } else {
        $target = New-Object ApexSenseBridgeTray.ControllerTestWindow -ArgumentList @($settings)
        Show-OffScreen $target
        foreach ($tab in "TabVibration", "TabRgb", "TabGyro", "TabLatency", "TabMapping", "TabAudio", "TabTriggers") {
            [ApexSenseBridgeTray.ControllerTestWindow].GetField($tab, $flags).GetValue($target).IsChecked = $true
            Pump 5
            $scenarios++
        }
    }
    Pump
    if ($errors.Count -gt 0) { throw "Dispatcher exceptions while rendering the $Window window:`n" + ($errors -join "`n----`n") }
    Write-Output "PASS: $Window window shown ($scenarios scenarios) without dispatcher exceptions."
} finally {
    if ($target) { $target.Close() }
    if ($manager) { ([Threading.Timer][ApexSenseBridgeTray.Services.EngineSessionManager].GetField("healthTimer", $flags).GetValue($manager)).Dispose() }
    $app.Shutdown()
}
