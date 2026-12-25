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

# The newest release below $Release that players got, by the committed notes in $Folder (docs\changelog): every release
# has its <release>.txt there, and one that was never published says "NEVER RELEASED: " in its second line. '' when there
# is none.
function Get-LastPublishedRelease([string]$Folder, [string]$Release) {
    $found = foreach ($file in Get-ChildItem -LiteralPath $Folder -Filter '*.txt' -File) {
        if ($file.BaseName -notmatch '^\d+\.\d+\.\d+$' -or [version]$file.BaseName -ge [version]$Release) { continue }
        $second = [string](@(Get-Content -LiteralPath $file.FullName -Encoding UTF8 -TotalCount 2)[1])
        if ($second -cmatch '^NEVER RELEASED: ') { continue }
        [version]$file.BaseName
    }
    $newest = @($found | Sort-Object -Descending | Select-Object -First 1)
    if ($newest.Count -eq 0) { return '' }
    return [string]$newest[0]
}
