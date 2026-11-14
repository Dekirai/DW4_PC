# Releases: the Windows zip and the Android APK together

One version, one commit, one protocol: a DW4_PC release is the Windows package
and the Android APK (AYN Thor) built from the same clean commit by one local
script, `scripts/release.ps1` (no hosted workflows, AGENTS.md). It checks both
packages and runs the det gates before anything lands in `dist/release/`.
Android's side of the port: [ANDROID.md](ANDROID.md); the server's release
kit: `server/DW4Online/deploy/DEPLOY.md`.

## 1. How the client was released before this script

Found on 14.11.2026 (the repository, the notes, `C:/Users/<owner>/Desktop/
DW4-Online`, read only):

- **No client zip was ever made.** The PC client went out as one file: the
  player build `build/Game/dw4_game.exe` (`work/port-research/build_game.cmd`:
  Release, `DW4_BUILD_APP=ON`, `BUILD_TESTING=OFF`, the pins from
  `local/online_pins.txt`, the third-party sources from `build/Release/_deps`)
  copied by hand into `Desktop/DW4-Online/PC/`. That folder holds
  `dw4_game.exe` and what the game itself made next to it (`settings.ini`,
  `saves/` with `online/`, `online.log`, `profile.dat`, `overflow.dat`,
  `savedata.dat`): the player's data, never part of a package.
