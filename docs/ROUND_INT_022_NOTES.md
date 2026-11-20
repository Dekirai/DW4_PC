# Round int-022: the integration of release 0.2.2

Release 0.2.2 (the release number follows the server, DW4Online 0.2.2; the game's own version is 0.47.0, versionCode
470000; online protocol 51, LAN version 44): PC, server and, for the first time, the Android APK for the AYN Thor.
Branch `int-022` from main c67f77d6 (release 0.2.1), worktree `DW4_PC-wt/int022`; not pushed, not tagged, not merged
into main (the main session does that after the owner's signing run). Checks and logs in `build/i22/` (gitignored;
"How to run" below).

The owner's decisions this round follows: 0.2.2 ships PC, server and the Android APK (the owner's release key, created
19.11.2026, kept outside the repository; the real signing run is the owner's); the LAN page and the Data Overflow
balance (the eased finale and the per-form factors) go into 0.2.2; release numbers follow the server, the game shows
its own version.

## The merges

In this order, `--no-ff`, one merge commit each:

| # | Branch | Head | Merge commit | Conflicts |
| --- | --- | --- | --- | --- |
| 1 | `feat-android-det51` (contains main c67f77d6) | cd3244ae | c9821bc4 | none (main is its ancestor) |
| 2 | `fix-do-balance` (from main a304d6c9) | 4ff536af | 2342d047 | none |
| 3 | `feat-android-f` (from the older feat-android line, de4ffe93 / fe2dae4d) | a0b4aeaa | 59d1fc8c | 5 files (below) |

**Merge 2** (`fix-do-balance`): git merged `CMakeLists.txt` (the director tests' source list), `docs/PLAYER_GUIDE.md`
and `src/engine/lua_host.cpp` (the late soft defence in `BLPisHitCheck` / the damage call) on its own; checked by
reading. **The simulation's math in its new code**: every line it added under `src/` and `include/` searched for host
libm calls and float-to-integer conversions (as round det51 did for int-021's code): the new ones are Data Overflow's
(`rules.cpp`'s soft defence `std::pow`, `director.cpp`'s `std::exp` factors and `std::lround` / `std::floor` of the
tuning and the bits). Data Overflow is single player and offline (SURVIVAL.md 4), never in an online or LAN session,
and docs/ANDROID.md already lists it as "Not on the MSL path": a run is not bit-for-bit the same on the PC and on
Android, nothing more. Left as it was (below, "Left").

**Merge 3** (`feat-android-f`): its 39 commits carry the feat-android line's merges of cdet and cux (already in main
through det51 and a304d6c9) and phase F (`scripts/release.ps1`, `scripts/release.sh`, `docs/RELEASE.md`,
`android/release_certificate.txt` with the owner's certificate `11909cb4...395e`, unchanged, `DW4_PC_COMMIT` in
CMake and `game_main.cpp`'s start-up line). The conflicts:

| File | Conflict | Resolution |
| --- | --- | --- |
| `.gitattributes` | main's `/tools/menu/** eol=lf` and f's `/scripts/*.sh eol=lf` at the same place | both |
| `CMakeLists.txt` | main's 0.2.1 install rules (the release layout of `package_windows.ps1`) against f's second `lang/` rule and `DW4_INSTALL_DEVELOPER_DOCS` | main's rules (one layout; the zip has `docs/PLAYER_GUIDE.md` only); f's `DW4_PC_COMMIT` block (no conflict) kept |
| `README.md` | main's rewritten "Building from source" against f's release paragraph | main's text with the release paragraph; f's line held `scripts<CR>elease.ps1` (a carriage return in the path, written by an escape): corrected to `scripts\release.ps1`, RELEASE.md linked on GitHub like the other developer docs |
| `android/app/build.gradle` | det51's online block (`dw4.onlineDev`, the pin count, `dw4.requirePins`) against f's release block (`dw4.commit`, `dw4.pinsFile`, `dw4.requirePins`); the signing comment | det51's block, which now also takes `dw4.pinsFile` (passed as `DW4_ONLINE_PINS_FILE` only when given, counted for `requirePins`); f's `dw4.commit`; one `DW4_ONLINE_REQUIRE_PINS`; f's release signing comment and `lint` block |
| `docs/ANDROID.md` | 8 hunks: det51's status, Building and later sections against the feat-android line's | det51's text (the newest truth); f's sections "Phase C status" and "Phase F" added (the truth for 0.2.2 in its own commit) |

Merged by git without a conflict and checked by reading: `docs/SEAMLESS.md` (f's status line of the determinism lane,
corrected in the docs commit), `src/game/game_main.cpp` (the start-up line `DW4_PC <version>, commit <commit>, online
protocol <n>` with `kOnlineProtocol`, 51), `docs/RELEASE.md`, `scripts/release.ps1`, `scripts/release.sh`,
`android/release_certificate.txt` (new files).

## The reconciliation

**One release path** (d0c10de2): `scripts/release.ps1` makes the 0.2.2 release from this tree.

- The release number follows the server (`Directory.Build.props`, 0.2.2): `dist/release/0.2.2/`,
  `DW4_PC-0.2.2-windows-x64.zip`, `DW4_PC-0.2.2-android-arm64.apk`, `DW4Online-0.2.2.zip`, `CHANGELOG_0.2.2.txt`,
  `build/Release-0.2.2/`. The game's version (0.47.0, versionCode 470000) stays what the APK's versionName, the det
  gates' start-up line and the server's `Play:CurrentClientVersion` / `Play:MinimumClientVersion` use (the online
  client sends `DW4_PC_VERSION`, `lobby.cpp` compares it). Manifest format `dw4pc-release/2` (`version` = the
  release, `game_version`).
- Windows: the zip is `scripts/package_windows.ps1`'s (the 0.2.1 layout and content rules), called with the
  release's version, commit, pins file and third-party sources through a small script in the logs (an array
  parameter does not pass through `powershell -File`); its build folder's cache is read back (`BUILD_TESTING` and
  `DW4_GAME_CONSOLE` OFF, the commit), the zip checked again (forbidden files, the required ones, the commit and the
  pins in `DW4_PC.exe`). ctest and the Python tests run in a test build of their own (`build/Release-<release>/tests`);
  the PC's det gate runs on a copy of the packaged `DW4_PC.exe`.
