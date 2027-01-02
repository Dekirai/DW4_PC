<#
.SYNOPSIS
Builds the Windows release zip DW4_PC-<Version>-windows-x64.zip and its SHA-256.

.DESCRIPTION
Configures and builds the release game in -BuildDirectory (Release, DW4_ONLINE_DEV=OFF, no tests, the Windows program
without a console window), installs it with "cmake --install" into a fresh staging folder, checks the content rules and
writes the zip and <zip>.sha256 into -OutputDirectory (docs/DEVELOPMENT.md "Release packages").

The content rules: exactly the release layout of CMakeLists.txt's install rules (DW4_PC.exe, dw4_catalog.exe, README.md,
LICENSE, THIRD_PARTY_NOTICES.md, licenses/*, docs/PLAYER_GUIDE.md, tools/verify_game.py, lang/<code>/language.ini,
textures.tsv and game.tsv of every pack committed in data/lang); a game.tsv only as the committed DW4_PC fan translation in
the shipped form (scripts/lang_rules.ps1: no English column, no notes, the committed bytes; never a full catalog or the
official text), no PDB; no file names the build machine's profile folder ("Users/" or "Users\", ASCII or UTF-16) or a
PDB path except Valve's own debug record in the verified embedded OpenVR DLL. DW4_PC.exe is a Windows (GUI) program
and needs no C++ runtime DLL.

-Version names the release (DW4_PC_RELEASE in CMakeLists.txt, for example 0.3.0); the game's own version, CMake's
project version, is not changed. Player packages need the server's certificate pins (DW4_ONLINE_REQUIRE_PINS=ON):
-CMakeArgs "-DDW4_ONLINE_PINS=<in use>,<spare>", else -PinsFile, else local/online_pins.txt. Every run passes both pin
variables (CMake cache variables: a value of an earlier run in the same -BuildDirectory never stays), and a content rule
checks that DW4_PC.exe holds exactly the pins of that source. -VcToolset picks an installed MSVC toolset (for example
14.44; default: Visual Studio's own newest). -NoPins makes a test package without any pins (not even
local/online_pins.txt's), whose game plays offline and over LAN only. The summary names the pins and their source.

.EXAMPLE
powershell -ExecutionPolicy Bypass -File scripts\package_windows.ps1 -Version 0.2.1
#>
param(
    [Parameter(Mandatory = $true)][ValidatePattern('^\d+\.\d+\.\d+$')][string]$Version,
    [string]$BuildDirectory = 'build\Package',
    [string]$OutputDirectory = 'dist',
    [string]$PinsFile = '',
    [switch]$NoPins,
    [string[]]$CMakeArgs = @(),
    [ValidatePattern('^(\d+\.\d+)?$')][string]$VcToolset = '',
    [ValidateRange(1, 64)][int]$Jobs = 4,
    [switch]$AllowDirty,
    [switch]$Force
)
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'lang_rules.ps1')
function Resolve-FromRoot([string]$path) {
    if ([System.IO.Path]::IsPathRooted($path)) { return [System.IO.Path]::GetFullPath($path) }
    return [System.IO.Path]::GetFullPath((Join-Path $projectRoot $path))
}
$buildDirectory = Resolve-FromRoot $BuildDirectory
$outputDirectory = Resolve-FromRoot $OutputDirectory
$name = "DW4_PC-$Version-windows-x64"
$zipPath = Join-Path $outputDirectory "$name.zip"
$shaPath = "$zipPath.sha256"
if ((Test-Path -LiteralPath $zipPath) -and -not $Force) { throw "$zipPath exists already (-Force replaces it)." }

# The server pins and their source, read as CMakeLists.txt reads them: a non-empty -CMakeArgs "-DDW4_ONLINE_PINS=..." wins,
# else the pins file (-PinsFile, else local/online_pins.txt: one pin per line, # comments); -NoPins: none at all.
$pinsArgPattern = '^-DDW4_ONLINE_PINS(:[A-Za-z]+)?='
if (@($CMakeArgs | Where-Object { $_ -match '^-DDW4_ONLINE_PINS_FILE(:[A-Za-z]+)?=' }).Count -gt 0) { throw '-PinsFile names the pins file (not -CMakeArgs).' }
$pinsGiven = @($CMakeArgs | Where-Object { $_ -match $pinsArgPattern })
$pinsValue = if ($pinsGiven.Count -gt 0) { ($pinsGiven[-1] -replace $pinsArgPattern, '').Trim().Trim('"') } else { '' }
if ($NoPins -and ($pinsValue -or $PinsFile)) { throw '-NoPins makes a package without pins: leave out -PinsFile and DW4_ONLINE_PINS.' }
$pinsFilePath = if ($PinsFile) { Resolve-FromRoot $PinsFile } else { Join-Path $projectRoot 'local\online_pins.txt' }
if ($PinsFile -and -not (Test-Path -LiteralPath $pinsFilePath)) { throw "$pinsFilePath does not exist." }
$expectedPins = @()
$pinsSource = 'none'
if ($NoPins) { $pinsSource = 'none (-NoPins)' }
elseif ($pinsValue) {
    $expectedPins = @($pinsValue -split ',' | ForEach-Object { $_.Trim() } | Where-Object { $_ })
    $pinsSource = '-CMakeArgs DW4_ONLINE_PINS'
} elseif (Test-Path -LiteralPath $pinsFilePath) {
    $expectedPins = @(Get-Content -LiteralPath $pinsFilePath | Where-Object { $_ -notmatch '^[ \t]*#' } | ForEach-Object { $_.Trim() } | Where-Object { $_ })
    $pinsSource = if ($PinsFile) { $pinsFilePath } else { 'local/online_pins.txt' }
}

# The source: a clean checkout of a commit (tracked files unchanged), unless -AllowDirty.
$git = (Get-Command git -ErrorAction Stop).Source
$commit = (& $git -C $projectRoot rev-parse --short=8 HEAD)
if ($LASTEXITCODE -ne 0) { throw 'git rev-parse failed: the packaging needs a git checkout.' }
$changes = @(& $git -C $projectRoot status --porcelain --untracked-files=no)
if ($changes.Count -gt 0) {
    if (-not $AllowDirty) { throw "The checkout has changes to tracked files (-AllowDirty packages them anyway):`n$($changes -join "`n")" }
    Write-Warning "Packaging a checkout with changes to tracked files ($($changes.Count))."
}
Write-Host "DW4_PC $Version from commit $commit"

# The compiler environment of Visual Studio, imported into this process only (as build.ps1).
$vswherePath = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path -LiteralPath $vswherePath)) { throw 'Install Visual Studio with Desktop development with C++.' }
$vsRoot = & $vswherePath -latest -prerelease -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vsRoot) { throw 'Visual Studio C++ tools were not found.' }
New-Item -ItemType Directory -Force $buildDirectory | Out-Null
$environmentScript = Join-Path $buildDirectory 'compiler-env.cmd'
$toolset = if ($VcToolset) { " -vcvars_ver=$VcToolset" } else { '' }
@('@echo off', "call `"$(Join-Path $vsRoot 'VC\Auxiliary\Build\vcvars64.bat')`"$toolset >nul 2>nul", 'if errorlevel 1 exit /b %errorlevel%', 'set') |
    Set-Content -LiteralPath $environmentScript -Encoding ascii
$compilerEnvironment = & $env:ComSpec /d /c $environmentScript
if ($LASTEXITCODE -ne 0) { throw 'Could not initialize the Visual Studio compiler environment.' }
foreach ($line in $compilerEnvironment) {
    # Windows PowerShell deletes the variable when SetEnvironmentVariable receives an empty value.
    # Keep inherited empty values (e.g. Git's indexed config entries) intact across vcvars64.
    if ($line -match '^([^=]+)=(.+)$') { [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2], 'Process') }
}
$cmakeExe = Join-Path $vsRoot 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
if (-not (Test-Path -LiteralPath $cmakeExe)) { $cmakeExe = (Get-Command cmake -ErrorAction Stop).Source }
if ($VcToolset -and [string]$env:VCToolsVersion -notlike "$VcToolset.*") { throw "MSVC toolset $VcToolset is not installed (Visual Studio took '$env:VCToolsVersion')." }
Write-Host "MSVC toolset $env:VCToolsVersion"

# Configure and build the release game (and dw4_catalog). Both pin variables are passed on every run (the review of 0.2.1:
# they are CMake cache variables, so a test server's pin from an earlier run's -CMakeArgs or another -PinsFile stayed in a
# reused build folder, and a non-empty DW4_ONLINE_PINS wins over any file); -NoPins passes an empty pins file, so not even
# local/online_pins.txt reaches the test package.
$require = if ($NoPins) { 'OFF' } else { 'ON' }
if ($NoPins) {
    $pinsFilePath = Join-Path $buildDirectory 'no_pins.txt'
    [System.IO.File]::WriteAllText($pinsFilePath, "# package_windows.ps1 -NoPins: a package without server pins`n", [System.Text.Encoding]::ASCII)
}
$configure = @('-S', $projectRoot, '-B', $buildDirectory, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release', '-DDW4_BUILD_APP=ON',
    '-DBUILD_TESTING=OFF', '-DDW4_ONLINE_DEV=OFF', '-DDW4_GAME_CONSOLE=OFF', '-DDW4_GHOST_PROBE=OFF',
    '-DDW4_ROLLBACK=ON', '-DDW4_ROLLBACK_PROBE=OFF', "-DDW4_ONLINE_REQUIRE_PINS=$require",
    "-DDW4_ONLINE_PINS=$pinsValue", "-DDW4_ONLINE_PINS_FILE=$($pinsFilePath -replace '\\', '/')")
$configure += @($CMakeArgs | Where-Object { $_ -notmatch $pinsArgPattern })
$configureOutput = & $cmakeExe @configure
$configureExit = $LASTEXITCODE
$configureOutput | ForEach-Object { Write-Host $_ }
if ($configureExit -ne 0) { throw 'CMake configuration failed.' }
$pinsLine = @($configureOutput | Where-Object { $_ -match 'DW4Online server pins: ' } | ForEach-Object { $_ -replace '^.*DW4Online server pins: ', '' })
& $cmakeExe --build $buildDirectory --parallel $Jobs --target dw4_game dw4_catalog
if ($LASTEXITCODE -ne 0) { throw 'Build failed.' }

# Install into a fresh staging folder (the script's own output inside the build folder).
$stage = Join-Path $buildDirectory "package\$name"
if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
& $cmakeExe --install $buildDirectory --prefix $stage
if ($LASTEXITCODE -ne 0) { throw 'cmake --install failed.' }

# The content rules.
$problems = New-Object System.Collections.Generic.List[string]
$expected = New-Object System.Collections.Generic.List[string]
foreach ($file in @('DW4_PC.exe', 'dw4_catalog.exe', 'README.md', 'LICENSE', 'THIRD_PARTY_NOTICES.md', 'licenses/SDL.txt',
        'licenses/imgui.txt', 'licenses/stb.txt', 'licenses/zstd.txt', 'licenses/enbrip-MIT.txt', 'licenses/pl_mpeg-MIT.txt',
        'docs/PLAYER_GUIDE.md', 'tools/verify_game.py')) { $expected.Add($file) }
# (Every pack committed in data/lang: its language.ini, textures.tsv and game.tsv, the fan translation's shipped form.)
$tracked = @(& $git -C $projectRoot ls-files -- data/lang)
if ($LASTEXITCODE -ne 0) { throw 'git ls-files failed.' }
foreach ($file in ($tracked | Sort-Object)) {
    if ($file -match '^data/lang/([^/]+)/(language\.ini|textures\.tsv|game\.tsv)$') { $expected.Add("lang/$($Matches[1])/$($Matches[2])") }
    # (The PAL import's map: places and hashes, no text, byte for byte the committed one: scripts/lang_rules.ps1.)
    if ($file -eq 'data/lang/pal_map.tsv') { $expected.Add('lang/pal_map.tsv') }
}
$staged = @(Get-ChildItem -LiteralPath $stage -Recurse -File | ForEach-Object {
        $_.FullName.Substring($stage.Length + 1).Replace('\', '/')
    })
foreach ($file in $staged) {
    if ($file -match '^lang/([^/]+)/game\.tsv$' -and $expected.Contains($file)) {
        # The committed fan translation only, byte for byte and in the shipped form (scripts/lang_rules.ps1), from a
        # data/lang copy git reports unchanged (also with -AllowDirty).
        $source = "data/lang/$($Matches[1])/game.tsv"
        & $git -C $projectRoot diff --quiet HEAD -- $source
        $committed = if ($LASTEXITCODE -eq 0) { [System.IO.File]::ReadAllBytes((Join-Path $projectRoot $source)) } else { $null }
        if ($null -eq $committed) { $problems.Add("$file`: $source differs from the commit") }
        else { foreach ($problem in @(Test-PackagedCatalog ([System.IO.File]::ReadAllBytes((Join-Path $stage $file))) $committed $file)) { $problems.Add($problem) } }
    }
    elseif ($file -eq 'lang/pal_map.tsv' -and $expected.Contains($file)) {
        & $git -C $projectRoot diff --quiet HEAD -- data/lang/pal_map.tsv
        $committed = if ($LASTEXITCODE -eq 0) { [System.IO.File]::ReadAllBytes((Join-Path $projectRoot 'data/lang/pal_map.tsv')) } else { $null }
        if ($null -eq $committed) { $problems.Add("$file`: data/lang/pal_map.tsv differs from the commit") }
        else { foreach ($problem in @(Test-PackagedPalMap ([System.IO.File]::ReadAllBytes((Join-Path $stage $file))) $committed $file)) { $problems.Add($problem) } }
    }
    elseif ($file -match '(^|/)game\.[^/]*$') { $problems.Add("$file`: only the committed fan translation's lang/<code>/game.tsv ships (game-derived text)") }
    elseif ($file -match '\.(pdb|ilk|exp|lib)$') { $problems.Add("$file`: a build file (PDB, ILK, EXP, LIB) must not ship") }
    elseif (-not $expected.Contains($file)) { $problems.Add("$file`: not part of the release layout") }
}
foreach ($file in $expected) { if ($staged -notcontains $file) { $problems.Add("$file`: missing") } }

function Test-OpenVrPdb([byte[]]$Bytes, [System.Text.RegularExpressions.Match]$Found) {
    # Valve's win64 DLL carries one ASCII CodeView path. Its offset and length below
    # refer to the pinned DLL, independent of where the linker places the resource.
    if ($Found.Value -cne 'c:\buildslave\steamvr_rel_hotfix_win64\build\src\openvr_api\Retailopenvr_api\win64\2017\openvr_api.pdb') { return $false }
    $start = $Found.Index - 686116
    $length = 837784
    if ($start -lt 0 -or $start -gt $Bytes.Length - $length) { return $false }
    $sha = [System.Security.Cryptography.SHA256]::Create()
    try {
        $digest = [BitConverter]::ToString($sha.ComputeHash($Bytes, $start, $length)).Replace('-', '')
        return $digest -ceq '5D2AB20DB40A68D5042AE52B1CAAEABE55E9DF09FFE9445AE07E1A3969EF7135'
    } finally { $sha.Dispose() }
}

$latin1 = [System.Text.Encoding]::GetEncoding(28591)
foreach ($file in $staged) {
    $bytes = [System.IO.File]::ReadAllBytes((Join-Path $stage $file))
    $texts = @($latin1.GetString($bytes), [System.Text.Encoding]::Unicode.GetString($bytes))
    if ($bytes.Length -gt 1) { $texts += [System.Text.Encoding]::Unicode.GetString($bytes, 1, $bytes.Length - 1) }
    for ($encodingIndex = 0; $encodingIndex -lt $texts.Count; ++$encodingIndex) {
        $text = $texts[$encodingIndex]
        $found = [regex]::Match($text, '(?i)users[/\\][ -~]{0,60}')
        if ($found.Success) { $problems.Add("$file`: names a profile folder: $($found.Value)"); break }
        $found = [regex]::Match($text, '(?i)[a-z]:[/\\][ -~]{0,200}\.pdb')
        # Only Latin-1 indices correspond to raw byte offsets. Check every other path.
        if ($found.Success -and $file -ceq 'DW4_PC.exe' -and $encodingIndex -eq 0 -and (Test-OpenVrPdb $bytes $found)) {
            $found = $found.NextMatch()
        }
        if ($found.Success) { $problems.Add("$file`: names a PDB: $($found.Value)"); break }
    }
}
# DW4_PC.exe: a Windows program (PE subsystem 2: no console window), linked without a C++ runtime DLL.
$gamePath = Join-Path $stage 'DW4_PC.exe'
if (Test-Path -LiteralPath $gamePath) {
    $bytes = [System.IO.File]::ReadAllBytes($gamePath)
    $pe = [BitConverter]::ToInt32($bytes, 0x3C)
    $subsystem = [BitConverter]::ToUInt16($bytes, $pe + 24 + 68)
    if ($subsystem -ne 2) { $problems.Add("DW4_PC.exe: PE subsystem $subsystem, not 2 (a Windows program without a console window)") }
    # Exactly the pins of their source (the strings shaped like a pin: 43 base64 characters and '='; compared case-sensitively).
    $held = @([regex]::Matches($latin1.GetString($bytes), '(?<![A-Za-z0-9+/=])[A-Za-z0-9+/]{43}=(?![A-Za-z0-9+/=])') |
        ForEach-Object { $_.Value } | Sort-Object -CaseSensitive -Unique)
    $wanted = @($expectedPins | Sort-Object -CaseSensitive -Unique)
    if (($held -join ',') -cne ($wanted -join ',')) {
        $problems.Add("DW4_PC.exe: holds $($held.Count) server pin(s), not the $($wanted.Count) of $pinsSource (configure: $($pinsLine -join '; '))")
    }
    $dumpbin = Get-Command dumpbin -ErrorAction SilentlyContinue
    if ($dumpbin) {
        foreach ($exe in @('DW4_PC.exe', 'dw4_catalog.exe')) {
            $dlls = @(& $dumpbin.Source /nologo /dependents (Join-Path $stage $exe) | Where-Object { $_ -match '^\s+\S+\.dll\s*$' } | ForEach-Object { $_.Trim() })
            Write-Host "$exe needs: $($dlls -join ', ')"
            foreach ($dll in $dlls) {
                if ($dll -match '^(msvcp|vcruntime|ucrtbase|api-ms-win-crt|concrt|sdl|zstd|imgui)') { $problems.Add("$exe`: needs $dll (not a system DLL)") }
            }
        }
    }
}
if ($problems.Count -gt 0) {
    $problems | ForEach-Object { Write-Host "PROBLEM: $_" }
    throw "The package breaks $($problems.Count) content rule(s); nothing was written to $outputDirectory."
}

# The zip (entries in the release layout's order, '/' separators) and its SHA-256.
New-Item -ItemType Directory -Force $outputDirectory | Out-Null
if (Test-Path -LiteralPath $zipPath) { Remove-Item -LiteralPath $zipPath -Force }
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem
$zip = [System.IO.Compression.ZipFile]::Open($zipPath, [System.IO.Compression.ZipArchiveMode]::Create)
try {
    foreach ($file in $expected) {
        [System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, (Join-Path $stage $file), $file,
            [System.IO.Compression.CompressionLevel]::Optimal) | Out-Null
    }
} finally {
    $zip.Dispose()
}
$hash = (Get-FileHash -LiteralPath $zipPath -Algorithm SHA256).Hash.ToLowerInvariant()
[System.IO.File]::WriteAllText($shaPath, "$hash  $name.zip`n", [System.Text.Encoding]::ASCII) # (sha256sum -c reads it)

Write-Host ''
Write-Host "Package $name (commit $commit)"
# (The pins are public values, hashes of the certificate's public key.)
Write-Host "Server pins: $($expectedPins.Count) from $pinsSource$(if ($expectedPins.Count -gt 0) { ': ' + ($expectedPins -join ', ') })"
$total = 0
foreach ($file in $expected) {
    $size = (Get-Item -LiteralPath (Join-Path $stage $file)).Length
    $total += $size
    Write-Host ('{0,10}  {1}' -f $size, $file)
}
Write-Host ('{0,10}  {1} files' -f $total, $expected.Count)
Write-Host "$zipPath ($((Get-Item -LiteralPath $zipPath).Length) bytes)"
Write-Host "SHA-256 $hash ($shaPath)"
