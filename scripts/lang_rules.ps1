<#
.SYNOPSIS
The release's rule for a language pack's game.tsv (docs/L10N.md 2); dot-sourced by package_windows.ps1 and release.ps1.

.DESCRIPTION
A package carries lang/<code>/game.tsv only as the DW4_PC fan translation in the shipped form (dw4_l10n ship): its first
line names the DW4_PC fan translation, its header row is exactly "id, english_hash, translation, flags", every row has
these columns and no more (an english_hash of 16 lowercase hex digits, no English text, no notes), no comment follows
the header row, and its bytes are those of the file committed in data/lang/<code>/game.tsv. A full catalog (an English
column, notes: a translator's local file, the official text a player imports from their own disc) is refused, and so
is any game.tsv that is not the committed one. tests/test_lang_rules.py runs the rule on made-up files.
#>

# The problems of a game.tsv's bytes against the shipped form (none: it is one).
function Get-ShippedCatalogProblems([byte[]]$Bytes, [string]$Name = 'game.tsv') {
    $problems = New-Object System.Collections.Generic.List[string]
    $utf8 = New-Object System.Text.UTF8Encoding($false, $true)
    try { $text = $utf8.GetString($Bytes) } catch { return @("$Name`: not UTF-8") }
    if ($text.Length -gt 0 -and $text[0] -eq [char]0xFEFF) { $text = $text.Substring(1) }
    $lines = @($text.Split("`n") | ForEach-Object { $_.TrimEnd("`r") })
    if ($lines.Count -eq 0 -or $lines[0] -cnotmatch '^# DW4_PC .*fan translation') {
        $problems.Add("$Name`: the first line does not name the DW4_PC fan translation")
    }
    $header = $false
    $rows = 0
    for ($i = 0; $i -lt $lines.Count; $i++) {
        $line = $lines[$i]
        if ($line.Trim().Length -eq 0) { continue }
        $where = "$Name line $($i + 1)"
        if ($line.StartsWith('#')) {
            if ($header) { $problems.Add("$where`: a comment after the header row (the shipped form has none)") }
            continue
        }
        if (-not $header) {
            if ($line -cne "id`tenglish_hash`ttranslation`tflags") {
                $problems.Add("$where`: the header row is not 'id, english_hash, translation, flags' (an English column: not the shipped form)")
                break
            }
            $header = $true
            continue
        }
        $columns = $line.Split("`t")
        if ($columns.Count -gt 4) { $problems.Add("$where`: more than four columns (English text or notes)"); continue }
        if ($columns.Count -lt 3) { $problems.Add("$where`: fewer than three columns"); continue }
        if ($columns[0] -cnotmatch '^(|[A-Za-z0-9_]+/[A-Za-z0-9_]+|db:[A-Za-z0-9_]+:[0-9]+:[A-Za-z0-9_]+)$') { $problems.Add("$where`: an id the engine does not know") }
        if ($columns[1] -cnotmatch '^[0-9a-f]{16}$') { $problems.Add("$where`: no english_hash (16 lowercase hex digits) in the second column") }
        if ($columns[2].Trim().Length -eq 0) { $problems.Add("$where`: an empty translation") }
        if ($columns.Count -eq 4 -and $columns[3] -cnotmatch '^(squeeze=(0\.9[0-9]|1\.00))?$') { $problems.Add("$where`: flags other than one squeeze=") }
        $rows++
    }
    if (-not $header) { $problems.Add("$Name`: no header row") }
    elseif ($rows -eq 0) { $problems.Add("$Name`: no rows") }
    return $problems.ToArray()
}

# The problems of a packaged game.tsv: the shipped form, and the very bytes of the committed file (-Committed, read from
# data/lang/<code>/game.tsv of a checkout whose copy git reports unchanged).
function Test-PackagedCatalog([byte[]]$Bytes, [byte[]]$Committed, [string]$Name) {
    $problems = @(Get-ShippedCatalogProblems $Bytes $Name)
    if ($null -eq $Committed) { return @($problems + "$Name`: no game.tsv is committed for this pack") }
    $sha = [System.Security.Cryptography.SHA256]::Create()
    $same = $Bytes.Length -eq $Committed.Length -and
        [System.BitConverter]::ToString($sha.ComputeHash($Bytes)) -eq [System.BitConverter]::ToString($sha.ComputeHash($Committed))
    $sha.Dispose()
    if (-not $same) {
        $problems += "$Name`: not the committed data/lang file (only the committed fan translation ships)"
    }
    return $problems
}

# The problems of a packaged lang/pal_map.tsv (the PAL import's map, docs/L10N_PS2.md 8): every line a comment, a
# known header line or a map row of places, positions, flags and hashes (tools/l10n/pal_map.py check_map: no text of
# the disc), and the very bytes of the committed data/lang/pal_map.tsv.
function Test-PackagedPalMap([byte[]]$Bytes, [byte[]]$Committed, [string]$Name) {
    $problems = New-Object System.Collections.Generic.List[string]
    $utf8 = New-Object System.Text.UTF8Encoding($false, $true)
    try { $text = $utf8.GetString($Bytes) } catch { return @("$Name`: not UTF-8") }
    $place = '(db:[A-Za-z0-9_]+:[0-9]+:[A-Z]+|[a-z0-9_]+/[A-Za-z0-9_]+)'
    $part = "(w[sb]*|d[0-9]+\.[0-9]+@$place)"
    $edit = "[0-9]+,[0-9]+(,$part)+"
    $row = "^row\t(de|es|it)\t(|[a-z0-9_]+/[A-Za-z0-9_]+)\t[0-9a-f]{16}\t(fan|$place)\t([0-9a-f]{16}|-)\t(|$edit( $edit)*)\t(-|squeeze=0\.[0-9][0-9]|)\t([0-9a-f]{16}|-)\t([0-9a-f]{16}|-|=)$"
    $lines = $text.Split("`n")
    for ($i = 0; $i -lt $lines.Count; $i++) {
        $line = $lines[$i]
        if ($line.Length -eq 0 -or $line.StartsWith('#')) { continue }
        if ($line -cmatch $row -or $line -ceq "row`tlang`tid`tenglish_hash`tsource`tbase_hash`tedits`tflags`tresult_hash`tps2_english_hash") { continue }
        if ($line -cmatch '^(revision\t[0-9a-f]{1,64}|disc\t[A-Z]{4}_[0-9]{3}\.[0-9]{2}|dbstage\t[a-z0-9_]+|fan\t(de|es|it)\t[0-9a-f]{64})$') { continue }
        if ($line -cmatch '^language\t(de\tde-pal\tDeutsch \(PAL\)|es\tes-pal\tEspa\u00f1ol \(PAL\)|it\tit-pal\tItaliano \(PAL\))\t[a-z]{3}\t[0-9]+\t[0-9a-f]{64}$') { continue }
        $problems.Add("$Name line $($i + 1)`: not a line of the PAL map (places, positions and hashes only)")
        if ($problems.Count -ge 5) { break }
    }
    $sha = [System.Security.Cryptography.SHA256]::Create()
    $same = $null -ne $Committed -and $Bytes.Length -eq $Committed.Length -and
        [System.BitConverter]::ToString($sha.ComputeHash($Bytes)) -eq [System.BitConverter]::ToString($sha.ComputeHash($Committed))
    $sha.Dispose()
    if (-not $same) { $problems.Add("$Name`: not the committed data/lang/pal_map.tsv") }
    return $problems.ToArray()
}

# Is this game.tsv in the shipped form (its header row names english_hash)? A file that is not, beside an installed
# game, is a player's or translator's own catalog: install_dist.ps1 keeps it (as the Android app does).
function Test-ShippedHeader([byte[]]$Bytes) {
    $text = [System.Text.Encoding]::UTF8.GetString($Bytes)
    foreach ($line in $text.Split("`n")) {
        $line = $line.TrimEnd("`r").TrimStart([char]0xFEFF)
        if ($line.Trim().Length -eq 0 -or $line.StartsWith('#')) { continue }
        $columns = $line.Split("`t")
        return ($columns.Count -gt 1 -and $columns[0].Trim() -ceq 'id' -and $columns[1].Trim() -ceq 'english_hash')
    }
    return $false
}
