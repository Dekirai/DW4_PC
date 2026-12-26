<#
.SYNOPSIS
  Builds what GitHub builds of a release from the checked out commit: the Windows zip or the unsigned APK
  (docs/RELEASE.md, "Built by GitHub").

.DESCRIPTION
  .github/workflows/release.yml starts this script; it runs the same on a PC. Everything comes from the commit, the
  third-party sources by the SHA-256 in cmake/third_party.cmake, and the two public server pins from the environment
  variable DW4_ONLINE_PINS ("<in use>,<spare>") or, without it, local/online_pins.txt. No key, no password and no game
  data is needed or read. A local model of the extra form is left out (DW4_EMBED_KUZUHAMON=OFF).

  -Part windows: the tests (the ones that need the game data say so and are skipped), then
     DW4_PC-<release>-windows-x64.zip and its .sha256 by scripts/package_windows.ps1, and the release notes.
  -Part android: DW4_PC-<release>-android-arm64-unsigned.apk. Nobody can install it: the owner's PC adds the model and
     signs it (scripts/release.ps1 -FromGitHub).

  -DepsDir names third-party sources that are there already (a PC without network); GitHub always fetches them.
  -Offline lets Gradle download nothing.

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File scripts\github_build.ps1 -Part windows -Output build\github\out
#>
param(
    [Parameter(Mandatory = $true)][ValidateSet('windows', 'android')][string]$Part,
    [Parameter(Mandatory = $true)][string]$Output,
    # The MSVC toolset of the release (docs/RELEASE.md, "The compiler").
    [ValidatePattern('^\d+\.\d+$')][string]$VcToolset = '14.44',
    [ValidateRange(1, 64)][int]$Jobs = 4,
    [string]$DepsDir = '',
    [switch]$Offline
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$build = Join-Path $root 'build\github'
$Output = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
New-Item -ItemType Directory -Force -Path $build, $Output | Out-Null
function Write-Utf8([string]$Path, [string]$Text) { [IO.File]::WriteAllText($Path, $Text, (New-Object System.Text.UTF8Encoding($false))) }
function Invoke-Tool([string]$What, [scriptblock]$Command) {
    Write-Host "== $What"
    # (Windows PowerShell makes an error of every line a program writes to stderr; the exit code decides.)
    $ErrorActionPreference = 'Continue'
    & $Command
    if ($LASTEXITCODE -ne 0) { throw "$What failed (exit code $LASTEXITCODE)" }
}

# The commit and the release number. A tag builds only the release it names.
$commit = (& git -C $root rev-parse HEAD)
if ($LASTEXITCODE -ne 0 -or $commit -notmatch '^[0-9a-f]{40}$') { throw 'git rev-parse failed: this needs a git checkout' }
if (@(& git -C $root status --porcelain --untracked-files=no).Count -gt 0) { throw 'the checkout has changes to tracked files' }
$cmakeText = [IO.File]::ReadAllText((Join-Path $root 'CMakeLists.txt'))
if ($cmakeText -notmatch '(?m)^set\(DW4_PC_RELEASE "(\d+\.\d+\.\d+)"\)') { throw 'CMakeLists.txt has no DW4_PC_RELEASE line' }
$release = $Matches[1]
if ($env:GITHUB_REF_TYPE -eq 'tag' -and $env:GITHUB_REF_NAME -cne "v$release") {
    throw "the tag $env:GITHUB_REF_NAME stands on a commit of release $release (DW4_PC_RELEASE in CMakeLists.txt)"
}
$notes = Join-Path $root "docs\changelog\$release.txt"
if ($env:GITHUB_REF_TYPE -eq 'tag' -and -not (Test-Path -LiteralPath $notes)) { throw "docs/changelog/$release.txt is missing" }

# The pins: public values, in every published program. Without them the game would refuse every server.
$pins = if ($env:DW4_ONLINE_PINS) { @($env:DW4_ONLINE_PINS -split ',') } else {
    $file = Join-Path $root 'local\online_pins.txt'
    if (-not (Test-Path -LiteralPath $file)) { throw 'no server pins: DW4_ONLINE_PINS (GitHub: the repository variable) or local/online_pins.txt' }
    @(Get-Content -LiteralPath $file | Where-Object { $_ -notmatch '^\s*#' })
}
$pins = @($pins | ForEach-Object { $_.Trim() } | Where-Object { $_ })
if ($pins.Count -ne 2 -or $pins[0] -ceq $pins[1] -or @($pins | Where-Object { $_ -cnotmatch '^[A-Za-z0-9+/]{43}=$' }).Count -gt 0) {
    throw "DW4_ONLINE_PINS must hold two different pins (base64 SHA-256, 44 characters each, a comma between); it holds $($pins.Count)"
}
$pinsFile = Join-Path $build 'online_pins.txt'
Write-Utf8 $pinsFile (($pins -join "`n") + "`n")

$image = if ($env:ImageOS) { "GitHub image $env:ImageOS $env:ImageVersion" } else { 'a PC' }
Write-Host "DW4_PC $release, commit $commit, on $image"
$record = [ordered]@{ Built = "DW4_PC $release"; Commit = $commit; Machine = $image }

# The third-party sources.
$sourceNames = [ordered]@{ SDL3 = 'sdl3-src'; IMGUI_SRC = 'imgui_src-src'; PL_MPEG_SRC = 'pl_mpeg_src-src'; STB_SRC = 'stb_src-src'; ZSTD_SRC = 'zstd_src-src' }
if ($DepsDir) { $DepsDir = (Resolve-Path -LiteralPath $DepsDir).ProviderPath }
else {
    $fetch = Join-Path $build 'sources'
    $cmake = Get-Command cmake -ErrorAction SilentlyContinue
    if (-not $cmake) { throw 'cmake is not on the PATH: it fetches the third-party sources (or name them with -DepsDir)' }
    Invoke-Tool 'third-party sources (SHA-256 checked)' { & $cmake.Source -S (Join-Path $root 'cmake\third_party_sources') -B $fetch -G Ninja }
    $DepsDir = Join-Path $fetch '_deps'
}
foreach ($name in $sourceNames.Values) { if (-not (Test-Path -LiteralPath (Join-Path $DepsDir $name))) { throw "no $name in $DepsDir" } }
$sources = @($sourceNames.GetEnumerator() | ForEach-Object { "-DFETCHCONTENT_SOURCE_DIR_$($_.Key)=$((Join-Path $DepsDir $_.Value).Replace('\', '/'))" }) + '-DFETCHCONTENT_FULLY_DISCONNECTED=ON'

if ($Part -eq 'windows') {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $vsRoot = & $vswhere -latest -prerelease -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vsRoot) { throw 'Visual Studio C++ tools were not found' }
    $vsCMake = Join-Path $vsRoot 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin'
    $tests = Join-Path $build 'tests'
    $common = @('-DDW4_ONLINE_DEV=OFF', '-DDW4_ONLINE_REQUIRE_PINS=ON', '-DDW4_ONLINE_PINS=', "-DDW4_ONLINE_PINS_FILE=$($pinsFile.Replace('\', '/'))",
        "-DDW4_PC_COMMIT=$commit", '-DDW4_EMBED_KUZUHAMON=OFF', '-DDW4_GHOST_PROBE=OFF') + $sources
    # The tests in a build of their own, as scripts/release.ps1 does it.
    $quote = { param([string]$Value) '"' + $Value + '"' }
    $script = Join-Path $build 'tests.cmd'
    [IO.File]::WriteAllLines($script, [string[]]@('@echo off',
        "call $(& $quote (Join-Path $vsRoot 'VC\Auxiliary\Build\vcvars64.bat')) -vcvars_ver=$VcToolset || exit /b 1",
        "echo toolset %VCToolsVersion% & cl 2>&1 | findstr Version",
        "$(& $quote "$vsCMake\cmake.exe") -S $(& $quote $root) -B $(& $quote $tests) -G Ninja -DCMAKE_BUILD_TYPE=Release -DDW4_BUILD_APP=ON -DBUILD_TESTING=ON -DDW4_TEST_DATA= $(($common | ForEach-Object { & $quote $_ }) -join ' ') || exit /b 1",
        "$(& $quote "$vsCMake\cmake.exe") --build $(& $quote $tests) --parallel $Jobs || exit /b 1",
        'set DW4_NO_ERROR_BOX=1',
        "$(& $quote "$vsCMake\ctest.exe") --test-dir $(& $quote $tests) --output-on-failure --timeout 900 --parallel 2 || exit /b 1"))
    $log = Join-Path $build 'tests.log'
    Invoke-Tool 'tests without game data' { & $env:ComSpec /d /c $script 2>&1 | ForEach-Object { "$_" } | Tee-Object -FilePath $log }
    $text = [string[]](Get-Content -LiteralPath $log)
    $record['Compiler'] = "MSVC toolset $(@($text | Where-Object { $_ -match '^toolset ' })[0] -replace '^toolset ', ''), $(@($text | Where-Object { $_ -match 'Compiler Version|Compilerversion' })[0])"
    $record['Tests'] = [string]@($text | Where-Object { $_ -match 'tests passed' })[-1]
    Invoke-Tool 'the Windows zip' {
        $global:LASTEXITCODE = 0
        & (Join-Path $PSScriptRoot 'package_windows.ps1') -Version $release -BuildDirectory (Join-Path $build 'package') -OutputDirectory $Output `
            -PinsFile $pinsFile -VcToolset $VcToolset -Jobs $Jobs -Force -CMakeArgs ($sources + @("-DDW4_PC_COMMIT=$commit", '-DDW4_EMBED_KUZUHAMON=OFF'))
    }
    if (Test-Path -LiteralPath $notes) { Copy-Item -LiteralPath $notes -Destination (Join-Path $Output 'NOTES.txt') -Force }
} else {
    # The SDK packages android/app/build.gradle pins; GitHub's image lacks some of them.
    $gradleText = [IO.File]::ReadAllText((Join-Path $root 'android\app\build.gradle'))
    $sdk = @($env:ANDROID_HOME, (Join-Path $env:LOCALAPPDATA 'Android\Sdk')) | Where-Object { $_ -and (Test-Path -LiteralPath $_) } | Select-Object -First 1
    if (-not $sdk) { throw 'no Android SDK (ANDROID_HOME)' }
    $wanted = [ordered]@{}
    if ($gradleText -match "ndkVersion '([^']+)'") { $wanted["ndk;$($Matches[1])"] = "ndk\$($Matches[1])" }
    if ($gradleText -cmatch "(?m)^\s+version '(\d+\.\d+\.\d+)'") { $wanted["cmake;$($Matches[1])"] = "cmake\$($Matches[1])" }
    if ($gradleText -match "buildToolsVersion '([^']+)'") { $buildTools = $Matches[1]; $wanted["build-tools;$buildTools"] = "build-tools\$buildTools" }
    if ($gradleText -match 'compileSdk (\d+)') { $wanted["platforms;android-$($Matches[1])"] = "platforms\android-$($Matches[1])" }
    if ($wanted.Count -ne 4) { throw 'android/app/build.gradle does not name the four SDK packages' }
    $missing = @($wanted.Keys | Where-Object { -not (Test-Path -LiteralPath (Join-Path $sdk $wanted[$_])) })
    if ($missing.Count -gt 0) {
        if (-not $env:GITHUB_ACTIONS) { throw "install these SDK packages: $($missing -join ', ')" }
        $manager = Join-Path $sdk 'cmdline-tools\latest\bin\sdkmanager.bat'
        Invoke-Tool "SDK packages $($missing -join ', ')" { 'y', 'y', 'y', 'y', 'y', 'y', 'y', 'y' | & $manager "--sdk_root=$sdk" --install @missing }
        foreach ($name in $missing) { if (-not (Test-Path -LiteralPath (Join-Path $sdk $wanted[$name]))) { throw "sdkmanager did not install $name" } }
    }
    $env:ANDROID_HOME = $sdk; $env:ANDROID_SDK_ROOT = $sdk
    $jdk = @($env:JAVA_HOME_17_X64, $env:JAVA_HOME, (Join-Path $env:ProgramFiles 'Java\jdk-17')) | Where-Object { $_ -and (Test-Path -LiteralPath (Join-Path $_ 'release')) } | Select-Object -First 1
    if (-not $jdk) { throw 'no JDK 17 (JAVA_HOME)' }
    $env:JAVA_HOME = $jdk
    $arguments = @('--no-daemon', '--max-workers=1', '--dependency-verification', 'strict', "-Pdw4.nativeJobs=$Jobs", '-Pdw4.abis=arm64-v8a', "-Pdw4.commit=$commit", "-Pdw4.pinsFile=$pinsFile",
        '-Pdw4.requirePins=true', '-Pdw4.onlineDev=false', '-Pdw4.embedForm=false', "-Pdw4.depsDir=$DepsDir", 'assembleRelease')
    if ($Offline) { $arguments = @('--offline') + $arguments }
    $log = Join-Path $build 'android.log'
    Invoke-Tool 'the unsigned APK' { & (Join-Path $root 'android\gradlew-dw4.cmd') @arguments 2>&1 | ForEach-Object { "$_" } | Tee-Object -FilePath $log }
    if ([IO.File]::ReadAllText($log) -notmatch 'DW4_ONLINE_DEV: OFF') { throw 'the APK is not a release build of the online client' }
    $apk = Join-Path $Output "DW4_PC-$release-android-arm64-unsigned.apk"
    Copy-Item -LiteralPath (Join-Path $root 'android\app\build\outputs\apk\release\app-release-unsigned.apk') -Destination $apk -Force
    $record['Tools'] = "$(@($wanted.Keys) -join ', '), JDK $([IO.File]::ReadAllText((Join-Path $jdk 'release')) -replace '(?s)^.*JAVA_VERSION="([^"]+)".*$', '$1')"
}
$changes = @(& git -C $root status --porcelain --untracked-files=no)
if ($changes.Count -gt 0) { throw "the build changed tracked files: $($changes -join '; ')" }

# What was built, for the log and the run's page: whoever has a download can compare its SHA-256 there.
$lines = @($record.GetEnumerator() | ForEach-Object { "- $($_.Key): $($_.Value)" })
foreach ($file in Get-ChildItem -LiteralPath $Output -File | Where-Object { $_.Name -match '\.(zip|apk)$' }) {
    $lines += "- ``$($file.Name)``: $($file.Length) bytes, SHA-256 ``$((Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToLowerInvariant())``"
}
$lines | ForEach-Object { Write-Host $_ }
if ($env:GITHUB_STEP_SUMMARY) { [IO.File]::AppendAllText($env:GITHUB_STEP_SUMMARY, "### $Part`n`n$($lines -join "`n")`n`n") }
