# Round int-022: the integration of release 0.2.2

Release 0.2.2 (the release number follows the server, DW4Online 0.2.2; the game's own version is 0.47.0, versionCode
470000; online protocol 51, LAN version 44): PC, server and, for the first time, the Android APK for the AYN Thor; the
German fan translation of the game text comes with the game (in its shipped form, without English text).
Branch `int-022` from main c67f77d6 (release 0.2.1), worktree `DW4_PC-wt/int022`; not pushed, not tagged, not merged
into main (the main session does that after the owner's signing run). Checks and logs in `build/i22/` (gitignored;
"How to run" below).

The owner's decisions this round follows: 0.2.2 ships PC, server and the Android APK (the owner's release key, created
19.11.2026, kept outside the repository; the real signing run is the owner's); the LAN page and the Data Overflow
balance (the eased finale and the per-form factors) go into 0.2.2; release numbers follow the server, the game shows
its own version; stage 1 of "German for everyone" (feat-de-022 at 9a2ec493: the project's own German fan translation
in the shipped form, in the PC zip and the APK) goes into 0.2.2, the branch's later commits (the PAL import) into 0.2.3.

## The merges

In this order, `--no-ff`, one merge commit each:

| # | Branch | Head | Merge commit | Conflicts |
| --- | --- | --- | --- | --- |
| 1 | `feat-android-det51` (contains main c67f77d6) | cd3244ae | c9821bc4 | none (main is its ancestor) |
| 2 | `fix-do-balance` (from main a304d6c9) | 4ff536af | 2342d047 | none |
| 3 | `feat-android-f` (from the older feat-android line, de4ffe93 / fe2dae4d) | a0b4aeaa | 59d1fc8c | 5 files (below) |
| 4 | `feat-de-022` at 9a2ec493 only (from f260cea0, 25.11) | 9a2ec493 | 815d1e72 | none (below, "The merge of feat-de-022") |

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
scenario, no save state suite, no Data Overflow bot runs (fix-do-balance's own checks stand: its notes 4.5 / 4.6). The
check pass below ran them.

## The release check pass (20.11.2026, on f260cea0)

The checks of the merged head before the owner's signing run, on this worktree (scripts and logs in `build/i22/`,
"How to run"). The machine was shared with other work all afternoon: the load gate (`gate2.ps1`, processor time
under 40 % twice, 6 GB free, gives up after 20 minutes) before every heavy step, builds and runs at idle priority with
4 jobs, at most 3 game processes, no window, no sound; while the machine was busy (14:40 on, up to 13 GB in use) the
gate held the remaining steps back (below). Every check that ran passed at its first run; no code, script or document
needed a fix, so this section is the only change.

**Builds** (`builds.sh`, BLD_N=2): `rel` (the release game, md5 09199825) and `dev` (`DW4_ONLINE_DEV` with the tests,
da6f835e) of f260cea0. No error.

**The PC**:

- Save state suite (det51's copy of int-021's suite, `st/run_st.sh`, on a copy of `rel`): 17 of 17 English and 17 of
  17 German (int-021's local language pack, game.tsv b96952d3, read only), each identical after loading with a
  loaded state.
- The console menu's scripts d1-d8 (`menu.sh`: `tools/menu/run.sh d`, each run on its own copy of `rel` beside the
  committed `lang/de`): 0 failed expects in all eight at the first run.
- The PC's F1 pictures (`f1cmp.sh`: CONSOLE_MENU.md's P0 set plus the Online tab's LAN section, 22 pictures at 100 %
  1280x960 with Xbox prompts and 231 % 1920x1080 with the Thor's, frame 240, both exes as `dw4_game.exe` in one
  folder): det51's `build/i51` release build of f6823b17 (78d8e100, the code of det51's head cd3244ae) against `rel`:
  22 of 22 bytewise identical. The merges of fix-do-balance and feat-android-f change nothing the F1 menu draws.
