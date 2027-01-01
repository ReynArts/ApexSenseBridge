param([string]$Tray = "$PSScriptRoot\..\build-win\Release\ApexSenseBridgeTray.exe")
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName PresentationFramework,PresentationCore,WindowsBase
$asm = [Reflection.Assembly]::LoadFrom((Resolve-Path -LiteralPath $Tray).Path)
$library = $asm.GetType('ApexSenseBridgeTray.Services.TriggerPresetLibrary', $true)
$pattern = $asm.GetType('ApexSenseBridgeTray.Services.TriggerPattern', $true)
function New-StudioObject([string]$Name) {
    [Activator]::CreateInstance($asm.GetType("ApexSenseBridgeTray.Services.$Name", $true), $true)
}
function Assert-Rejected([scriptblock]$Action) {
    try { & $Action } catch [IO.InvalidDataException], [InvalidOperationException] { return }
    throw "Invalid operation accepted: $Action"
}

$path = Join-Path ([IO.Path]::GetTempPath()) ("presets-" + [Guid]::NewGuid().ToString('N') + ".json")
try {
    $items = $library::Load($path)
    if ($items.Count) { throw 'New library must be empty' }
    $card = New-StudioObject UserTriggerPreset
    $card.Name = 'Burst ' + [char]0x42F
    $card.BaseId = 'weapon:machinegun'
    $card.Strength = 115
    $card.StartRaw = 92
    $card.Rate = 1
    $items.Add($card)
    $library::Save($path, $items)

    $source = New-StudioObject TriggerKickdownProfile
    $source.Game = 'source.exe'
    $source.Global = $true
    $source.VibrationBoostPercent = 180
    $source.VibrationSegments.Add((New-StudioObject TriggerVibrationSegment))
    $source.Effects.Add((New-StudioObject TriggerEffectItem))
    $source.WeaponPresets.Add((New-StudioObject TriggerWeaponPresetEffect))
    $source.VibrationSegments[0].Curve = 'pulsation'
    $source.Effects[0].EndPercent = 90
    $source.WeaponPresets[0].EndRaw = 170
    $source.WeaponPresets[0].Preset = 'lmg'
    $source.WeaponPresets[0].PeriodPercent = 150
    $source.VibrationSegments[0].PressOnly = $true
    $source.Effects[0].PressOnly = $true
    $source.WeaponPresets[0].PressOnly = $true
    $full = New-StudioObject UserTriggerPreset
    $full.Pattern = $pattern::Capture($source)
    $source.VibrationSegments[0].Frequency = 120
    $full.Name = $card.Name.ToLowerInvariant()
    $items.Add($full)
    Assert-Rejected { $library::Save($path, $items) }
    $full.Name = 'Full'
    $library::Save($path, $items)
    if ($library::Load("$path.bak").Count -ne 1) { throw 'Backup missing or incorrect' }
    $saved = $library::Load($path)
    if ($saved.Count -ne 2 -or $saved[0].Name -cne $card.Name -or $saved[0].Rate -ne 1 -or
        $saved[0].Strength -ne 115 -or $saved[0].StartRaw -ne 92) { throw 'Card did not round-trip' }
    if ([IO.File]::ReadAllText($path).Contains($source.Game)) { throw 'Saved source game' }

    $target = New-StudioObject TriggerKickdownProfile
    $target.Game = 'target.exe'
    $target.Id = 'abc'
    $target.Mask = 77
    $target.EffectId = '123'
    $target.Name = 'Brake'
    $target.SourceSide = 'lt'
    $result = $saved[1].Pattern.ApplyTo($target)
    if ($result.Global -or !$result.VibrationSegments[0].PressOnly -or !$result.Effects[0].PressOnly -or
        !$result.WeaponPresets[0].PressOnly) { throw 'Incorrect press-only flags or global assignment' }
    if ($result.VibrationSegments[0].Curve -ne 'pulsation' -or
        $result.Effects[0].EndPercent -ne 90 -or $result.WeaponPresets[0].EndRaw -ne 170 -or
        $result.WeaponPresets[0].PeriodPercent -ne 150) {
        throw 'Lost custom ranges on preset round trip'
    }
    foreach ($key in 'Game','Id','EffectId','Name','SourceSide','Mask') {
        if ($result.$key -cne $target.$key) { throw "Changed $key" }
    }
    if ($result.Frequency -ne 85 -or $result.VibrationBoostPercent -ne 180 -or
        $result.Effects.Count -ne 1 -or $result.WeaponPresets.Count -ne 1 -or
        $target.Effects.Count -ne 0) { throw 'Incorrect pattern application' }
    $result.Effects[0].PositionPercent = 55
    if ($saved[1].Pattern.Clicks[0].PositionPercent -eq 55) { throw 'Shared effect reference' }
    $rhythm = $asm.GetType('ApexSenseBridgeTray.Services.VibrationRhythm', $true)
    foreach ($bad in '12:1:1;100:150;25:85','96:1:0;0:40','96:1:1;30:50;10:181','96:1:1;101:80;10:100') {
        if ($null -ne $rhythm::Parse($bad)) { throw 'Invalid rhythm accepted' }
    }
    $code = '88:0:1;100:95;0:75;65:115;0:50'
    $flat = New-StudioObject TriggerVibrationSegment
    $flat.NormalizedPower = $true
    $flat.MediumPercent = 73
    $flat.Rhythm = $rhythm::Parse($code)
    $saved[1].Pattern.Bands.Add($flat)
    $library::Save($path, $saved)
    $test = $library::Load($path)[1].Pattern.ApplyTo($target)
    if (!$test.VibrationSegments[1].NormalizedPower -or $test.VibrationSegments[1].MediumPercent -ne 73 -or
        $test.VibrationSegments[0].NormalizedPower) { throw 'Lost preset strength units' }
    $test.VibrationSegments[1].Rhythm.Resize(8)
    if ($test.VibrationSegments[1].Rhythm.Levels[4] -ne 100 -or
        $saved[1].Pattern.Bands[1].Rhythm.Encode() -ne $code) { throw 'Independent band rhythm lost or aliased' }
    $saved[1].Pattern.Bands.RemoveAt(1)
    $saved[1].Pattern.Rhythm = $rhythm::Parse($code)
    $saved[1].Pattern.VibrationOnly = $true
    $saved[1].Pattern.Bands[0].Curve = ''
    $library::Save($path, $saved)
    $loaded = $library::Load($path)
    $copy = $loaded[1].Pattern.ApplyTo($result)
    if ($copy.VibrationSegments.Count -ne 2 -or $copy.VibrationSegments[1].Curve -ne 'pulsation') {
        throw 'Applying a vibration removed the mode lane'
    }
    if ($copy.Rhythm.Encode() -ne $code -or $copy.Effects[0].PositionPercent -ne 55 -or
        $copy.VibrationBoostPercent -ne 180 -or $copy.WeaponPresets.Count -ne 1) { throw 'Rhythm changed existing effects' }
    $copy.Rhythm.Levels[0] = 50
    if ($loaded[1].Pattern.Rhythm.Levels[0] -ne 100) { throw 'Shared rhythm data' }
    $saved[1].Pattern.Rhythm = $null
    $saved[1].Pattern.VibrationOnly = $false
    $target.Mode = 0x25
    Assert-Rejected { $saved[1].Pattern.ApplyTo($target) }
    $saved[1].Pattern.Bands.Clear()
    if ($saved[1].Pattern.ApplyTo($target).Mode -ne 0x25) { throw 'Weapon mode lost' }
    $saved.RemoveAt(1)
    $library::Save($path, $saved)
    $saved[0].Strength = 500
    Assert-Rejected { $library::Save($path, $saved) }
    if ($library::Load($path).Count -ne 1) { throw 'Delete failed' }
    $card = $library::Load($path)[0]
    $card.BaseId = 'mode:bow'
    $card.ModeStart = 21
    $card.FrequencyHz = 93
    $saved[0] = $card
    $library::Save($path, $saved)
    $mode = $library::Load($path)[0]
    if ($mode.ModeStart -ne 21 -or $mode.FrequencyHz -ne 93) { throw 'Lost mode settings' }
    [IO.File]::WriteAllText($path, '[{"Name":"x","BaseId":"unknown"}]')
    Assert-Rejected { $library::Load($path) }
    Write-Output 'Trigger preset library passed'
} finally {
    foreach ($file in $path, "$path.bak") {
        if (Test-Path -LiteralPath $file) { Remove-Item -LiteralPath $file }
    }
}
