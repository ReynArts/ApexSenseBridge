param([string]$TrayAssembly = (Join-Path $PSScriptRoot '..\build-win\Release\ApexSenseBridgeTray.exe'))
# Windows PowerShell -STA. Fixtures and presets stay in the test process or temp folder.
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName PresentationFramework,PresentationCore,WindowsBase
$asm = [Reflection.Assembly]::LoadFrom((Resolve-Path $TrayAssembly).Path)
$app = [Windows.Application]::new()
$app.ShutdownMode = 'OnExplicitShutdown'
[ApexSenseBridgeTray.Common.LocalizationManager]::Initialize('ru')
$flags = [Reflection.BindingFlags]'Instance,NonPublic,Public'
$static = [Reflection.BindingFlags]'Static,NonPublic,Public'
function Invoke-Instance($object,$method,[object[]]$arguments=@()) {
    $object.GetType().GetMethod($method,$flags).Invoke($object,$arguments)
}
function Assert-Import($condition,$text) {
    if (!$condition) { throw $text }
}
function Write-Example($fileName,$count) {
    if ($count -eq 1) { $encoder = [Windows.Media.Imaging.PngBitmapEncoder]::new() }
    else { $encoder = [Windows.Media.Imaging.GifBitmapEncoder]::new() }
    for ($i=0; $i -lt $count; $i++) {
        $visual = [Windows.Media.DrawingVisual]::new()
        $dc = $visual.RenderOpen()
        $dc.DrawRectangle([Windows.Media.Brushes]::Black,$null,[Windows.Rect]::new(0,0,180,120))
        $brush = [Windows.Media.LinearGradientBrush]::new([Windows.Media.Colors]::DeepSkyBlue,[Windows.Media.Colors]::Orchid,30)
        $dc.PushTransform([Windows.Media.TranslateTransform]::new((($i%9)-4)*2,0))
        $dc.DrawGeometry($brush,$null,[Windows.Media.Geometry]::Parse('M90,4 L107,38 148,45 118,74 125,113 90,95 55,113 62,74 32,45 73,38 Z'))
        $dc.Pop()
        $dc.Close()
        $image = [Windows.Media.Imaging.RenderTargetBitmap]::new(180,120,96,96,[Windows.Media.PixelFormats]::Pbgra32)
        $image.Render($visual)
        $encoder.Frames.Add([Windows.Media.Imaging.BitmapFrame]::Create($image))
    }
    $fs = [IO.File]::Create($fileName)
    try { $encoder.Save($fs) } finally { $fs.Dispose() }
}
$folder = Join-Path $env:TEMP ('dock-import-' + [guid]::NewGuid().ToString('N'))
[void][IO.Directory]::CreateDirectory($folder)
try {
    $store = $asm.GetType('ApexSenseBridgeTray.Services.DockPresetStore')
    $import = $asm.GetType('ApexSenseBridgeTray.Services.DockAnimationImporter')
    $ctor = $asm.GetType('ApexSenseBridgeTray.DockImportWindow').GetConstructors($flags)[0]
    # A 4x2 logical GIF with partial rectangles. Frame two restores the
    # previous canvas. Frame three clears its rectangle before frame four.
    $patches = Join-Path $folder 'partial.gif'
    [IO.File]::WriteAllBytes($patches,[Convert]::FromBase64String('R0lGODlhBAACAIEAAAAAAP8AAAAA/wD/ACH5BAQKAAAALAAAAAAEAAIAAAIHDMMwDMMwBQAh+QQMCgAAACwCAAAAAgACAAACBBRFUQUAIfkECAoAAAAsAQAAAAEAAgAAAgIcVwAh+QQECgAAACwAAAAAAQACAAACAhRVADs='))
    $gif = $import.GetMethod('LoadSource',$static).Invoke($null,@($patches.ToString()))
    Assert-Import ($gif.Frames[1].Width -eq 4 -and $gif.Frames[1].Bgra[2] -eq 255 -and $gif.Frames[1].Bgra[8] -eq 255) 'GIF partial frame position'
    Assert-Import ($gif.Frames[2].Bgra[10] -eq 255 -and $gif.Frames[2].Bgra[5] -eq 255) 'GIF restore previous'
    Assert-Import ($gif.Frames[3].Bgra[7] -eq 0 -and $gif.Frames[3].Bgra[0] -eq 255) 'GIF clear background'
    Write-Output 'Partial GIF passed'
    # Synthetic BGRA stripes. Every interior LED spans exactly four columns.
    $testFrame = [Activator]::CreateInstance($asm.GetType('ApexSenseBridgeTray.Services.DockAnimationSourceFrame'),$true)
    $testFrame.Width = $testFrame.Height = 61
    $render = $import.GetMethod('RenderFrame',$static)
    $default = $asm.GetType('ApexSenseBridgeTray.Services.DockImageFilter').GetField('Default',$static).GetValue($null)
    $testFrame.Bgra = [byte[]](@(0,0,255,255, 255,0,0,0) * 1861)
    $sample = $render.Invoke($null,@($testFrame,0.0,0.0,1.0,$default))
    Assert-Import ($sample.Rgb[6] -in 127,128 -and !$sample.Rgb[7] -and !$sample.Rgb[8]) 'Area filter leaked transparent blue or lost red'
    $testFrame.Bgra = [byte[]](@(12,14,19,255) * 3721)
    $sample = $render.Invoke($null,@($testFrame,0.0,0.0,1.0,$default))
    Assert-Import (!($sample.Rgb -ne 0)) 'Near-black red tint survived cutoff'
    $testFrame.Bgra = [byte[]](@(61,62,69,255) * 3721)
    $sample = $render.Invoke($null,@($testFrame,0.0,0.0,1.0,$default))
    Assert-Import ($sample.Rgb[0] -gt 0 -and !($sample.Rgb -ne $sample.Rgb[0])) 'Weak shadow tint survived'
    Write-Output 'LED sampling passed'
    $editor = [ApexSenseBridgeTray.DockPresetWindow]::new()
    $set = $store.GetMethod('Defaults',$static).Invoke($null,$null)
    $editor.GetType().GetField('set',$flags).SetValue($editor,$set)
    foreach ($fn in 'BuildLedGrid','BuildPalette','UpdateBrushUi','RefreshPresetList') { Invoke-Instance $editor $fn }
    Invoke-Instance $editor 'SelectPreset' @(0)
    $preset = $set.Presets[0]
    $oldPixels = [Convert]::ToBase64String($preset.Frames[0].Rgb)
    foreach ($count in 1,12,60) {
        $file = if ($count -eq 1) {'Star.png'} else {'Star.gif'}
        $path = Join-Path $folder $file
        Write-Example $path $count
        $source = $import.GetMethod('LoadSource',$static).Invoke($null,@($path.ToString()))
        Assert-Import ($source.Frames.Count -le 48 -and $source.SourceFrameCount -eq $count) 'Incorrect frame count'
        $before = [Convert]::ToBase64String($store.GetMethod('Serialize',$static).Invoke($null,@($set)))
        $cancelled = $ctor.Invoke(@($source,$preset.Name))
        Invoke-Instance $cancelled 'Place' @(0.35,-0.5,2.1)
        $cancelled.Opacity = 0
        $cancelled.add_ContentRendered({Invoke-Instance $cancelled 'OnCancel' @($null,$null)})
        Assert-Import ($cancelled.ShowDialog() -eq $false) 'Cancelled dialog returned true'
        Assert-Import ($before -eq [Convert]::ToBase64String($store.GetMethod('Serialize',$static).Invoke($null,@($set)))) 'Cancel modified the preset'
        $preview = $ctor.Invoke(@($source,$preset.Name))
        Invoke-Instance $preview 'OnFit' @($null,$null)
        Assert-Import ($preview.FindName('ScaleSlider').Value -lt 50) 'Fit cropped the image'
        Invoke-Instance $preview 'OnCover' @($null,$null)
        Assert-Import ($preview.FindName('ScaleSlider').Value -eq 100) 'Cover did not reset scale'
        Invoke-Instance $preview 'Place' @(0.1,0.2,1.3)
        Invoke-Instance $preview 'OnCenter' @($null,$null)
        Assert-Import ($preview.FindName('ScaleSlider').Value -eq 130 -and $preview.FindName('PanY').Value -eq 0) 'Center changed scale'
        if ($count -gt 1) {
            Invoke-Instance $preview 'SetPlaying' @($true)
            Invoke-Instance $preview 'OnTick' @($null,$null)
            Assert-Import ($preview.FindName('FrameSlider').Value -eq 2) 'Playback failed'
            $preview.FindName('FrameSlider').Value = 3
            $preview.FindName('DelaySlider').Value = 160
            Assert-Import (!$preview.GetType().GetField('timer',$flags).GetValue($preview).IsEnabled) 'Scrubbing failed to pause'
        } else {
            Assert-Import ($preview.FindName('Timeline').Visibility -eq 'Collapsed') 'PNG has animation controls'
        }
        Invoke-Instance $preview 'Place' @(0.032,-0.081,0.86)
        Assert-Import ($preview.FindName('MatrixMode').IsChecked -and $preview.FindName('Shadow').Value -eq 20) 'Wrong default filter'
        $mode = switch ($count) {1 {'Matrix'} 12 {'Monochrome'} 60 {'Original'}}
        if ($count -eq 12) { $preview.FindName('MonoMode').IsChecked = $true }
        if ($count -eq 60) { $preview.FindName('OriginalMode').IsChecked = $true }
        $preview.FindName('Shadow').Value = 27
        $preview.FindName('Overlay').IsChecked = $true
        $preview.Opacity = 0
        $preview.add_ContentRendered({Invoke-Instance $preview 'OnAccept' @($null,$null)})
        Assert-Import ($preview.ShowDialog() -eq $true) 'Accepted dialog returned false'
        Assert-Import (!$preview.GetType().GetField('timer',$flags).GetValue($preview).IsEnabled) 'Closed dialog still animating'
        $preview.FindName('Overlay').IsChecked = $false
        Invoke-Instance $editor 'ApplyImport' @($source,$preview)
        Assert-Import ($preset.SourceOffsetX -eq 0.032 -and $preset.SourceOffsetY -eq -0.081 -and $preset.SourceZoom -eq 0.86) 'Placement lost'
        Assert-Import ($preset.Frames.Count -eq $source.Frames.Count) 'Frames lost'
        if ($count -gt 1) { Assert-Import ($preset.FrameDelayMs -eq 160) 'Delay lost' }
        $dots = $preview.GetType().GetField('dots',$flags).GetValue($preview)
        for ($i=0; $i -lt $preset.Frames.Count; $i++) {
            $preview.FindName('FrameSlider').Value = $i+1
            Invoke-Instance $editor 'SelectFrame' @($i)
            $leds = $editor.GetType().GetField('leds',$flags).GetValue($editor)
            for ($n=0; $n -lt 162; $n++) {
                if ($count -eq 12) {
                    $rgb = $preset.Frames[$i].Rgb
                    Assert-Import ($rgb[3*$n] -eq $rgb[3*$n+1] -and $rgb[3*$n] -eq $rgb[3*$n+2]) 'Monochrome introduced a tint'
                }
                Assert-Import ($dots[$n].Fill.Color -eq $leds[$n].Fill.Color) "Preview mismatch frame $i LED $n"
            }
        }

        # Verify zoom outside the old 50..300 range survives the preset format.
        $preset.SourceZoom = if ($count -eq 1) { 0.32 } else { 4.5 }
        $bytes = $store.GetMethod('Serialize',$static).Invoke($null,@($set))
        $argsRead = [object[]]@($bytes,$null)
        Assert-Import ($store.GetMethod('TryParse',$static).Invoke($null,$argsRead)) 'Could not reload preset'
        $saved = $argsRead[1].Presets[0]
        Assert-Import ($saved.SourceZoom -eq $preset.SourceZoom -and $saved.SourceOffsetX -eq 0.032 -and $saved.SourceOffsetY -eq -0.081) 'Reload changed placement'
        Assert-Import ($saved.SourceFilter.Mode -eq $mode -and $saved.SourceFilter.ShadowPercent -eq 27) 'Reload changed filter'
        # Old metadata ends just before the optional filter block.
        $legacy = [byte[]]$bytes[0..($bytes.Length-8)]
        $readOld = [object[]]@($legacy,$null)
        Assert-Import ($store.GetMethod('TryParse',$static).Invoke($null,$readOld)) 'Legacy preset failed to parse'
        $previous = $readOld[1].Presets[0]
        Assert-Import ($previous.SourceFilter.Mode -eq 'Original' -and $previous.SourceZoom -eq $preset.SourceZoom) 'Legacy preset changed'
        $preset.SourceZoom = 0.86
        Invoke-Instance $editor 'OnUndo'
        Assert-Import ($preset.Frames.Count -eq 1 -and [Convert]::ToBase64String($preset.Frames[0].Rgb) -eq $oldPixels) 'Import undo lost initial frame'
        Invoke-Instance $editor 'OnRedo'
        Assert-Import ($preset.SourcePath -eq $path -and $preset.SourceZoom -eq 0.86) 'Redo lost image transform'
        Assert-Import ($preset.SourceFilter.Mode -eq $mode) 'Redo lost filter'
        $preset.Brightness = 30
        $adjust = $ctor.Invoke(@($source,$preset.Name))
        Invoke-Instance $adjust 'RestoreSettings' @($preset)
        Assert-Import ($adjust.FindName('ScaleSlider').Value -eq 86 -and $adjust.FindName('Shadow').IsEnabled -eq ($count -ne 60)) 'Reopened wrong controls'
        $adjust.FindName('MonoMode').IsChecked = $true
        $adjust.FindName('Shadow').Value = 32
        Invoke-Instance $editor 'ApplyImport' @($source,$adjust)
        Assert-Import ($preset.Brightness -eq 30 -and $preset.SourceFilter.ShadowPercent -eq 32) 'Adjustment lost brightness or cutoff'
        Invoke-Instance $editor 'OnUndo'
        Assert-Import ($preset.SourceFilter.ShadowPercent -eq 27 -and $preset.SourceFilter.Mode -eq $mode) 'Adjustment undo lost filter'
        Invoke-Instance $editor 'OnUndo'
        Write-Output "$file ($count) passed"
    }
} finally {
    if (Test-Path -LiteralPath $folder) { Remove-Item -LiteralPath $folder -Recurse -Force }
}