- Scenarios (`scen.sh`: run.py under `python -I`, `--parallel 1`, `DW4_TEST_IDLE`; own mysqld 3770 from this
  worktree's `tools/online_test/.work`, test ports 61000-61039 and LAN 61045, loopback only; the client a copy of
  `dev`), all passed at the first run, no repeat:
  - smoke (`W1 W4c W10 W31 S22b RGJ1`, 32 minutes with the server's build): 6 of 6; fingerprint ticks reported by two
    or more clients 101 / 68 / 20 / 188 / 234 / 67, none differ.
  - D51a (det51's stage 1 dev build 28dfae56, online protocol 50, as the 0.2.1 client): "Update required", never in
    the world.
  - D51b (run.py `--server-root` of int-021's `server/DW4Online`, its Debug build of 18.11, relay protocol 50,
    `--server-has-story`): this build is turned away with the protocol text.
  - W22 (the protocol 48 client e527c2cf): "Update required", `/api/v1/rooms` 410.
  - `ui lan` (the PC's F1 Online tab, LAN page through ImGui): passed, LAN final fingerprints a and b
    d75b53dc8b5b5d7 (the same value as det51's stage 8 run).
  - W4 (`W4 W4b W4bx W4d W4e W4f W4g W4h W4i`, 17:37-18:07): 9 of 9. W10 (`W10b W10c W10d W10s`, 19:21-19:44): 4 of
    4. The join set (`W2 W11 S11a S11b JR JS W5 W5s`, 19:48-20:20): 8 of 8.
  - W7 (`W7 W7b W7c W7d W7e W7f W7g`): not run on 20.11 (its gate gave up three times, 18:07-19:08, while the machine
    was busy; the weekly usage limit stopped the pass afterwards). Run on 25.11 on the same builds (code of f260cea0,
    the head ece8bddd changed these notes only; the gate open after 61 s; 14:41-15:15): 7 of 7 at the first run, no
    repeat; no fingerprint tick reported by two clients differs.

**The server** (`srv.sh`, idle): the solution's Debug build 0 warnings, 0 errors; unit tests 718 of 718; integration
tests 155 passed, 3 skipped, 0 failed (own mysqld 3771 from a fresh `build/i22/it-mysql`, test ports 61050-61099,
SQL SHUTDOWN afterwards).

**The release pipeline, end to end** (`s4.sh release`: `scripts\release.ps1 -TestSign -TestAbis arm64-v8a,x86_64
-Avd dw4cux33 -Jobs 4`, 12:39-12:56, exit 0; the pins of the main checkout's `local\online_pins.txt` through
release.ps1's own lookup, read only; the release key was never looked at, `-TestSign` uses the SDK's debug key):

- Preflight: every check ok (release 0.2.2, game 0.47.0 / 470000, online 51 / LAN 44, the server's relay 51, no
  previous manifest; the Play values 0.47.0 / 0.47.0 / 51 / 51).
- Windows: the test build (`DW4_ONLINE_DEV` OFF, `DW4_ONLINE_REQUIRE_PINS` ON, the commit) 240 s; ctest 86 of 86;
  the Python tests (unittest discovery, the two CLI tests, `test_run_verdicts.py`) passed; `package_windows.ps1`'s
  zip `DW4_PC-0.2.2-windows-x64.zip` (141 s): 15 files, 4.9 MB, the same file list as 0.2.1's zip, the commit and
  both pins in `DW4_PC.exe`, the cache checks (`BUILD_TESTING` and `DW4_GAME_CONSOLE` OFF) passed.
- Android: `assembleRelease` for arm64-v8a and x86_64, 354 s, offline, no download; "DW4Online server pins: 2
  (dw4.pinsFile, required)"; zipalign; apksigner (scheme v3, one signer: the debug key's certificate, as a TEST run
  must); aapt2 (org.dw4pc.game, 470000 / 0.47.0, minSdk 33, targetSdk 35, INTERNET and VIBRATE only, not
  debuggable, native code arm64-v8a and x86_64); the APK's files: `lib/*/libmain.so` and `libSDL3.so`, the assets
  `lang/de/language.ini` and `textures.tsv` only (no game.tsv, no pins file), the commit and both pins in each
  `libmain.so`.
- det gates: the packaged `DW4_PC.exe` twice (four runs) and `dw4_det` x86_64 on the emulator dw4cux33 (started
  headless and stopped by the run, port 5580): 4004f056 / 396cb219 in every run; data_hash 1c693d45198dd6c1, version
  0.47.0, commit f260cea0, protocol 51, math self-test passed in every run.
- Output `dist/release/0.2.2-TEST/`: the zip, its .sha256, `DW4_PC-0.2.2-android-arm64-x86_64-TESTSIGNED.apk`,
  `CHANGELOG_0.2.2.txt` (the draft with the TEST header and the files footer), `manifest.json`
  (`dw4pc-release/2`, version 0.2.2, game_version 0.47.0) and `SHA256SUMS.txt`. The working tree stayed clean.
- Not exercised by a TEST run: the server zip (`publish.ps1`; a TEST run builds none), the release key's signing and
  certificate check, `-UpdateTest`.

**The emulator smoke** (`emu_smoke.sh`: dw4cux33 headless `-read-only`, port 5594): the TEST APK installed over the
image's 0.46.0 debug build (460000 -> 470000, the debug key's signature fits), a player's start (the APK is not
debuggable: no dw4args): "DW4_PC 0.47.0, commit f260cea0..., online protocol 51", "math self-test: passed", the
title (stagis08, stagis09), Back opens the console F1 (Saves page) and closes it; no fatal line. Nothing kept (the
image is read only).

**The AYN Thor** (`thor5.sh`: listed as device; `thor.lock`; the app did not run; awake, no keyguard touched; every
run muted):

- The md5 snapshot of the app's files first (8 external, 1 internal); `install -r` of the profile APK with the
  development override (`apk.sh profdev`, arm64-v8a, debuggable, md5 0678ecaa) over the installed debuggable 0.47.0
  build (det51's): the files unchanged.
- det_android.sh with this head's `dw4_det` arm64-v8a (`detelf.sh`, cb4881f5): 4004f056 / 396cb219 in both runs,
  data_hash 1c693d45198dd6c1 (the same as the PC and the emulator), math self-test passed; `/data/local/tmp/dw4c`
  removed.
- W4 with the Thor as b (run.py `--android-client b`, adb reverse to the loopback test server, the PC's a a copy of
  `dev`): passed (186 s; 68 fingerprint ticks, none differ). (Its first start failed in the harness before any
  scenario ran: `MSYS_NO_PATHCONV` of the Thor script reached run.py's path; fixed in the script, run again.)
- LAN both ways through the console F1 (`lan_thor_menu.sh` l1 / l2, the PC `rel`): the Thor hosts and the PC joins
  through adb forward, and the PC hosts and the Thor joins through adb reverse: final fingerprints eba7f1888c0b7fca on
  both sides each time (det51's value), 0 failed expects.
- Afterwards the app's files the same as the snapshot (external and internal), `files/` holds only `saves`, no
  `dw4args.allow`, no `files/dw4test`, nothing in `/data/local/tmp`, no tunnel left; then `install -r` of the TEST
  APK (the player's APK, signed with the debug key, not debuggable; md5 on the device = the local file): the
  external files the same as the snapshot again. The TEST APK stays installed; run-as no longer works on it (a later
  test needs a debuggable build installed over it first, same key).

**Data Overflow** (`s23.sh doe doc`, a copy of `rel`, `do/jobs.sh` as fix-do-balance's `jobs2.sh`, 3 processes at
idle priority; the summaries read by `do/eval.py`):

- E3, the S0 keys (fix-do-balance's key set with all three form columns `none`): 52e34d6ed1cbaebd (kite Agumon seed
  1, cleared) and c47b55c29e20d031 (kite Dorumon seed 1, TIME UP): main's hashes, as on fix-do-balance.
- E2, the same run twice: human Guilmon seed 141 (p0) 96d71cc7ec30eed9 both, 905 Sim Bits (4.5's hash); H7 Dorumon
  seed 101 (all seven stats full) 31cf8645fea66200 both, TIME UP with LordKnightmon 4 % left, 1,718 Sim Bits. Equal
  twice, but not 4.5's b8932caf76e2ac2d (TIME UP, 9 % left).
- **Why**: fix-do-balance's own release build of d2b05ad1 (its `build/do/rel`, the code of its head 4ff536af,
  copied) gives b8932caf76e2ac2d for that run, and its Data Overflow code is the same in the merge (`git diff
  4ff536af HEAD` over `src/engine/overflow`, the overflow files of `src/game` and `include`, `combat.cpp`: empty;
  `lua_host.cpp`: det51's lines only). The run changed with det51's engine: the simulation's math through
  `dw4::sim` (MSL; `lua_host.cpp`'s number conversions by `sim::to_i32`) instead of the host libm, whose results
  differ in the last bit for some arguments (ANDROID.md "Determinism across platforms": thousands of 100,000 per
  routine). fix-do-balance branched from main a304d6c9, before det51, so its measured runs ran on the host libm; a
  run whose doubles reach such an argument takes another course on the merged build. The same check on 4.6's default
  runs (H0L seed 141 on this build): Dorumon a1b85543f109f58c and Veemon 82c95e2a48a41cb2 (4.6's), Guilmon
  2956cffb8760af96 (defeated at 21:50, 1,536 Sim Bits; 4.6: 7fa48ddcebc545ed, cleared at 22:57). Expected (the same
  reason as CHANGELOG's "save states ... may replay slightly differently"), single player, no desync; but 4.5 / 4.6's
  per-run hashes of those two runs no longer hold on main. The references on this build: the S0 keys and human
  Guilmon 141 as before; H7 Dorumon 101 31cf8645fea66200; H0L Dorumon / Veemon / Guilmon 141 a1b85543f109f58c /
  82c95e2a48a41cb2 / 2956cffb8760af96.
- **The open cells of 4.6** (all on this build; targets from 3.4):

  | Cell | Seeds | Clears | Other ends | Median end | Target | |
  | --- | --- | --- | --- | --- | --- | --- |
  | Guilmon K0 (kite, no gear) | 1-20 | 14 of 20 | 6 defeated, all in the finale (21:01-22:48) | 22:24 | B4: at most 70 % (14 of 20) | met, at the limit |
  | Dorumon H7 (human, seven stats full) | 101-110 | 8 of 10 | seed 101 TIME UP (4 % left), seed 105 defeated at 21:50 | 23:06 | B2: at least 40 % | met |
  | Dorumon K7L (kite, seven stats full, start gear) | 101-110 | 10 of 10 | none; clears 22:40-24:42 | 23:09 | B4: at least 70 % | met |

  No cell clearly missed its target, so no factor changed. The TIME UP risk: one H7 run of ten (seed 101, the E2
  run) and no K7L run hit the clock; the latest K7L clear came at 24:42 (seed 106). Guilmon's K0 sits on its limit
  (M2: 13 of 20 at x 1 throughout); its six defeats all fall in the finale, where Guilmon takes x 1.
- A1 stays as the owner's earlier sample left it (pooled about 23 %, the start gear's cell about 42 %, accepted); the
  one newcomer run above that changed course (H0L Guilmon 141, now a defeat) is within that sample's scatter and was
  not re-sampled.
- Bot time: 49 runs, 42 minutes of wall-clock time at three processes (E 5, the cells 33, the comparison 5), 118
  minutes of process time summed over the runs: more than the planned 25 minutes (the 39 cell runs took 1:41-4:16
  each at idle priority beside the owner's programs, fix-do-balance's 1:30-1:50).

## The merge of feat-de-022 (25.11.2026)

**Merge 4** (815d1e72, `git merge --no-ff 9a2ec493`): stage 1 of "German for everyone", approved by the owner. The
branch starts at f260cea0 (this round's merge stage), so git found no conflict; the merged tree is 9a2ec493's plus this
file's later commits (`git diff 9a2ec493 HEAD`: this file only). Its later commits (89ec0528 on: the PAL import from
the player's own PS2 disc, for 0.2.3) are not taken (89ec0528 is no ancestor of the head). What it brings:

- `data/lang/de/game.tsv`: the DW4_PC German fan translation in the **shipped form** (L10N.md 2): the header row `id,
  english_hash, translation, flags`, 4,515 rows, no English text (the English text is Bandai's: `english_hash` names it
  by the first 16 hex digits of its SHA-256), LF in every checkout (`.gitattributes`), md5 9e363dbe, 336,643 bytes.
  `dw4_l10n ship` writes it from a translator's full catalog; the engine reads both forms (`game_text.cpp`) and logs
  "(shipped form)".
- Packaging: CMake installs and `copy_lang.cmake` copies every committed pack's `game.tsv`; `scripts/lang_rules.ps1`
  (the one `game.tsv` a package may carry is the committed one in the shipped form, byte for byte), called by
  `package_windows.ps1` (the staged file against `data/lang`, unchanged against HEAD) and `release.ps1`
  (`Test-PackagedLanguage`: `lang/de/game.tsv` in the zip and `assets/lang/de/game.tsv` in the APK required and
  checked); Gradle's `copyLangAssets` takes `game.tsv` and stops on one without the `english_hash` header; Android's
  `install_bundled_language_packs` copies it into the game's folder but never over a player's own full catalog;
  `install_dist.ps1` keeps such a file too; d8 expects the full label "Deutsch (Fan-Übersetzung)".
- The merge of feat-l10n-ps2 (14e73aca): `tools/l10n/ps2_pal_import.py`, its tests and `docs/L10N_PS2.md` (the tool
  only; no PAL text in the repository).
- Its docs already tell 0.2.2's truth (README, PLAYER_GUIDE, L10N, LOCALIZATION, RELEASE, DEVELOPMENT, ANDROID,
  CONSOLE_MENU). The release notes' draft `docs/changelog/0.2.2.txt` did not name German: a bullet added (with these
  notes).

**The checks of the merged head** (`s5.sh`, the gate before every heavy step, idle / nice 19, -j4, hidden, muted; no
Thor):

- Builds (`builds.sh`, BLD_N=3) of 815d1e72: `rel` (333b49d8) and `dev` (e2e6fb9d), no error, the same 24 / 26 warning
  places as on 20.11 (none in a merged file); both put all three `lang/de` files beside the program.
- ctest in `dev`: 86 of 86. The Python tests the branch added (`python -I`): `tests/test_lang_rules.py` 11 tests OK,
  `tests/test_ps2_pal_import.py` 18 tests OK.
- det.sh's pair (its input script, 6000 frames, `DW4_TRACE_FINGERPRINT=300`, the audio dump; with `--mute`) twice on a
  copy of `rel` with German chosen (`DW4_LANGUAGE=de`, `DW4_LANG_DIR` a copy of the committed `data/lang/de`): all four
  runs 4004f056 / audio 396cb219, each "language: de: game.tsv 4515 texts, 0 rejected (English), 0 untranslated or
  repeated, revision 44d775ae069c5db8 (shipped form)".
- The save state suite in German with the shipped file: 17 of 17 identical after loading with a loaded state, every
  run on the shipped form.
- The console menu's scripts d1-d8 (each exe beside all three committed `lang/de` files, as in the release; `menu.sh`
  copies `game.tsv` now): 0 failed expects; d8's Language row "Deutsch (Fan-Übersetzung)" (no "(pictures only)").
- The PC's F1 pictures (`rel` beside all three files; `f1cmp.sh` copies `game.tsv` now) against det51's release
  build's of 20.11 (beside the two files of then): 22 of 22 identical (the pictures show English chosen; the language
  row's label is the same).
- `package_windows.ps1 -NoPins` (a test package, `pkg.ps1`, the main checkout's fetched sources): exit 0, 16 files
  (0.2.1's 15 plus `lang/de/game.tsv`, 336,643 bytes = the committed file), "Server pins: 0 from none (-NoPins)".
- `release.ps1 -TestSign -TestAbis arm64-v8a,x86_64 -Avd dw4cux33 -Jobs 4` (`s4.sh release`, 15:40-16:00, exit 0; the
  pins of the main checkout's `local\online_pins.txt` through the script's own lookup, read only; the release key never
  looked at): every preflight check ok; the Windows test build, ctest 86 of 86, the Python tests,
  `package_windows.ps1`'s zip (16 files with `lang/de/game.tsv`) and `Test-PackagedLanguage` passed; `assembleRelease` "DW4Online server pins: 2
  (dw4.pinsFile, required)", `copyLangAssets` took the shipped file; apksigner: the debug key's certificate, scheme v3;
  the APK 16 files with the assets `lang/de/game.tsv`, `language.ini`, `textures.tsv`; the det gates (the packaged
  `DW4_PC.exe` twice, `dw4_det` x86_64 on dw4cux33): 4004f056 / 396cb219 in every run, data_hash 1c693d45198dd6c1,
  version 0.47.0, commit 815d1e72, protocol 51. Output `dist/release/0.2.2-TEST/` (20.11's moved to
  `dist/release/0.2.2-TEST-f260cea0/` first: its APK is the one installed on the Thor).
- The packages' language files against HEAD (`git show`): `lang/de/game.tsv` in the zip and `assets/lang/de/game.tsv`
  in the APK are the committed bytes (9e363dbe). `language.ini` and `textures.tsv` carry the checkout's CRLF
  (`core.autocrlf`; the same text as committed), as in 0.2.1 and on 20.11; only `game.tsv` is held to LF.
- The emulator smoke (`emu_smoke_de.sh`: dw4cux33 headless `-read-only`) on this TEST APK over the image's 0.46.0
  debug build: "DW4_PC 0.47.0, commit 815d1e72..., online protocol 51", "math self-test: passed", "language: 2
  language pack files from the APK into .../files/lang" (the new `game.tsv` and the changed `language.ini`), the game
  folder's `lang/de/game.tsv` 336,643 bytes, md5 9e363dbe; the title (stagis08, stagis09); Back opens the console F1
  (Saves page) and closes it; no fatal line. Nothing kept (the image is read only).

Not run again (the merge does not touch them): the server's tests, the online and LAN scenarios, Data Overflow, the
English save states (English is the det gates' and the menu scripts' default language and passed there). No Thor (not
connected, and not part of this step).

## The review of int-022 and its fixes (25.11.2026)

Two reviews of 31a1bc8f (the merge of feat-de-022 and the notes) found twelve points; each was checked against the code
and the files first. Fixed (commits a93a6a5d, 32810524, 51afb735, d2decb1e):

| Finding | Fix |
| --- | --- |
| CharacterSync: the answer lost (status 0, 5xx) while no newer save waited left a plain waiting copy; a save in the 10 s before the retry replaced it and went on the old revision: 409, "saved on another PC", no uploads for the room session (6752dea8 covered only a save that waited already) | a93a6a5d: every lost answer and server error marks the save as owed (`resend_`): it goes again first on its base revision (the server's replay rule answers it), the newer one after it; `resend_` stays until an answer settles it (saved, refused, a conflict, a 409 at the base revision), so a 429 or another lost answer on the resend sends it again; a save equal to the confirmed record is not skipped while one is owed. `online_character_tests` `newer_save_after_the_lost_answer` |
| Data Overflow: a 0.2.1 file without the economy line that earned nothing (only the intro seen) stayed economy 1, so its first economy 2 earnings brought the recount question | 32810524: `parse()` reads such a file (no earned total, no balance, no Plug Lab step) as economy 2; `overflow_profile_tests` (the intro-only file, a run after it, a balance or steps alone stay 1) |
| The recount question named only the steps ("its N steps back to 0 for M Sim Bits") although a recount replaces the whole balance | 32810524: "... its N steps go back to 0, and your B Sim Bits become M." and a third page "Your records and bests stay. Recount?"; `overflow_screens_tests`; SURVIVAL.md, PLAYER_GUIDE ("Progress from 0.2.1 or earlier", not a date) |
| The changelog draft's date (20.11.2026) went into CHANGELOG_0.2.2.txt as written | 51afb735: the run writes its own day into the first line (`scripts/release_notes.ps1`, `Set-ChangelogDate`; the preflight checks the line's form); the draft holds `dd.mm.yyyy`; `tests/test_release_notes.py` (8) |
| Android: nothing kept `dw4.onlineDev` off in a release run (a gradle.properties could switch it on unseen) | 51afb735: `-Pdw4.onlineDev=false` on Gradle's command line, build.gradle logs `DW4_ONLINE_DEV: OFF`, the run reads the native build's CMake cache of every ABI back |
| "APK Signature Scheme v3 only" was not true: apksigner wrote v1 (META-INF/*.SF, .RSA) and v2 too | 51afb735: `--v1-signing-enabled false --v2-signing-enabled false`; the run wants v3 as the only verified scheme and no JAR signature file |
| The migration texts left out what an uninstall loses (the cloud backup is slot A only; saves/online with unsent unlocks; the disc image for the new first start) | 51afb735: README, the changelog draft and RELEASE.md section 4: adb pull is the way, play online first, an image in Download/ |
| RELEASE.md section 4 restored lang/de/game.tsv: the owner's full catalog on the Thor would be kept (`own_catalog`) and hide the shipped one | 51afb735: step 5 leaves it out |
| Order: notes and RELEASE.md said "sign in the main checkout after the merge", the round's rule "merge after the signing run" | 51afb735: RELEASE.md section 2: the run's checkout is the one whose HEAD is the release commit; a branch's run is followed by `git merge --ff-only` on main, the tag on that commit |
| Docs: the APK's assets without game.tsv, the zip's update text, PLAYER_GUIDE's date, ANDROID.md | 51afb735 |
| The Thor's serial in release.ps1 and test_adb_lifecycle.py; notes on what the machine's owner did; a profile folder name | 51afb735 (the example), d2decb1e (the test's serial R5CT000000, "the machine was busy") |
| ROUND_DET51_NOTES still said 0.2.2 has no Android version | d2decb1e: marked superseded |

**Not changed: the German game.tsv in the repository, the zip and the APK** (the first review's blocker). The owner
decided on 20.11.2026 that the project's own fan translation ships from 0.2.2 on, in the repository, the PC zip and
the APK, without Bandai's English column (the old rule "never a game.tsv" stays for every other catalog), and chose
the in-game import from the player's own PAL disc for the official German text (the repository holds a key-to-place
table, no text). The round's task text still carried the old rule. README's Legal section now says that the fan
translation is the one file derived from the game's text.

**Checks** (`build/i22/s6.sh builds ctest det char dry release emu`, log `logs/s6.log`, 16:46-17:30 on d2decb1e; the
load gate before every step, idle priority, 4 jobs, no window, no sound):

- Builds `rel` (7c928758) and `dev` (da2cf97e): no error; the warnings 138 / 151 as on 20.11 and 25.11, none in a
  changed file.
- ctest of `dev`: 86 of 86 (`online_character`, `overflow_profile`, `overflow_screens` among them). Python:
  `test_release_notes.py` 8, `test_lang_rules.py` 11, `test_adb_lifecycle.py` 10, `test_run_verdicts.py` 15: OK.
- det: the pair twice on a copy of `rel` (English, `--mute`): all four runs 4004f056 / 396cb219, math self-test passed.
- `character_test.py` C3, C2, C1: not run. The harness is stale since round I1a: its clients pass `--online-create`,
  which `--online-play` replaced, and the game refuses the option at once (each client exited with 1 in a second; the
  same on main). Instead the run.py scenario `ui newchars` (the S2 done-when: two clients make new characters, save at
  stage changes and in the save room, the leaving save; the server's records checked; 17:41-17:50 on a copy of
  `dev`): passed at the first run (a: revisions 1-4 at stage changes and 5 when leaving the room, the server at 5;
  b: 1-3, the server at 3).
- `release.ps1 -DryRun -PreviousProtocol 50` (the owner's first command): every check ok, the changelog's "its first
  line gets the date of the run"; the signing check only looks whether the keystore file is there.
- `release.ps1 -TestSign -TestAbis arm64-v8a,x86_64 -Avd dw4cux33 -Jobs 4` (17:08-17:28, exit 0): "native release
  build: DW4_ONLINE_DEV=OFF, DW4_ONLINE_REQUIRE_PINS=ON, the commit (Gradle's log and the CMake cache of arm64-v8a,
  x86_64)", "schemes v3", no `META-INF/*.SF` / `.RSA` in the APK (only `app-metadata.properties` and
  `version-control-info.textproto`), the manifest's `signature_schemes` `["v3"]`; `CHANGELOG_0.2.2.txt` starts (under
  the TEST line) with `Changelog (25.11.2026) - DW4_PC 0.2.2`; the det gates (PC four runs, the emulator two)
  4004f056 / 396cb219, data_hash 1c693d45198dd6c1, commit d2decb1e, protocol 51. Its PC det folders in the main
  checkout's `work/dref/checks/det/` were removed afterwards.
- The emulator smoke (`emu_smoke_de.sh`, the AVD read-only): the v3-only TEST APK installed over the image's debug
  build (460000 -> 470000, "Success"), the self-test passed, the title, F1 opened and closed, `lang/de/game.tsv` md5
  9e363dbe, no fatal line.
- Not run: the Thor (`adb devices` listed no device), the scenario batches (the fixes touch neither the relay nor the
  session), the save state suite and the F1 pictures (no change there), Data Overflow's bot runs (neither fix touches a
  run); the recount's three pages were checked by `overflow_screens`, not looked at in the game.

## The final review and its fixes (25.11.2026, evening)

The check pass before the signing run on 99996c04 (`build/i22/s7.sh`, 17:55-19:20): builds `rel` / `dev` without
error (138 / 151 warning lines as before); W7 7 of 7 at the first run (no `revision_conflict`, no 409, no "saved on
another PC"); W4, join, W10, the save state suite and the recount pictures not run (the machine was busy: the load gate
gave up). The final review of 99996c04 found eight points; each was checked against the code first, and all eight
hold. Fixed (this section's commit):

| Finding | Fix |
| --- | --- |
| A create whose answer was lost (status 0, 5xx) went again with `If-None-Match: *` and met 409 `character_exists` (the server's replay rule knew only `If-Match`): "saved on another PC or device meanwhile", no uploads for the room session; the same for the room entry's recovered create. Older than a93a6a5d | The server's replay rule answers a create too: the stored record the same outside the story bytes and the live revision the character's creation (its history row `create`, not ended; the revisions go on after a reset, so not "revision 1"). Integration test `Reset_empties_a_story_alone_...` (the create twice: 201 with revision 1; another record: `character_exists`; after the reset the new character's create again: its own revision; after an upload of the very same record: `character_exists`); `online_character_tests` `lost_create_goes_again` |
| The room entry could not tell this PC's own lost write from another PC's save: a save whose answer never settled it and that did not go again in the session (Android ended the app after `onStop` cut the PUT, the network stayed away, a crash, the leave's wait) left the server at the state's revision + 1; the entry said "saved on another PC or device since this PC's last save", made a backup and a newer pending save stayed in it. Since 0.2.1 | `online_card.state` names that save: `sent=` (`record_digest`: SHA-256 of the record with its story bytes zeroed, as the server keeps an upload outside the story), written when a PUT leaves, cleared by a revision in an answer or a reload, kept after a lost answer or server error and when a resend meets a refused login. `enter()`: the server's revision right after the state's (a create: its revision) holding that record is this PC's own; a newer pending save goes up on it, without one the room is entered silently; another record is another PC's as before. `own_lost_write_at_the_next_entry` (A lost and L pending; the app ended with B in flight; another record; a lost create) |
| The leave's flush waits 8 s at most, the retry after a lost answer came after 10 s: neither the owed save nor the leaving save went up in that window | `CharacterSync::leaving()` (`OnlineRun::save_on_leave`, before the leaving save): an owed retry (a lost answer, a server error, a lost server race) is due at once, and again 1 s after another lost answer; a rate limit (429) keeps its wait. `the_leave_sends_an_owed_save_at_once` |
| `replaced()` left a waiting or owed save counted by `idle()`: the leave after it spun its whole 8 s on the main thread (the window froze) though nothing may go up | `idle()` counts a waiting or owed save only while uploads may go (not after a 409, a refused login, a replaced connection). The saves stay as they are, pending in the card cache (the review's idea, resetting them as the 401 branch does, would let a PUT in flight at the replacement write `pending=0` over the newer cached save). `replaced_while_a_save_is_owed` |
| The branch's history since main (175 commits) still holds what d2decb1e / 51afb735 removed from the tree (an older device serial, a profile path in an earlier `det_android.sh`, notes on the machine's use); the fast-forward and push publish it, and the release commit is built into every program | Not rewritten: the owner decides. RELEASE.md section 2 now says what the push publishes and how to squash before the run (`git switch -c release-<release> origin/main`, `git merge --squash <branch>`, `git commit`, the run there); a squash after the run needs a new run |
| The changelog's German bullet named "F1 > Settings > Language" for Android too, where the console menu has it under General | "on the PC (F1 > Settings > Language) and on Android (F1 > General > Language)" |
| The changelog's test-build migration said "put the files back" without the exception of `lang/de/game.tsv` (a catalog put back hides the shipped translation) | "all but lang/de/game.tsv" |
| RELEASE.md did not say where the GitHub release's text comes from (only `dist/release/<release>/CHANGELOG_<release>.txt` has the date, the files and their SHA-256; the tagged draft keeps `dd.mm.yyyy`) | Step 4: the text is `CHANGELOG_<release>.txt`, the players' assets the zip and its `.sha256`, the APK and `SHA256SUMS.txt` |

Docs: SEAMLESS.md 9 (the state's `sent=`, the entry's own-write rule, the create's replay), the server's README
(`PUT /online-character`).

**Checks** (`build/i22/s8.sh`, log `logs/s8.log`, 20:00-20:48 on 32625eff / 6a5426f3; the load gate before every
heavy step (its first try gave up at 19:51: the machine was busy), idle priority, 4 jobs, no window, no sound):

- Builds `rel` (2ee0118d) and `dev` (0d5d8090) of 32625eff: no error, 138 / 151 warning lines as before, none in a
  changed file.
- ctest of `dev`: 86 of 86 (`online_character` with the new cases); `tests/test_release_notes.py` 8: OK.
- det: the pair twice on a copy of `rel` (English, `--mute`): all four runs 4004f056 / 396cb219, math self-test passed.
- The server's integration tests (`srv.sh it`, own mysqld 3771, ports 61050-61099): 154 passed, 3 skipped as before,
  1 failed: `Create_update_conflict_and_history` asserted the old answer to the very create sent twice
  (`character_exists`), which the replay rule changes on purpose; 6a5426f3 wants the replay (201, revision 1) and
  another record's create as the conflict. The replay test (`Reset_empties_a_story_alone_...`, creates included)
  passed. The rerun on 6a5426f3 did not run (its load gate gave up at 20:48: the machine was busy).
- run.py `ui newchars` (two clients make new characters: the create with `If-None-Match: *`, saves at stage changes
  and in the save room, the leaving save; the server built by run.py; 20:18-20:27 on a copy of `dev`): passed at the
  first run (a: revisions 1-5, the leaving save 5; b: 1-3); no conflict, no lost answer in the clients' logs.
- `release.ps1 -DryRun -PreviousProtocol 50` on 6a5426f3 (the tree clean): every check ok, "Dry run: every check
  passed; nothing was built or written".
- Not run: `release.ps1 -TestSign` (neither the release script nor Gradle changed), the emulator, the Thor, the W4 /
  join / W10 batches, the save state suite and the recount pictures (the check pass before, above). No scenario
  loses an upload's answer on purpose: the new paths are covered by the unit tests only.

## Left

- Before the signing run, the owner's decision whether the branch's history goes public as it is or is squashed first
  (the final review above; RELEASE.md section 2); after a squash the run happens on the squashed branch instead.
- Not run since the check pass before the signing run (the machine was busy): the W4, join and W10 batches, the save
  state suite (English, 17) and the three recount pictures (`s7.sh builds pics st w4 join w10`, about 85 minutes plus
  the builds; the pictures' frame numbers are estimates); no scenario loses an upload's answer on purpose (the lost
  answer, the own-write entry and the leave's flush are covered by `online_character_tests` only).
- The owner's signing run on this branch's head (RELEASE.md section 2, since the review: the run builds the checkout's
  `HEAD`): in this worktree, `scripts\release.ps1 -DryRun -PreviousProtocol 50`, then the same without `-DryRun` (it
  asks for the password); afterwards the main session fast-forwards main to exactly that commit (`git merge --ff-only
  int-022`, no merge commit), tags it and pushes, and copies `dist/release/0.2.2/` to the main worktree's
  `dist/release/`. Then DEPLOY.md 9.4 (the server first, then the clients) and the Thor's migration from its debug APK
  (RELEASE.md section 4: backup, a disc image in `Download/`, uninstall without keeping the data, install, restore
  without `lang/de/game.tsv`).
- `docs/changelog/0.2.2.txt`: its wording is the main session's / the owner's to check before the run; the date is the
  run's own now (the draft holds `dd.mm.yyyy`).
- The check pass ran the changed pipeline end to end with `-TestSign` (above); not exercised before the real run:
  the server zip (`publish.ps1`, never built in a TEST run), the release key's signing and certificate check, the
  update test. `dist/release/0.2.2-TEST-f260cea0/` in this worktree holds that run's output (its TEST APK is the one
  installed on the Thor), `dist/release/0.2.2-TEST/` the run of 815d1e72 (with the German `game.tsv`); neither is a
  release.
- The Thor runs the TEST APK of f260cea0 (debug key, not debuggable; without the German `game.tsv`) since the check
  pass: the owner's migration (RELEASE.md section 4) starts from it as from any debug-key build, and the release APK
  brings the fan translation as long as the restore leaves out `lang/de/game.tsv` (the Thor's own full catalog of
  13.11 in `files/lang/de`, from the notes, not looked at on the device; the game keeps a catalog of that form); a later test run on the Thor needs a debuggable build installed over it first (same
  key). The merge of feat-de-022 was not checked on the Thor (the emulator smoke and the APK's content were).
- `docs/changelog/0.2.2.txt`'s German bullet (25.11) is part of the draft the main session / the owner check.
- `release.ps1`'s PC det gate leaves its run folders (`det_release_<release>_<commit>_1` / `_2`, about 37 MB each) in
  the main checkout's `work/dref/checks/det/`; removed by hand after both TEST runs. A real run leaves them too.
- `tools/online_test/character_test.py` (C1-C4, P1, K3, K5) is stale since round I1a (`--online-create` /
  `--online-join` became `--online-play`): every client exits at once, on main c67f77d6 too. Its checks need the new
  options (or run.py scenarios such as `ui newchars`, which passed here).
- Data Overflow still calls the host libm (now more places with fix-do-balance): runs are not bit-equal across
  platforms (single player, offline: no desync). Its runs on main are not those fix-do-balance measured: det51's MSL
  math in the shared engine changed some of them (the check pass: two of six compared runs); ROUND_DO_BALANCE_NOTES.md
  4.5 / 4.6's hashes of H7 Dorumon 101 and H0L Guilmon 141 no longer hold (the new references above).
- The live server's address stands in several documents and scripts from before this round (`server/DW4Online/
  README.md`, `deploy/DEPLOY.md`, `SEAMLESS.md`, the deploy scripts, the server's certificate code); the public
  repository rule says no server IP in docs: the owner's decision.

## How to run

Scripts in `build/i22/` (copies adapted from det51's `build/i51/`): `gate2.ps1` (the load gate), `bld.cmd DIR TESTING
[dev]` and `builds.sh rel dev` (the builds, idle, -j4), `run_builds.sh` (gate + builds), `ctest.cmd DIR`,
`run_checks.sh` (gate, ctest of `dev`, det.sh twice on a copy of `rel`; its run folders removed afterwards),
`gradle_cfg.sh` (Gradle's configuration; needs `android/local.properties`, removed again afterwards),
`wrapcheck/check.ps1` (release.ps1's package call against a stand-in script). The dry
runs: `powershell -ExecutionPolicy Bypass -File scripts\release.ps1 -DryRun -PreviousProtocol 50` (and with
`-TestSign`), output in `logs/dryrun*.log`.

The check pass (`build/i22/`, the merge stage's logs moved to `logs/prev/`): `env.sh`; `s1.sh STEP...` (gate before
each step; `st` = `st/run_st.sh`, `menu` = `menu.sh EXE`, `f1` = `f1cmp.sh shots NAME EXE` / `compare A B` against
`ref/dw4_det51_rel.exe`, the scenario batches `smoke w4 w7 w10 join d51a d51b w22 uilan` through `scen.sh LOG ARGS...`
with one repeat of a batch's failures; the old clients in `old/`); `srv.sh [sln] [unit] [it]`; `s4.sh STEP...`
(`release` = release.ps1 -TestSign -TestAbis arm64-v8a,x86_64 -Avd dw4cux33 -Jobs 4, `emu` = `emu_smoke.sh APK`,
`profdev` = `apk.sh profdev`, `detarm` = `detelf.sh`); `thor5.sh [1-7]` (the Thor, its rules in the header, with
`thor_md5.sh` and `lan_thor_menu.sh`); `s23.sh srv doe doc` (the server; Data Overflow through `do/jobs.sh EXE NAME
JOBFILE 3` with `do/jobs_e.txt` and `do/jobs_c.txt`, `do/eval.py RUNS_DIR...`); `s3x.sh` (the comparison runs of
`do/jobs_m.txt` and `do/jobs_r.txt`); `rest.sh STEP...` (a step whose gate gave up, tried again).

The merge of feat-de-022 (25.11): `s5.sh STEP...` (`builds ctest lang det st menu f1 pkg release`, log `logs/s5.log`;
`lang` copies the committed `data/lang/de` into `build/i22/lang` for `DW4_LANG_DIR`; `pkg` = `pkg.ps1`, `release` =
`s4.sh release` plus the packages' language files against HEAD); `emu_smoke_de.sh APK` (`emu_smoke.sh` plus the game
folder's `lang/de` and its `game.tsv`'s md5). `menu.sh` and `f1cmp.sh` copy `data/lang/de/game.tsv` beside the exe
since then. The build folders, run folders, the test package and the scenario harness's `.work` were removed
afterwards; logs and scripts stay.

The review fixes (25.11): `s6.sh STEP...` (`builds ctest det char dry release emu`, log `logs/s6.log`; `det` the English
pair, `char` `character_test.py` C3 C2 C1 on mysqld 3772 and ports 61100-61149, `dry` the owner's dry run); `ui
newchars` through `scen.sh LOG ui newchars --no-build` (log `logs/scen_newchars.log`).

The check pass before the signing run (25.11, 17:55): `s7.sh STEP...` (`builds w4 w7 w10 join st pics`, log
`logs/s7.log`; `cgrep.sh RUN_DIR` greps a run.py run folder's client logs for conflicts and 409s; `rc/` the recount
pictures' script, keys and profiles). The final review's fixes (25.11, evening): `s8.sh STEP...` (`builds ctest det it
newchars dry`, log `logs/s8.log`; `it` = `srv.sh it`, `newchars` = `scen.sh LOG ui newchars` with the server built by
run.py).
