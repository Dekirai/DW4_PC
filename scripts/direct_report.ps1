# Summarize the last two-player visit in the newest online session. Output is
# strictly a fixed vocabulary and counters. Never copy log lines or paths.
[CmdletBinding()]
param([string]$LogPath = '.\saves\online.log')

$ErrorActionPreference = 'Stop'
$stamp = '^[0-9]{4}-[0-9]{2}-[0-9]{2} [0-9]{2}:[0-9]{2}:[0-9]{2}\.[0-9]{3} '
$sample = $stamp + 'direct v1 enabled=([01]) rollback=([01]) players=([0-4]) cookie=([01]) pairs=([0-3]) active=([0-3]) sent=([0-9]{1,10}) received=([0-9]{1,10}) used=([0-9]{1,10}) confirmed=([0-9]{1,10})$'
$begin = $stamp + '(?:---- online session: |mode [a-z_]+ -> sealed |barrier: decision )'
$windows = @()
try {
    foreach ($line in (Get-Content -LiteralPath $LogPath -Encoding UTF8)) {
        if ($line -cmatch $begin) {
            $windows = @()
            continue
        }
        if ($line -cnotmatch $sample) { continue }
        if ($Matches[3] -ne '2') {
            $windows = @()
            continue
        }
        $windows += [pscustomobject]@{
            enabled = [int]$Matches[1]
            rollback = [int]$Matches[2]
            cookie = [int]$Matches[4]
            pairs = [int]$Matches[5]
            active = [int]$Matches[6]
            sent = [long]$Matches[7]
            received = [long]$Matches[8]
            used = [long]$Matches[9]
            confirmed = [long]$Matches[10]
        }
        if ($windows.Count -gt 6) { $windows = $windows[-6..-1] }
    }
} catch {
    throw 'Could not read the local online log.'
}

$result = [ordered]@{
    result = 'insufficient'
    windows = $windows.Count
    enabledWindows = 0
    cookieWindows = 0
    pairedWindows = 0
    activeWindows = 0
    directWindows = 0
    padsSent = 0L
    padsReceived = 0L
    predictionsUsingPads = 0L
    confirmedSamples = 0L
}
foreach ($w in $windows) {
    if ($w.enabled -and $w.rollback) { $result.enabledWindows++ }
    if ($w.cookie) { $result.cookieWindows++ }
    if ($w.pairs -eq 1) { $result.pairedWindows++ }
    if ($w.active -eq 1) { $result.activeWindows++ }
    if ($w.active -eq 1 -and $w.pairs -eq 1 -and $w.sent -and $w.received -and $w.confirmed) {
        $result.directWindows++
    }
    $result.padsSent += $w.sent
    $result.padsReceived += $w.received
    $result.predictionsUsingPads += $w.used
    $result.confirmedSamples += $w.confirmed
}
if ($windows.Count -ge 4 -and $result.confirmedSamples) {
    if ($result.enabledWindows -ne $windows.Count) { $result.result = 'disabled-or-mixed-settings' }
    elseif ($result.directWindows -eq $windows.Count) { $result.result = 'direct' }
    elseif (!$result.activeWindows -and !$result.padsReceived) { $result.result = 'relay' }
    else { $result.result = 'mixed' }
}
$result | ConvertTo-Json