- The server zip (`publish.ps1`) comes with every release (not in a `-TestSign` run, not with `-SkipServer`); 0.2.2
  is called with `-PreviousProtocol 50` (0.2.1 has no manifest of this script), which makes the protocol change 50 ->
  51 and `Play:MinimumClientVersion` 0.47.0.
- `kSimMathAwaitsProtocolBump`'s check removed (det51 replaced it with protocol 51); the emulator gate's default AVD is
  `dw4cux33`; `-Pdw4.requirePins=true` was already passed; `-TestSign` and `-DryRun` need no release key (a dry run
  without the key prints the plan and fails its signing check; `-TestSign` never looks at it).
- `docs/RELEASE.md` rewritten where it no longer fitted (the numbers, 0.2.1's packaging, the call, the checks, the key
  created, the migration from a debug APK, the parameters); `docs/DEVELOPMENT.md` "Release packages" names
  release.ps1; `docs/changelog/0.2.2.txt` is a draft of the release notes (a real run needs the file).

**Docs truth** (4dabb1a3): README (Windows and Android since 0.2.2; the APK's download, install, update and the
one-time change from a test build), PLAYER_GUIDE (an Android paragraph; the LAN note), ANDROID.md (the status, the
version, the Gradle properties, "Release signing and the players" instead of "no APK goes to players", f's sections as
history plus release 0.2.2's changes), DEPLOY.md 9.4 (the client release 0.2.2: zip and APK, game 0.47.0, the Play
values; a 0.2.1 client gets "Update required"), 9.2 (no migration in 0.2.1 / 0.2.2), SEAMLESS.md (the determinism
lane reached main with protocol 51). The migration's advice: the save kept with the cloud backup or `adb pull`, the
uninstall answered "do not keep the data" (kept data stays bound to the debug key's signature), the save back by the
cloud backup or `adb push` into folders the app made (a release APK has no `run-as`; most file managers cannot reach
`Android/data` on Android 13).

## Checks

Machine shared with the user's games: one job at a time, the load gate `gate2.ps1` (processor time under 40 % twice,
6 GB free) before each heavy stage, builds at idle priority with 4 jobs, no window, no sound.

- **Builds** (Release, Ninja, `-j4`, idle; the main checkout's FetchContent sources; code of 59d1fc8c, the later
  commits change scripts and docs only): `rel` (the release game: `DW4_ONLINE_DEV` OFF, no tests; `bld_rel_1.log`)
  and `dev` (`DW4_ONLINE_DEV` ON with tests; `bld_dev_1.log`). No error.
