param(
    [string]$TrayAssembly = (Join-Path (Split-Path -Parent $PSScriptRoot) "build-win\Release\ApexSenseBridgeTray.exe")
)

# Issue #29: the home shelf leads with the latest catalogue additions.
$ErrorActionPreference = "Stop"
if ([Threading.Thread]::CurrentThread.ApartmentState -ne "STA") {
    throw "Run this WPF regression test with Windows PowerShell -STA."
}
$TrayAssembly = (Resolve-Path -LiteralPath $TrayAssembly).Path
Add-Type -AssemblyName PresentationFramework, PresentationCore, WindowsBase
$trayResourceAssembly = [Reflection.Assembly]::LoadFrom($TrayAssembly)
[System.Windows.Application]::ResourceAssembly = $trayResourceAssembly
$app = New-Object ApexSenseBridgeTray.App
$app.InitializeComponent()
[ApexSenseBridgeTray.Common.LocalizationManager]::Initialize("en")
[ApexSenseBridgeTray.Common.ThemeManager]::Initialize()
$flags = [Reflection.BindingFlags]"Instance,NonPublic"
$windowType = [ApexSenseBridgeTray.GameListWindow]
$managerType = [ApexSenseBridgeTray.Services.EngineSessionManager]
$serviceType = [ApexSenseBridgeTray.Services.CloudGameListService]

function New-Catalog([object[]]$games) {
    $service = New-Object ApexSenseBridgeTray.Services.CloudGameListService
    [string]$json = (@{ games = $games } | ConvertTo-Json -Depth 4 -Compress)
    if (-not $serviceType.GetMethod("ParseAndLoadJson", $flags).Invoke($service, [object[]]@([string]$json))) { throw "Catalogue rejected" }
    return $service
}
function Game([string]$title, [string]$added) {
    $g = [ordered]@{ title = $title; normalized = ($title.ToLowerInvariant() -replace '[^a-z0-9]', ''); adaptiveTriggers = $true; hapticFeedback = $true }
    if ($added) { $g.addedAt = $added }
    return $g
}
function Day([int]$daysAgo) { [DateTime]::UtcNow.Date.AddDays(-$daysAgo).ToString("yyyy-MM-dd") }

