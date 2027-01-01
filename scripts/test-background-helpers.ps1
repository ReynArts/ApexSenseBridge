param([string]$Directory = (Join-Path $PSScriptRoot "..\build-win\Release"))

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath $Directory).Path
$roles = @('', 'Recovery')
$descriptions = foreach ($role in $roles) {
    $file = Get-Item -LiteralPath (Join-Path $root "ApexSenseBridge$role.exe")
    if (!$file.VersionInfo.FileDescription) { throw "No description for $role" }
    $file.VersionInfo.FileDescription
}
if (@($descriptions | Sort-Object -Unique).Count -ne $roles.Count) { throw "Ambiguous process descriptions" }

# Simulate a clean engine exit without the launcher setting Stop. Use unique
# events and a disposable owner that never accesses HidHide or a controller.
foreach ($role in 'Recovery', '') {
    $token = [Guid]::NewGuid().ToString('N')
    $stop = [Threading.EventWaitHandle]::new($false, 'ManualReset', "Local\ApexSenseBridge.Session.$token.Stop")
    $finish = [Threading.EventWaitHandle]::new($false, 'ManualReset', "Local\ASB.OwnerTest.$token")
    $owner = $null
    $watch = $null
    try {
        $command = "[Threading.EventWaitHandle]::OpenExisting('Local\ASB.OwnerTest.$token').WaitOne(10000) | Out-Null"
        $encoded = [Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes($command))
        $owner = Start-Process powershell.exe -WindowStyle Hidden -PassThru -ArgumentList "-NoProfile -EncodedCommand $encoded"
        $watch = Start-Process (Join-Path $root "ApexSenseBridge$role.exe") -WindowStyle Hidden -PassThru -ArgumentList "hidhide-watchdog $($owner.Id) $token"
        if ($watch.WaitForExit(300)) { throw "Recovery exited before owner" }
        [void]$finish.Set()
        if (!$owner.WaitForExit(5000) -or $owner.ExitCode -ne 0) { throw "Owner fixture failed" }
        if (!$watch.WaitForExit(3000)) { throw "Orphan recovery process after engine exit" }
        if ($watch.ExitCode -ne 0 -or $stop.WaitOne(0)) { throw "Incorrect watchdog exit" }
    } finally {
        [void]$finish.Set()
        if ($watch -and !$watch.HasExited) { Stop-Process -InputObject $watch }
        if ($watch) { $watch.Dispose() }
        if ($owner) { $owner.Dispose() }
        $stop.Dispose()
        $finish.Dispose()
    }
}
Write-Output "PASS: distinct process descriptions, helper dispatch and watchdog cleanup (dedicated and fallback)."
