# The release notes (docs/RELEASE.md, "One release"), dot-sourced by scripts\release.ps1 and
# tests/test_release_notes.py: docs\changelog\<release>.txt starts with "Changelog (<date>) - DW4_PC <release>". The
# committed draft names any date there (the placeholder dd.mm.yyyy, or the day it was written); the release run writes
# the day of the run itself, so the date players read in CHANGELOG_<release>.txt is the release's, and no commit is
# needed for it (the run wants a clean tree).

# Why the notes' first line is not "Changelog (<anything>) - DW4_PC <release>", or '' when it is.
function Get-ChangelogHeadProblem([string]$Text, [string]$Release) {
    $first = ($Text -split "`r?`n", 2)[0].TrimStart([char]0xFEFF)
    $pattern = '^Changelog \([^()]*\) - DW4_PC ' + [regex]::Escape($Release) + '$'
    if ($first -cnotmatch $pattern) { return "its first line is '$first', not 'Changelog (dd.mm.yyyy) - DW4_PC $Release'" }
    return ''
}

# The notes with $Date (dd.MM.yyyy) in their first line; every other line as it was (CRLF line ends, as the release
# folder's text files). Throws when the first line has not the form above.
function Set-ChangelogDate([string]$Text, [string]$Release, [datetime]$Date) {
    $problem = Get-ChangelogHeadProblem $Text $Release
    if ($problem) { throw "changelog: $problem" }
    $lines = @($Text.TrimStart([char]0xFEFF) -split "`r?`n")
    $lines[0] = "Changelog ($($Date.ToString('dd.MM.yyyy', [Globalization.CultureInfo]::InvariantCulture))) - DW4_PC $Release"
    return ($lines -join "`r`n")
}

# Whether the notes are a server-only release's (docs/RELEASE.md, "A server-only release"): their second line
# starts with "SERVER ONLY: ". Such a release took its number with the server zip alone (no manifest.json, its zip in
# the dist\ of whichever checkout built it), so release.ps1 refuses that number for a client release.
function Test-ServerOnlyNotes([string]$Text) {
    $lines = @($Text.TrimStart([char]0xFEFF) -split "`r?`n", 3)
    return ($lines.Count -ge 2 -and $lines[1].StartsWith('SERVER ONLY: ', [StringComparison]::Ordinal))
}

# The newest release below $Release that players got as a game, by the committed notes in $Folder (docs\changelog):
# every release has its <release>.txt there, a server-only one marks its second line "SERVER ONLY: " and one that was
# never published "NEVER RELEASED: ". '' when there is none.
function Get-LastPublishedRelease([string]$Folder, [string]$Release) {
    $found = foreach ($file in Get-ChildItem -LiteralPath $Folder -Filter '*.txt' -File) {
        if ($file.BaseName -notmatch '^\d+\.\d+\.\d+(\.\d+)?$' -or [version]$file.BaseName -ge [version]$Release) { continue }
        $second = [string](@(Get-Content -LiteralPath $file.FullName -Encoding UTF8 -TotalCount 2)[1])
        if ($second -cmatch '^(SERVER ONLY|NEVER RELEASED): ') { continue }
        [version]$file.BaseName
    }
    $newest = @($found | Sort-Object -Descending | Select-Object -First 1)
    if ($newest.Count -eq 0) { return '' }
    return [string]$newest[0]
}

# The changelog's line about the server package: what the server operator has to know about the order of the update.
# $MinimumProtocol and $MinimumClientVersion are the server's Play values; a game below either gets "Update required".
function Get-ServerPackageLine([string]$File, [string]$Sha256, [string]$GameVersion, [string]$MinimumClientVersion,
    [int]$Protocol, [int]$MinimumProtocol, [int]$PreviousProtocol) {
    $line = "* Server (the server operator's package, not a download for players): $File (SHA-256 $Sha256): "
    if ($PreviousProtocol -lt $MinimumProtocol -or [version]$MinimumClientVersion -ge [version]$GameVersion) {
        return $line + 'the server and these clients go together: older games get "Update required"'
    }
    if ($PreviousProtocol -eq $Protocol) {
        return $line + "games from $MinimumClientVersion on play with it; the online protocol stays $Protocol, so either side can be updated first"
    }
    return $line + "update it before the clients: it still admits older games (version $MinimumClientVersion or newer with online protocol $MinimumProtocol or newer), an older server refuses these clients"
}
