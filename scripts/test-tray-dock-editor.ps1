param(
    [string]$TrayAssembly = (Join-Path (Split-Path -Parent $PSScriptRoot) "build-win\Release\ApexSenseBridgeTray.exe")
)

$ErrorActionPreference = "Stop"
if ([Threading.Thread]::CurrentThread.ApartmentState -ne "STA") {
    throw "Run this WPF regression test with Windows PowerShell -STA."
}
$TrayAssembly = (Resolve-Path -LiteralPath $TrayAssembly).Path
# Load a copy from a local temp folder: reflection refuses to load an assembly
# directly from some redirected/workspace paths ("network location").
$loadDir = Join-Path $env:TEMP "asb-wpf-dock-test"
New-Item -ItemType Directory -Path $loadDir -Force | Out-Null
$loadAssembly = Join-Path $loadDir "ApexSenseBridgeTray.exe"
Copy-Item -LiteralPath $TrayAssembly -Destination $loadAssembly -Force
$configSource = $TrayAssembly + ".config"
if (Test-Path -LiteralPath $configSource) {
    Copy-Item -LiteralPath $configSource -Destination ($loadAssembly + ".config") -Force
}
Add-Type -AssemblyName PresentationFramework, PresentationCore, WindowsBase
$trayResourceAssembly = [Reflection.Assembly]::LoadFrom($loadAssembly)
[System.Windows.Application]::ResourceAssembly = $trayResourceAssembly
$app = New-Object ApexSenseBridgeTray.App
$app.InitializeComponent()
[ApexSenseBridgeTray.Common.LocalizationManager]::Initialize("en")
[ApexSenseBridgeTray.Common.ThemeManager]::Initialize()
$flags = [Reflection.BindingFlags]"Instance,NonPublic,Public"
$windowType = [ApexSenseBridgeTray.DockPresetWindow]
$window = $null
$count = 0

function Get-Field([string]$name) {
    $field = $windowType.GetField($name, $flags)
    if ($field -ne $null) { return ,$field.GetValue($window) }
    $property = $windowType.GetProperty($name, $flags)
    if ($property -ne $null) { return ,$property.GetValue($window) }
    throw "Dock editor test: no field or property named $name"
}
function Call([string]$name, [object[]]$arguments = @()) {
    return $windowType.GetMethod($name, $flags).Invoke($window, $arguments)
}
function Assert([bool]$condition, [string]$message) {
    if (-not $condition) { throw "Dock editor test failed: $message" }
}

