<#
.SYNOPSIS
  Builds a DW4_PC release from one clean commit: the Windows zip and the Android APK, with the det gates
  (docs/RELEASE.md).

.DESCRIPTION
  The release number is DW4_PC_RELEASE in CMakeLists.txt (e.g. 0.3.0): it names the folder and the packages. The game
  keeps its own version (CMakeLists.txt's project version, e.g. 0.55.0): the APK's versionName and versionCode and the
  version every program of the release prints at start.

  The online server has a repository and a release script of its own. Its release command starts this script for a
  release of both, after it has compared the two sides (the online protocol, the files of data\online, the notes), and
  names the commit it compared in the environment variable DW4_PAIRED_COMMIT. Nothing in this repository can make that
  comparison: a release run that was not started that way stops, unless -WithoutServerCheck says that somebody has
  compared the protocols by hand.

  One run, in this order (every long step at idle priority, its log in build\Release-<release>\logs):

   1. Preflight: a clean working tree (its commit is the release's), local\online_pins.txt with the two server pins,
      the signing files outside the repository, the pinned tools (NDK, CMake, build tools, compile SDK, JDK 17,
      Gradle 8.9, Visual Studio, Python, Git Bash, adb), the versions (the release number and the game's VERSION from
      CMakeLists.txt, the protocols from the sources, the versionCode from docs/ANDROID.md's formula), that no server
      file is in this repository, the comparison with the server (above) and the last published release's manifest.json
      (in dist\release or by -PreviousManifest), whose versionCode the game's must exceed.
   2. Windows: a test build build\Release-<release>\tests (Release with tests, DW4_ONLINE_DEV=OFF,
      DW4_ONLINE_REQUIRE_PINS=ON, the commit compiled in) for ctest (with the game data of -TestData, else the tests
      that need it are skipped) and the Python tests; then the release zip
      DW4_PC-<release>-windows-x64.zip by scripts\package_windows.ps1 (the release layout of CMakeLists.txt's install
      rules and its content rules, docs/DEVELOPMENT.md "Release packages") from the same commit, pins and
      third-party sources, checked again here (no game-derived file, no key, no settings or saves; the commit in
      DW4_PC.exe).
   3. Android: gradlew-dw4 assembleRelease offline (arm64-v8a only, the same commit, pins and third-party sources,
      -Pdw4.requirePins=true, -Pdw4.onlineDev=false; the native build's CMake cache read back), zipalign checked,
      signed with apksigner and the release key (or the SDK's debug key with -TestSign; APK Signature Scheme v3
      only), the certificate compared with android\release_certificate.txt, aapt2 dump badging checked (package,
      version, SDK levels, permissions, not debuggable, arm64-v8a only) and the APK's files checked.
   4. The det gates: work\dref\checks\det.sh on a copy of the packaged DW4_PC.exe (twice), det_android.sh on the
      x86_64 emulator (the AVD -Avd, default dw4cux33, which the script starts headless, or a running emulator by
      -Emulator) and, only with -Device, on that device. Every run must print the det pair, the game's version, the
      commit and the protocol, and the same data_hash on every platform.
   5. With -UpdateTest: the APK installed as an update over the installed previous version on the emulator (or
      -UpdateSerial): the same certificate, a higher versionCode, the app's files unchanged afterwards.
   6. dist\release\<release>\: the zip and its .sha256, the APK, CHANGELOG_<release>.txt (English, from
      docs\changelog\<release>.txt with the run's date in its first line), manifest.json (release, game version,
      protocols, commit, SHA-256 of the packages, the APK certificate, the det results) and SHA256SUMS.txt (the zip and
      the APK).

  -FromGitHub finishes a release that GitHub built from the pushed tag (docs/RELEASE.md, "Built by GitHub"): the run
  takes the zip and the unsigned APK of the draft release, has the GitHub CLI check that the workflow of this repository
  built them from this commit and tag, builds the APK once more here and compares the two, adds the extra form's model to
  the APK, and then goes on as above with GitHub's files: the tests, the signature, every check, the det gates. It says
  at the end what to upload; it uploads nothing itself.

  -DryRun runs the preflight only and prints the values and the plan; nothing is built, started or written, and no
  password is asked.

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File scripts\release.ps1 -DryRun
.EXAMPLE
  powershell -ExecutionPolicy Bypass -File scripts\release.ps1 -WithoutServerCheck -FromGitHub
.EXAMPLE
  powershell -ExecutionPolicy Bypass -File scripts\release.ps1 -WithoutServerCheck -PreviousManifest <the last release's manifest.json>
.EXAMPLE
  powershell -ExecutionPolicy Bypass -File scripts\release.ps1 -WithoutServerCheck -Device <serial>
  (<serial>: the device's line in 'adb devices'; only on the device owner's word)
.EXAMPLE
  powershell -ExecutionPolicy Bypass -File scripts\release.ps1 -TestSign -Build 1 -UpdateTest
#>
[CmdletBinding()]
param(
    # Preflight only: the values, the checks and the plan; nothing is built, started or written.
    [switch]$DryRun,
    # A test of the pipeline: the APK is signed with the SDK's debug key, every output is marked TEST and goes to
    # dist\release\<version>[-b<N>]-TEST. Never a release (a real run refuses the debug key's certificate).
    [switch]$TestSign,
    # (-TestSign only) The APK's ABIs instead of arm64-v8a alone, e.g. arm64-v8a,x86_64 for the update test on an
    # x86_64 emulator image without ARM translation (the default AOSP image has none).
    [string]$TestAbis = '',
    # The release keystore (PKCS12 or JKS), outside the repository. Default: $env:DW4_RELEASE_KEYSTORE, else
    # %USERPROFILE%\.dw4-signing\dw4pc-release.p12.
    [string]$Keystore = '',
    [string]$KeyAlias = 'dw4pc',
    # The name of an environment variable that holds the keystore password; without it the script asks for it.
    [string]$KeystorePasswordEnv = '',
    # The versionCode's BUILD (0..99) for a rebuild of the same version (docs/ANDROID.md, Version).
    [ValidateRange(0, 99)][int]$Build = 0,
    # The DW4Online server's SPKI pins (default local\online_pins.txt of this checkout, else of the main worktree).
    [string]$PinsFile = '',
    # The third-party sources (the FetchContent copies; default build\Release\_deps of this checkout, else of the
    # main worktree). Nothing in it is written.
    [string]$DepsDir = '',
    # The extracted game data for ctest (read only; default: $env:DW4_TEST_DATA). Without it ctest skips the tests that need it
    # and runs others only in part.
    [string]$TestData = $env:DW4_TEST_DATA,
    # An emulator (adb serial emulator-NNNN, x86_64) for the Android det gate that runs, or is started apart from this
    # run and booted by the time the gate comes (the run waits up to -EmulatorWaitMinutes); empty: the run starts -Avd.
    [string]$Emulator = '',
    [ValidateRange(1, 240)][int]$EmulatorWaitMinutes = 30,
    # The x86_64 AVD the run starts for the emulator's det gate (it must have had the game's first start once: the
    # app's disc copy).
    [string]$Avd = 'dw4cux33',
    [ValidateRange(5554, 5680)][int]$EmulatorPort = 5580,
    # A real device (the AYN Thor) for a third det gate; only when its owner says so.
    [string]$Device = '',
    # Install the APK as an update over the installed previous version and check the data stayed.
    [switch]$UpdateTest,
    # The device for -UpdateTest (default: the det gate's emulator).
    [string]$UpdateSerial = '',
    # The last published release's manifest.json (default: the newest one in this checkout's dist\release below this
    # version; a release that was never published, 0.2.2's signed draft, is skipped there and refused here). Without
    # one the preflight fails: the run would not know whether the online protocol changed. (A -TestSign run needs none.)
    [string]$PreviousManifest = '',
    # A release run that the online server's release command did not start: nobody but you has compared the online
    # protocol and the files of data\online with the server's.
    [switch]$WithoutServerCheck,
    # Writes the preflight's values (release, versions, protocols, commit, output folder) as JSON into this file, only when
    # every check passed: what the online server's release command compares itself with. Works with -DryRun too.
    [string]$PlanFile = '',
    # Compare the zip's file list with this zip or folder (read only); default: the previous release's zip.
    [string]$CompareWith = '',
    # Parallel compile jobs (the Windows build, the NDK builds, Gradle's native build; Gradle itself runs one worker).
    [ValidateRange(1, 64)][int]$Jobs = 4,
    # Keep an existing build\Release-<version> and Gradle's native release build (test runs only).
    [switch]$ReuseBuild,
    [string]$Python = '',
    # Take the packages from the draft release GitHub built instead of building them here.
    [switch]$FromGitHub,
    # (-FromGitHub) The draft's files, downloaded already; empty: the GitHub CLI downloads them (a draft needs your login).
    [string]$GitHubFolder = '',
    # (-FromGitHub) The GitHub CLI (default: gh on the PATH).
    [string]$Gh = '',
    # (-FromGitHub) Go on although the APK built here differs from GitHub's; the run names the files that differ.
    [switch]$AcceptOtherApk,
    # The extra form's model (default local\kuzuhamon.dw4form of this checkout, else of the main worktree).
    [string]$FormFile = '',
    # Print the release keystore's certificate digest as the line for android\release_certificate.txt (asks for the
    # keystore's password) and stop.
    [switch]$ShowCertificate
)

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
. (Join-Path $PSScriptRoot 'lang_rules.ps1')
. (Join-Path $PSScriptRoot 'release_notes.ps1')
. (Join-Path $PSScriptRoot 'release_github.ps1')

if ($ShowCertificate) {
    if (-not $Keystore) { $Keystore = if ($env:DW4_RELEASE_KEYSTORE) { $env:DW4_RELEASE_KEYSTORE } else { Join-Path $env:USERPROFILE '.dw4-signing\dw4pc-release.p12' } }
    $jdk = if ($env:JAVA_HOME) { $env:JAVA_HOME } else { Join-Path $env:ProgramFiles 'Java\jdk-17' }
    if (-not (Test-Path -LiteralPath $Keystore)) { throw "release: no keystore at $Keystore" }
    $secure = Read-Host -AsSecureString "Password of the keystore $Keystore"
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = Join-Path $jdk 'bin\keytool.exe'
    $psi.Arguments = "-J-Duser.language=en -list -v -keystore ""$Keystore"" -alias $KeyAlias -storepass:env DW4_SIGNING_PASSWORD"
    $psi.UseShellExecute = $false
    $psi.RedirectStandardOutput = $true
    $psi.EnvironmentVariables['DW4_SIGNING_PASSWORD'] = [Runtime.InteropServices.Marshal]::PtrToStringBSTR([Runtime.InteropServices.Marshal]::SecureStringToBSTR($secure))
    $process = [System.Diagnostics.Process]::Start($psi)
    $text = $process.StandardOutput.ReadToEnd()
    $process.WaitForExit()
    if ($process.ExitCode -ne 0 -or $text -notmatch 'SHA256:\s*([0-9A-F:]{95})') { throw "release: keytool could not read $Keystore (alias $KeyAlias)" }
    $digest = $Matches[1].Replace(':', '').ToLowerInvariant()
    if ($text -match 'Owner:\s*(.+)') { Write-Host "Owner: $($Matches[1].Trim())" }
    Write-Host "The line for android\release_certificate.txt:"
    Write-Host "release: $digest"
    exit 0
}

# The det reference (docs/ANDROID.md, "Determinism across platforms"): newgame_dng101b1, 6000 frames.
$DetFingerprints = '4004f056'
$DetAudio = '396cb219'
# The disc data det.sh reads (its own fixed path) and the APK's disc copy det_android.sh reads.
$DetDiscOnDevice = '/storage/emulated/0/Android/data/org.dw4pc.game/files/data/dw4.iso'
$ApplicationId = 'org.dw4pc.game'
$ExpectedPermissions = @('android.permission.INTERNET', 'android.permission.REQUEST_INSTALL_PACKAGES', 'android.permission.VIBRATE')

# ---------------------------------------------------------------------------------------------------------------
# Helpers
# ---------------------------------------------------------------------------------------------------------------

$script:logFile = $null
function Write-Log([string]$Text) {
    Write-Host $Text
    if ($script:logFile) { Add-Content -LiteralPath $script:logFile -Value $Text -Encoding utf8 }
}
function Write-Step([string]$Text) { Write-Log ''; Write-Log "== $Text ($(Get-Date -Format 'HH:mm:ss'))" }
function Stop-Release([string]$Text) { throw "release: $Text" }

# Windows command-line quoting (the C runtime's rules) for Process.Start.
function ConvertTo-ArgumentString([string[]]$Arguments) {
    $parts = foreach ($argument in $Arguments) {
        $a = [string]$argument
        if ($a.Length -gt 0 -and $a -notmatch '[\s"]') { $a; continue }
        $sb = New-Object System.Text.StringBuilder
        [void]$sb.Append('"')
        $backslashes = 0
        foreach ($ch in $a.ToCharArray()) {
            if ($ch -eq '\') { $backslashes++; continue }
            if ($ch -eq '"') { [void]$sb.Append('\' * (2 * $backslashes + 1)); [void]$sb.Append('"') }
            else { [void]$sb.Append('\' * $backslashes); [void]$sb.Append($ch) }
            $backslashes = 0
        }
        [void]$sb.Append('\' * (2 * $backslashes))
        [void]$sb.Append('"')
        $sb.ToString()
    }
    return ($parts -join ' ')
}

# A short tool call with its output captured (git, adb, keytool, apksigner, aapt2). $Environment adds variables to
# the child's environment only (the keystore password never enters this process's environment or a command line).
function Invoke-Capture([string]$File, [string[]]$Arguments = @(), [hashtable]$Environment = @{}, [int]$TimeoutSeconds = 600) {
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $File
    $psi.Arguments = ConvertTo-ArgumentString $Arguments
    $psi.WorkingDirectory = $repoRoot
    $psi.UseShellExecute = $false
    $psi.CreateNoWindow = $true
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    # (stdin closed at once: a tool that reads it must not wait on this process's input, e.g. a pipe from Git Bash)
    $psi.RedirectStandardInput = $true
    foreach ($key in $Environment.Keys) { $psi.EnvironmentVariables[$key] = [string]$Environment[$key] }
    $process = [System.Diagnostics.Process]::Start($psi)
    $process.StandardInput.Close()
    $out = $process.StandardOutput.ReadToEndAsync()
    $err = $process.StandardError.ReadToEndAsync()
    if (-not $process.WaitForExit($TimeoutSeconds * 1000)) {
        Stop-Release "$([System.IO.Path]::GetFileName($File)) did not finish within $TimeoutSeconds s"
    }
    $process.WaitForExit()
    return [pscustomobject]@{ ExitCode = $process.ExitCode; Out = $out.Result; Err = $err.Result }
}

function ConvertTo-CmdArgument([string]$Value) {
    $v = $Value.Replace('%', '%%')
    if ($v -match '[\s&|<>^(),;=]' -or $v.Length -eq 0) { return '"' + $v + '"' }
    return $v
}

# A long step as a .cmd file of its own, run at idle priority (start /low: every child process inherits it) with
# its output in logs\<name>.log and no input. Returns the exit code (start /b /wait does not pass it on: a small
# wrapper writes it into logs\<name>.exitcode).
function Invoke-IdleStep([string]$Name, [string[]]$Lines) {
    $cmdFile = Join-Path $logDir "$Name.cmd"
    $runFile = Join-Path $logDir "$Name.run.cmd"
    $codeFile = Join-Path $logDir "$Name.exitcode"
    $log = Join-Path $logDir "$Name.log"
    Set-Content -LiteralPath $cmdFile -Value (@('@echo off', 'setlocal') + $Lines + @('exit /b %errorlevel%')) -Encoding ascii
    Set-Content -LiteralPath $runFile -Encoding ascii -Value @('@echo off', "call ""$cmdFile"" < nul > ""$log"" 2>&1",
        "> ""$codeFile"" echo %errorlevel%")
    if (Test-Path -LiteralPath $codeFile) { Remove-Item -LiteralPath $codeFile -Force }
    Write-Log "   $Name (log: $log)"
    $started = Get-Date
    $null = & $env:ComSpec /d /c start """""" /low /b /wait $env:ComSpec /d /c $runFile
    $code = if (Test-Path -LiteralPath $codeFile) { [int](Get-Content -LiteralPath $codeFile -TotalCount 1).Trim() } else { -1 }
    Write-Log ("   {0}: exit {1}, {2:N0} s" -f $Name, $code, ((Get-Date) - $started).TotalSeconds)
    return $code
}
function Assert-IdleStep([string]$Name, [string[]]$Lines) {
    $code = Invoke-IdleStep $Name $Lines
    if ($code -ne 0) {
        $log = Join-Path $logDir "$Name.log"
        if (Test-Path -LiteralPath $log) { Get-Content -LiteralPath $log -Tail 30 | ForEach-Object { Write-Log "   | $_" } }
        Stop-Release "step $Name failed (exit $code, $log)"
    }
}
function Join-CmdLine([string[]]$Parts) { return (($Parts | ForEach-Object { ConvertTo-CmdArgument $_ }) -join ' ') }

# UTF-8 without a byte order mark (Windows PowerShell's Set-Content -Encoding utf8 writes one, which JSON readers refuse).
function Write-TextFile([string]$Path, [string]$Text) { [System.IO.File]::WriteAllText($Path, $Text, (New-Object System.Text.UTF8Encoding($false))) }

function Get-Sha256([string]$Path) { return (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant() }

# Does the file contain this ASCII text (a string literal compiled into a program)?
function Test-BinaryContains([byte[]]$Bytes, [string]$Text) {
    $latin1 = [System.Text.Encoding]::GetEncoding(28591)
    return $latin1.GetString($Bytes).Contains($Text)
}

function Get-ZipEntryBytes([string]$Zip, [string]$EntryName) {
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $archive = [System.IO.Compression.ZipFile]::OpenRead($Zip)
    try {
        $entry = $archive.GetEntry($EntryName)
        if (-not $entry) { return $null }
        $stream = $entry.Open()
        $memory = New-Object System.IO.MemoryStream
        $stream.CopyTo($memory)
        $stream.Dispose()
        return , $memory.ToArray()
    } finally { $archive.Dispose() }
}
function Get-ZipEntryNames([string]$Zip) {
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $archive = [System.IO.Compression.ZipFile]::OpenRead($Zip)
    try { return @($archive.Entries | Where-Object { $_.FullName -notmatch '/$' } | ForEach-Object { $_.FullName }) }
    finally { $archive.Dispose() }
}

# The files of a folder relative to it, with forward slashes.
function Get-RelativeFiles([string]$Folder) {
    $root = (Resolve-Path -LiteralPath $Folder).Path.TrimEnd('\')
    return @(Get-ChildItem -LiteralPath $root -Recurse -File -Force | ForEach-Object { $_.FullName.Substring($root.Length + 1).Replace('\', '/') } | Sort-Object)
}

# Files that never go into a package: the game's content (the .gitignore's list), game-derived text, exported
# pictures and sounds, keys and certificates, the pins file, a player's settings and saves, logs. (A language pack's
# lang/<code>/game.tsv, the committed fan translation, is the one game.* file a package carries: Test-PackageFiles
# leaves it to Test-PackagedLanguage, scripts/lang_rules.ps1.)
$ForbiddenPackagePattern = '(^|/)(game\.[^/]*|online_pins\.txt|settings\.ini|imgui\.ini|keystore\.properties|[^/]*signing[^/]*\.properties)$|' +
    '\.(iso|gcm|rvz|wia|wbfs|dol|elf|rel|afs|igb|bnr|bin|raw|sav|gci|png|bmp|dds|wav|adp|hps|thp|pem|pfx|p12|key|jks|keystore|pdb|log)$|' +
    '(^|/)(saves|mods|data)/'
function Test-PackageFiles([string[]]$Files, [string]$What) {
    $bad = @($Files | Where-Object { $_ -notmatch '^(assets/)?lang/[^/]+/game\.tsv$' -and $_ -match $ForbiddenPackagePattern })
    if ($bad.Count -gt 0) { Stop-Release "$What holds files that never go into a release: $($bad -join ', ')" }
}

# Every lang/<code>/game.tsv of a package (the zip's, or the APK's under assets/): the fan translation committed in
# data/lang/<code>/ in the shipped form (no English column, no notes; scripts/lang_rules.ps1), byte for byte; and every
# committed one is there. Returns how many it checked.
function Test-PackagedLanguage([string]$Package, [string[]]$Files, [string]$Prefix, [string]$What) {
    $committed = @((Invoke-Git @('ls-files', '--', 'data/lang')) -split "`n" | ForEach-Object { $_.Trim() } | Where-Object { $_ -match '^data/lang/[^/]+/game\.tsv$' })
    $packaged = @($Files | Where-Object { $_ -match "^$([regex]::Escape($Prefix))lang/[^/]+/game\.tsv$" })
    foreach ($source in $committed) {
        if ($packaged -notcontains ($Prefix + $source.Substring(5))) { Stop-Release "$What lacks $($Prefix + $source.Substring(5)) (the committed fan translation)" }
    }
    foreach ($file in $packaged) {
        $source = 'data/' + $file.Substring($Prefix.Length)
        if ($committed -notcontains $source) { Stop-Release "$What carries $file, which data/lang does not commit" }
        $bytes = Get-ZipEntryBytes $Package $file
        $problems = @(Test-PackagedCatalog $bytes ([System.IO.File]::ReadAllBytes((Join-Path $repoRoot $source))) "$What $file")
        if ($problems.Count -gt 0) { Stop-Release ($problems -join '; ') }
    }
    # The PAL import's map (docs/L10N_PS2.md 8): the committed one, byte for byte, places and hashes only.
    if (@((Invoke-Git @('ls-files', '--', 'data/lang/pal_map.tsv')) -split "`n" | Where-Object { $_.Trim() }).Count -gt 0) {
        $map = $Prefix + 'lang/pal_map.tsv'
        if ($Files -notcontains $map) { Stop-Release "$What lacks $map (the PAL import's map)" }
        $problems = @(Test-PackagedPalMap (Get-ZipEntryBytes $Package $map) ([System.IO.File]::ReadAllBytes((Join-Path $repoRoot 'data/lang/pal_map.tsv'))) "$What $map")
        if ($problems.Count -gt 0) { Stop-Release ($problems -join '; ') }
    }
    return $packaged.Count
}

function Read-Version([string]$Text) {
    if ($Text -notmatch '^(\d+)\.(\d+)\.(\d+)$') { return $null }
    return [version]$Text
}

# ---------------------------------------------------------------------------------------------------------------
# Preflight
# ---------------------------------------------------------------------------------------------------------------

$checks = New-Object System.Collections.ArrayList
function Add-Check([string]$Name, [bool]$Ok, [string]$Detail) {
    [void]$checks.Add([pscustomobject]@{ Name = $Name; Ok = $Ok; Detail = $Detail })
}

function Invoke-Git([string[]]$Arguments) {
    $r = Invoke-Capture 'git' (@('-C', $repoRoot) + $Arguments)
    if ($r.ExitCode -ne 0) { Stop-Release "git $($Arguments -join ' '): $($r.Err.Trim())" }
    return $r.Out.TrimEnd()
}

# The repository and its worktrees (the main one first).
$worktrees = @((Invoke-Git @('worktree', 'list', '--porcelain')) -split "`n" | Where-Object { $_ -like 'worktree *' } |
    ForEach-Object { [System.IO.Path]::GetFullPath($_.Substring(9).Trim()) })
$mainTree = $worktrees[0]
function Test-InsideRepository([string]$Path) {
    $full = [System.IO.Path]::GetFullPath($Path).TrimEnd('\') + '\'
    foreach ($tree in (@($repoRoot) + $worktrees)) {
        if ($full.StartsWith($tree.TrimEnd('\') + '\', [System.StringComparison]::OrdinalIgnoreCase)) { return $true }
    }
    return $false
}
# The first of the paths (relative to this checkout, then the main worktree) that exists.
function Find-InTrees([string]$Relative) {
    foreach ($tree in @($repoRoot, $mainTree)) {
        $candidate = Join-Path $tree $Relative
        if (Test-Path -LiteralPath $candidate) { return (Resolve-Path -LiteralPath $candidate).Path }
    }
    return $null
}

$commit = Invoke-Git @('rev-parse', 'HEAD')
$shortCommit = $commit.Substring(0, 8)
$branch = Invoke-Git @('rev-parse', '--abbrev-ref', 'HEAD')
$dirty = Invoke-Git @('status', '--porcelain', '--untracked-files=normal')
Add-Check 'clean working tree' ([string]::IsNullOrEmpty($dirty)) $(if ($dirty) { "uncommitted or untracked: $(($dirty -split "`n" | Select-Object -First 8) -join '; ')" } else { "commit $commit ($branch)" })

# Versions: CMakeLists.txt, the protocols.
$cmakeText = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'CMakeLists.txt')
if ($cmakeText -notmatch 'project\(\s*DW4_PC\s+VERSION\s+(\d+)\.(\d+)\.(\d+)') { Stop-Release "CMakeLists.txt has no 'project(DW4_PC VERSION x.y.z' line" }
$vMajor = [int]$Matches[1]; $vMinor = [int]$Matches[2]; $vPatch = [int]$Matches[3]
# $version is the game's own version (the APK's versionName, the start-up line, what the online server compares);
# $release, the release number of the folder and the packages, is DW4_PC_RELEASE (below).
$version = "$vMajor.$vMinor.$vPatch"
$versionFits = ($vMajor -le 209 -and $vMinor -le 999 -and $vPatch -le 99)
$versionCode = $vMajor * 10000000 + $vMinor * 10000 + $vPatch * 100 + $Build
Add-Check 'game version' $versionFits "VERSION $version, versionCode $versionCode (MAJOR*10000000 + MINOR*10000 + PATCH*100 + BUILD $Build)"

$onlineRun = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\game\online_run.hpp')
if ($onlineRun -notmatch 'inline constexpr std::uint32_t kOnlineProtocol = (\d+);') { Stop-Release 'kOnlineProtocol not found in src\game\online_run.hpp' }
$protocol = [int]$Matches[1]
$netplay = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\game\netplay.cpp')
if ($netplay -notmatch 'constexpr std::uint32_t kProtocol = (\d+);') { Stop-Release 'kProtocol not found in src\game\netplay.cpp' }
$lanProtocol = [int]$Matches[1]
Add-Check 'protocols' $true "online $protocol (kOnlineProtocol), LAN $lanProtocol"
# The release number (docs/RELEASE.md): CMakeLists.txt's DW4_PC_RELEASE names the release and its packages. A number whose
# tag stands on another commit is taken (-Build N rebuilds a published release).
if ($cmakeText -notmatch '(?m)^set\(DW4_PC_RELEASE "(\d+\.\d+\.\d+)"\)') { Stop-Release "CMakeLists.txt has no 'set(DW4_PC_RELEASE ""x.y.z"")' line" }
$release = $Matches[1]
# A source build can run without this model. A release has it on both platforms, or the form looks like Agumon: compiled
# into the programs when they are built here, as a file of its own when GitHub built them. It is one file, whose hash the
# code names (src/game/form_file.hpp).
$form = Get-FormFile $repoRoot
if (-not $FormFile) { $FormFile = if ($FromGitHub) { Find-InTrees "local\$($form.Name)" } else { Join-Path $repoRoot "local\$($form.Name)" } }
$formProblem = Get-FormFileProblem $FormFile $form
# Windows embeds OpenVR so the updater's 17-file allowlist remains unchanged.
# Pin the SDK before asking for the signing password. Nothing is downloaded here.
$vrSdk = Join-Path $repoRoot 'build\openvr'
$vrExpected = [ordered]@{
    'bin/win64/openvr_api.dll' = '5d2ab20db40a68d5042ae52b1caaeabe55e9df09ffe9445ae07e1a3969ef7135'
    'lib/win64/openvr_api.lib' = 'a0bf57c5920f569e8d21ab3e5bc95bac4b73e2016217f8b5b93495a2a7197bbb'
    'headers/openvr.h' = '09bb181b22e41d2d43a1ad57acd008a2562806f66123249ca39d3c73b99cea37'
    'LICENSE' = '9e6d1480fb68e86ceafed312f7e67dadcdc2a99b350b710d624b8f0f0f1a2329'
}
$vrCache = @('DW4_STEAMVR:BOOL=ON', 'DW4_VR_ADDON:BOOL=ON', 'DW4_LOCAL_TEST_ONLY:BOOL=OFF',
    "DW4_OPENVR_SDK:PATH=$($vrSdk.Replace('\','/'))")
$vrArgs = @($vrCache | ForEach-Object { "-D$_" })
$vrProblems = @(foreach ($part in $vrExpected.Keys) {
    $vrSource = Join-Path $vrSdk $part
    if (-not (Test-Path -LiteralPath $vrSource -PathType Leaf) -or
        (Get-Sha256 $vrSource) -cne $vrExpected[$part]) { $part }
})
Add-Check 'OpenVR SDK' ($vrProblems.Count -eq 0) $(if ($vrProblems.Count) {
    "Check build/openvr (docs/RELEASE.md): $($vrProblems -join ', ')"
} else { 'Valve OpenVR 2.18.4, four files verified' })
$formBytes = $null
if (-not $formProblem -and -not $FromGitHub) { $formBytes = [System.Text.Encoding]::GetEncoding(28591).GetString([IO.File]::ReadAllBytes($FormFile)) }
Add-Check 'Kuzuhamon model' (-not $formProblem -or ($TestSign -and $FormFile -and (Test-Path -LiteralPath $FormFile))) "$(if ($formProblem) { "$formProblem " } else { "$FormFile " })(tools/forms/README.md)"
$releaseProblem = ''
if ($Build -eq 0 -and -not $TestSign) {
    $tag = Invoke-Capture 'git' @('-C', $repoRoot, 'rev-parse', '--verify', '--quiet', "refs/tags/v$release^{commit}")
    if ($tag.ExitCode -eq 0 -and $tag.Out.Trim() -ne $commit) { $releaseProblem = ": the tag v$release stands on $($tag.Out.Trim().Substring(0, 8)); raise DW4_PC_RELEASE" }
}
Add-Check 'release number' (-not $releaseProblem) "$release (DW4_PC_RELEASE in CMakeLists.txt)$releaseProblem; the game's own version stays $version"
if ($FromGitHub) {
    # GitHub built the tag, so the tag must be here and stand on this commit; and it builds each version once.
    $tagged = (Invoke-Capture 'git' @('-C', $repoRoot, 'rev-parse', '--verify', '--quiet', "refs/tags/v$release^{commit}")).Out.Trim()
    Add-Check 'GitHub tag' ($Build -eq 0 -and ($TestSign -or $tagged -eq $commit)) $(if ($Build -gt 0) { '-Build N does not go with -FromGitHub: a rebuild gets a new release number' } elseif ($tagged) { "v$release stands on $tagged" } else { "no tag v$release here (git fetch --tags)" })
    if ($GitHubFolder) { $GitHubFolder = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($GitHubFolder) }
    $absent = @(if ($GitHubFolder) { Get-GitHubFileNames $release | Where-Object { -not (Test-Path -LiteralPath (Join-Path $GitHubFolder $_) -PathType Leaf) } })
    Add-Check 'GitHub files' ($absent.Count -eq 0) $(if ($absent) { "$GitHubFolder lacks $($absent -join ', ')" } elseif ($GitHubFolder) { $GitHubFolder } else { "from the draft release v$release of $GitHubRepository" })
    if (-not $Gh) { $command = Get-Command 'gh' -ErrorAction SilentlyContinue; if ($command) { $Gh = $command.Source } }
    $ghVersion = if ($Gh -and (Test-Path -LiteralPath $Gh)) { (Invoke-Capture $Gh @('--version')).Out } else { '' }
    $ghOk = ($ghVersion -match 'gh version (\d+\.\d+\.\d+)' -and [version]$Matches[1] -ge [version]'2.68.0')
    $ghLogin = ($ghOk -and (Invoke-Capture $Gh @('auth', 'status')).ExitCode -eq 0)
    Add-Check 'GitHub CLI' (($ghOk -and $ghLogin) -or ($TestSign -and $GitHubFolder)) $(if (-not $ghOk) { 'gh 2.68 or newer is needed (https://cli.github.com, or -Gh <gh.exe>)' } elseif (-not $ghLogin) { "$Gh`: not logged in ('gh auth login')" } else { $Gh })
}
# The online server and its tests have a repository of their own: a merge of an old branch must not bring them back, nor
# their history.
$serverPaths = @('server', 'tools/online_test')
$strays = @((Invoke-Git (@('ls-files', '--') + $serverPaths)) -split "`n" | Where-Object { $_ })
$strayCommit = Invoke-Git (@('rev-list', '-n', '1', '--full-history', 'HEAD', '--') + $serverPaths)
Add-Check 'game only' ($strays.Count -eq 0 -and -not $strayCommit) $(if ($strays) { "server files in this commit: $($strays.Count), e.g. $($strays[0].Trim())" } elseif ($strayCommit) { "commit $strayCommit of this history touches $($serverPaths -join ' or ')" } else { 'no server file in this commit or its history' })
# Whether this commit fits the online server only the server's release command can tell. It compares the two and names the
# commit it compared; a commit made since then was never compared.
$paired = [string]$env:DW4_PAIRED_COMMIT
$isRelease = (-not $DryRun -and -not $TestSign)
if ($paired -and $paired -eq $commit) { Add-Check 'server check' $true "the server's release command compared this commit with the server" }
elseif ($WithoutServerCheck) { Add-Check 'server check' $true "NOT compared with the server (-WithoutServerCheck): the server must admit online protocol $protocol and hold this commit's data\online" }
elseif ($paired -and -not $DryRun) { Add-Check 'server check' $false "the server was compared with commit $paired, this is $commit`: start the server's release command again" }
else { Add-Check 'server check' (-not $isRelease) "not compared with the server$(if ($isRelease) { ': start the release with the server''s release command, or pass -WithoutServerCheck when you have compared the protocols by hand (docs/RELEASE.md 2)' } else { '; a release run needs the server''s release command or -WithoutServerCheck' })" }

# Pins: two, base64 SHA-256, not tracked by git.
if (-not $PinsFile) { $PinsFile = Find-InTrees 'local\online_pins.txt' }
$pins = @()
if ($PinsFile -and (Test-Path -LiteralPath $PinsFile)) {
    $pins = @(Get-Content -LiteralPath $PinsFile | ForEach-Object { $_.Trim() } | Where-Object { $_ -and -not $_.StartsWith('#') })
    $pinsOk = ($pins.Count -eq 2 -and ($pins | Where-Object { $_ -notmatch '^[A-Za-z0-9+/]{43}=$' }).Count -eq 0 -and $pins[0] -ne $pins[1])
    $tracked = $false
    if (Test-InsideRepository $PinsFile) {
        $tracked = (Invoke-Capture 'git' @('-C', $repoRoot, 'ls-files', '--error-unmatch', $PinsFile)).ExitCode -eq 0
    }
    Add-Check 'server pins' ($pinsOk -and -not $tracked) "$PinsFile$(if (-not $pinsOk) { ": needs exactly two different SPKI pins (base64 SHA-256, 44 characters), has $($pins.Count)" })$(if ($tracked) { ': tracked by git (it must never be committed)' })"
} else {
    Add-Check 'server pins' $false "no local\online_pins.txt (docs/DEVELOPMENT.md)"
}

# Third-party sources.
if (-not $DepsDir) { $DepsDir = Find-InTrees 'build\Release\_deps' }
$depsNames = @('sdl3-src', 'imgui_src-src', 'pl_mpeg_src-src', 'stb_src-src', 'zstd_src-src')
$depsMissing = @()
if ($DepsDir) { $depsMissing = @($depsNames | Where-Object { -not (Test-Path -LiteralPath (Join-Path $DepsDir $_)) }) }
Add-Check 'third-party sources' ($DepsDir -and $depsMissing.Count -eq 0) "$DepsDir$(if ($depsMissing) { ": missing $($depsMissing -join ', ')" })"

# The game data for ctest: none is allowed and said, a wrong folder would skip the tests unnoticed.
$testDataNote = 'none (-TestData or DW4_TEST_DATA): ctest skips the tests that need the game data and runs others only in part'
$testDataOk = (-not $TestData -or (Test-Path -LiteralPath "$TestData\files" -PathType Container))
if ($TestData -and $testDataOk) { $TestData = (Resolve-Path -LiteralPath $TestData).ProviderPath }
Add-Check 'test data' $testDataOk $(if (-not $TestData) { $testDataNote } elseif ($testDataOk) { $TestData } else { "$TestData`: no extracted game there (no folder 'files' in it)" })

# The Android SDK and the pinned packages (android\app\build.gradle).
$gradleText = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'android\app\build.gradle')
$ndkVersion = if ($gradleText -match "ndkVersion '([^']+)'") { $Matches[1] } else { '' }
$cmakeVersion = if ($gradleText -cmatch "(?m)^\s+version '(\d+\.\d+\.\d+)'") { $Matches[1] } else { '' }
$buildToolsVersion = if ($gradleText -match "buildToolsVersion '([^']+)'") { $Matches[1] } else { '' }
$compileSdk = if ($gradleText -match 'compileSdk (\d+)') { $Matches[1] } else { '' }
$minSdk = if ($gradleText -match 'minSdk (\d+)') { $Matches[1] } else { '' }
$targetSdk = if ($gradleText -match 'targetSdk (\d+)') { $Matches[1] } else { '' }
$agpVersion = if ((Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'android\build.gradle')) -match "com\.android\.application' version '([^']+)'") { $Matches[1] } else { '' }
$wrapperText = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'android\gradle\wrapper\gradle-wrapper.properties')
$gradleVersion = if ($wrapperText -match 'gradle-(\d+\.\d+(\.\d+)?)-bin\.zip') { $Matches[1] } else { '' }
$sdk = $null
$localProperties = Join-Path $repoRoot 'android\local.properties'
if (Test-Path -LiteralPath $localProperties) {
    foreach ($line in Get-Content -LiteralPath $localProperties) {
        if ($line -match '^\s*sdk\.dir\s*=\s*(.+?)\s*$') { $sdk = $Matches[1].Replace('\:', ':').Replace('\\', '\') }
    }
}
foreach ($candidate in @($sdk, $env:ANDROID_SDK_ROOT, $env:ANDROID_HOME, (Join-Path $env:LOCALAPPDATA 'Android\Sdk'))) {
    if ($candidate -and (Test-Path -LiteralPath (Join-Path $candidate 'platform-tools'))) { $sdk = (Resolve-Path -LiteralPath $candidate).Path; break }
}
$ndkDir = if ($sdk) { Join-Path $sdk "ndk\$ndkVersion" } else { '' }
$ndkRevision = ''
if ($ndkDir -and (Test-Path -LiteralPath (Join-Path $ndkDir 'source.properties'))) {
    foreach ($line in Get-Content -LiteralPath (Join-Path $ndkDir 'source.properties')) { if ($line -match '^Pkg\.Revision\s*=\s*(\S+)') { $ndkRevision = $Matches[1] } }
}
Add-Check 'NDK' ($ndkVersion -and $ndkRevision -eq $ndkVersion) "ndkVersion $ndkVersion (build.gradle), installed $ndkRevision at $ndkDir"
$sdkCmake = if ($sdk) { Join-Path $sdk "cmake\$cmakeVersion\bin\cmake.exe" } else { '' }
$sdkNinja = if ($sdk) { Join-Path $sdk "cmake\$cmakeVersion\bin\ninja.exe" } else { '' }
Add-Check 'SDK CMake' ($sdkCmake -and (Test-Path -LiteralPath $sdkCmake) -and (Test-Path -LiteralPath $sdkNinja)) "cmake;$cmakeVersion"
$buildTools = if ($sdk) { Join-Path $sdk "build-tools\$buildToolsVersion" } else { '' }
$apksigner = Join-Path $buildTools 'apksigner.bat'
$zipalign = Join-Path $buildTools 'zipalign.exe'
$aapt2 = Join-Path $buildTools 'aapt2.exe'
Add-Check 'build tools' ($buildToolsVersion -and (Test-Path -LiteralPath $apksigner) -and (Test-Path -LiteralPath $zipalign) -and (Test-Path -LiteralPath $aapt2)) "build-tools;$buildToolsVersion (apksigner, zipalign, aapt2)"
Add-Check 'compile SDK' ($sdk -and (Test-Path -LiteralPath (Join-Path $sdk "platforms\android-$compileSdk"))) "platforms;android-$compileSdk, minSdk $minSdk, targetSdk $targetSdk, AGP $agpVersion"
$adb = if ($sdk) { Join-Path $sdk 'platform-tools\adb.exe' } else { '' }
$emulatorExe = if ($sdk) { Join-Path $sdk 'emulator\emulator.exe' } else { '' }
Add-Check 'adb' ($adb -and (Test-Path -LiteralPath $adb)) $adb

$javaHome = if ($env:JAVA_HOME) { $env:JAVA_HOME } else { Join-Path $env:ProgramFiles 'Java\jdk-17' }
$javaVersion = ''
if (Test-Path -LiteralPath (Join-Path $javaHome 'bin\java.exe')) {
    $r = Invoke-Capture (Join-Path $javaHome 'bin\java.exe') @('-version')
    if ($r.Err -match 'version "([^"]+)"') { $javaVersion = $Matches[1] }
}
Add-Check 'JDK 17' ($javaVersion -like '17.*') "$javaHome ($javaVersion)"
$gradleHome = if ($env:DW4_GRADLE_USER_HOME) { $env:DW4_GRADLE_USER_HOME } else { Join-Path $env:USERPROFILE '.gradle-dw4' }
$gradleDist = @(Get-ChildItem -LiteralPath (Join-Path $gradleHome 'wrapper\dists') -Directory -Filter "gradle-$gradleVersion-bin" -ErrorAction SilentlyContinue)
Add-Check 'Gradle' ($gradleVersion -and $gradleDist.Count -gt 0) "Gradle $gradleVersion in DW4_PC's Gradle user home $gradleHome (offline)"

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vsRoot = ''; $vsVersion = ''
if (Test-Path -LiteralPath $vswhere) {
    $vsRoot = (Invoke-Capture $vswhere @('-latest', '-prerelease', '-products', '*', '-requires', 'Microsoft.VisualStudio.Component.VC.Tools.x86.x64', '-property', 'installationPath')).Out.Trim()
    $vsVersion = (Invoke-Capture $vswhere @('-latest', '-prerelease', '-products', '*', '-requires', 'Microsoft.VisualStudio.Component.VC.Tools.x86.x64', '-property', 'installationVersion')).Out.Trim()
}
$vcvars = if ($vsRoot) { Join-Path $vsRoot 'VC\Auxiliary\Build\vcvars64.bat' } else { '' }
$vsCmake = if ($vsRoot) { Join-Path $vsRoot 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe' } else { '' }
$vsCtest = if ($vsRoot) { Join-Path $vsRoot 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\ctest.exe' } else { '' }
Add-Check 'Visual Studio' ($vcvars -and (Test-Path -LiteralPath $vcvars) -and (Test-Path -LiteralPath $vsCmake)) "$vsRoot ($vsVersion)"

$pythonExe = ''
foreach ($candidate in @($Python, 'python', 'py')) {
    if (-not $candidate) { continue }
    $command = Get-Command $candidate -ErrorAction SilentlyContinue
    if (-not $command) { continue }
    $arguments = if ($candidate -eq 'py') { @('-3', '--version') } else { @('--version') }
    $r = Invoke-Capture $command.Source $arguments
    if ($r.ExitCode -eq 0 -and ($r.Out + $r.Err) -match 'Python 3\.') { $pythonExe = $command.Source; if ($candidate -eq 'py') { $pythonExe = "$($command.Source)|-3" }; break }
}
Add-Check 'Python 3' ([bool]$pythonExe) $(if ($pythonExe) { $pythonExe.Replace('|', ' ') } else { 'pass -Python' })
$bash = ''
foreach ($candidate in @((Join-Path $env:ProgramFiles 'Git\bin\bash.exe'), (Join-Path $env:ProgramFiles 'Git\usr\bin\bash.exe'))) {
    if (Test-Path -LiteralPath $candidate) { $bash = $candidate; break }
}
Add-Check 'Git Bash' ([bool]$bash) $bash
$detSh = Find-InTrees 'work\dref\checks\det.sh'
$detScript = Find-InTrees 'work\dref\scripts\newgame_dng101b1.txt'
Add-Check 'det.sh' ($detSh -and $detScript) "$detSh, $detScript"
$detAndroid = Join-Path $repoRoot 'tools\android\det_android.sh'

# Signing: the expected certificate, the key file outside the repository, no key files inside it.
$certFile = Join-Path $repoRoot 'android\release_certificate.txt'
$releaseCert = ''; $refusedCerts = @{}
foreach ($line in Get-Content -LiteralPath $certFile) {
    if ($line -match '^\s*release:\s*(\S+)') { $releaseCert = $Matches[1].ToLowerInvariant() }
    if ($line -match '^\s*refuse:\s*([0-9a-fA-F]{64})\s*(.*)$') { $refusedCerts[$Matches[1].ToLowerInvariant()] = $Matches[2].Trim() }
}
$debugKeystore = Join-Path $env:USERPROFILE '.android\debug.keystore'
$debugCert = ''
if (Test-Path -LiteralPath $debugKeystore) {
    $r = Invoke-Capture (Join-Path $javaHome 'bin\keytool.exe') @('-J-Duser.language=en', '-list', '-v', '-keystore', $debugKeystore, '-storepass', 'android', '-alias', 'androiddebugkey')
    if ($r.Out -match 'SHA256:\s*([0-9A-F:]{95})') { $debugCert = $Matches[1].Replace(':', '').ToLowerInvariant() }
}
if ($debugCert) { $refusedCerts[$debugCert] = "the SDK's debug key ($debugKeystore)" }
if ($TestSign) {
    $Keystore = $debugKeystore
    $KeyAlias = 'androiddebugkey'
    Add-Check 'signing (TEST)' ([bool]$debugCert) "TEST: the SDK's debug key $debugKeystore (certificate $debugCert); every output is marked TEST"
} else {
    if (-not $Keystore) { $Keystore = if ($env:DW4_RELEASE_KEYSTORE) { $env:DW4_RELEASE_KEYSTORE } else { Join-Path $env:USERPROFILE '.dw4-signing\dw4pc-release.p12' } }
    $problems = @()
    if ($releaseCert -notmatch '^[0-9a-f]{64}$') { $problems += 'android\release_certificate.txt holds no certificate yet (the placeholder: create the release key first, docs/RELEASE.md)' }
    elseif ($refusedCerts.ContainsKey($releaseCert)) { $problems += "android\release_certificate.txt names a refused certificate: $($refusedCerts[$releaseCert])" }
    if (-not (Test-Path -LiteralPath $Keystore)) { $problems += "no keystore at $Keystore" }
    elseif (Test-InsideRepository $Keystore) { $problems += "the keystore $Keystore lies inside the repository" }
    $leaf = [System.IO.Path]::GetFileName($Keystore)
    if ($leaf -match '(?i)emusavesync|debug\.keystore' -or [System.IO.Path]::GetFullPath($Keystore).StartsWith((Join-Path $env:USERPROFILE '.android\'), [System.StringComparison]::OrdinalIgnoreCase)) {
        $problems += "$Keystore is another project's or the SDK's key (DW4_PC's release key lives in %USERPROFILE%\.dw4-signing)"
    }
    if ($KeystorePasswordEnv -and -not [Environment]::GetEnvironmentVariable($KeystorePasswordEnv)) { $problems += "the environment variable $KeystorePasswordEnv is empty" }
    # The password now, before anything is built (a wrong one would stop the run after the builds, an unattended
    # run would wait at the prompt): keytool opens the keystore with it. It stays in memory as a SecureString and
    # reaches keytool's and apksigner's environment only (never a command line or a file). A dry run asks nothing.
    $passwordNote = ''
    $stopped = @($checks | Where-Object { -not $_.Ok }).Count -gt 0
    if ($problems.Count -eq 0 -and $stopped) { $passwordNote = '; the password was not asked: another check failed' }
    elseif ($problems.Count -eq 0 -and -not $DryRun) {
        $script:signingSecret = if ($KeystorePasswordEnv) { ConvertTo-SecureString -String ([Environment]::GetEnvironmentVariable($KeystorePasswordEnv)) -AsPlainText -Force } else {
            Read-Host -AsSecureString "Password of the release keystore $Keystore" }
        $plain = [Runtime.InteropServices.Marshal]::PtrToStringBSTR([Runtime.InteropServices.Marshal]::SecureStringToBSTR($script:signingSecret))
        $r = Invoke-Capture (Join-Path $javaHome 'bin\keytool.exe') @('-J-Duser.language=en', '-list', '-keystore', $Keystore, '-alias', $KeyAlias, '-storepass:env', 'DW4_SIGNING_PASSWORD') @{ DW4_SIGNING_PASSWORD = $plain }
        $plain = $null
        if ($r.ExitCode -ne 0) { $problems += "the password does not open $Keystore (alias $KeyAlias): $(($r.Out + $r.Err).Trim() -replace '\s+', ' ')" }
        else { $passwordNote = '; the password opens it' }
    } elseif ($DryRun) { $passwordNote = '; the password is asked and checked when a real run starts' }
    Add-Check 'signing' ($problems.Count -eq 0) $(if ($problems) { $problems -join '; ' } else { "$Keystore, alias $KeyAlias, certificate $releaseCert$passwordNote" })
}
# The APK's ABIs: arm64-v8a only (the AYN Thor); a test run may add x86_64.
$apkAbis = @('arm64-v8a')
if ($TestAbis) {
    $apkAbis = @($TestAbis.Split(',') | ForEach-Object { $_.Trim() } | Where-Object { $_ })
    $abisOk = $TestSign -and ($apkAbis -contains 'arm64-v8a') -and (@($apkAbis | Where-Object { @('arm64-v8a', 'x86_64') -notcontains $_ }).Count -eq 0)
    Add-Check 'ABIs (TEST)' $abisOk "$($apkAbis -join ', ')$(if (-not $TestSign) { ': -TestAbis is for -TestSign runs only (a release is arm64-v8a only)' } elseif (-not $abisOk) { ': arm64-v8a and optionally x86_64' })"
}
# No key or signing file in the checkout: every file git tracks or would add (git ls-files: the tracked ones and
# the untracked ones no .gitignore excludes). Ignored files (build output) never reach a package; the package checks
# below look at what does.
$listed = Invoke-Capture 'git' @('-C', $repoRoot, 'ls-files', '-co', '--exclude-standard')
if ($listed.ExitCode -ne 0) { Stop-Release "git ls-files: $($listed.Err.Trim())" }
$keyFiles = @($listed.Out -split "`r?`n" | Where-Object { $_ } |
    Where-Object { [System.IO.Path]::GetFileName($_) -match '(?i)\.(jks|keystore|p12|pfx|pem|key)$|signing.*\.properties$|keystore.*\.properties$' } |
    ForEach-Object { Join-Path $repoRoot $_.Replace('/', '\') })
Add-Check 'no keys in the checkout' ($keyFiles.Count -eq 0) $(if ($keyFiles) { $keyFiles -join ', ' } else { 'none (the files git tracks or would add)' })

# The det gates' devices.
$emulatorSerial = $Emulator
if ($Emulator) {
    $state = (Invoke-Capture $adb @('-s', $Emulator, 'get-state')).Out.Trim()
    if (-not $state) { $state = "not running yet: the det gate waits up to $EmulatorWaitMinutes minutes for it" }
    Add-Check 'emulator' ($Emulator -match '^emulator-\d+$') "$Emulator ($state)"
} else {
    $avds = if ($emulatorExe -and (Test-Path -LiteralPath $emulatorExe)) { @((Invoke-Capture $emulatorExe @('-list-avds')).Out -split "`r?`n" | Where-Object { $_ }) } else { @() }
    $emulatorSerial = "emulator-$EmulatorPort"
    $busy = (Invoke-Capture $adb @('devices')).Out -match [regex]::Escape($emulatorSerial)
    Add-Check 'emulator' (($avds -contains $Avd) -and -not $busy) "AVD $Avd started headless as $emulatorSerial$(if ($busy) { ': that port is in use (pass -Emulator or another -EmulatorPort)' })$(if ($avds -notcontains $Avd) { ": no AVD $Avd" })"
}
if ($Device) {
    $state = (Invoke-Capture $adb @('-s', $Device, 'get-state')).Out.Trim()
    Add-Check 'device' ($state -eq 'device') "$Device ($state): det gate on it"
}

# The previous release, the protocol change.
$releaseBase = Join-Path $repoRoot 'dist\release'
$folderName = $release + $(if ($Build -gt 0) { "-b$Build" } else { '' }) + $(if ($TestSign) { '-TEST' } else { '' })
$outDir = Join-Path $releaseBase $folderName
$previous = $null
# Releases whose signed draft was never published (docs/RELEASE.md, the table): players never had them, so their
# folder in dist\release (kept by the owner) is never the previous release, and -PreviousManifest may not name one.
# 0.2.2: skipped by the owner's decision of 2 December 2026; players update from 0.2.1 (protocol 50) to 0.2.3.
$neverPublished = @('0.2.2')
$skippedDrafts = @()
$previousProblem = ''
# The manifests this script reads: /3 is its own, /2 (up to 0.2.10) also held the server's half, which nothing here needs.
$readableManifests = @('dw4pc-release/2', 'dw4pc-release/3')
if ($PreviousManifest) {
    if (-not (Test-Path -LiteralPath $PreviousManifest -PathType Leaf)) { $previousProblem = "-PreviousManifest: there is no file $PreviousManifest" }
    else {
        $previous = Get-Content -Raw -LiteralPath $PreviousManifest | ConvertFrom-Json
        if ($readableManifests -notcontains [string]$previous.format) {
            $previousProblem = "-PreviousManifest: $PreviousManifest is no manifest of a game release (format '$($previous.format)', wanted $($readableManifests -join ' or ')); the online server's releases have a manifest.json of their own"
            $previous = $null
        } elseif ($neverPublished -contains [string]$previous.version) {
            $previousProblem = "-PreviousManifest names release $($previous.version), which was never published: name the last published release's manifest"
        } elseif ([bool]$previous.test_signed -and -not $TestSign) {
            $previousProblem = "-PreviousManifest names a TEST run of $($previous.version): name the last published release's manifest"
        }
    }
} elseif (Test-Path -LiteralPath $releaseBase) {
    # (Manifests name the release number in "version" since format dw4pc-release/2; the game's in "game_version".)
    $current = [version]"$release.$Build"
    $candidates = foreach ($file in Get-ChildItem -LiteralPath $releaseBase -Directory | ForEach-Object { Join-Path $_.FullName 'manifest.json' } | Where-Object { Test-Path -LiteralPath $_ }) {
        $m = Get-Content -Raw -LiteralPath $file | ConvertFrom-Json
        if ($readableManifests -notcontains [string]$m.format -or [bool]$m.test_signed -ne [bool]$TestSign) { continue }
        if ($neverPublished -contains [string]$m.version) { $skippedDrafts += [string]$m.version; continue }
        $v = [version]"$($m.version).$($m.android.versionCode % 100)"
        if ($v -lt $current) { [pscustomobject]@{ Version = $v; Manifest = $m; File = $file } }
    }
    $newest = @($candidates | Sort-Object Version -Descending | Select-Object -First 1)
    if ($newest.Count -gt 0) { $previous = $newest[0].Manifest; $PreviousManifest = $newest[0].File }
}
# A release needs the last published one's manifest. Without it (a release branch's worktree has no dist\release of its own)
# or with an older one the run would call a protocol change none, or none a change, and compare its files with the wrong
# zip. The committed notes say which release that is.
if (-not $previousProblem -and -not $TestSign) {
    $lastPublished = Get-LastPublishedRelease (Join-Path $repoRoot 'docs\changelog') $release
    $wanted = if ($lastPublished) { "release $lastPublished, the last published one by docs\changelog" } else { 'the last published release' }
    if (-not $previous) { $previousProblem = "a release needs the manifest.json of $wanted`: name it with -PreviousManifest or copy it to dist\release\$(if ($lastPublished) { $lastPublished } else { '<release>' })\" }
    elseif ($lastPublished -and [version][string]$previous.version -lt [version]$lastPublished) {
        $previousProblem = "that is not $wanted`: name its manifest.json with -PreviousManifest (a release that was never published says so in its notes' second line, 'NEVER RELEASED: ...')"
    }
}
$previousProtocolValue = if ($previous) { [int]$previous.protocol.online } else { 0 }
$protocolChanged = ($previousProtocolValue -ne $protocol)
$previousText = if ($previous) { "$($previous.version) build $($previous.android.versionCode % 100), protocol $($previous.protocol.online), commit $($previous.commit) ($PreviousManifest)" } else { 'none' }
if ($skippedDrafts.Count -gt 0) { $previousText += "; skipped in dist\release: $(($skippedDrafts | Sort-Object -Unique) -join ', ') (never published)" }
# (An installed app takes only a higher versionCode as an update: with the game's version forgotten the APK would reach nobody.)
$gameProblem = ''
if ($previous -and -not $TestSign -and $versionCode -le [int]$previous.android.versionCode) { $gameProblem = "the game's versionCode $versionCode (VERSION $version, build $Build) is not above the previous release's $($previous.android.versionCode): raise VERSION in CMakeLists.txt, or -Build N for a rebuild" }
$previousProblems = @(@($previousProblem, $gameProblem) | Where-Object { $_ })
Add-Check 'previous release' ($previousProblems.Count -eq 0) "$previousText$(if ($previousProblems) { ": $($previousProblems -join '; ')" })"
if (-not $TestSign -and (Test-Path -LiteralPath $outDir)) { Add-Check 'output' $false "$outDir exists (a release is never overwritten; -Build N makes a rebuild; left by a run that reached no player: docs/RELEASE.md section 2 step 2)" }
if ($ReuseBuild -and -not $TestSign) { Add-Check 'reuse' $false '-ReuseBuild is for test runs only (a release builds from nothing)' }

$changelogSource = Join-Path $repoRoot "docs\changelog\$release.txt"
$hasChangelog = Test-Path -LiteralPath $changelogSource
if ($hasChangelog) {
    # (Its first line names the release; the run writes its own date there: scripts\release_notes.ps1.)
    $changelogText = Get-Content -Raw -Encoding UTF8 -LiteralPath $changelogSource
    $changelogProblem = Get-ChangelogHeadProblem $changelogText $release
    # The footer describes the actual build. The same draft can also appear on the website.
    if (-not $changelogProblem -and -not $FromGitHub -and $changelogText -match '\bbuilt\s+by\s+GitHub\b') {
        $changelogProblem = 'Remove the "built by GitHub" claim for a local build. It requires -FromGitHub.'
    }
    Add-Check 'changelog' (-not $changelogProblem) "docs\changelog\$release.txt$(if ($changelogProblem) { ": $changelogProblem" } else { ": its first line gets the date of the run ($(Get-Date -Format 'dd.MM.yyyy') today)" })"
} elseif (-not $TestSign) {
    Add-Check 'changelog' $false "docs\changelog\$release.txt: missing (the release notes in English, committed with the release)"
}

# ---------------------------------------------------------------------------------------------------------------
# The values and the plan
# ---------------------------------------------------------------------------------------------------------------

$buildDir = Join-Path $repoRoot "build\Release-$release"
$logDir = Join-Path $buildDir 'logs'
# The Windows zip's name is package_windows.ps1's (DW4_PC-<release>-windows-x64.zip, as 0.2.1's).
$zipName = "DW4_PC-$release-windows-x64.zip"
# (A rebuild's APK keeps the release's name: the app's own update looks for exactly DW4_PC-<release>-android-arm64.apk, GameRelease.java.)
$apkName = "DW4_PC-$release" + $(if ($Build -gt 0 -and $TestSign) { "-build$Build" } else { '' }) + '-android-arm64' + $(if ($apkAbis -contains 'x86_64') { '-x86_64' } else { '' }) + $(if ($TestSign) { '-TESTSIGNED' } else { '' }) + '.apk'

Write-Host ''
Write-Host "DW4_PC release $release$(if ($TestSign) { ' (TEST: signed with the debug key, not for distribution)' })"
Write-Host "  commit            $commit ($branch)"
Write-Host "  game version      $version, versionCode $versionCode (build $Build)"
Write-Host "  protocols         online $protocol, LAN $lanProtocol; previous release: $previousText"
Write-Host "  protocol changed  $(if ($protocolChanged) { "yes ($(if ($previousProtocolValue -gt 0) { $previousProtocolValue } else { 'unknown' }) -> $protocol)" } else { 'no' })"
if ($FromGitHub) { Write-Host "  packages          GitHub's, from $(if ($GitHubFolder) { $GitHubFolder } else { "the draft release v$release" }); the lines below name the tests and the comparison built here" }
Write-Host "  Windows           tests: $buildDir\tests (Release, DW4_ONLINE_DEV=OFF, DW4_ONLINE_REQUIRE_PINS=ON); package: scripts\package_windows.ps1 -> $zipName"
Write-Host "  Android           assembleRelease $($apkAbis -join ', '), minSdk $minSdk, targetSdk $targetSdk -> $apkName"
Write-Host "  signing           $(if ($TestSign) { "TEST: $debugKeystore" } else { "$Keystore (alias $KeyAlias), expected certificate $releaseCert" })"
Write-Host "  det gates         PC (det.sh twice) $DetFingerprints / $DetAudio; emulator $emulatorSerial$(if (-not $Emulator) { " (AVD $Avd, started and stopped by this run)" })$(if ($Device) { "; device $Device" } else { '; no device (-Device)' })"
Write-Host "  update test       $(if ($UpdateTest) { if ($UpdateSerial) { $UpdateSerial } else { $emulatorSerial } } else { 'no (-UpdateTest)' })"
Write-Host "  output            $outDir"
Write-Host "  tools             MSVC $vsVersion; NDK $ndkVersion; CMake $cmakeVersion; build-tools $buildToolsVersion; JDK $javaVersion; Gradle $gradleVersion; AGP $agpVersion"
Write-Host ''
Write-Host 'Preflight:'
foreach ($c in $checks) { Write-Host ("  [{0}] {1,-24} {2}" -f $(if ($c.Ok) { 'ok' } else { 'FAIL' }), $c.Name, $c.Detail) }
$failed = @($checks | Where-Object { -not $_.Ok })
if ($PlanFile) {
    # The plan (dw4pc-plan/1) for the server's release command. An old one never stays for a run that failed.
    $PlanFile = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($PlanFile)
    if (Test-Path -LiteralPath $PlanFile) { Remove-Item -LiteralPath $PlanFile -Force }
    if ($failed.Count -eq 0) {
        $plan = [ordered]@{ format = 'dw4pc-plan/1'; release = $release; game_version = $version; test = [bool]$TestSign; build = $Build
            protocol = [ordered]@{ online = $protocol; lan = $lanProtocol }; commit = $commit; repository = [string]$repoRoot; output = $outDir }
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $PlanFile) | Out-Null
        Write-TextFile $PlanFile (($plan | ConvertTo-Json -Depth 4) + "`n")
    }
}
if ($DryRun) {
    Write-Host ''
    if ($failed.Count -gt 0) { Write-Host "Dry run: $($failed.Count) check(s) failed; a release run would stop here."; exit 1 }
    Write-Host "Dry run: every check passed; nothing was built$(if ($PlanFile) { ", the plan is in $PlanFile" } else { ' or written' })."
    exit 0
}
if ($failed.Count -gt 0) { Stop-Release "preflight: $(($failed | ForEach-Object { $_.Name }) -join ', ') failed" }

# ---------------------------------------------------------------------------------------------------------------
# The run
# ---------------------------------------------------------------------------------------------------------------

if (-not $ReuseBuild -and (Test-Path -LiteralPath $buildDir)) { Remove-Item -LiteralPath $buildDir -Recurse -Force }
New-Item -ItemType Directory -Force -Path $logDir | Out-Null
$script:logFile = Join-Path $logDir 'release.log'
Write-Log "DW4_PC release $release, game $version (commit $commit, $(Get-Date -Format 'yyyy-MM-dd HH:mm:ss'))$(if ($TestSign) { ' TEST' })"
foreach ($c in $checks) { Write-Log ("  [{0}] {1}: {2}" -f $(if ($c.Ok) { 'ok' } else { 'FAIL' }), $c.Name, $c.Detail) }
$staging = Join-Path $buildDir 'out'
# (An earlier run that stopped half-way may have left its outputs there.)
if (Test-Path -LiteralPath $staging) { Remove-Item -LiteralPath $staging -Recurse -Force }
New-Item -ItemType Directory -Force -Path $staging | Out-Null
$startedEmulator = $null
$fetchContent = @(
    "-DFETCHCONTENT_SOURCE_DIR_SDL3=$((Join-Path $DepsDir 'sdl3-src').Replace('\', '/'))",
    "-DFETCHCONTENT_SOURCE_DIR_IMGUI_SRC=$((Join-Path $DepsDir 'imgui_src-src').Replace('\', '/'))",
    "-DFETCHCONTENT_SOURCE_DIR_PL_MPEG_SRC=$((Join-Path $DepsDir 'pl_mpeg_src-src').Replace('\', '/'))",
    "-DFETCHCONTENT_SOURCE_DIR_STB_SRC=$((Join-Path $DepsDir 'stb_src-src').Replace('\', '/'))",
    "-DFETCHCONTENT_SOURCE_DIR_ZSTD_SRC=$((Join-Path $DepsDir 'zstd_src-src').Replace('\', '/'))",
    '-DFETCHCONTENT_FULLY_DISCONNECTED=ON')
$releaseDefinitions = @('-DDW4_ONLINE_DEV=OFF', '-DDW4_ONLINE_REQUIRE_PINS=ON', '-DDW4_ONLINE_PINS=',
    "-DDW4_ONLINE_PINS_FILE=$($PinsFile.Replace('\', '/'))", "-DDW4_PC_COMMIT=$commit")

# What a program of this release prints at start (game_main.cpp): the version, the commit, the protocol, the data.
function Get-RunIdentity([string]$Log) {
    $text = Get-Content -Raw -LiteralPath $Log
    $identity = [ordered]@{ Version = ''; Commit = ''; Protocol = 0; DataHash = ''; SelfTest = '' }
    if ($text -match 'DW4_PC (\S+), commit (\S+), online protocol (\d+)') { $identity.Version = $Matches[1]; $identity.Commit = $Matches[2]; $identity.Protocol = [int]$Matches[3] }
    if ($text -match 'data_hash ([0-9a-f]{16})') { $identity.DataHash = $Matches[1] }
    if ($text -match 'math self-test: (\S+)') { $identity.SelfTest = $Matches[1] }
    return [pscustomobject]$identity
}
# det.sh's / det_android.sh's lines: "runN <lines> lines md5 <fingerprints> audio <audio> | ...".
function Read-DetLines([string]$Log, [string]$Platform) {
    $runs = @(Get-Content -LiteralPath $Log | Where-Object { $_ -match '^run(\d) (\d+) lines md5 ([0-9a-f]{8}) audio ([0-9a-f]{8})' } | ForEach-Object {
        [pscustomobject]@{ Run = [int]$Matches[1]; Lines = [int]$Matches[2]; Fingerprints = $Matches[3]; Audio = $Matches[4] } })
    if ($runs.Count -ne 2) { Stop-Release "det gate ${Platform}: no result lines in $Log" }
    foreach ($run in $runs) {
        Write-Log ("   {0} run{1}: {2} lines, {3} / {4}" -f $Platform, $run.Run, $run.Lines, $run.Fingerprints, $run.Audio)
        if ($run.Lines -eq 0 -or $run.Fingerprints -ne $DetFingerprints -or $run.Audio -ne $DetAudio) {
            Stop-Release "det gate ${Platform}: run$($run.Run) gave $($run.Fingerprints) / $($run.Audio), the reference is $DetFingerprints / $DetAudio"
        }
    }
    return $runs
}
function Assert-Identity($Identity, [string]$Platform) {
    if ($Identity.Version -ne $version -or $Identity.Commit -ne $commit -or $Identity.Protocol -ne $protocol) {
        Stop-Release "det gate ${Platform}: the program says version $($Identity.Version), commit $($Identity.Commit), protocol $($Identity.Protocol); the release is game $version, $commit, $protocol"
    }
    if ($Identity.SelfTest -ne 'passed') { Stop-Release "det gate ${Platform}: math self-test $($Identity.SelfTest)" }
    if ($Identity.DataHash -notmatch '^[0-9a-f]{16}$') { Stop-Release "det gate ${Platform}: no data_hash line" }
}

function Invoke-ApkCheck([string[]]$Arguments) {
    $python = $pythonExe.Split('|')
    return Invoke-Capture $python[0] (@($python | Select-Object -Skip 1) + @(Join-Path $repoRoot 'tools\android\check_apk.py') + $Arguments)
}
function Invoke-Adb([string]$Serial, [string[]]$Arguments, [int]$TimeoutSeconds = 600) {
    return Invoke-Capture $adb (@('-s', $Serial) + $Arguments) @{ MSYS_NO_PATHCONV = '1' } $TimeoutSeconds
}
function Start-Emulator {
    Write-Log "   starting AVD $Avd headless as $emulatorSerial (idle priority)"
    $emuLog = Join-Path $logDir 'emulator.log'
    $line = (Join-CmdLine @($emulatorExe, '-avd', $Avd, '-no-window', '-no-audio', '-gpu', 'swiftshader_indirect', '-no-snapshot', '-no-boot-anim', '-port', "$EmulatorPort")) + " < nul > ""$emuLog"" 2>&1"
    # Through ShellExecute (Start-Process -WindowStyle Hidden): the emulator inherits no handle of this process (a
    # pipe it held open would keep this run, or whoever reads its output, waiting until the emulator ends).
    Start-Process -FilePath $env:ComSpec -ArgumentList @('/d', '/c', "start """" /low /b $line") -WindowStyle Hidden
    $deadline = (Get-Date).AddSeconds(900)
    do {
        Start-Sleep -Seconds 5
        $booted = (Invoke-Adb $emulatorSerial @('shell', 'getprop', 'sys.boot_completed') 30).Out.Trim()
    } while ($booted -ne '1' -and (Get-Date) -lt $deadline)
    if ($booted -ne '1') { Stop-Release "the emulator $emulatorSerial did not boot within 15 minutes ($emuLog)" }
    $process = Get-CimInstance Win32_Process -Filter "Name like 'emulator%' or Name like 'qemu%'" | Where-Object { $_.CommandLine -match "-avd\s+$([regex]::Escape($Avd))\b" -and $_.CommandLine -match "-port\s+$EmulatorPort\b" } | Select-Object -First 1
    Write-Log "   $emulatorSerial booted$(if ($process) { " (process $($process.ProcessId))" })"
    return $(if ($process) { [int]$process.ProcessId } else { -1 })
}
function Stop-Emulator {
    Write-Log "   stopping $emulatorSerial (adb emu kill)"
    [void](Invoke-Capture $adb @('-s', $emulatorSerial, 'emu', 'kill') @{} 60)
    $deadline = (Get-Date).AddSeconds(120)
    while ((Get-Date) -lt $deadline -and ((Invoke-Capture $adb @('devices')).Out -match [regex]::Escape($emulatorSerial))) { Start-Sleep -Seconds 3 }
}

try {
    # -----------------------------------------------------------------------------------------------------------
    Write-Step 'Windows: tests, package'
    # The tests in a build of their own (the package's build has none: package_windows.ps1 builds the release game
    # without tests, as every release zip since 0.2.1).
    $testDir = Join-Path $buildDir 'tests'
    $configure = @($vsCmake, '-S', $repoRoot, '-B', $testDir, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release', '-DDW4_BUILD_APP=ON',
        '-DBUILD_TESTING=ON', '-DDW4_GHOST_PROBE=OFF', '-DDW4_ROLLBACK=ON', '-DDW4_ROLLBACK_PROBE=OFF', "-DDW4_TEST_DATA=$(([string]$TestData).Replace('\', '/'))") + $releaseDefinitions + $fetchContent + $vrArgs
    $vcvarsLine = "call $(ConvertTo-CmdArgument $vcvars) >nul 2>nul || exit /b 1"
    Assert-IdleStep 'win_configure' @($vcvarsLine, (Join-CmdLine $configure))
    $cache = Get-Content -LiteralPath (Join-Path $testDir 'CMakeCache.txt')
    foreach ($expected in $vrCache + @('DW4_ONLINE_DEV:BOOL=OFF', 'DW4_ONLINE_REQUIRE_PINS:BOOL=ON', "DW4_PC_COMMIT:STRING=$commit", 'CMAKE_BUILD_TYPE:STRING=Release', 'DW4_GHOST_PROBE:BOOL=OFF', 'DW4_ROLLBACK:BOOL=ON', 'DW4_ROLLBACK_PROBE:BOOL=OFF')) {
        if ($cache -notcontains $expected) { Stop-Release "$testDir\CMakeCache.txt lacks $expected" }
    }
    if ((Get-Content -Raw -LiteralPath (Join-Path $logDir 'win_configure.log')) -notmatch 'DW4Online server pins: 2 ') { Stop-Release 'the configure did not take two server pins' }
    Assert-IdleStep 'win_build' @($vcvarsLine, (Join-CmdLine @($vsCmake, '--build', $testDir, '--parallel', "$Jobs")))
    Assert-IdleStep 'win_ctest' @($vcvarsLine, 'set DW4_NO_ERROR_BOX=1', (Join-CmdLine @($vsCtest, '--test-dir', $testDir, '--output-on-failure')))
    # The server's release command runs this one on the server's own scenarios when the release is done.
    if (-not (Test-Path -LiteralPath (Join-Path $testDir 'dw4_online_script_tests.exe'))) { Stop-Release "no $testDir\dw4_online_script_tests.exe (the server's release command needs it)" }
    $ctestSummary = (Get-Content -LiteralPath (Join-Path $logDir 'win_ctest.log') | Where-Object { $_ -match 'tests passed' } | Select-Object -Last 1)
    Write-Log "   ctest: $ctestSummary"
    Write-Log "   game data: $(if ($TestData) { $TestData } else { $testDataNote })"
    $py = $pythonExe.Split('|')
    $pyLine = { param([string[]]$a) Join-CmdLine (@($py) + $a) }
    Assert-IdleStep 'win_python' @(
        "set PYTHONIOENCODING=utf-8",
        "set PYTHONDONTWRITEBYTECODE=1",
        "set DW4_L10N=$(Join-Path $testDir 'dw4_l10n.exe')",
        "cd /d $(ConvertTo-CmdArgument $repoRoot)",
        ((& $pyLine @('-m', 'unittest', 'discover', '-s', 'tests', '-p', 'test_*.py', '-v')) + ' || exit /b 1'),
        ((& $pyLine @('tests\cli_tests.py', (Join-Path $testDir 'dw4_inspect.exe'))) + ' || exit /b 1'),
        ((& $pyLine @('tests\catalog_cli_tests.py', (Join-Path $testDir 'dw4_catalog.exe'))) + ' || exit /b 1'))

    # The release zip: scripts\package_windows.ps1 (the 0.2.1 layout, its content rules: exactly the install rules'
    # files, a game.tsv only as the committed fan translation's shipped form, no PDB, no profile path, a Windows program
    # without a C++ runtime DLL, exactly the pins of
    # -PinsFile), with this release's commit and third-party sources, into the staging folder. A small script in the
    # logs calls it (an array parameter does not pass through powershell -File).
    $packageBuildDir = Join-Path $buildDir 'win-package'
    $packageName = "DW4_PC-$release-windows-x64"
    $packageStage = Join-Path $packageBuildDir "package\$packageName"
    $zipPath = Join-Path $staging $zipName
    if ($FromGitHub) {
        Write-Step 'GitHub: the files of the draft release, their origin'
        $runLink = 'TEST, its origin was not checked'
        if (-not $GitHubFolder) {
            $GitHubFolder = Join-Path $buildDir 'github'
            New-Item -ItemType Directory -Force -Path $GitHubFolder | Out-Null
            $download = @('release', 'download', "v$release", '--repo', $GitHubRepository, '--dir', $GitHubFolder, '--clobber')
            foreach ($name in Get-GitHubFileNames $release) { $download += @('--pattern', $name) }
            $r = Invoke-Capture $Gh $download @{} 1800
            if ($r.ExitCode -ne 0) { Stop-Release "gh release download v$release`: $($r.Err.Trim())" }
        }
        foreach ($name in Get-GitHubFileNames $release) {
            $file = Join-Path $GitHubFolder $name
            if (-not (Test-Path -LiteralPath $file -PathType Leaf)) { Stop-Release "the draft release v$release has no $name" }
            if ($TestSign) { Write-Log "   $name`: TEST, its origin was NOT checked (SHA-256 $(Get-Sha256 $file))"; continue }
            $r = Invoke-Capture $Gh (Get-ProvenanceArguments $file $release $commit)
            Set-Content -LiteralPath (Join-Path $logDir "provenance_$name.log") -Value ($r.Out + $r.Err) -Encoding utf8
            if ($r.ExitCode -ne 0) { Stop-Release "$name was not built by $GitHubWorkflow from the tag v$release at $commit`: $($r.Err.Trim())" }
            $runLink = Get-GitHubRunLink $r.Out
            if (-not $runLink) { Stop-Release "the record of $name names no run of $GitHubRepository (see $logDir\provenance_$name.log)" }
            Write-Log "   $name`: built by GitHub from v$release, commit $shortCommit (SHA-256 $(Get-Sha256 $file))"
        }
        Copy-Item -LiteralPath (Join-Path $GitHubFolder $zipName) -Destination $zipPath
        if (Test-Path -LiteralPath $packageStage) { Remove-Item -LiteralPath $packageStage -Recurse -Force }
        Expand-Archive -LiteralPath $zipPath -DestinationPath $packageStage
        $apkFromGitHub = Join-Path $GitHubFolder (Get-GitHubFileNames $release)[1]
    } else {
        $literal = { param([string]$Value) "'" + $Value.Replace("'", "''") + "'" }
        $packageCMakeArgs = @($fetchContent) + @("-DDW4_PC_COMMIT=$commit") + $vrArgs
        $packageCall = "& $(& $literal (Join-Path $repoRoot 'scripts\package_windows.ps1')) -Version $(& $literal $release)" +
            " -BuildDirectory $(& $literal $packageBuildDir) -OutputDirectory $(& $literal $staging) -PinsFile $(& $literal $PinsFile)" +
            " -Jobs $Jobs -CMakeArgs @(" + ((@($packageCMakeArgs | ForEach-Object { & $literal $_ })) -join ', ') + ')'
        $packageScript = Join-Path $logDir 'win_package.ps1'
        Write-TextFile $packageScript ((@("`$ErrorActionPreference = 'Stop'", $packageCall, 'exit 0') -join "`r`n") + "`r`n")
        Assert-IdleStep 'win_package' @((Join-CmdLine @('powershell.exe', '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass', '-File', $packageScript)))
        $cache = Get-Content -LiteralPath (Join-Path $packageBuildDir 'CMakeCache.txt')
        foreach ($expected in $vrCache + @('DW4_ONLINE_DEV:BOOL=OFF', 'DW4_ONLINE_REQUIRE_PINS:BOOL=ON', "DW4_PC_COMMIT:STRING=$commit", 'CMAKE_BUILD_TYPE:STRING=Release', 'DW4_GHOST_PROBE:BOOL=OFF', 'DW4_ROLLBACK:BOOL=ON', 'DW4_ROLLBACK_PROBE:BOOL=OFF', 'BUILD_TESTING:BOOL=OFF', 'DW4_GAME_CONSOLE:BOOL=OFF')) {
            if ($cache -notcontains $expected) { Stop-Release "$packageBuildDir\CMakeCache.txt lacks $expected" }
        }
    }
    if (-not (Test-Path -LiteralPath $zipPath)) { Stop-Release "package_windows.ps1 made no $zipPath" }
    if (-not (Test-Path -LiteralPath (Join-Path $packageStage 'DW4_PC.exe'))) { Stop-Release "no $packageStage\DW4_PC.exe" }
    $zipFiles = Get-ZipEntryNames $zipPath
    Test-PackageFiles $zipFiles $zipName
    foreach ($required in @('DW4_PC.exe', 'README.md', 'LICENSE', 'THIRD_PARTY_NOTICES.md', 'licenses/SDL.txt', 'docs/PLAYER_GUIDE.md', 'lang/de/language.ini', 'lang/de/textures.tsv', 'lang/de/game.tsv')) {
        if ($zipFiles -notcontains $required) { Stop-Release "$zipName lacks $required" }
    }
    [void](Test-PackagedLanguage $zipPath $zipFiles '' $zipName)
    $exeBytes = Get-ZipEntryBytes $zipPath 'DW4_PC.exe'
    foreach ($text in @($commit, $pins[0], $pins[1])) {
        if (-not (Test-BinaryContains $exeBytes $text)) { Stop-Release "DW4_PC.exe does not carry $(if ($text -eq $commit) { 'the commit' } else { 'a server pin' })" }
    }
    # (The game reads the model from beside the program only when it knows the hash.)
    if (-not (Test-BinaryContains $exeBytes $form.Sha256)) { Stop-Release "DW4_PC.exe does not know the model file $($form.Name)" }
    if ($formBytes -and -not (Test-BinaryContains $exeBytes $formBytes)) { Stop-Release 'DW4_PC.exe lacks the expected Kuzuhamon model' }
    if (-not (Test-BinaryContains $exeBytes 'DW4_VR_MODE')) { Stop-Release 'DW4_PC.exe lacks SteamVR support' }
    foreach ($asset in @((Join-Path $vrSdk 'bin\win64\openvr_api.dll'),
                          (Join-Path $repoRoot 'scripts\steamvr\input\actions.json'),
                          (Join-Path $repoRoot 'scripts\steamvr\input\bindings_oculus_touch.json'))) {
        $raw = [Text.Encoding]::GetEncoding(28591).GetString([IO.File]::ReadAllBytes($asset))
        if (-not $raw -or -not (Test-BinaryContains $exeBytes $raw)) { Stop-Release "DW4_PC.exe lacks the expected $asset" }
    }
    $exeBytes = $null
    Write-Log "   $zipName`: $($zipFiles.Count) files, $([math]::Round((Get-Item -LiteralPath $zipPath).Length / 1MB, 1)) MB ($(if ($FromGitHub) { 'built by GitHub' } else { 'package_windows.ps1' }))"

    # -----------------------------------------------------------------------------------------------------------
    Write-Step 'Android: assembleRelease, signing, checks'
    $apkUnsigned = Join-Path $repoRoot 'android\app\build\outputs\apk\release\app-release-unsigned.apk'
    if (-not $ReuseBuild) {
        foreach ($stale in @('android\app\.cxx\RelWithDebInfo', 'android\app\build\intermediates\cxx\RelWithDebInfo', 'android\app\build\outputs\apk\release')) {
            $path = Join-Path $repoRoot $stale
            if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path -Recurse -Force }
        }
    }
    Assert-IdleStep 'android_gradle' @(
        "set ""JAVA_HOME=$javaHome""",
        "set ""ANDROID_HOME=$sdk""",
        "set ""ANDROID_SDK_ROOT=$sdk""",
        "call $(ConvertTo-CmdArgument (Join-Path $repoRoot 'android\gradlew-dw4.cmd')) --offline --no-daemon --max-workers=1 -Pdw4.nativeJobs=$Jobs $(ConvertTo-CmdArgument "-Pdw4.abis=$($apkAbis -join ',')") -Pdw4.build=$Build -Pdw4.commit=$commit $(ConvertTo-CmdArgument "-Pdw4.pinsFile=$PinsFile") -Pdw4.requirePins=true -Pdw4.onlineDev=false -Pdw4.rollback=true -Pdw4.rollbackProbe=false -Pdw4.embedForm=$(if ($FromGitHub) { 'false' } else { 'true' }) $(ConvertTo-CmdArgument "-Pdw4.depsDir=$DepsDir") assembleRelease")
    $gradleLog = Get-Content -Raw -LiteralPath (Join-Path $logDir 'android_gradle.log')
    if ($gradleLog -match 'Downloading ') { Stop-Release 'Gradle downloaded something (the release builds offline)' }
    # The online client's development override (DW4_ONLINE_DEV: a loopback test server) stays out of the APK, as the
    # Windows side's cache check: -Pdw4.onlineDev=false on the command line wins over a gradle.properties (the Gradle
    # user home's, the project's) and ORG_GRADLE_PROJECT_dw4.onlineDev; build.gradle names the value it used, and the
    # native release build's CMake cache of every ABI is read back.
    if ($gradleLog -notmatch '(?m)^DW4_ONLINE_DEV: OFF\b') { Stop-Release "Gradle's log lacks 'DW4_ONLINE_DEV: OFF' (android\app\build.gradle's dw4.onlineDev)" }
    foreach ($abi in $apkAbis) {
        $abiCache = @(Get-ChildItem -LiteralPath (Join-Path $repoRoot 'android\app\.cxx\RelWithDebInfo') -Directory -ErrorAction SilentlyContinue |
            ForEach-Object { Join-Path $_.FullName "$abi\CMakeCache.txt" } | Where-Object { Test-Path -LiteralPath $_ } |
            ForEach-Object { Get-Item -LiteralPath $_ } | Sort-Object LastWriteTime -Descending | Select-Object -First 1)
        if ($abiCache.Count -eq 0) { Stop-Release "no CMake cache of the native release build for $abi under android\app\.cxx\RelWithDebInfo" }
        $cacheLines = Get-Content -LiteralPath $abiCache[0].FullName
        foreach ($expected in @('DW4_ONLINE_DEV:BOOL=OFF', 'DW4_ONLINE_REQUIRE_PINS:BOOL=ON', "DW4_PC_COMMIT:STRING=$commit", 'DW4_ROLLBACK:BOOL=ON', 'DW4_ROLLBACK_PROBE:BOOL=OFF')) {
            if ($cacheLines -notcontains $expected) { Stop-Release "$($abiCache[0].FullName) lacks $expected" }
        }
    }
    Write-Log "   native release build: DW4_ONLINE_DEV=OFF, DW4_ONLINE_REQUIRE_PINS=ON, DW4_ROLLBACK=ON, DW4_ROLLBACK_PROBE=OFF, the commit (Gradle's log and the CMake cache of $($apkAbis -join ', '))"
    if (-not (Test-Path -LiteralPath $apkUnsigned)) { Stop-Release "no $apkUnsigned" }
    if ($FromGitHub) {
        # The same commit, NDK and SDK give the same files wherever they are built (docs/RELEASE.md, "The compiler"). So the
        # APK's program is the one the det gates of this commit speak for, and nobody changed it on GitHub's machine.
        $r = Invoke-ApkCheck @('--same', $apkUnsigned, $apkFromGitHub)
        Write-Log "   GitHub's APK beside the one built here: $($r.Out.Trim() -replace '\s*\n\s*', '; ')$($r.Err.Trim())"
        if ($r.ExitCode -ne 0 -and -not $AcceptOtherApk) { Stop-Release "GitHub's APK is not the one this commit gives here (first: this PC's, second: GitHub's). -AcceptOtherApk goes on; then -Device must show the det pair on a real device" }
        $apkUnsigned = Join-Path $buildDir 'github-apk-with-model.apk'
        $r = Invoke-ApkCheck @('--add', $FormFile, $apkFromGitHub, $apkUnsigned)
        if ($r.ExitCode -ne 0) { Stop-Release "the model could not be added to the APK: $($r.Err.Trim())" }
    }
    $r = Invoke-Capture $zipalign @('-c', '-p', '4', $apkUnsigned)
    if ($r.ExitCode -ne 0) { Stop-Release "the unsigned APK is not aligned: $($r.Out)$($r.Err)" }
    $apkPath = Join-Path $staging $apkName
    # APK Signature Scheme v3 only: minSdk 33 (Android 13) checks v3 and never looks at a v1 (JAR) or v2 signature, which
    # apksigner writes too unless told not to. (No v4 signature: its .idsig file only serves adb's incremental install.)
    $signArguments = @('sign', '--ks', $Keystore, '--ks-key-alias', $KeyAlias, '--v1-signing-enabled', 'false', '--v2-signing-enabled', 'false',
        '--v3-signing-enabled', 'true', '--v4-signing-enabled', 'false', '--out', $apkPath)
    $signEnvironment = @{ PATH = "$javaHome\bin;$env:PATH" }
    if ($TestSign) {
        $signArguments += @('--ks-pass', 'pass:android', '--key-pass', 'pass:android')
    } else {
        # The password (asked and checked in the preflight) goes to apksigner's environment only (never a command
        # line, a file or this process's environment).
        $password = [Runtime.InteropServices.Marshal]::PtrToStringBSTR([Runtime.InteropServices.Marshal]::SecureStringToBSTR($script:signingSecret))
        $signEnvironment['DW4_SIGNING_PASSWORD'] = $password
        $signArguments += @('--ks-pass', 'env:DW4_SIGNING_PASSWORD', '--key-pass', 'env:DW4_SIGNING_PASSWORD')
    }
    $r = Invoke-Capture $apksigner ($signArguments + @($apkUnsigned)) $signEnvironment
    $signEnvironment.Remove('DW4_SIGNING_PASSWORD'); $password = $null
    if ($r.ExitCode -ne 0) { Stop-Release "apksigner sign failed: $($r.Err.Trim())" }
    $r = Invoke-Capture $apksigner @('verify', '--verbose', '--print-certs', $apkPath) @{ PATH = "$javaHome\bin;$env:PATH" }
    Set-Content -LiteralPath (Join-Path $logDir 'apksigner_verify.log') -Value ($r.Out + $r.Err) -Encoding utf8
    if ($r.ExitCode -ne 0 -or $r.Out -notmatch '(?m)^Verifies') { Stop-Release "apksigner verify failed: $($r.Out)$($r.Err)" }
    $signers = @([regex]::Matches($r.Out, 'Signer #\d+ certificate SHA-256 digest: ([0-9a-f]{64})') | ForEach-Object { $_.Groups[1].Value })
    $apkCertSubject = if ($r.Out -match 'Signer #1 certificate DN: (.+)') { $Matches[1].Trim() } else { '' }
    if ($signers.Count -ne 1) { Stop-Release "the APK has $($signers.Count) signers (one expected)" }
    $apkCert = $signers[0]
    $schemes = @([regex]::Matches($r.Out, 'Verified using (v\S+) scheme \([^)]*\): true') | ForEach-Object { $_.Groups[1].Value })
    if (($schemes -join ',') -ne 'v3') { Stop-Release "apksigner verify: schemes $($schemes -join ', '); expected v3 only" }
    # (apksigner verify of a minSdk 33 APK reports v3 only even when v1 and v2 are there: the v1 files must be absent.)
    $jarSignature = @(Get-ZipEntryNames $apkPath | Where-Object { $_ -match '^META-INF/[^/]+\.(SF|RSA|DSA|EC)$' })
    if ($jarSignature.Count -gt 0) { Stop-Release "the APK carries a v1 (JAR) signature: $($jarSignature -join ', ')" }
    if ($TestSign) {
        if ($apkCert -ne $debugCert) { Stop-Release "TEST: the APK's certificate $apkCert is not the debug key's $debugCert" }
    } else {
        if ($refusedCerts.ContainsKey($apkCert)) { Stop-Release "the APK is signed with a refused certificate: $($refusedCerts[$apkCert])" }
        if ($apkCertSubject -match 'CN=Android Debug') { Stop-Release 'the APK is signed with a debug key' }
        if ($apkCert -ne $releaseCert) { Stop-Release "the APK's certificate $apkCert is not the release key's $releaseCert (android\release_certificate.txt)" }
    }
    Write-Log "   signed: certificate $apkCert ($apkCertSubject), schemes $($schemes -join ', ')"
    $r = Invoke-Capture $zipalign @('-c', '-p', '4', $apkPath)
    if ($r.ExitCode -ne 0) { Stop-Release 'the signed APK is not aligned' }
    $r = Invoke-Capture $aapt2 @('dump', 'badging', $apkPath)
    Set-Content -LiteralPath (Join-Path $logDir 'aapt2_badging.log') -Value $r.Out -Encoding utf8
    $badging = $r.Out
    if ($badging -notmatch "package: name='([^']+)' versionCode='(\d+)' versionName='([^']+)'") { Stop-Release 'aapt2 dump badging: no package line' }
    if ($Matches[1] -ne $ApplicationId -or [int]$Matches[2] -ne $versionCode -or $Matches[3] -ne $version) {
        Stop-Release "aapt2: package $($Matches[1]) versionCode $($Matches[2]) versionName $($Matches[3]); expected $ApplicationId $versionCode $version"
    }
    if ($badging -notmatch "(?m)^sdkVersion:'$minSdk'" -or $badging -notmatch "(?m)^targetSdkVersion:'$targetSdk'") { Stop-Release "aapt2: minSdk / targetSdk are not $minSdk / $targetSdk" }
    $permissions = @([regex]::Matches($badging, "(?m)^uses-permission: name='([^']+)'") | ForEach-Object { $_.Groups[1].Value } | Sort-Object)
    if (($permissions -join ',') -ne (($ExpectedPermissions | Sort-Object) -join ',')) { Stop-Release "aapt2: permissions $($permissions -join ', '); expected $($ExpectedPermissions -join ', ')" }
    if ($badging -match '(?m)^application-debuggable') { Stop-Release 'aapt2: the APK is debuggable' }
    $nativeCode = "native-code: " + (($apkAbis | Sort-Object | ForEach-Object { "'$_'" }) -join ' ')
    if ($badging -notmatch "(?m)^$([regex]::Escape($nativeCode))\s*$") { Stop-Release "aapt2: not '$nativeCode'" }
    $apkFiles = Get-ZipEntryNames $apkPath
    $formAsset = "assets/$($form.Name)"
    Test-PackageFiles ($apkFiles | Where-Object { $_ -notmatch '^(META-INF/|res/|resources\.arsc$|classes\d*\.dex$|AndroidManifest\.xml$)' -and -not ($FromGitHub -and $_ -eq $formAsset) }) $apkName
    if ($FromGitHub) {
        # The check a player can repeat: GitHub's files, the model, nothing else.
        $r = Invoke-ApkCheck @($apkFromGitHub, $apkPath, '--model-sha256', (Get-Sha256 $FormFile))
        if ($r.ExitCode -ne 0) { Stop-Release "the signed APK is not GitHub's with the model: $($r.Out.Trim())$($r.Err.Trim())" }
        Write-Log "   $($r.Out.Trim())"
    }
    $assets = @($apkFiles | Where-Object { $_ -like 'assets/*' })
    # (assets/lang/pal_map.tsv: the PAL import's map, checked with the packs by Test-PackagedLanguage.)
    if ($assets -notcontains 'assets/THIRD_PARTY_NOTICES.md') { Stop-Release 'the APK lacks the third-party notices' }
    $badAssets = @($assets | Where-Object { $_ -ne 'assets/THIRD_PARTY_NOTICES.md' -and -not ($FromGitHub -and $_ -eq $formAsset) -and $_ -notmatch '^assets/lang/([a-z]{2}(-[A-Za-z]+)?/(language\.ini|textures\.tsv|game\.tsv|[^/]+\.po)|pal_map\.tsv)$' })
    if ($badAssets.Count -gt 0) { Stop-Release "unexpected assets in the APK: $($badAssets -join ', ')" }
    if ($assets -notcontains 'assets/lang/de/game.tsv') { Stop-Release 'the APK lacks assets/lang/de/game.tsv (the fan translation)' }
    [void](Test-PackagedLanguage $apkPath $apkFiles 'assets/' $apkName)
    foreach ($abi in $apkAbis) {
        foreach ($required in @("lib/$abi/libmain.so", "lib/$abi/libSDL3.so")) { if ($apkFiles -notcontains $required) { Stop-Release "the APK lacks $required" } }
        $libBytes = Get-ZipEntryBytes $apkPath "lib/$abi/libmain.so"
        foreach ($text in @($commit, $pins[0], $pins[1])) {
            if (-not (Test-BinaryContains $libBytes $text)) { Stop-Release "lib/$abi/libmain.so does not carry $(if ($text -eq $commit) { 'the commit' } else { 'a server pin' })" }
        }
        if (-not (Test-BinaryContains $libBytes $form.Sha256)) { Stop-Release "lib/$abi/libmain.so does not know the model file $($form.Name)" }
        if ($formBytes -and -not (Test-BinaryContains $libBytes $formBytes)) { Stop-Release "lib/$abi/libmain.so lacks the expected Kuzuhamon model" }
        $libBytes = $null
    }
    $otherAbis = @($apkFiles | Where-Object { $_ -like 'lib/*' -and $apkAbis -notcontains ($_.Split('/')[1]) })
    if ($otherAbis.Count -gt 0) { Stop-Release "the APK carries other ABIs: $($otherAbis -join ', ')" }
    Write-Log "   $apkName`: versionCode $versionCode, $($apkFiles.Count) files, $([math]::Round((Get-Item -LiteralPath $apkPath).Length / 1MB, 1)) MB, assets $($assets -join ', ')"

    # -----------------------------------------------------------------------------------------------------------
    Write-Step 'det gates'
    $detResults = [ordered]@{}
    $identities = @()
    # (A copy of the packaged DW4_PC.exe: the PC's gate runs the program the zip ships.)
    $detCopy = Join-Path $buildDir 'det\dw4_game_det.exe'
    New-Item -ItemType Directory -Force -Path (Split-Path $detCopy) | Out-Null
    Copy-Item -LiteralPath (Join-Path $packageStage 'DW4_PC.exe') -Destination $detCopy -Force
    $detDir = Split-Path $detSh
    foreach ($round in 1, 2) {
        $name = "release_$($release.Replace('.', '_'))_$($shortCommit)_$round"
        Assert-IdleStep "det_pc_$round" @("set DW4_NO_ERROR_BOX=1", (Join-CmdLine @($bash, $detSh.Replace('\', '/'), $detCopy.Replace('\', '/'), $name)))
        $runs = Read-DetLines (Join-Path $logDir "det_pc_$round.log") "PC round $round"
        foreach ($i in 1, 2) {
            $identity = Get-RunIdentity (Join-Path $detDir "det\det_$name\run$i.log")
            Assert-Identity $identity "PC round $round run$i"
            $identities += [pscustomobject]@{ Platform = 'windows-x64'; DataHash = $identity.DataHash }
        }
        $detResults["windows-x64 round $round"] = "$($runs[0].Fingerprints) / $($runs[0].Audio) (both runs)"
    }

    # dw4_det for an ABI: the game target as the headless executable of the det runs (cmake/android.cmake).
    function Build-Det([string]$Abi) {
        $dir = Join-Path $buildDir "det-$Abi"
        $toolchain = (Join-Path $ndkDir 'build\cmake\android.toolchain.cmake').Replace('\', '/')
        $configure = @($sdkCmake, '-S', $repoRoot, '-B', $dir, '-G', 'Ninja', "-DCMAKE_MAKE_PROGRAM=$($sdkNinja.Replace('\', '/'))",
            "-DCMAKE_TOOLCHAIN_FILE=$toolchain", "-DANDROID_ABI=$Abi", "-DANDROID_PLATFORM=android-$minSdk", '-DANDROID_STL=c++_static',
            '-DCMAKE_BUILD_TYPE=RelWithDebInfo', '-DDW4_ANDROID_DET=ON', '-DDW4_ROLLBACK=ON', '-DDW4_ROLLBACK_PROBE=OFF') + $releaseDefinitions + $fetchContent
        # (Each line in its own parentheses: PowerShell's comma binds tighter than +.)
        Assert-IdleStep "det_build_$Abi" @(
            ((Join-CmdLine $configure) + ' || exit /b 1'),
            ((Join-CmdLine @($sdkNinja, '-C', $dir, "-j$Jobs", 'dw4_game')) + ' || exit /b 1'),
            (Join-CmdLine @((Join-Path $ndkDir 'toolchains\llvm\prebuilt\windows-x86_64\bin\llvm-strip.exe'), '-o', (Join-Path $dir 'dw4_det_s'), (Join-Path $dir 'dw4_det'))))
        return (Join-Path $dir 'dw4_det_s')
    }
    function Invoke-DetAndroid([string]$Serial, [string]$Exe, [string]$Label) {
        $state = (Invoke-Adb $Serial @('shell', "ls -l $DetDiscOnDevice")).Out
        if ($state -notmatch '1459978240') { Stop-Release "det gate ${Label}: no disc copy at $DetDiscOnDevice on $Serial (the app's first start imports it once)" }
        $exe = $Exe
        $out = Join-Path $buildDir "det\det_android_$Label"
        $name = "release_$($shortCommit)_$Label"
        # (The device's folder goes also when the gate fails: on -Device the owner's Thor.)
        try {
            Assert-IdleStep "det_$Label" @("set SERIAL=$Serial", "set ""ADB=$($adb.Replace('\', '/'))""", "set ""OUT=$($out.Replace('\', '/'))""",
                "set ""SCRIPT=$($detScript.Replace('\', '/'))""", 'set MSYS_NO_PATHCONV=1',
                (Join-CmdLine @($bash, $detAndroid.Replace('\', '/'), $exe.Replace('\', '/'), $name)))
        } finally {
            [void](Invoke-Adb $Serial @('shell', 'rm -rf /data/local/tmp/dw4c'))
        }
        $runs = Read-DetLines (Join-Path $logDir "det_$Label.log") $Label
        foreach ($i in 1, 2) {
            $identity = Get-RunIdentity (Join-Path $out "run$i.lf.log")
            Assert-Identity $identity "$Label run$i"
            $script:identities += [pscustomobject]@{ Platform = $Label; DataHash = $identity.DataHash }
        }
        $detResults[$Label] = "$($runs[0].Fingerprints) / $($runs[0].Audio) (both runs, $Serial)"
    }
    # The det executables first (the emulator runs only for the gate itself).
    $emulatorExeDet = Build-Det 'x86_64'
    $deviceAbi = ''
    if ($Device) {
        $deviceAbi = (Invoke-Adb $Device @('shell', 'getprop', 'ro.product.cpu.abi')).Out.Trim()
        $deviceExeDet = if ($deviceAbi -eq 'x86_64') { $emulatorExeDet } else { Build-Det $deviceAbi }
    }
    if ($Emulator) {
        Write-Log "   waiting for $emulatorSerial (up to $EmulatorWaitMinutes minutes)"
        $deadline = (Get-Date).AddMinutes($EmulatorWaitMinutes)
        while ((Invoke-Adb $emulatorSerial @('shell', 'getprop', 'sys.boot_completed') 30).Out.Trim() -ne '1') {
            if ((Get-Date) -gt $deadline) { Stop-Release "the emulator $emulatorSerial did not come up within $EmulatorWaitMinutes minutes" }
            Start-Sleep -Seconds 10
        }
    } else {
        $startedEmulator = Start-Emulator
    }
    $emulatorAbi = (Invoke-Adb $emulatorSerial @('shell', 'getprop', 'ro.product.cpu.abi')).Out.Trim()
    if ($emulatorAbi -ne 'x86_64') { Stop-Release "$emulatorSerial is $emulatorAbi, not x86_64" }
    Invoke-DetAndroid $emulatorSerial $emulatorExeDet 'android-x86_64-emulator'
    if ($Device) { Invoke-DetAndroid $Device $deviceExeDet "android-$deviceAbi-device" }
    $dataHashes = @($identities | ForEach-Object { $_.DataHash } | Sort-Object -Unique)
    if ($dataHashes.Count -ne 1) { Stop-Release "the platforms report different data_hash values: $(($identities | ForEach-Object { "$($_.Platform) $($_.DataHash)" }) -join ', ')" }
    $dataHash = $dataHashes[0]
    Write-Log "   data_hash $dataHash on every platform; version $version, commit $commit, protocol $protocol in every run"

    # -----------------------------------------------------------------------------------------------------------
    $updateResult = $null
    if ($UpdateTest) {
        $target = if ($UpdateSerial) { $UpdateSerial } else { $emulatorSerial }
        Write-Step "update install on $target"
        function Get-PackageState([string]$Serial) {
            $dump = (Invoke-Adb $Serial @('shell', "dumpsys package $ApplicationId")).Out
            $state = [ordered]@{ VersionCode = 0; FirstInstall = ''; LastUpdate = '' }
            if ($dump -match 'versionCode=(\d+)') { $state.VersionCode = [int]$Matches[1] }
            if ($dump -match 'firstInstallTime=([^\r\n]+)') { $state.FirstInstall = $Matches[1].Trim() }
            if ($dump -match 'lastUpdateTime=([^\r\n]+)') { $state.LastUpdate = $Matches[1].Trim() }
            return [pscustomobject]$state
        }
        $filesDir = "/storage/emulated/0/Android/data/$ApplicationId/files"
        function Get-AppFiles([string]$Serial) {
            return (Invoke-Adb $Serial @('shell', "cd $filesDir && find . -type f -exec md5sum {} + | sort -k 2") 900).Out.Trim()
        }
        $before = Get-PackageState $target
        if ($before.VersionCode -eq 0) { Stop-Release "$ApplicationId is not installed on ${target}: nothing to update" }
        if ($versionCode -le $before.VersionCode) { Stop-Release "update test: the APK's versionCode $versionCode is not higher than the installed $($before.VersionCode)" }
        $abis = (Invoke-Adb $target @('shell', 'getprop', 'ro.product.cpu.abilist')).Out.Trim()
        if (@($apkAbis | Where-Object { ($abis -split ',') -contains $_ }).Count -eq 0) { Stop-Release "update test: $target runs $abis, the APK carries $($apkAbis -join ', ')" }
        $installedPath = ((Invoke-Adb $target @('shell', "pm path $ApplicationId")).Out -split "`r?`n" | Where-Object { $_ -like 'package:*base.apk' } | Select-Object -First 1)
        $installedCopy = Join-Path $buildDir 'update\installed.apk'
        New-Item -ItemType Directory -Force -Path (Split-Path $installedCopy) | Out-Null
        $r = Invoke-Adb $target @('pull', $installedPath.Substring(8).Trim(), $installedCopy)
        if ($r.ExitCode -ne 0) { Stop-Release "update test: cannot pull the installed APK: $($r.Err)" }
        $r = Invoke-Capture $apksigner @('verify', '--print-certs', $installedCopy) @{ PATH = "$javaHome\bin;$env:PATH" }
        $installedCert = if ($r.Out -match 'Signer #1 certificate SHA-256 digest: ([0-9a-f]{64})') { $Matches[1] } else { '' }
        if ($installedCert -ne $apkCert) { Stop-Release "update test: the installed app is signed with $installedCert, this APK with $apkCert (an update needs the same key; never uninstall: the app's storage holds the player's disc copy and saves)" }
        $filesBefore = Get-AppFiles $target
        Set-Content -LiteralPath (Join-Path $logDir 'update_files_before.txt') -Value $filesBefore -Encoding utf8
        $r = Invoke-Adb $target @('install', '-r', $apkPath) 900
        Set-Content -LiteralPath (Join-Path $logDir 'update_install.log') -Value ($r.Out + $r.Err) -Encoding utf8
        if ($r.ExitCode -ne 0 -or $r.Out -notmatch 'Success') { Stop-Release "update test: adb install -r failed: $($r.Out)$($r.Err)" }
        $after = Get-PackageState $target
        $filesAfter = Get-AppFiles $target
        Set-Content -LiteralPath (Join-Path $logDir 'update_files_after.txt') -Value $filesAfter -Encoding utf8
        if ($after.VersionCode -ne $versionCode) { Stop-Release "update test: installed versionCode $($after.VersionCode) after the update" }
        if ($after.FirstInstall -ne $before.FirstInstall) { Stop-Release 'update test: firstInstallTime changed (the app was installed anew, not updated)' }
        if ($filesAfter -ne $filesBefore) { Stop-Release 'update test: the app''s files changed (update_files_before.txt / update_files_after.txt)' }
        $fileCount = @($filesAfter -split "`n" | Where-Object { $_ }).Count
        Write-Log "   $target`: versionCode $($before.VersionCode) -> $($after.VersionCode), same certificate, firstInstallTime $($after.FirstInstall) kept, $fileCount files of the app unchanged"
        $updateResult = [ordered]@{ serial = $target; from_versionCode = $before.VersionCode; to_versionCode = $after.VersionCode; files_unchanged = $fileCount }
    }

    # -----------------------------------------------------------------------------------------------------------
    Write-Step 'output'
    $after = Invoke-Git @('status', '--porcelain', '--untracked-files=normal')
    if ($after) { Stop-Release "the run changed the working tree: $after" }
    if ((Invoke-Git @('rev-parse', 'HEAD')) -ne $commit) { Stop-Release 'HEAD moved during the run' }
    $compare = $CompareWith
    if (-not $compare -and $previous -and $PreviousManifest) {
        $candidate = Join-Path (Split-Path $PreviousManifest) $previous.windows.file
        if (Test-Path -LiteralPath $candidate) { $compare = $candidate }
    }
    $comparison = $null
    if ($compare) {
        $old = if ((Get-Item -LiteralPath $compare).PSIsContainer) { Get-RelativeFiles $compare } else { Get-ZipEntryNames $compare }
        $onlyNew = @($zipFiles | Where-Object { $old -notcontains $_ })
        $onlyOld = @($old | Where-Object { $zipFiles -notcontains $_ })
        Write-Log "   compared with $compare (read only): $($zipFiles.Count - $onlyNew.Count) in both, $($onlyNew.Count) only in the new zip, $($onlyOld.Count) only in the old"
        foreach ($f in $onlyNew | Select-Object -First 40) { Write-Log "     + $f" }
        foreach ($f in $onlyOld | Select-Object -First 40) { Write-Log "     - $f" }
        # The lists stay in the build's logs: a player's folder names their saves and accounts, which a published
        # manifest must not carry (it keeps the counts).
        Write-TextFile (Join-Path $logDir 'compare.txt') ((@("compared with $compare") + @($onlyNew | ForEach-Object { "+ $_" }) + @($onlyOld | ForEach-Object { "- $_" })) -join "`r`n")
        $comparison = [ordered]@{ with = [System.IO.Path]::GetFileName($compare.TrimEnd('\', '/')); both = $zipFiles.Count - $onlyNew.Count
            only_new = $onlyNew.Count; only_old = $onlyOld.Count }
    }

    $zipSha = Get-Sha256 $zipPath
    $apkSha = Get-Sha256 $apkPath
    $date = Get-Date
    # (The committed notes with the day of this run in their first line: the date players read is the release's.)
    $notes = if ($hasChangelog) { Set-ChangelogDate ((Get-Content -Raw -Encoding UTF8 -LiteralPath $changelogSource).TrimEnd()) $release $date } else {
        $log = @()
        if ($previous -and $previous.commit) {
            $r = Invoke-Capture 'git' @('-C', $repoRoot, 'log', '--no-merges', '--format=  - %s', "$($previous.commit)..$commit")
            $log = @($r.Out -split "`r?`n" | Where-Object { $_ } | Select-Object -First 60)
        }
        (@("Changelog ($($date.ToString('dd.MM.yyyy'))) - DW4_PC $release (game $version)", "* DRAFT: docs/changelog/$release.txt is missing in this commit") +
            $(if ($log) { @('* Commits since the previous release:') + $log } else { @() })) -join "`r`n"
    }
    $footer = @('', 'Files',
        "* Windows: $zipName (SHA-256 $zipSha): extract it into your game folder (settings.ini, saves\ and mods\ stay; the zip's",
        "  lang\de\game.tsv replaces a catalog of your own there: keep a copy of it first); start DW4_PC.exe",
        "  (An older dw4_game.exe in that folder is a version before 0.2.1: delete it, and point a shortcut to DW4_PC.exe instead.)",
        "* Android, AYN Thor (Android 13): $apkName (SHA-256 $apkSha), versionCode $versionCode; certificate SHA-256 $apkCert",
        "* The game's version $version, online protocol $protocol, LAN protocol $lanProtocol; built from commit $commit")
    if ($FromGitHub) {
        $footer += @("* $($form.Name) (SHA-256 $(Get-Sha256 $FormFile)): the model of Kuzuhamon Maid Mode, adapted from the one listed by",
            '  DrewsDigitalDesigns under CC BY 4.0 (THIRD_PARTY_NOTICES.md). The Windows game downloads it by itself, with the automatic',
            '  updates on; else put it beside DW4_PC.exe. The APK has it inside.',
            "* Both programs were built by GitHub from the public code (tag v$release). How to check that: docs/RELEASE.md, ""How a player checks a download""",
            '', (Get-BuiltByGitHubLine $commit $runLink))
    }
    $header = if ($TestSign) { @('TEST BUILD: the APK is signed with a debug key. Not for distribution.', '') } else { @() }
    $changelogName = "CHANGELOG_$release.txt"
    Write-TextFile (Join-Path $staging $changelogName) ((($header + ($notes -split "`r?`n") + $footer) -join "`r`n") + "`r`n")

    $manifest = [ordered]@{
        format = 'dw4pc-release/3'
        version = $release
        game_version = $version
        test_signed = [bool]$TestSign
        date = $date.ToString('yyyy-MM-ddTHH:mm:sszzz')
        commit = $commit
        branch = $branch
        protocol = [ordered]@{ online = $protocol; lan = $lanProtocol; previous_online = $(if ($previousProtocolValue -gt 0) { $previousProtocolValue } else { $null }); changed = $protocolChanged }
        data_hash = $dataHash
        windows = [ordered]@{ file = $zipName; sha256 = $zipSha; size = (Get-Item -LiteralPath $zipPath).Length; files = $zipFiles.Count; exe = 'DW4_PC.exe'; exe_sha256 = (Get-Sha256 (Join-Path $packageStage 'DW4_PC.exe'))
            made_by = $(if ($FromGitHub) { $GitHubWorkflow } else { 'scripts/package_windows.ps1' }) }
        android = [ordered]@{ file = $apkName; sha256 = $apkSha; size = (Get-Item -LiteralPath $apkPath).Length; applicationId = $ApplicationId
            versionName = $version; versionCode = $versionCode; minSdk = [int]$minSdk; targetSdk = [int]$targetSdk; abi = $apkAbis
            permissions = $ExpectedPermissions; debuggable = $false; signature_schemes = $schemes
            certificate_sha256 = $apkCert; certificate_subject = $apkCertSubject; signing = $(if ($TestSign) { 'TEST: the debug key of the Android SDK' } else { 'the DW4_PC release key' }) }
        model = $(if ($FromGitHub) { [ordered]@{ file = $form.Name; sha256 = (Get-Sha256 $FormFile); size = (Get-Item -LiteralPath $FormFile).Length } } else { $null })
        det = [ordered]@{ reference = "$DetFingerprints / $DetAudio"; route = 'newgame_dng101b1, 6000 frames'; results = $detResults }
        update_test = $updateResult
        compared_with = $comparison
        previous_release = $(if ($previous) { [ordered]@{ version = $previous.version; versionCode = $previous.android.versionCode; commit = $previous.commit } } else { $null })
        tools = [ordered]@{ msvc = $(if ($FromGitHub) { 'the workflow run names it' } else { $vsVersion }); ndk = $ndkVersion; cmake_android = $cmakeVersion; build_tools = $buildToolsVersion; compile_sdk = [int]$compileSdk
            jdk = $javaVersion; gradle = $gradleVersion; agp = $agpVersion }
    }
    Write-TextFile (Join-Path $staging 'manifest.json') (($manifest | ConvertTo-Json -Depth 8) + "`n")
    # SHA256SUMS.txt names the players' downloads only, the zip and the APK: the GitHub release's assets are these two,
    # the zip's .sha256 and this file (docs/RELEASE.md 2 step 4), so `sha256sum -c SHA256SUMS.txt` beside them checks
    # every line. (LF line ends: sha256sum -c reads a CR as part of the name.)
    $sums = @("$zipSha  $zipName", "$apkSha  $apkName")
    if ($FromGitHub) {
        Copy-Item -LiteralPath $FormFile -Destination (Join-Path $staging $form.Name)
        $sums += "$(Get-Sha256 $FormFile)  $($form.Name)"
    }
    Write-TextFile (Join-Path $staging 'SHA256SUMS.txt') (($sums -join "`n") + "`n")

    if (Test-Path -LiteralPath $outDir) { Remove-Item -LiteralPath $outDir -Recurse -Force }
    New-Item -ItemType Directory -Force -Path $releaseBase | Out-Null
    Move-Item -LiteralPath $staging -Destination $outDir
    Write-Log ''
    Write-Log "Release $release (game $version)$(if ($TestSign) { ' (TEST)' }) in $outDir"
    Get-ChildItem -LiteralPath $outDir -File | ForEach-Object { Write-Log ("  {0,-52} {1,12:N0} bytes" -f $_.Name, $_.Length) }
    if ($FromGitHub) {
        Write-Log ''
        Write-Log "Add these files to the draft release v$release (the zip, its .sha256 and the unsigned APK are there already and stay as they are):"
        foreach ($name in @($apkName, $form.Name, 'SHA256SUMS.txt')) { Write-Log "  $(Join-Path $outDir $name)" }
        Write-Log "Its text: $(Join-Path $outDir $changelogName). Publish it only when the server admits online protocol $protocol."
    }
} finally {
    if ($startedEmulator) { Stop-Emulator }
}
