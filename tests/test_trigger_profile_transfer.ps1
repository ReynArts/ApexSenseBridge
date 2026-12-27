param([string]$Tray = "$PSScriptRoot\..\build-win\Release\ApexSenseBridgeTray.exe")
# Run in Windows PowerShell after building the Tray. Only temporary INIs are used.
$ErrorActionPreference = 'Stop'
$assembly = [Reflection.Assembly]::LoadFrom((Resolve-Path -LiteralPath $Tray).Path)
$type = $assembly.GetType('ApexSenseBridgeTray.Services.TriggerStudioProfiles', $true)
$folder = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ('asb-transfer-' + [guid]::NewGuid().ToString('N')))
function Assert-Transfer($ok, $reason) {
    if (!$ok) { throw $reason }
}
try {
    $current = Join-Path $folder.FullName 'profiles.ini'
    $single = Join-Path $folder.FullName 'transfer.ini'
    $all = Join-Path $folder.FullName 'all.ini'
    $empty = $type::Load($current, $false)
    @'
[profile]
game=vodka.exe
name=Brake
effect_id=21 C0 03 00 00 44 09 00 00 00 00
global=1
side=lt
mode=0x21
mask=960
packed=155451392
vibration_segments=45:80:110:40:bow:down;85:100:100:90:resistance
vibration_rhythm=96:1:0;95:40;0:90;50:120;15:60
effects=22:soft:75:56:down

[profile]
game=vodka.exe
name=Gas
side=rt
mode=0x21
mask=128
weapon_presets=axe:4:204:95:100:245:down
vibration_segments=70:100:100:85:down
effects=

[profile]
game=other.exe
name=Other
mode=0x21
effects=
'@ | Set-Content -LiteralPath $current -Encoding UTF8
    $library = $type::Load($current, $false)
    $id = '21 C0 03 00 00 44 09 00 00 00 00'
    Assert-Transfer ($library.FindMatch('vodka.exe','lt',33,960,155451392,$id).Global) 'Missing source'
    Assert-Transfer ($null -eq $library.FindMatch('vodka.exe','lt',33,960,155451392,($id.Substring(0,30) + '01'))) 'Matched another ID'
    Assert-Transfer ($null -eq $library.FindMatch('third.exe','lt',33,960,155451392,$id)) 'Editing another game would overwrite source'
    $manager = $assembly.GetType('ApexSenseBridgeTray.Services.EngineSessionManager', $true)
    $proc = $manager.GetMethod('TriggerGameArgument',[Reflection.BindingFlags]'Static,NonPublic')
    $settings = [Activator]::CreateInstance($assembly.GetType('ApexSenseBridgeTray.Models.TraySettings',$true))
    $settings.TriggerStudioGameProcess = 'last.exe'
    Assert-Transfer ($proc.Invoke($null,@($settings,'game.exe')) -eq ' --trigger-game "game.exe"') 'Detected process ignored'
    Assert-Transfer ($proc.Invoke($null,@($settings,$null)) -eq ' --trigger-game "last.exe"') 'Manual process lost'
    $before = $library.ForGame('vodka.exe')[0].ToIniSection()
    Assert-Transfer ($library.Export($single,'vodka.exe','C:\Games\New Game.exe') -eq 2) 'Wrong count'
    $file = $type::Load($single, $false)
    Assert-Transfer ($file.Games.Count -eq 1 -and $file.Games[0] -eq 'New Game.exe') 'Export name'
    Assert-Transfer ($file.All[0].VibrationSegments.Count -eq 2 -and $file.All[1].WeaponPresets.Count -eq 1) 'Lost parameters'
    Assert-Transfer ($library.ForGame('vodka.exe').Count -eq 2) 'Source changed by export'
    $affected = $null
    $first = $empty.WithImport($file,'New Game.exe','New Game.exe',[ref]$affected)
    Assert-Transfer ($first.ForGame('New Game.exe').Count -eq 2 -and !$empty.HasProfiles) 'Import without recording'
    $copy = $library.WithImport($file,'New Game.exe','vodka-continued',[ref]$affected)
    Assert-Transfer ($affected.Count -eq 1 -and $affected[0] -eq 'vodka-continued.exe') 'Wrong destination'
    $copy.Save($current)
    $saved = $type::Load($current,$false)
    Assert-Transfer ($saved.ForGame('vodka-continued.exe').Count -eq 2) 'Retarget after reload'
    Assert-Transfer ($saved.ForGame('vodka-continued.exe')[0].Rhythm.Encode() -eq '96:1:0;95:40;0:90;50:120;15:60') 'Lost rhythm'
    $transferred = $saved.ForGame('vodka-continued.exe')
    Assert-Transfer ($first.ForGame('New Game.exe')[0].Global -and
        !$transferred[0].Global -and $saved.ForGame('vodka.exe')[0].Global) 'Duplicate global mapping'
    Assert-Transfer ($transferred[0].VibrationSegments[0].PressOnly -and
        !$transferred[0].VibrationSegments[1].PressOnly -and $transferred[0].Effects[0].PressOnly -and
        $transferred[1].VibrationSegments[0].PressOnly -and $transferred[1].WeaponPresets[0].PressOnly) 'Lost press-only flags'
    Assert-Transfer ($transferred[0].VibrationSegments[0].Curve -eq 'bow' -and
        $transferred[0].VibrationSegments[1].Curve -eq 'resistance' -and
        $transferred[0].Effects[0].EndPercent -eq 56 -and
        $transferred[1].WeaponPresets[0].EndRaw -eq 245) 'Lost range or curve'
    Assert-Transfer ($saved.ForGame('vodka.exe')[0].ToIniSection() -eq $before) 'Source changed by import'
    Assert-Transfer ($saved.ForGame('other.exe').Count -eq 1) 'Unrelated game changed'
    $replacement = $saved.WithImport($file,'New Game.exe','OTHER.EXE',[ref]$affected)
    Assert-Transfer ($replacement.ForGame('other.exe').Count -eq 2 -and $saved.ForGame('other.exe').Count -eq 1) 'Scoped replacement'
    # PowerShell coerces $null to an empty string in .NET string parameters.
    $none = [System.Management.Automation.Language.NullString]::Value
    Assert-Transfer ($saved.Export($all,$none,$none) -eq 5) 'Export all'
    $multiple = $type::Load($all,$false)
    $restored = $empty.WithImport($multiple,$none,$none,[ref]$affected)
    Assert-Transfer ($affected.Count -eq 3 -and $restored.All.Count -eq 5) 'Bulk transfer'
    $selected = $empty.WithImport($multiple,'other.exe','third.exe',[ref]$affected)
    Assert-Transfer ($selected.All.Count -eq 1 -and $selected.All[0].Name -eq 'Other') 'Combined multiple games'
    foreach ($value in @('', '.exe', 'bad*name.exe', 'C:\Games\', ("bad" + [char]10 + "name"))) {
        Assert-Transfer ($null -eq $type::ProcessName($value)) 'Invalid process accepted'
    }
    $zones = $transferred[1]
    $zones.VibrationBoostPercent = 350
    $zones.VibrationSegments.Add($zones.VibrationSegments[0].Clone())
    $zones.VibrationSegments[0].StartPercent = 10
    $zones.VibrationSegments[0].EndPercent = 50
    $zones.VibrationSegments[0].Rhythm = $transferred[0].Rhythm.Clone()
    $zones.VibrationSegments[1].Rhythm = $transferred[0].Rhythm.Clone()
    $zones.VibrationSegments[1].Rhythm.Levels[0] = 77
    $zones.VibrationSegments[1].Rhythm.StepMs = 64
    $saved.Upsert($zones)
    $saved.Save($current)
    $roundTrip = $type::Load($current, $false).ForGame('vodka-continued.exe')[1]
    Assert-Transfer ($roundTrip.VibrationBoostPercent -eq 350 -and !$roundTrip.Rhythm -and
        $roundTrip.VibrationSegments[0].PressOnly -and
        $roundTrip.VibrationSegments[0].Rhythm.Encode() -eq '96:1:0;95:40;0:90;50:120;15:60' -and
        $roundTrip.VibrationSegments[1].Rhythm.Encode() -eq '64:1:0;77:40;0:90;50:120;15:60') 'Independent zone rhythms lost'
    # The unit is explicit so old 100 and new 100% cannot be confused.
    $power = $assembly.GetType('ApexSenseBridgeTray.Services.VibrationPower',$true)
    Assert-Transfer ($power::Display(100,$false,100,33,85) -eq 21 -and
        $power::Display(400,$false,100,33,85) -eq 83 -and
        $power::Display(165,$false,200,33,85) -eq 69 -and
        $power::Display(95,$false,100,33,85) -eq 20 -and
        $power::Display(50,$true,200,33,85) -eq 50) 'Incorrect displayed power'
    $zones.VibrationSegments[0].NormalizedPower = $true
    $zones.VibrationSegments[0].MediumPercent = 100
    $zones.VibrationSegments[1].MediumPercent = 165
    $zones.VibrationBoostPercent = 200
    $saved.Upsert($zones)
    $saved.Save($current)
    $saved = $type::Load($current, $false)
    $mixed = $saved.ForGame('vodka-continued.exe')[1]
    Assert-Transfer ($mixed.NormalizedPower -and $mixed.VibrationSegments[0].NormalizedPower -and
        !$mixed.VibrationSegments[1].NormalizedPower -and $mixed.VibrationSegments[1].MediumPercent -eq 165 -and
        $mixed.ToIniSection().Contains('10:50:100%:85:down@') -and
        $mixed.ToIniSection().Contains('70:100:165:85:down@')) 'Mixed strength units lost'
    foreach ($value in 0,1,50,99,100) {
        $mixed.VibrationSegments.Clear()
        $mixed.VibrationSegmentsSpecified = $false
        $mixed.MediumPercent = $value
        $saved.Upsert($mixed)
        $saved.Save($current)
        $one = $type::Load($current,$false).ForGame('vodka-continued.exe')[1]
        Assert-Transfer ($one.NormalizedPower -and $one.VibrationSegments[0].NormalizedPower -and
            $one.MediumPercent -eq $value -and $one.ToIniSection().Contains("medium=$value%")) 'Single zone power lost'
    }
    Add-Content -LiteralPath $single -Value "[profile]" -Encoding UTF8
    $hash = (Get-FileHash -LiteralPath $single).Hash
    $null = $type::Load($single,$false)
    Assert-Transfer ((Get-FileHash -LiteralPath $single).Hash -eq $hash) 'Input file rewritten'
    Write-Output 'Trigger profile transfer passed'
} finally {
    foreach ($path in @($single,$all,$current)) {
        if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path }
    }
    Remove-Item -LiteralPath $folder.FullName
}