- **ctest** in `dev`: 86 of 86 passed (`ctest_dev_1.log`; fix-do-balance's `overflow_*` tests included).
- **det.sh** (the main checkout's) twice on a copy of `rel` (md5 d72fb3b7): all four runs 4004f056 / audio 396cb219,
  20 fingerprint lines each (`det.log`); the run folders removed afterwards.
- **release.ps1 -DryRun -PreviousProtocol 50** at 4dabb1a3 (`dryrun.log`): every check passed: release 0.2.2, game
  0.47.0 / 470000, online 51 / LAN 44, the server's world protocol 51, protocol changed 50 -> 51, the server package
  `DW4Online-0.2.2.zip`, the Play values 0.47.0 / 0.47.0 / 51 / 51, the APK name, the expected certificate
  `11909cb4...395e`, the emulator `dw4cux33` as `emulator-5580`, the changelog. The key file was only looked for (no
  password, never opened).
- **-DryRun -TestSign -Build 1 -TestAbis arm64-v8a,x86_64** (`dryrun_testsign.log`): every check passed, the debug
  key's certificate, no server package, `dist/release/0.2.2-b1-TEST`. **-DryRun with a missing key** (`-Keystore` of a
  path that does not exist, `dryrun_nokey.log`): the plan printed, `[FAIL] signing no keystore at ...`, exit 1.
- **The package call** (`build/i22/wrapcheck/check.ps1`): release.ps1's generated call aimed at a script with
  `package_windows.ps1`'s parameter block: every value bound (four `-CMakeArgs`, a quote and a space kept); a throw
  in the called script ends the call with exit code 1.
- **Gradle's configuration** of the merged `android/app/build.gradle` (task `help`: no native build, offline, idle, 4
  native jobs, DW4_PC's Gradle user home; `build/i22/gradle_cfg.sh`): plain "DW4Online server pins: 0
  (local/online_pins.txt)" (the worktree has none), BUILD SUCCESSFUL; with release.ps1's properties (`dw4.abis`,
  `dw4.commit`, `dw4.pinsFile` of the main checkout, `dw4.requirePins=true`) "DW4Online server pins: 2
  (dw4.pinsFile, required)", BUILD SUCCESSFUL; a `dw4.pinsFile` that does not exist stops it ("dw4.pinsFile: no file
  ..."). No download.

Not run (light checks only; say so): no Gradle build (no APK, no `assembleRelease`, no NDK compile of the merged tree:
fix-do-balance's code reaches Android only through the same sources), no emulator or Thor (the Thor was not touched),
no `-TestSign` run of the pipeline, no `package_windows.ps1` build of this tree, no server unit tests, no online or LAN
scenario, no save state suite, no Data Overflow bot runs (fix-do-balance's own checks stand: its notes 4.5 / 4.6).

## Left

- The owner's signing run in the main checkout after the merge into main:
  `scripts\release.ps1 -DryRun -PreviousProtocol 50`, then the same without `-DryRun` (it asks for the password); then
  DEPLOY.md 9.4 (the server first, then the clients) and the Thor's migration from its debug APK (RELEASE.md section 4:
  backup, uninstall without keeping the data, install, restore).
- `docs/changelog/0.2.2.txt` is a draft: its date (20.11.2026) and wording are the main session's / the owner's to
  check before the run (the run copies it as written).
- A full `-TestSign` run of the changed pipeline (the package_windows path, the server zip in a real run) has not run
  yet; the first real run is its first end-to-end test of these changes.
- Data Overflow still calls the host libm (now more places with fix-do-balance): runs are not bit-equal across
  platforms (single player, offline: no desync).
- `server/DW4Online/README.md` names the live server's address (from before this round; the public repository rule
  says no server IP in docs).

## How to run

Scripts in `build/i22/` (copies adapted from det51's `build/i51/`): `gate2.ps1` (the load gate), `bld.cmd DIR TESTING
[dev]` and `builds.sh rel dev` (the builds, idle, -j4), `run_builds.sh` (gate + builds), `ctest.cmd DIR`,
`run_checks.sh` (gate, ctest of `dev`, det.sh twice on a copy of `rel`; its run folders removed afterwards),
`gradle_cfg.sh` (Gradle's configuration; needs `android/local.properties`, removed again afterwards),
`wrapcheck/check.ps1` (release.ps1's package call against a stand-in script). The dry
runs: `powershell -ExecutionPolicy Bypass -File scripts\release.ps1 -DryRun -PreviousProtocol 50` (and with
`-TestSign`), output in `logs/dryrun*.log`.
