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
    $originalFrameBytes = New-Object System.Collections.ArrayList
    foreach ($f in $preset.Frames) { [void]$originalFrameBytes.Add([byte[]]$f.Rgb.Clone()) }
    $originalBrightness = $preset.Brightness
    $originalDelay = $preset.FrameDelayMs
    $originalSelected = Get-Field "selectedFrame"
    $frameCtor = $frame.GetType().GetConstructor(
        [Reflection.BindingFlags]"Instance,Public,NonPublic", $null, [Type[]]@([byte[]]), $null)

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
        Assert ((Get-Field "TxtPaintHint").Text -eq [ApexSenseBridgeTray.Common.LocalizationManager]::Get("Loc_DockPresetPaintHint")) `
            "the painting hint was not restored after leaving replace mode"
        Assert ((Get-Field "ReplacePanel").Visibility -eq [Windows.Visibility]::Collapsed) `
            "the replace panel stayed visible after leaving replace mode"
        $count++

        # 5. RGB numeric fields and HEX edit the same brush: setting 255,31,31
        # paints visible sRGB #FF1F1F, stored as linear bytes (255,3,3), and
        # previews as soft red rather than the raw pink of linear 31.
        (Get-Field "TxtHex").Text = "#00A2FF"
        Assert ((Get-Field "TxtG").Text -eq "162" -and (Get-Field "SliderB").Value -eq 255) "HEX to RGB sync failed"
        (Get-Field "TxtHex").Text = "#XX"
        Call "OnHexLostFocus" @($null,$null)
        Assert ((Get-Field "TxtHex").Text -eq "#00A2FF") "invalid HEX input corrupted the brush"
        $palette = $windowType.GetField("PaletteColors", [Reflection.BindingFlags]"Static,NonPublic").GetValue($null)
        Assert ($palette -contains "#FF0000") "pure red missing from the palette"
        for ($i = 0; $i -lt $frame.Rgb.Length; $i++) { $frame.Rgb[$i] = 0 }
        Call "DrawFrame" @($frame)
        (Get-Field "TxtR").Text = "255"
        (Get-Field "TxtG").Text = "31"
        (Get-Field "TxtB").Text = "31"
        Call "OnRgbLostFocus" @($null, $null)
        Assert ((Get-Field "brushR") -eq 255 -and (Get-Field "brushG") -eq 31 -and (Get-Field "brushB") -eq 31) `
            "RGB fields did not update the brush"
        Assert ((Get-Field "TxtHex").Text -eq "#FF1F1F") "RGB to HEX sync failed"
        Call "ApplyPaint" @(0, $frame, $false)
        Assert ($frame.Rgb[0] -eq 255 -and $frame.Rgb[1] -eq 3 -and $frame.Rgb[2] -eq 3) `
            "visible sRGB 255,31,31 was not stored as linear 255,3,3 (got $($frame.Rgb[0]),$($frame.Rgb[1]),$($frame.Rgb[2]))"
        Call "DrawFrame" @($frame)
        $fill = $leds[0].Fill.Color
        Assert ($fill.R -eq 255 -and $fill.G -ge 26 -and $fill.G -le 31 -and $fill.B -ge 26 -and $fill.B -le 31) `
            "sRGB 255,31,31 previewed as $($fill.R),$($fill.G),$($fill.B), expected soft red"
        $count++

        # 6. Brush size 3 paints a neighbourhood; undo/redo restore the frame.
        Call "ClearHistory" @()
        for ($i = 0; $i -lt $frame.Rgb.Length; $i++) { $frame.Rgb[$i] = 0 }
        Call "DrawFrame" @($frame)
        Call "SetBrush" @([byte]255, [byte]0, [byte]0)
        (Get-Field "SliderBrushSize").Value = 3
        Call "OnBrushSizeChanged" @($null, $null)
        Assert ((Get-Field "TxtBrushSize").Text -eq "3") "brush size label did not update"
        Call "PushUndo" @()
        Call "ApplyPaint" @(0, $frame, $false)
        $litAfterPaint = 0
        for ($i = 0; $i -lt 162; $i++) {
            if ($frame.Rgb[$i * 3] -ne 0 -or $frame.Rgb[$i * 3 + 1] -ne 0 -or $frame.Rgb[$i * 3 + 2] -ne 0) { $litAfterPaint++ }
        }
        Assert ($litAfterPaint -gt 1) "brush size 3 painted only $litAfterPaint LED(s)"
        Assert ($frame.Rgb[0] -eq 255 -and $frame.Rgb[1] -eq 0 -and $frame.Rgb[2] -eq 0) `
            "brush size 3 did not paint the centre LED red"
        $afterPaint = New-Object byte[] $frame.Rgb.Length
        [Array]::Copy($frame.Rgb, $afterPaint, $afterPaint.Length)
        Call "OnUndoClick" @($null, $null)
        $frame = Get-Field "CurrentFrame"
        for ($i = 0; $i -lt $frame.Rgb.Length; $i++) {
            Assert ($frame.Rgb[$i] -eq 0) "undo did not restore the frame"
        }
        Assert (-not (Get-Field "BtnUndo").IsEnabled -and (Get-Field "BtnRedo").IsEnabled) `
            "undo/redo button state was not updated"
        Call "OnRedoClick" @($null, $null)
        $frame = Get-Field "CurrentFrame"
        for ($i = 0; $i -lt $frame.Rgb.Length; $i++) {
            Assert ($frame.Rgb[$i] -eq $afterPaint[$i]) "redo did not restore the painted frame"
        }
        (Get-Field "SliderBrushSize").Value = 1
        Call "OnBrushSizeChanged" @($null, $null)
        $count++

        # 7. Shape tools: a dragged oval fills a region; undo/redo work; the
        # line/rectangle helpers return sensible LED sets.
        Call "ClearHistory" @()
        for ($i = 0; $i -lt $frame.Rgb.Length; $i++) { $frame.Rgb[$i] = 0 }
        Call "DrawFrame" @($frame)
        Call "SetBrush" @([byte]0, [byte]255, [byte]0)
        (Get-Field "BtnToolEllipse").IsChecked = $true
        Call "OnToolChanged" @((Get-Field "BtnToolEllipse"), $null)
        Assert ((Get-Field "paintTool").ToString() -eq "Ellipse") `
            "the oval tool was not selected, got $((Get-Field 'paintTool').ToString())"
        Call "BeginShape" @(0, $frame, $false)
        Call "ApplyShapePreview" @($frame, 80)
        Call "OnLedMouseUp" @($null, $null)
        $frame = Get-Field "CurrentFrame"
        $ovalLit = 0
        for ($i = 0; $i -lt 162; $i++) {
            if ($frame.Rgb[$i * 3] -ne 0 -or $frame.Rgb[$i * 3 + 1] -ne 0 -or $frame.Rgb[$i * 3 + 2] -ne 0) { $ovalLit++ }
        }
        Assert ($ovalLit -gt 5) "the dragged oval filled only $ovalLit LED(s)"
        Assert (-not (Get-Field "shapeDragging")) "the shape drag did not finish"
        $ovalBytes = New-Object byte[] $frame.Rgb.Length
        [Array]::Copy($frame.Rgb, $ovalBytes, $ovalBytes.Length)
        Call "OnUndoClick" @($null, $null)
        $frame = Get-Field "CurrentFrame"
        Assert ($frame.Rgb[0] -eq 0 -and $frame.Rgb[1] -eq 0) "undo of the oval did not restore the frame"
        Call "OnRedoClick" @($null, $null)
        $frame = Get-Field "CurrentFrame"
        for ($i = 0; $i -lt $frame.Rgb.Length; $i++) {
            Assert ($frame.Rgb[$i] -eq $ovalBytes[$i]) "redo of the oval did not restore the shape"
        }
        $toolType = $windowType.GetNestedType("PaintTool", [Reflection.BindingFlags]"NonPublic")
        $lineTool = [Enum]::Parse($toolType, "Line")
        $rectTool = [Enum]::Parse($toolType, "Rectangle")
        $lineIndices = @(Call "ShapeLedIndices" @(0, 50, $lineTool, 1))
        Assert ($lineIndices.Count -ge 2 -and ($lineIndices -contains 0)) `
            "the line helper returned $($lineIndices.Count) LEDs"
        $rectIndices = @(Call "ShapeLedIndices" @(0, 50, $rectTool, 1))
        Assert ($rectIndices.Count -gt 10) "the rectangle helper returned $($rectIndices.Count) LEDs"
        (Get-Field "BtnToolBrush").IsChecked = $true
        Call "OnToolChanged" @((Get-Field "BtnToolBrush"), $null)
        Assert ((Get-Field "paintTool").ToString() -eq "Brush") "the brush tool was not restored"
        $count++

        # 8. Onion skin draws the previous frame as a ghost on dark LEDs without
        # changing the current frame's stored bytes.
        $preset.Frames.Clear()
        $whiteFrame = $frame.Clone()
        for ($i = 0; $i -lt 162; $i++) { $whiteFrame.SetPixel($i, 0, 0, 0) }
        $whiteFrame.SetPixel(0, 255, 255, 255)
        $blankFrame = $whiteFrame.Clone()
        for ($i = 0; $i -lt 162; $i++) { $blankFrame.SetPixel($i, 0, 0, 0) }
        $preset.Frames.Add($whiteFrame)
        $preset.Frames.Add($blankFrame)
        Call "RefreshFrameList" @()
        Call "SelectFrame" @(1)
        $frame = Get-Field "CurrentFrame"
        Assert ((Get-Field "BtnOnionSkin").IsEnabled) "the onion toggle stayed disabled with two frames"
        Assert ([Windows.Automation.AutomationProperties]::GetName((Get-Field "BtnOnionSkin")) -eq "Onion Skin") `
            "missing accessible name on the onion toggle"
        Assert ($windowType.GetField("BtnFireEffect", $flags) -eq $null) "the campfire button must be removed"
        (Get-Field "BtnOnionSkin").IsChecked = $true
        Call "OnOnionSkinChanged" @($null, $null)
        $ghost = $leds[0].Fill.Color
        Assert ($ghost.R -gt 60 -and $ghost.G -gt 60) `
            "the onion ghost was not visible, got $($ghost.R),$($ghost.G),$($ghost.B)"
        Assert ($frame.Rgb[0] -eq 0 -and $frame.Rgb[1] -eq 0 -and $frame.Rgb[2] -eq 0) `
            "the onion ghost modified the current frame data"
        (Get-Field "BtnOnionSkin").IsChecked = $false
        Call "OnOnionSkinChanged" @($null, $null)
        $dark = $leds[0].Fill.Color
        Assert ($dark.R -eq 0x1B -and $dark.G -eq 0x23 -and $dark.B -eq 0x32) `
            "turning onion skin off did not restore the dark cell"
        $count++

        # Mirror and gradient use physical LED positions. Off pixels stay off.
        $frame.SetPixel(0, 255, 0, 0)
        $frame.SetPixel(13, 0, 0, 255)
        $preset.Brightness = 20
        Call "PickColor" @(13)
        Assert ((Get-Field "TxtHex").Text -eq "#0000FF") "picker sampled dimmed preview"
        Call "OnSwapColorsClick" @($null, $null)
        Call "PickColor" @(0)
        Call "ApplyGradient" @($false)
        Assert ($frame.Rgb[0] -eq 255 -and $frame.Rgb[41] -eq 255 -and !$frame.IsPixelOn(1)) "gradient changed unlit LEDs"
        Call "OnFlipClick" @($null,$null)
        Assert ($frame.Rgb[2] -eq 255 -and $frame.Rgb[39] -eq 255) "horizontal flip failed"
        Call "OnUndo" @()
        $frame = Get-Field "CurrentFrame"
        Assert ($frame.Rgb[0] -eq 255 -and $frame.Rgb[41] -eq 255) "undo of flip failed"
        Call "OnBlankFrameClick" @($null,$null)
        $blank = Get-Field "CurrentFrame"
        Assert ($preset.Frames.Count -eq 3 -and !$blank.IsPixelOn(0)) "blank frame was not inserted"
        $angle = Get-Field "SliderGradientAngle"
        Call "OnGradientDragStarted" @($angle, $null)
        $angle.Value = 20
        $angle.Value = 45
        $preview = (Get-Field "GradientSwatch").Background
        Assert ($preview.EndPoint.X -gt $preview.StartPoint.X -and
            $preview.EndPoint.Y -gt $preview.StartPoint.Y) "gradient preview did not rotate"
        Assert ($blank.Rgb[0] -eq 255 -and $blank.Rgb[41] -gt 0 -and
            $blank.Rgb[41] -lt 255 -and $blank.Rgb[485] -eq 255) "live diagonal gradient failed"
        $angle.Value = 270
        Assert ($blank.Rgb[2] -eq 255 -and $blank.Rgb[483] -eq 255) "upward gradient failed"
        Call "OnGradientDragCompleted" @($angle, $null)
        Call "OnUndo" @()
        $blank = Get-Field "CurrentFrame"
        Assert (!$blank.IsPixelOn(0) -and !$blank.IsPixelOn(80)) "one undo should revert the whole drag"
        # A 12-pitch span gives exact LED positions for halves and thirds.
        foreach ($index in @(0, 2, 4, 6, 8, 12)) { $blank.SetPixel($index, 255, 255, 255) }
        $stops = Get-Field "GradientColorsPanel"
        $hex = Get-Field "TxtHex"
        Call "OnAddGradientColor" @($null, $null)
        $hex.Text = "#00FF00"
        $angle.Value = 0
        Assert ($blank.Rgb[0] -eq 255 -and $blank.Rgb[20] -eq 255 -and $blank.Rgb[37] -eq 255) "three-color gradient failed"
        Call "OnAddGradientColor" @($null, $null)
        $hex.Text = "#FFFF00"
        Assert ($stops.Children.Count -eq 4 -and !(Get-Field "BtnAddGradientColor").IsEnabled) "four-color limit failed"
        $stops.Children[1].RaiseEvent([Windows.RoutedEventArgs]::new([Windows.Controls.Button]::ClickEvent))
        Assert ($hex.Text -eq "#0000FF") "clicking a gradient color did not load it into the palette"
        $hex.Text = "#00FFFF"
        Call "ApplyGradient" @($false)
        Assert ($blank.Rgb[0] -eq 255 -and $blank.Rgb[13] -eq 255 -and $blank.Rgb[14] -eq 255 -and
            $blank.Rgb[25] -eq 255 -and $blank.Rgb[26] -eq 0 -and $blank.Rgb[36] -eq 255 -and
            $blank.Rgb[37] -eq 255 -and !$blank.IsPixelOn(1)) "four-color stops or mask failed"
        Assert ($blank.Rgb[6] -eq $blank.Rgb[7] -and $blank.Rgb[6] -gt 0 -and $blank.Rgb[6] -lt 255) "interpolation between stops failed"
        Call "OnSwapColorsClick" @($null, $null)
        $colors = (Get-Field "GradientSwatch").Background.GradientStops
        Assert ($colors.Count -eq 4 -and $colors[0].Color -eq [Windows.Media.Colors]::Yellow -and
            $colors[1].Color -eq [Windows.Media.Colors]::Lime -and $colors[2].Color -eq [Windows.Media.Colors]::Cyan -and
            $colors[3].Color -eq [Windows.Media.Colors]::Red) "reversing four colors failed"
        Call "OnRemoveGradientColor" @($null, $null)
        Assert ($hex.Text -eq "#00FFFF" -and $stops.Children.Count -eq 3) "wrong gradient color removed"
        Call "OnRemoveGradientColor" @($null, $null)
        Assert ($stops.Children.Count -eq 2 -and !(Get-Field "BtnRemoveGradientColor").IsEnabled) "two-color minimum failed"
        $hex.Text = "#0000FF"
        Call "SelectGradientColor" @(0)
        $hex.Text = "#FF0000"
        [Array]::Clear($blank.Rgb, 0, $blank.Rgb.Length)
        $count++
        Call "ApplyGradient" @($true)
        Assert ($blank.Rgb[0] -eq 255 -and $blank.Rgb[485] -eq 255 -and $blank.IsPixelOn(80)) "vertical gradient failed"
        Call "OnShiftFrameClick" @((Get-Field "BtnEarlier"), $null)
        Assert ((Get-Field "selectedFrame") -eq 1 -and $preset.Frames[1] -eq $blank) "moving frame left failed"
        Call "OnAddFrameClick" @($null,$null)
        Assert ($preset.Frames.Count -eq 4 -and $preset.Frames[2] -ne $blank -and $preset.Frames[2].IsPixelOn(80)) "duplicating frame failed"
        Call "OnPlayFramesClick" @($null,$null)
        Call "OnPlayTick" @($null,$null)
        Call "OnPlayTick" @($null,$null)
        Assert ((Get-Field "LstFrames").SelectedIndex -eq 3) "timeline did not follow playback"
        Call "StopPlayback" @()
        Assert ((Get-Field "LstFrames").SelectedIndex -eq 2) "playback lost the edited frame"
        $count++

        # 9. Fifth standard preset ("Off"): the power-symbol artwork, the new
        # Off profile radio (slot 5) and the "keep last preset" fallback rule.
        $set = Get-Field "set"
        $selectedBefore = Get-Field "selectedPreset"
        Assert ($set.Presets.Count -ge 5 -and $set.SlotMap.Length -eq 5) `
            "the editor did not load five standard presets / five profile slots"
        Assert ((Get-Field "RbSlotOff") -ne $null) "the Off profile radio button is missing"
        $storeType = $trayResourceAssembly.GetType("ApexSenseBridgeTray.Services.DockPresetStore")
        $sflags = [Reflection.BindingFlags]"Static,Public,NonPublic"
        $offFrame = $storeType.GetMethod("RenderOffFrame", $sflags).Invoke($null, @())
        $offBytes = $offFrame.Rgb
        $defaults = $storeType.GetMethod("Defaults", $sflags).Invoke($null, @())
        $defaultsOff = $defaults.Presets[4]
        $defaultsMatch = ($defaults.Presets.Count -eq 5 -and $defaults.SlotMap.Length -eq 5 -and
            $defaults.SlotMap[4] -eq 4 -and $defaultsOff.Frames.Count -eq 1 -and
            $defaultsOff.Frames[0].Rgb.Length -eq $offBytes.Length)
        if ($defaultsMatch) {
            for ($i = 0; $i -lt $offBytes.Length; $i++) {
                if ($defaultsOff.Frames[0].Rgb[$i] -ne $offBytes[$i]) { $defaultsMatch = $false; break }
            }
        }
        Assert $defaultsMatch "the default fifth standard preset is not the built-in Off power symbol"
        Assert ($defaultsOff.Name -eq 'Off') `
            "the default Off preset has an unexpected name '$($defaultsOff.Name)'"
        $offPreset = $set.Presets[4]
        $savedOffFrame = New-Object byte[] $offPreset.Frames[0].Rgb.Length
        [Array]::Copy($offPreset.Frames[0].Rgb, $savedOffFrame, $savedOffFrame.Length)
        $savedOffName = $offPreset.Name
        $slotMapBefore = @($set.SlotMap | ForEach-Object { $_ })
        # Assign standard preset 1 to the Off profile via the new radio button.
        Call "SelectPreset" @(0)
        (Get-Field "RbSlot1").IsChecked = $true
        Call "OnSlotRadioChecked" @((Get-Field "RbSlot1"), $null)
        (Get-Field "RbSlotOff").IsChecked = $true
        Call "OnSlotRadioChecked" @((Get-Field "RbSlotOff"), $null)
        Assert ($set.SlotMap[0] -eq 0 -and $set.SlotMap[4] -eq 0) "the Off radio did not assign the preset to slot 5"
        Call "UpdateSlotRadios" @()
        Assert ((Get-Field "RbSlotOff").IsChecked -eq $true) `
            "the Off radio did not stay selected for the preset on slot 5"
        # Restore the user's slot map (this test never saves the presets file).
        $set.SlotMap = $slotMapBefore
        # Reset the fifth standard preset with the built-in Off artwork.
        Call "SelectPreset" @(4)
        for ($i = 0; $i -lt $offPreset.Frames[0].Rgb.Length; $i++) { $offPreset.Frames[0].Rgb[$i] = 0 }
        Call "OnInsertOffClick" @((Get-Field "BtnInsertOff"), $null)
        $inserted = Get-Field "CurrentFrame"
        $insertOk = $true
        for ($i = 0; $i -lt $offBytes.Length; $i++) {
            if ($inserted.Rgb[$i] -ne $offBytes[$i]) { $insertOk = $false; break }
        }
        Assert $insertOk "the Insert Off button did not draw the Off power symbol"
        # Version-2 serialization roundtrip must keep all five slots.
        $bytes = $storeType.GetMethod("Serialize", $sflags).Invoke($null, @($set))
        Assert ($bytes[8] -eq 2 -and $bytes[9] -eq $set.Presets.Count -and $bytes[10..14].Length -eq 5) `
            "the serialized presets file is not version 2 with five slot bytes"
        $parseArgs = @($bytes, $null)
        Assert ($storeType.GetMethod("TryParse", $sflags).Invoke($null, $parseArgs)) `
            "the version-2 presets file did not parse back"
        $roundtrip = $parseArgs[1]
        Assert ($roundtrip.SlotMap.Length -eq 5 -and $roundtrip.Presets.Count -eq $set.Presets.Count) `
            "the version-2 roundtrip lost presets or profile slots"
        # Restore in-memory state (never mark/save dirty; the script closes without saving).
        [Array]::Copy($savedOffFrame, $offPreset.Frames[0].Rgb, $savedOffFrame.Length)
        $offPreset.Name = $savedOffName
        $set.SlotMap = $slotMapBefore
        Call "RefreshPresetList" @()
        Call "SelectPreset" @($selectedBefore)
        $count++

        # Resize the editor without opening a desktop window or touching saved presets.
        $chrome = [Windows.Shell.WindowChrome]::GetWindowChrome($window)
        Assert ($window.ResizeMode -eq "CanResize" -and $chrome.ResizeBorderThickness.Left -gt 0) "resize border missing"
        $root = $window.Content
        $canvas = Get-Field "LedCanvas"
        $previousWidth = 0
        foreach ($size in @(@(864,642), @(1280,720), @(1600,1000))) {
            $width, $height = $size
            $root.Measure([Windows.Size]::new($width, $height))
            $root.Arrange([Windows.Rect]::new(0, 0, $width, $height))
            $root.UpdateLayout()
            $matrix = $canvas.TransformToAncestor($root).TransformBounds([Windows.Rect]::new($canvas.RenderSize))
            Assert ($matrix.Width -gt $previousWidth -and
                [Math]::Abs($matrix.Width / $matrix.Height - $canvas.Width / $canvas.Height) -lt 0.001) "matrix distorted or failed to scale"
            $previousWidth = $matrix.Width
            foreach ($name in @("BtnClose", "BtnMaximize", "BtnSave", "BtnPreview", "BtnGradient", "BtnInsertOff")) {
                $control = Get-Field $name
                $bounds = $control.TransformToAncestor($root).TransformBounds([Windows.Rect]::new($control.RenderSize))
                Assert ($bounds.Width -gt 0 -and $bounds.Right -le $width -and $bounds.Bottom -le $height) "$name outside resized editor"
            }
        }
        $count++
    }
    finally {
        try {
            $preset.Frames.Clear()
            foreach ($bytes in $originalFrameBytes) {
                $preset.Frames.Add($frameCtor.Invoke([object[]]@(,$bytes)))
            }
            $preset.Brightness = $originalBrightness
            $preset.FrameDelayMs = $originalDelay
            Call "ClearHistory" @()
            Call "RefreshFrameList" @()
            Call "SelectFrame" @($originalSelected)
        } catch { }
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