$count = 0
$windows = New-Object System.Collections.ArrayList
try {
    $games = @()
    foreach ($i in 1..10) { $games += Game "Initial $i" (Day 120) }
    $games += Game "Fresh Arrival" (Day 2)
    $games += Game "Same Day B" (Day 5)
    $games += Game "Same Day A" (Day 5)
    $games += Game "Older Addition" (Day 45)
    $games += Game "Excluded Addition" (Day 1)
    $settings = New-Object ApexSenseBridgeTray.Models.TraySettings
    $settings.ExcludedGames.Add("excludedaddition")
    $manager = New-Object ApexSenseBridgeTray.Services.EngineSessionManager
    $window = New-Object ApexSenseBridgeTray.GameListWindow -ArgumentList @((New-Catalog $games), $settings, $null, $manager, $null, $null, "dashboard")
    [void]$windows.Add([pscustomobject]@{ Window = $window; Manager = $manager })
    $windowType.GetField("controllerDetection", $flags).GetValue($window).Dispose()
    $shelf = @($windowType.GetField("dashboardFeaturedGames", $flags).GetValue($window))

    $titles = @($shelf | ForEach-Object { $_.Title })
    $expectedHead = @("Fresh Arrival", "Same Day A", "Same Day B", "Older Addition")
    if (($titles[0..3] -join "|") -ne ($expectedHead -join "|")) { throw "Additions are not newest first: $($titles -join ', ')" }
    $count++
    if ($titles -contains "Excluded Addition") { throw "Excluded games must not be featured" }
    $count++
    if ($shelf.Count -ne 14 -or $titles[4] -notlike "Initial *") { throw "The shelf was not completed with the regular selection" }
    $count++
    $flagsByTitle = @{}; $shelf | ForEach-Object { $flagsByTitle[$_.Title] = $_.IsRecentlyAdded }
    if (-not $flagsByTitle["Fresh Arrival"] -or -not $flagsByTitle["Same Day A"]) { throw "Recent additions lack the New badge" }
    if ($flagsByTitle["Older Addition"]) { throw "Additions older than 30 days keep the New badge" }
    if ($flagsByTitle["Initial 1"]) { throw "The initial import must not be flagged as new" }
    $count++
    if ($windowType.GetField("TxtShelfTitle", $flags).GetValue($window).Text -ne "Recently added") { throw "Shelf title does not announce additions" }
    $count++

    # Catalogue without dates (older cache): regular featured shelf and title.
    $undated = @(); foreach ($i in 1..6) { $undated += Game "Plain $i" $null }
    $manager2 = New-Object ApexSenseBridgeTray.Services.EngineSessionManager
    $window2 = New-Object ApexSenseBridgeTray.GameListWindow -ArgumentList @((New-Catalog $undated), (New-Object ApexSenseBridgeTray.Models.TraySettings), $null, $manager2, $null, $null, "dashboard")
    [void]$windows.Add([pscustomobject]@{ Window = $window2; Manager = $manager2 })
    $windowType.GetField("controllerDetection", $flags).GetValue($window2).Dispose()
    $shelf2 = @($windowType.GetField("dashboardFeaturedGames", $flags).GetValue($window2))
    if ($shelf2.Count -ne 6 -or ($shelf2 | Where-Object { $_.IsRecentlyAdded })) { throw "Undated catalogue shelf is wrong" }
    if ($windowType.GetField("TxtShelfTitle", $flags).GetValue($window2).Text -ne "Certified games") { throw "Undated catalogue title is wrong" }
    $count++

    # No shelf collection or image requests on startup or catalogue refresh.
    $hidden = New-Object ApexSenseBridgeTray.Models.TraySettings
    $hidden.HideRecentGames = $true
    foreach ($game in $games) { $game.iconUrl = "https://example.invalid/shelf.png" }
    $manager3 = New-Object ApexSenseBridgeTray.Services.EngineSessionManager
    $window3 = New-Object ApexSenseBridgeTray.GameListWindow -ArgumentList @((New-Catalog $games), $hidden, $null, $manager3, $null, $null, "dashboard")
    [void]$windows.Add([pscustomobject]@{ Window = $window3; Manager = $manager3 })
    $windowType.GetField("controllerDetection", $flags).GetValue($window3).Dispose()
    $hiddenShelf = $windowType.GetField("dashboardFeaturedGames", $flags).GetValue($window3)
    $hostPanel = $windowType.GetField("ShelfHost", $flags).GetValue($window3)
    foreach ($refresh in $false, $true) {
        if ($refresh) { $windowType.GetMethod("LoadGames", $flags).Invoke($window3, $null) }
        if ($hiddenShelf.Count -or $hostPanel.Visibility -ne "Collapsed") { throw "Hidden shelf was populated" }
        $items = $windowType.GetField("allGameViewModels", $flags).GetValue($window3)
        if (!$items[0].IconUrl) { throw "Missing test cover URL" }
        foreach ($item in $items) {
            if ($item.CoverImage -or $item.GetType().GetField("coverRequested", $flags).GetValue($item)) { throw "Hidden shelf requested a cover" }
        }
        $count++
    }
    foreach ($item in $items) { $item.Game.IconUrl = "" }
    $hidden.HideRecentGames = $false
    $rebuild = $windowType.GetMethod("RebuildDashboardShelf", $flags)
    $rebuild.Invoke($window3, [object[]]@($items[0].AddedAt))
    if ($hiddenShelf.Count -ne 14 -or $hostPanel.Visibility -ne "Visible") { throw "Shelf did not return" }
    $hidden.HideRecentGames = $true
    $rebuild.Invoke($window3, [object[]]@($items[0].AddedAt))
    if ($hiddenShelf.Count -or $hostPanel.Visibility -ne "Collapsed") { throw "Shelf was not released" }
    $count++

    $scene = $windowType.GetField("SeasonArt", $flags).GetValue($window3)
    foreach ($mode in "Off", "Spring", "Summer", "Autumn", "Winter", "Auto") {
        $hidden.SeasonalTheme = $mode
        $windowType.GetMethod("InitializeSeasonPicker", $flags).Invoke($window3, $null)
        if ($mode -eq "Off") {
            if ($scene.Source -or $scene.Visibility -ne "Collapsed") { throw "Season art remained enabled" }
        } elseif (!$scene.Source.IsFrozen -or $scene.Visibility -ne "Visible") { throw "Missing static artwork for $mode" }
        $count++
    }
    $months = @("Winter","Winter","Spring","Spring","Spring","Summer","Summer","Summer","Autumn","Autumn","Autumn","Winter")
    foreach ($month in 1..12) {
        $windowType.GetMethod("ApplySeason", $flags).Invoke($window3, [object[]]@($month))
        if ($windowType.GetField("appliedSeason", $flags).GetValue($window3) -ne $months[$month-1]) { throw "Wrong season in month $month" }
    }
    $count++
    # Use the same identity format as the engine, without talking to HID or saving preferences.
    $detection = $windowType.GetField("controllerDetection", $flags).GetValue($window3)
    $parseType = $detection.GetType().GetMethod("ParseDeviceType", [Reflection.BindingFlags]"NonPublic,Static")
    $deviceType = $detection.GetType().GetField("currentDeviceType", $flags)
    $model = $windowType.GetField("lastControllerStatus", $flags)
    $applied = $windowType.GetField("appliedSeason", $flags)
    $choose = $windowType.GetMethod("InitializeSeasonPicker", $flags)
    $preview = $windowType.GetField("ThemeController", $flags).GetValue($window3)
    $hero = $windowType.GetField("ImgDashboardController", $flags).GetValue($window3)
    $standard = $window3.FindResource("PlayStationBlue")
    $themes = @{ 152 = "PhantomBladeZero"; 153 = "AngelsOfDelusion"; 129 = "Evangelion";
                 133 = "Wuchang"; 135 = "GenshinImpact"; 136 = "DragonBallZ" }
    foreach ($id in $themes.Keys) {
        $isPro = $id -gt 150
        $desc = if ($isPro) { "Apex 6 Pro (k6, DeviceType $id, features 0x9F)" } else { "Apex 5 (k5, DeviceType $id)" }
        $model.SetValue($window3, $(if ($isPro) { "apex6" } else { "apex5" }))
        $deviceType.SetValue($detection, $parseType.Invoke($null, @("Verified: $desc")))
        $hidden.SeasonalTheme = "Auto"
        $choose.Invoke($window3, $null)
        if ($applied.GetValue($window3) -ne $themes[$id] -or !$scene.Source.IsFrozen -or !$preview.Source -or
            $hero.Source -ne $preview.Source -or $hidden.SeasonalTheme -ne "Auto") { throw "Auto theme failed for $id" }
        $count++
        $hidden.SeasonalTheme = $themes[$id]
        $model.SetValue($window3, "disconnected")
        $deviceType.SetValue($detection, 0)
        $choose.Invoke($window3, $null)
        if ($applied.GetValue($window3) -ne $themes[$id] -or $hero.Source -or !$preview.Source) {
            throw "Manual theme failed without hardware for $id"
        }
        $count++
    }
    $hidden.SeasonalTheme = "Auto"
    $model.SetValue($window3, "apex5")
    $deviceType.SetValue($detection, 134)
    $choose.Invoke($window3, $null)
    if ($preview.Source -or $window3.FindResource("PlayStationBlue") -ne $standard -or
        $applied.GetValue($window3) -ne $months[(Get-Date).Month - 1]) { throw "Unknown edition did not restore seasonal colors" }
    $count++
    Write-Output "PASS: $count dashboard scenarios; no user settings written."
} finally {
    foreach ($pair in $windows) {
        $pair.Window.Close()
        ([Threading.Timer]$managerType.GetField("healthTimer", $flags).GetValue($pair.Manager)).Dispose()
    }
    $app.Shutdown()
}
