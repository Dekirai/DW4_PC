# The release notes' first line (docs/RELEASE.md, "One release"), dot-sourced by scripts\release.ps1 and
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

# Whether the notes are a server-only release's (docs/RELEASE.md, "A server-only release", 0.2.5): their second line
# starts with "SERVER ONLY: ". Such a release took its number with the server zip alone (no manifest.json, its zip in
# the dist\ of whichever checkout built it), so release.ps1 refuses that number for a client release.
function Test-ServerOnlyNotes([string]$Text) {
    $lines = @($Text.TrimStart([char]0xFEFF) -split "`r?`n", 3)
    return ($lines.Count -ge 2 -and $lines[1].StartsWith('SERVER ONLY: ', [StringComparison]::Ordinal))
}