- **The server's release zips** come from `server/DW4Online/deploy/
  publish.ps1`: a folder `dist/DW4Online-<version>` zipped as
  `dist/DW4Online-<version>.zip` with the files at the zip's root (no top
  folder; the owner extracts it into the service's `app` folder).
- **The documented package** (README, `scripts/build.ps1 -Package`) is
  `cmake --install` into `dist/DW4_PC`: `DW4_PC.exe` (the game, `dw4_game` in
  the build: AGENTS.md's single entry point), `dw4_inspect.exe`,
  `dw4_catalog.exe`, `README.md`, `LICENSE`, `THIRD_PARTY_NOTICES.md`,
  `licenses/`, `docs/**.md`, `tools/verify_game.py` (`docs/` no longer since
  the review of 14.11.2026, below).

The release zip `DW4_PC-<version>-windows-x64.zip` is that `cmake --install`
tree with the files at the zip's root as the server's zips, plus the committed
language packs (`lang/<code>/language.ini`, `textures.tsv`: a new install rule,
since the build only copied them next to `build/.../dw4_game.exe`). Against the
hand-filled folder the game is **`DW4_PC.exe`** instead of `dw4_game.exe`: a
player extracts the zip into the old folder (settings.ini and saves stay, the
game finds them next to the new exe) and deletes the old `dw4_game.exe`
(the changelog's file list says so, and to point a shortcut at `DW4_PC.exe`).
Nothing of a player's folder (settings, saves, logs, the disc) and nothing
game-derived is ever in the zip.

**No development notes in the zip** (since 14.11.2026): `docs/*.md` are the
port's development notes (round notes, research, plans) with local paths, an
account name and the website's address; until then the install rule put all
of them (248 files) into the package, so the first zips through this script
would have handed them to the players for the first time. The install rule
leaves them out now (`DW4_INSTALL_DEVELOPER_DOCS=ON` puts them in, for a
developer's own install). Which documents players get (none, or a short
player's guide) is the owner's decision; until then the zip holds README,
LICENSE, THIRD_PARTY_NOTICES, `licenses/`, `lang/` and the tools. `DW4_PC.exe`
still carries SDL's source file names with the build machine's path (SDL's
`__FILE__` in its asserts and logs, as every `dw4_game.exe` before; the
APK's `libmain.so` has none).

## 2. One release

1. Write the release notes in English as `docs/changelog/<version>.txt`
   (players read them; the style of the server's `CHANGELOG_0.1.x.txt`:
   `Changelog (dd.mm.yyyy) - DW4_PC <version>` and `*` bullets) and commit them
   with the version in `CMakeLists.txt` (`project(DW4_PC VERSION ...)`, the
   only place of the version).
2. From a clean checkout of that commit (the main worktree, where
   `local/online_pins.txt` and `build/Release/_deps` are):

       powershell -ExecutionPolicy Bypass -File scripts\release.ps1 -DryRun
       powershell -ExecutionPolicy Bypass -File scripts\release.ps1

   (`sh scripts/release.sh -DryRun` in Git Bash.) The dry run prints the
   values and every check and builds nothing (it asks for no password). The
   real run asks for the keystore's password at its start, in the preflight
   (or reads it from the environment variable named by
   `-KeystorePasswordEnv`), and checks it with `keytool` before anything is
   built; then it takes about 40 minutes at idle priority and stops at the
   first failed check. The checkout needs no `android/local.properties`: the
   Gradle step gets the SDK the preflight found (`ANDROID_HOME`). The
   preflight's key scan looks at the files git tracks or would add (`git
   ls-files -co --exclude-standard`), so ignored leftovers of other work (a
   test run's TLS files under `tools/online_test/.work`) do not stop it.
3. The Thor's det gate only on the owner's word: `-Device <serial>` (its
   `adb devices` serial). It runs `dw4_det` by `adb shell` (no app, works on a
   locked device) in `/data/local/tmp/dw4c` and removes that folder.
4. Publish by hand: the zip to the players, the APK sideloaded on the Thor
   (`adb install -r`, or copied over and opened there; an update keeps the
   app's data; **the first release-signed APK on a device that has a debug
   APK needs one uninstall**, section 4), the server values (below) into the
   server's `appsettings.Production.json` when the server goes with it.

`dist/release/<version>/` then holds:

| File | Contents |
| --- | --- |
| `DW4_PC-<version>-windows-x64.zip` | The Windows package (section 1) |
| `DW4_PC-<version>-android-arm64.apk` | The APK: `org.dw4pc.game`, arm64-v8a only, minSdk 33, signed with the release key (APK Signature Scheme v3: apksigner signs a minSdk 33 APK with v3 only) |
| `CHANGELOG_<version>.txt` | The notes of `docs/changelog/<version>.txt` and a list of the files with their SHA-256, the protocols and the commit |
| `manifest.json` | Version, versionCode, both protocols, commit, data_hash, both files' SHA-256 and sizes, the APK's certificate, SDK levels, permissions, the det results, the update test, the server's values, the tools' versions |
| `SHA256SUMS.txt` | `sha256sum -c` lines for the packages |
| `DW4Online-<server version>.zip` | Only when the online protocol changed: the server package of the same commit |

**The server values** (`manifest.json` `server`): `Play:CurrentClientVersion`
is the release's version (the game's update notice, `lobby.cpp`
`newer_version`, stays silent while the server's value is empty),
`Play:CurrentProtocol` and `Play:MinimumProtocol` the online protocol, and
`Play:MinimumClientVersion` the release's version when the protocol changed
(older clients cannot play anyway), else the previous release's value
(`-MinimumClientVersion` overrides it).

**The protocol change**: the online protocol (`kOnlineProtocol`) is compared
with the previous release's `manifest.json` (the newest in `dist/release/`
below this version; `-PreviousManifest FILE`; for the first release by this
script `-PreviousProtocol N`, without it the protocol counts as changed). When
it changed, the run calls the server's own `deploy/publish.ps1` (its unit
tests, then the self-contained publish into `dist/`; never uploaded or
installed) and copies its zip into the release folder; the preflight wants the
server's world protocol (`WorldProtocol.Version`) equal to the client's, a
server version other than the previous release's, and no existing
`dist/DW4Online-<server version>.zip` (a published server package is never
rebuilt; `-SkipServer` when that package is this release's server).

## 3. What the run checks

**Preflight** (also the dry run; every check is listed, a failed one stops a
real run):

- the working tree is clean (no change, no untracked file); its `HEAD` is the
  release's commit;
- `local/online_pins.txt` (of the checkout, else of the main worktree, or
  `-PinsFile`) holds exactly two different SPKI pins and is not tracked;
- the third-party sources (`build/Release/_deps`, `-DepsDir`) are there;
- the pinned tools: `ndkVersion`, the CMake package and `buildToolsVersion` of
  `android/app/build.gradle` installed in the SDK, `platforms;android-35`, JDK
  17, Gradle 8.9 in DW4_PC's Gradle user home (offline), Visual Studio's C++
  tools, Python 3, Git Bash, adb, `work/dref/checks/det.sh` with its input;
- the versions: `VERSION` fits the versionCode formula
  (`MAJOR*10000000 + MINOR*10000 + PATCH*100 + BUILD`, `-Build N` for a
  rebuild), the online and LAN protocols, the server's world protocol equal to
  the online protocol, `kSimMathAwaitsProtocolBump` false (a build with it
  true cannot play online: refused for a release, a warning in a test run);
- signing: `android/release_certificate.txt` holds the release key's
  certificate digest (not the placeholder, not a refused one), the keystore
  exists outside the repository and its worktrees and is neither
  `%USERPROFILE%\.android\*` (the SDK's debug key, EmuSaveSync's key) nor named
  after another project; no key or signing file anywhere in the checkout;
- the det gates' emulator (an AVD to start, or `-Emulator`) and `-Device`;
- the previous release and the server package (above); the output folder must
  not exist (a release is never overwritten);
- `docs/changelog/<version>.txt` exists.

**Windows**: `build/Release-<version>` from nothing (`Release`,
`DW4_ONLINE_DEV=OFF`, `DW4_ONLINE_REQUIRE_PINS=ON`, the pins file,
`DW4_PC_COMMIT=<commit>`, `DW4_GHOST_PROBE=OFF`; the cache is read back), the
configure must report two pins; `ctest`; the Python tests (`tests/test_*.py`,
`tests/cli_tests.py` with `dw4_inspect.exe`, `tests/catalog_cli_tests.py` with
`dw4_catalog.exe`, `tools/online_test/test_run_verdicts.py`); `cmake
--install`; the package must hold the exe, the licenses and the language packs
and no forbidden file (a file named `game.*`, the game's content types of
`.gitignore`, pictures, sounds, keys, `online_pins.txt`, `settings.ini`,
`saves/`, `mods/`, `data/`, logs, PDBs); `DW4_PC.exe` must contain the commit
and both pins.

**Android**: `android/gradlew-dw4.cmd --offline assembleRelease` with
`-Pdw4.abis=arm64-v8a`, `-Pdw4.build`, `-Pdw4.commit`, `-Pdw4.pinsFile`,
`-Pdw4.requirePins=true` and `-Pdw4.depsDir` (the Windows build's values; its
native release build is `RelWithDebInfo`, stripped in the APK, and is rebuilt
from nothing: `android/app/.cxx/RelWithDebInfo` and
`android/app/build/intermediates/cxx/RelWithDebInfo` are removed first, which
another RelWithDebInfo build of the same checkout, e.g. a profile build, then
makes again); no download; the unsigned APK must be zip-aligned (4-byte, .so
on pages); `apksigner sign` with the release key; `apksigner verify
--print-certs`: one signer whose certificate is the one in
`android/release_certificate.txt` and none of the refused ones (EmuSaveSync's,
the machine's debug key, any `CN=Android Debug`); `aapt2 dump badging`:
`org.dw4pc.game`, the versionCode and versionName, minSdk 33, targetSdk 35,
exactly the permissions `INTERNET` and `VIBRATE`, not debuggable,
`native-code: 'arm64-v8a'` only; the APK's files: `lib/arm64-v8a/libmain.so`
and `libSDL3.so` only, assets only `lang/<code>/language.ini`, `textures.tsv`
or `*.po`, no forbidden file; `libmain.so` must contain the commit and both
pins.

**det gates** (the det pair `4004f056` / `396cb219` of
`newgame_dng101b1`, 6000 frames, every run):

- the PC: `det.sh` twice on a copy of the release build's exe;
- the x86_64 emulator: `dw4_det` of the same commit (the game target as a
  headless executable, `-DDW4_ANDROID_DET=ON`, RelWithDebInfo as the APK's
  native code, the same pins and commit) by `tools/android/det_android.sh` on
  the app's disc copy in the emulator (the AVD must have had the game's first
  start once); the run starts the AVD headless (`-Avd`, default `dw4thor33`,
  port `-EmulatorPort`) once the det executables are built and stops it with
  `adb emu kill`, or uses an emulator started apart from it (`-Emulator
  emulator-NNNN`: the run waits up to `-EmulatorWaitMinutes`, default 30, for
  it to have booted, and leaves it running);
- `-Device`: the same on that device with its ABI's `dw4_det`.

Every run must print the release's version, commit and protocol (the start-up
line `DW4_PC <version>, commit <commit>, online protocol <n>`), `math
self-test: passed` and a `data_hash`; the `data_hash` must be the same on
every platform (`manifest.json` keeps it).

**The update test** (`-UpdateTest`, on the emulator or `-UpdateSerial`): the
app must be installed there, signed with the same certificate as the new APK
(checked on the pulled `base.apk`), with a lower versionCode; the device must
run one of the APK's ABIs (the AOSP x86_64 emulator image has no ARM
translation: a test run adds x86_64 with `-TestAbis`); every file of the
app's folder (`Android/data/org.dw4pc.game/files`, the disc copy included) is
hashed before and after `adb install -r`; afterwards the versionCode is the
new one, `firstInstallTime` unchanged (an update, not a new install) and every
file the same. On the Thor the owner's own update is the same `adb install -r`
(never an uninstall: the app's storage holds the disc copy and the saves).

The run's logs: `build/Release-<version>/logs/` (one `.cmd` and `.log` per step,
`release.log`). `-ReuseBuild` (test runs only) keeps an existing build.

## 4. The release key

The APK is signed with DW4_PC's own key. Android accepts an update only from
the same key, so **without this key no update of an installed DW4_PC is ever
possible again** (the players would have to uninstall, which deletes the app's
disc copy and saves unless they export them first). It is never another
project's key (EmuSaveSync's is refused by the script) and never in the
repository (`.gitignore` excludes `*.jks`, `*.keystore`, `*.p12`, `*.pfx`,
`*signing*.properties`, `*keystore*.properties`).

**Create it (the owner, once)**, in `cmd`:

    mkdir "%USERPROFILE%\.dw4-signing"
    "C:\Program Files\Java\jdk-17\bin\keytool.exe" -genkeypair -storetype PKCS12 -keystore "%USERPROFILE%\.dw4-signing\dw4pc-release.p12" -alias dw4pc -keyalg RSA -keysize 4096 -validity 10950 -dname "CN=DW4_PC, O=DW4_PC"

keytool asks for a password twice (at least 6 characters; a PKCS12 keystore
uses it for the key too). 10950 days are 30 years. The `-dname` is shown to
anyone who inspects the APK: no personal name is needed.

**Write its certificate into the repository**:

    powershell -ExecutionPolicy Bypass -File scripts\release.ps1 -ShowCertificate

asks for the password and prints `release: <64 hex digits>`; that line replaces
`release: PLACEHOLDER` in `android/release_certificate.txt`, committed (the
digest is public: every installed APK shows it). The same digest comes from
`keytool -list -v -keystore ... -alias dw4pc` (its `SHA256:` line without the
colons, in lower case).

**Back it up** before the first release, twice, offline:

1. Copy `%USERPROFILE%\.dw4-signing\dw4pc-release.p12` onto two separate
   offline media (e.g. two USB sticks kept in different places; not a cloud
   folder that syncs on its own).
2. Keep the password apart from the file (a password manager, or on paper with
   the second stick).
3. Check each copy once: `keytool -list -v -keystore <copy> -alias dw4pc` must
   print the same `SHA256:` as the original.

**The first release-signed APK on a device with a debug APK** (the owner's
Thor until then: every APK so far was a debug build). Android installs an
update only when its certificate is the installed app's, so `adb install -r`
of the first release-signed APK over a debug one fails with
`INSTALL_FAILED_UPDATE_INCOMPATIBLE`. Once, on that device:

1. Back up the app's folder: `adb pull /sdcard/Android/data/org.dw4pc.game/files
   <a folder on the PC>` (the saves, settings.ini, `lang/` with a `game.tsv`,
   `mods/`; the disc copy `data/dw4.iso` is 1.4 GB and can be imported again
   from the disc image instead). The remembered online login lies in the
   app's internal folder and is not kept: log in again afterwards.
2. Uninstall the debug APK: Settings > Apps > DW4_PC > Uninstall (or `adb
   uninstall org.dw4pc.game`). The app declares `hasFragileUserData`, so
   Android asks whether to keep the app's data: keeping it is no help here (a
   differently signed app does not get it back), the backup is.
3. Install the release APK and start it once (the first start asks for the
   disc image and imports it).
4. Put the backup back into the app's folder the way docs/ANDROID.md shows
   for a `game.tsv` (`run-as` works only for a debug build, so for the
   release APK: copy the files with the device's file manager into
   `Android/data/org.dw4pc.game/files`, or `adb push` into a folder the app
   made itself), then start the game again.

From then on every update is `adb install -r` (never an uninstall).

**Test signing** (`-TestSign`): the pipeline's test signs with the SDK's debug
key (`%USERPROFILE%\.android\debug.keystore`, the public password `android`).
Every output is marked: the folder `dist/release/<version>[-b<N>]-TEST`, the
APK `...-TESTSIGNED.apk`, `"test_signed": true` in `manifest.json` and a TEST
line at the top of the changelog. A real run refuses the debug key's
certificate, so a test-signed APK can never come out as a release. A test run
builds no server package, also when the protocol counts as changed:
`publish.ps1` writes `dist/DW4Online-<version>.zip`, the name of a real server
release, which a later real run would then refuse to rebuild (two such test
zips of 14.11.2026 lie in the `android-f` worktree's `dist/`: they are not
the live 0.1.9 package; deleting them is the owner's choice).

**Open: the version players see.** Players know the releases as "DW4Online
0.1.x" (the server's changelogs also name the client, "keep playing with the
0.1.7 client"); this pipeline names packages and changelog "DW4_PC <CMake
version>" (0.46.0). Which scheme players get is the owner's decision; this
file and the changelog's first line follow it.

## 5. Parameters

| Parameter | Meaning |
| --- | --- |
| `-DryRun` | Preflight and plan only |
| `-TestSign` | Sign with the debug key, outputs marked TEST (section 4) |
| `-Keystore`, `-KeyAlias`, `-KeystorePasswordEnv` | The release key (default `%USERPROFILE%\.dw4-signing\dw4pc-release.p12` or `$env:DW4_RELEASE_KEYSTORE`, alias `dw4pc`, the password asked for) |
| `-ShowCertificate` | Print the keystore's certificate line for `android/release_certificate.txt` |
| `-Build N` | The versionCode's BUILD (a rebuild of the same version: the folder `<version>-b<N>`, the APK `...-build<N>-...`) |
| `-PinsFile`, `-DepsDir` | Another pins file or third-party source folder |
| `-Avd`, `-EmulatorPort`, `-Emulator`, `-EmulatorWaitMinutes` | The emulator of the det gate (default: the run starts AVD `dw4thor33` on port 5580; `-Emulator` names one started apart from the run) |
| `-Device` | A real device's det gate (the Thor: only on the owner's word) |
| `-UpdateTest`, `-UpdateSerial` | The update install test (section 3) |
| `-TestAbis arm64-v8a,x86_64` | (`-TestSign` only) The APK with x86_64 as well, for the update test on the x86_64 emulator: the AOSP x86_64 image `system-images;android-33;default;x86_64` has no ARM translation (`ro.product.cpu.abilist` is `x86_64`), so it cannot install an arm64-v8a-only APK |
| `-PreviousManifest`, `-PreviousProtocol`, `-MinimumClientVersion`, `-SkipServer` | The previous release and the server (section 2) |
| `-CompareWith` | A zip or folder whose file list the new zip is compared with (default: the previous release's zip; read only) |
| `-Jobs` | Parallel compile jobs (default 4) |
| `-ReuseBuild` | Keep an existing build (test runs only) |
| `-Python` | Another Python 3 |

## 6. The pipeline's test runs (14.11.2026)

On `feat-android-f`, the PC at idle priority with at most 4 compile jobs, the
x86_64 emulator `dw4cux33` (AOSP `android-33;default;x86_64`, headless) with
the app's disc copy, every APK signed with the debug key (`-TestSign`); the
logs in `build/phf/` and `build/Release-0.46.0/logs/` of that worktree.

| | Run 1 (8e70271f) | Run 2 (4997d049) | Run 3 (49df6180) |
| --- | --- | --- | --- |
| Call | `-TestSign -Build 1 -UpdateTest -Emulator emulator-5594` | `-TestSign -Build 1 -TestAbis arm64-v8a,x86_64 -UpdateTest -Emulator emulator-5594` | `-TestSign -Build 2 -TestAbis arm64-v8a,x86_64 -UpdateTest -Avd dw4cux33 -EmulatorPort 5594 -ReuseBuild -CompareWith <the hand-filled folder>` |
| Preflight | every check ok (the bump's warning) | the same | the same; previous release: run 2's manifest |
| Windows | from nothing: configure 36 s, build 384 s, ctest 80 of 80 (39 s), Python 31 tests (6 + 8 + 5 + 12); the zip 263 files, 6.3 MB | from nothing: build 285 s, ctest 80 of 80, the same zip | the build reused (56 s for the new commit), ctest 80 of 80, the same 263 files |
| Android | assembleRelease (arm64-v8a) 320 s, no download, aligned, signed (scheme v3), badging ok; 10.7 MB, 13 files | assembleRelease (both ABIs) 633 s; 22.4 MB, 15 files | 648 s; versionCode 460002 |
| det, PC | 4004f056 / 396cb219 in all four runs (20 fingerprint lines each) | the same | the same |
| det, emulator | `dw4_det` x86_64 (501 s to build): 4004f056 / 396cb219 in both runs | the same | the AVD started by the run (booted in 31 s) and stopped by it; the same |
| Identity | `DW4_PC 0.46.0, commit 8e70271f..., online protocol 49`, `math self-test: passed` in every run; data_hash 1c693d45198dd6c1 on the PC and the emulator | the same with 4997d049...; 1c693d45198dd6c1 | the same with 49df6180...; 1c693d45198dd6c1 |
| Server | the protocol counted as changed (no previous release): `publish.ps1`, 477 unit tests passed, `DW4Online-0.1.9.zip` (41 s) | the same (36 s) | no package: protocol 49, as the previous release |
| Update test | stopped: the image runs `x86_64` only (no ARM translation), an arm64-v8a-only APK cannot install there; hence `-TestAbis` | 460000 (the emulator's debug APK, the same debug key) -> 460001: the same certificate, `firstInstallTime` kept, the app's 15 files (the disc copy, settings.ini, saves, the language packs) unchanged | 460001 -> 460002 (a release over the previous one): the same |
| Output | none (stopped before it) | `dist/release/0.46.0-b1-TEST/`: zip, APK, changelog, manifest.json, SHA256SUMS.txt, the server zip | `dist/release/0.46.0-b2-TEST/` without a server zip; `sha256sum -c SHA256SUMS.txt` OK; the changelog's draft lists the commits since run 2 |

Afterwards the emulator got its own debug APK back (`adb install -r -d` of
the pulled `base.apk`, 460002 -> 460000: the image is debuggable): DEBUGGABLE
again, `firstInstallTime` kept, the 15 files unchanged. Besides: the save state
suite (a private copy of `work/dref/checks/st`) on run 1's `dw4_game.exe` 17 of
17 identical after loading; the zip read by Python's `zipfile`: 263 entries,
forward slashes only, every CRC right; `git merge-tree` of the branch with
main 12f6a1a8, int-i1b, feat-android-cux 2b8fd054 (its profile build type and
the same `dw4.abis` block), feat-android-cdet, feat-remaster and feat-l10n: no
conflict.

**The zip against the hand-filled folder** (`Desktop/DW4-Online/PC`, read
only, run 3's `-CompareWith`): no file in common. The folder holds
`dw4_game.exe` and the player's data (`settings.ini` and 19 files in
`saves/`: the online login, the online card and achievements per account,
`profile.dat`, `overflow.dat`, `savedata.dat`, `online.log`); the zip holds
`DW4_PC.exe`, `dw4_inspect.exe`, `dw4_catalog.exe`, `README.md`, `LICENSE`,
`THIRD_PARTY_NOTICES.md`, `licenses/` (6), `lang/de/` (2), `tools/
verify_game.py` and `docs/` (248). The zip of run 2 and run 3 have the same
263 files. A comparison's lists stay in the build's `logs/compare.txt`; the
manifest keeps only the counts (a player's folder names their accounts).

What the test runs found in the script (fixed on the branch): `start /b /wait`
does not pass a step's exit code on (a wrapper writes it into a file); a tool
waited on the run's stdin (closed now); PowerShell's comma binds tighter than
`+` (the det build's step lines); an emulator started from the run inherited
its output pipe and kept the run waiting (it starts through ShellExecute now);
a stopped run's zip in the staging folder; Windows PowerShell's byte order
mark in manifest.json and CR line ends in SHA256SUMS.txt; apksigner's v4
`.idsig` next to the APK. The last two changes (the comparison's lists out of
the manifest, the changelog's final line end) came after run 3 and were run on
their own against run 2's zip and the folder.
