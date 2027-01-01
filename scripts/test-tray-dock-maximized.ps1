param(
    [string]$TrayAssembly = (Join-Path (Split-Path -Parent $PSScriptRoot) "build-win\Release\ApexSenseBridgeTray.exe")
)

$ErrorActionPreference = "Stop"
if ([Threading.Thread]::CurrentThread.ApartmentState -ne "STA") {
    throw "Run this WPF regression test with Windows PowerShell -STA."
}
Add-Type -AssemblyName PresentationFramework, PresentationCore, WindowsBase, System.Windows.Forms
$assembly = [Reflection.Assembly]::LoadFrom((Resolve-Path -LiteralPath $TrayAssembly).Path)
[Windows.Application]::ResourceAssembly = $assembly
# Use a plain WPF application so displaying the test window does not start the tray.
$app = [Windows.Application]::new()
$app.ShutdownMode = [Windows.ShutdownMode]::OnExplicitShutdown
[ApexSenseBridgeTray.Common.LocalizationManager]::Initialize("ru")
[ApexSenseBridgeTray.Common.ThemeManager]::Initialize()
$flags = [Reflection.BindingFlags]"Instance,NonPublic"
$window = $null
try {
    $window = New-Object ApexSenseBridgeTray.DockPresetWindow
    $type = $window.GetType()
    # Do not pause the live dock helper or load/save the user's presets.
    $loaded = [Delegate]::CreateDelegate([Windows.RoutedEventHandler], $window, $type.GetMethod("OnWindowLoaded", $flags))
    $window.Remove_Loaded($loaded)
    $window.ShowActivated = $false
    $window.ShowInTaskbar = $false
    $window.Show()
    $app.Dispatcher.Invoke([action]{}, [Windows.Threading.DispatcherPriority]::ApplicationIdle)
    $normalSize = [Windows.Size]::new($window.ActualWidth, $window.ActualHeight)
    foreach ($state in @("Maximized", "Normal", "Maximized", "Normal")) {
        $window.WindowState = $state
        $app.Dispatcher.Invoke([action]{}, [Windows.Threading.DispatcherPriority]::ApplicationIdle)
        $window.UpdateLayout()
        if ($state -eq "Normal") {
            if ([Math]::Abs($window.ActualWidth - $normalSize.Width) -gt 1 -or
                [Math]::Abs($window.ActualHeight - $normalSize.Height) -gt 1) {
                throw "Restoring from maximized did not keep the original editor size."
            }
            continue
        }
        $handle = [Windows.Interop.WindowInteropHelper]::new($window).Handle
        $work = [Windows.Forms.Screen]::FromHandle($handle).WorkingArea
        foreach ($name in @("BtnPreview", "BtnSave", "BtnMaximize", "BtnClose")) {
            $control = $type.GetField($name, $flags).GetValue($window)
            $topLeft = $control.PointToScreen([Windows.Point]::new(0, 0))
            $bottomRight = $control.PointToScreen([Windows.Point]::new($control.ActualWidth, $control.ActualHeight))
            if (!$control.IsVisible -or $topLeft.X -lt $work.Left - 1 -or $topLeft.Y -lt $work.Top - 1 -or
                $bottomRight.X -gt $work.Right + 1 -or $bottomRight.Y -gt $work.Bottom + 1) {
                throw "$name is outside the visible working area in maximized mode."
            }
        }
    }
    Write-Output "PASS: dock editor footer and title controls stay inside the monitor work area through maximize/restore."
}
finally {
    if ($window) { $window.Close() }
}