try {
    $window = New-Object ApexSenseBridgeTray.DockPresetWindow
    Call "OnWindowLoaded" @($null, $null)
    $preset = Get-Field "current"
    Assert ($preset -ne $null) "the editor did not load a preset"
    $frame = Get-Field "CurrentFrame"
    Assert ($frame -ne $null) "the editor did not select a frame"

    # Save the in-memory frame so the test never writes the user's presets.
    $saved = New-Object byte[] $frame.Rgb.Length
    [Array]::Copy($frame.Rgb, $saved, $saved.Length)
    try {
        # 1. Preview: stored bytes are linear LED drive, 100 % physical = byte
        # 60, and raw #FF1F1F (255,31,31) must preview pink while pure red
        # stays red.
        for ($i = 0; $i -lt $frame.Rgb.Length; $i++) { $frame.Rgb[$i] = 0 }
        $frame.SetPixel(0, 255, 255, 255)
        $frame.SetPixel(1, 255, 31, 31)
        $frame.SetPixel(2, 255, 0, 0)
        $preset.Brightness = 36
        Call "DrawFrame" @($frame)
        $leds = Get-Field "leds"
        $fill = $leds[0].Fill.Color
        Assert ($fill.R -eq 203 -and $fill.G -eq 203 -and $fill.B -eq 203) `
            "60% physical preview white was $($fill.R),$($fill.G),$($fill.B), expected 203,203,203"
        $preset.Brightness = 30
        Call "DrawFrame" @($frame)
        $fill = $leds[0].Fill.Color
        Assert ($fill.R -eq 188 -and $fill.G -eq 188 -and $fill.B -eq 188) `
            "50% physical preview white was $($fill.R),$($fill.G),$($fill.B), expected 188,188,188"
        $preset.Brightness = 60
        Call "DrawFrame" @($frame)
        $fill = $leds[0].Fill.Color
        Assert ($fill.R -eq 255 -and $fill.G -eq 255 -and $fill.B -eq 255) `
            "100% physical preview white was not full white"
        $fill = $leds[1].Fill.Color
        Assert ($fill.R -eq 255 -and $fill.G -eq 98 -and $fill.B -eq 98) `
            "raw 255,31,31 previewed as $($fill.R),$($fill.G),$($fill.B) instead of pink 255,98,98"
        $fill = $leds[2].Fill.Color
        Assert ($fill.R -eq 255 -and $fill.G -eq 0 -and $fill.B -eq 0) `
            "pure red previewed as $($fill.R),$($fill.G),$($fill.B)"
        Call "DrawFrame" @($frame)
        $count++

        # 2. Colour groups: fill pure red, a near-red display shade, blue and
        # grey; select red with tolerance 16, right click removes, left click
        # adds, replace with the green brush.
        for ($i = 0; $i -lt $frame.Rgb.Length; $i++) { $frame.Rgb[$i] = 0 }
        $frame.SetPixel(0, 255, 0, 0)
        $frame.SetPixel(1, 239, 1, 0)
        $frame.SetPixel(2, 0, 0, 255)
        $frame.SetPixel(3, 40, 40, 40)
        Call "DrawFrame" @($frame)
        Call "SetBrush" @([byte]0, [byte]255, [byte]0)
        (Get-Field "BtnReplaceColor").IsChecked = $true
        Call "OnReplaceModeChanged" @($null, $null)
        Call "OnColorToleranceChanged" @($null, $null)
        Call "ToggleColorGroup" @(0, $frame, $false)
        $selected = Get-Field "selectedLeds"
        Assert ($selected.Count -eq 2 -and $selected.Contains(0) -and $selected.Contains(1)) `
            "the red group selected $($selected.Count) LEDs instead of 2"
        Assert ($leds[0].Stroke.Color.R -eq 0xFF -and $leds[0].StrokeThickness -gt 2.0) `
            "selected LEDs were not outlined"
        $count++

        # Right click on a selected group removes it.
        Call "ToggleColorGroup" @(0, $frame, $true)
        Assert ($selected.Count -eq 0) "right click did not remove the group (still $($selected.Count) selected)"
        Call "ToggleColorGroup" @(0, $frame, $false)
        Assert ($selected.Count -eq 2) "left click did not re-add the group"

        # Replace the selected red group with the green brush.
        Call "OnApplyColorReplaceClick" @($null, $null)
        Assert ($frame.Rgb[0] -eq 0 -and $frame.Rgb[1] -eq 255 -and $frame.Rgb[2] -eq 0) `
            "LED 0 was not replaced by the brush colour"
        Assert ($frame.Rgb[3] -eq 0 -and $frame.Rgb[4] -eq 255 -and $frame.Rgb[5] -eq 0) `
            "LED 1 (near-red shade) was not replaced"
        Assert ($frame.Rgb[6] -eq 0 -and $frame.Rgb[7] -eq 0 -and $frame.Rgb[8] -eq 255) `
            "an unselected blue LED was changed"
        Assert ($frame.Rgb[9] -eq 40 -and $frame.Rgb[10] -eq 40 -and $frame.Rgb[11] -eq 40) `
            "an unselected grey LED was changed"
        Assert ($selected.Count -eq 0) "the selection survived a replacement"
        $count++

        # 3. "All lit" selects every non-black LED, and replacing with black
        # turns them off while keeping black LEDs off.
        for ($i = 0; $i -lt $frame.Rgb.Length; $i++) { $frame.Rgb[$i] = 0 }
        $frame.SetPixel(5, 10, 20, 30)
        $frame.SetPixel(6, 200, 100, 50)
        $frame.SetPixel(7, 0, 0, 0)
        Call "DrawFrame" @($frame)
        Call "SetBrush" @([byte]0, [byte]0, [byte]0)
        Call "OnSelectAllColoredClick" @($null, $null)
        $selected = Get-Field "selectedLeds"
        Assert ($selected.Count -eq 2 -and $selected.Contains(5) -and $selected.Contains(6)) `
            "All lit selected $($selected.Count) LEDs instead of 2"
        Call "OnApplyColorReplaceClick" @($null, $null)
        Assert ($frame.Rgb[15] -eq 0 -and $frame.Rgb[16] -eq 0 -and $frame.Rgb[17] -eq 0) `
            "All lit + black brush did not turn LED 5 off"
        Assert ($frame.Rgb[18] -eq 0 -and $frame.Rgb[19] -eq 0 -and $frame.Rgb[20] -eq 0) `
            "All lit + black brush did not turn LED 6 off"
        $count++

        # 4. Leaving replace mode restores painting hints and clears selection.
        (Get-Field "BtnReplaceColor").IsChecked = $false
        Call "OnReplaceModeChanged" @($null, $null)
        Assert ((Get-Field "TxtPaintHint").Text -eq "Left click paints, right click erases; drag to paint several LEDs") `
            "the painting hint was not restored after leaving replace mode"
        Assert ((Get-Field "ReplacePanel").Visibility -eq [Windows.Visibility]::Collapsed) `
            "the replace panel stayed visible after leaving replace mode"
        $count++

        # 5. RGB numeric fields replace the old HEX field: setting 255,31,31
        # paints visible sRGB #FF1F1F, stored as linear bytes (255,3,3), and
        # previews as soft red rather than the raw pink of linear 31.
        Assert ($windowType.GetField("TxtHex", $flags) -eq $null) "the old HEX field must be gone"
        $palette = $windowType.GetField("PaletteColors", [Reflection.BindingFlags]"Static,NonPublic").GetValue($null)
        Assert ($palette[$palette.Length - 1] -eq "#FF0000") `
            "the palette red must be pure #FF0000, got $($palette[$palette.Length - 1])"
        for ($i = 0; $i -lt $frame.Rgb.Length; $i++) { $frame.Rgb[$i] = 0 }
        Call "DrawFrame" @($frame)
        (Get-Field "TxtR").Text = "255"
        (Get-Field "TxtG").Text = "31"
        (Get-Field "TxtB").Text = "31"
        Call "OnRgbLostFocus" @($null, $null)
        Assert ((Get-Field "brushR") -eq 255 -and (Get-Field "brushG") -eq 31 -and (Get-Field "brushB") -eq 31) `
            "RGB fields did not update the brush"
        Call "ApplyPaint" @(0, $frame, $false)
        Assert ($frame.Rgb[0] -eq 255 -and $frame.Rgb[1] -eq 3 -and $frame.Rgb[2] -eq 3) `
            "visible sRGB 255,31,31 was not stored as linear 255,3,3 (got $($frame.Rgb[0]),$($frame.Rgb[1]),$($frame.Rgb[2]))"
        Call "DrawFrame" @($frame)
        $fill = $leds[0].Fill.Color
        Assert ($fill.R -eq 255 -and $fill.G -ge 26 -and $fill.G -le 31 -and $fill.B -ge 26 -and $fill.B -le 31) `
            "sRGB 255,31,31 previewed as $($fill.R),$($fill.G),$($fill.B), expected soft red"
        $count++
    }
    finally {
        [Array]::Copy($saved, $frame.Rgb, $saved.Length)
        $preset.Brightness = 60
        $windowType.GetField("dirty", $flags).SetValue($window, $false)
        try { Call "ResumeEditor" @() } catch { }
        try { $window.Close() } catch { }
    }
    Write-Output "Dock editor preview/replace tests passed ($count scenarios)."
}
finally {
    if ($window -ne $null) {
        try { $windowType.GetField("dirty", $flags).SetValue($window, $false) } catch { }
        try { $window.Close() } catch { }
    }
}
