# Round det51: the determinism line with round 0.2.1 (progress notes)

Goal of the round: Android (AYN Thor) plays online and LAN together with PCs, 1:1 the same game, on a branch that can
become the next release after 0.2.1. The determinism line `feat-android-cdet` (dw4::sim: the original's MSL routines on
every platform, also in the audio and the test bots; `sim::fma`, NaN canonical in every hash, `fctiwz` conversions,
`-ffp-contract=off` / `-fsigned-char` with their configure check, the math self-test as the online gate, the det pair
4004f056 / 396cb219 on the PC, the emulator and the Thor) reaches players only with its own protocol bump (51) after the
0.2.0 release. Branch `feat-android-det51`, worktree `DW4_PC-wt/det51`; scripts, builds and logs in `build/m51/`
(gitignored). Not merged into main, not pushed.

## Stage 1: the merge (18.11.2026)

Branch `feat-android-det51` from `feat-android-cdet` b6078b8b (19 own commits over feat-android 0dc24e67). Merged
`int-021` at its head of that moment, **2f44debd** ("docs: DEVELOPMENT "Test runs": --env DW4_NO_ERROR_BOX=1 counts
wherever it stands"; round 0.2.1: main a304d6c9 = release 0.2.0 with the Android UX line `feat-android-cux` and the
console F1, the relay and client lanes of 0.2.1 and their fix stage; protocol 50), `--no-ff`, one merge commit. int-021
moves on after this (its fix stage ships 0.2.1); a later stage merges its newer head or main.

Rules of the resolution: the determinism line's self-test gate and `kSimMathAwaitsProtocolBump` stay for now (the
next stage removes them with protocol 51); the UX line's Android texts and the LAN hello's platform tag stay for now;
main's / int-021's behaviour everywhere else (relay-facing client code, engine fixes, install rules, README as the
players' landing page, the 0.2.1 fixes).

| File | Conflict | Resolution |
| --- | --- | --- |
| `src/game/online/cpu_gate.hpp` / `.cpp` | cdet: `online_cpu_refusal` = Android refused ("Online play is not available on Android yet."), else the protocol bump's gate (a `DW4_ONLINE_DEV` loopback server only), else the self-test; `lan_refusal` = the bump's gate (loopback or a `DW4_ONLINE_DEV` build). int-021 (cux): `online_refusal_for(android, crt_path)` (Android refused, the PC wants the CRT's path 3), `lan_refusal_for(android, loopback)`, the LAN tag (`lan_game_for`, `lan_game_problem`), `cloud_refusal`, the texts `kAndroidRefusal` "Online play on Android comes with a later update.", `kAndroidLanRefusal`, `kPcLanAndroidRefusal`, the cloud texts | `online_refusal_for(android, development_server, self_test_failure)`: cdet's rule with int-021's Android text (the CRT's path no longer counts: dw4::sim); `online_cpu_refusal()` passes `server_endpoint().development` and the start-up self-test's result (Android: neither). `lan_refusal_for` as int-021's; `lan_refusal` = `lan_refusal_for` (Android) plus cdet's gate. The LAN tag, the cloud refusal and every text of int-021 as they are; cdet's `kProtocolBumpRefusal`, `kSelfTestRefusal`, `ipv4_loopback` kept. The header's comment says both |
| `tests/online_cpu_gate_tests.cpp` | cdet's `this_machine` (the self-test gate) and `lan_gate`; int-021's `platform_rules` | `this_machine` as cdet's (Android: int-021's text); `online_rules` (the new `online_refusal_for` through its arguments: Android, the bump's gate, the self-test text), `lan_rules` (int-021's platform rule and LAN tag checks, cdet's bump gate on `lan_refusal`), `cloud_rules` (int-021's) |
| `src/game/netplay.cpp` | the two comments above `lan_refusal` | one comment naming both rules |
| `src/engine/online.cpp` | the presentation env list: cdet's `DW4_APP_ROOT`, int-021's `DW4_UI_SCALE` / `DW4_TOUCH_UI` / `DW4_FRAME_STATS` | both |
| `.gitattributes` | cdet's `/tools/android/*.sh` eol=lf, int-021's `/tools/menu/**` eol=lf | both |
| `docs/ANDROID.md` | the status paragraph; "Floating-point environment"'s refusal sentence; the determinism section (cdet) and the UX sections (int-021) at the same place | the status names both lines and this branch; the refusal sentence names main's text and that both refusals go with protocol 51; both sections kept (determinism first). The determinism section's notes on the Android text and the protocol numbers (online 50 since this merge) and "The main merge of 16.11.2026"'s note on this merge updated |

Merged by git without a conflict and checked by reading: `CMakeLists.txt` (cdet's `sim_selftest.cpp` line, the
`sim_flags.cmake` include, the `msl_math` tests; int-021's release layout and install rules), `cmake/android.cmake`
(cdet's flags through `sim_flags.cmake` and `DW4_ANDROID_DET`), `game_main.cpp`, `campaign.cpp`, `online_script.cpp`,
`test_path.cpp`, the engine files both sides changed (`engine.cpp`, `managers_core.cpp`, `mat_ctrl.cpp`,
`online_exits.cpp`, `save_state.cpp`), `app_paths.hpp`, `docs/SEAMLESS.md`.

**The simulation's math in int-021's new code**: every line int-021 added under `src/` and `include/` since the merge
base 0dc24e67 searched for host libm calls (`sin cos tan asin acos atan atan2 exp log log10 pow hypot`, their float
forms, `fma` / `fmaf`) and for float-to-integer casts: the only libm call is `console_nav.cpp`'s fling decay
(`std::exp`, the console menu's scrolling: presentation, never the simulation); the casts are UI and log lines
(`console_menu.cpp`, `console_pages.cpp`, `host_view.cpp`, `screen2_android.cpp`) and the menu script's virtual stick
(`menu_script.cpp`: a value clamped to [-1, 1] times 32767, in range).

### Checks of the merge

Logs in `build/m51/logs/`; scripts in `build/m51/` (copies adapted from int-021's `build/r021/`, "How to run" below).
Code of the merge commit 79f99a51.

- **Builds** (Release, Ninja, -j6, BelowNormal; the FetchContent sources of the main checkout): `dev` (DEV=ON, tests;
  `bld_dev_1.log`, `dw4_game.exe` md5 28dfae56, PE subsystem 3), `rel` (the release game: DEV=OFF, no tests;
  `bld_rel_1.log`, md5 f6cd9be9, PE subsystem 2, 139 compiler warnings as int-021's), `plain` (DEV=OFF with tests;
  `bld_plain_1.log`). No error.
- **ctest** 83/83 in `dev` (`ctest_dev_1.log`) and 83/83 in `plain` (`ctest_plain_1.log`): int-021's 81 plus the
  determinism line's `msl_math` and `msl_math_vectors`. `online_cpu_gate` 38 checks in both (the self-test passed; the
  development build's and the plain build's branches of the bump gate).
- **det.sh** (the main checkout's) twice on a copy of `rel`: all four runs 4004f056 / audio 396cb219 (`det.log`).
- **Save state suite** (`build/m51/st`, a copy of int-021's) on a copy of `rel`: 17/17 English (`st_en.log`), 17/17
  German (`st_de.log`; every case "game.tsv 4515 texts, 0 rejected").
- **The console menu's scripts** (`menu.sh`: `tools/menu/run.sh d` on a copy of `rel` beside the committed `lang/de`):
  d2-d8 0 failed expects at the first run (`menu_d_1.log`); d1 failed 23 expects there (from line 13 on: one row off
  after General > Preset, every later expect shifted; `menu/d/d1_run1.log`) and passed alone with 0 (`menu_d1_2.log`).
  The three runs of a batch share the exe's folder and its `settings.ini` (d2 and d3 change settings while d1 starts
  from a folder without one): a harness race, not the merge (int-021's fix stage saw d3 race the same way under load).
- **The PC's F1 against int-021** (`f1cmp.sh`: CONSOLE_MENU.md's P0 set, the 8 tabs plus Settings at Graphics and at
  Second screen, 100 % 1280x960 with Xbox prompts and 231 % 1920x1080 with the Thor's, `DW4_MENU_STILL`, frame 240,
  both exes as `dw4_game.exe` in the same folder beside the committed `lang/de`): det51's `rel` (f6cd9be9) against a
  copy of int-021's `build/r021/rel` of the fix stage (7039ab62, the code of a3f683b3 = 2f44debd): 20 of 20 pictures
  bytewise identical (`f1cmp.log`).
- **APKs** (`apk.sh`: `android/gradlew-dw4.sh --offline --no-daemon -Pdw4.nativeJobs=6 --max-workers=1` at idle
  priority in DW4_PC's own Gradle user home, no download): `assembleProfile -Pdw4.abis=arm64-v8a` (the Thor; 15 min 48 s,
  `apk_profile_arm64-v8a.log`, 11.9 MB, md5 399dc6e8) and `assembleDebug -Pdw4.abis=x86_64` (the emulator; 5 min 4 s,
  `apk_debug_x86_64.log`, 25.8 MB, md5 e54dea80); each with `libmain.so`, `libSDL3.so` and the committed
  `lang/de` (`language.ini`, `textures.tsv`; no game.tsv). Copies in `build/m51/apk/`. No device used in this stage.
- **Scenarios** (`marathon.sh`, `logs/marathon.log`: run.py under `python -I`, `--parallel 1`, BelowNormal, the load
  gate `gate.ps1` before every batch (7 cores at normal priority); own mysqld on 3770 from this worktree's
  `tools/online_test/.work`, test ports 61000-61099, loopback only; the client `scen/dw4_det51_dev.exe`, a copy of
  `dev`, md5 28dfae56): `m_smoke` (W1 W4c W10 W31 S22b RGJ1) 6 of 6 passed on the first run (`scen_m_smoke.log`,
  `run_20261118_160745`; 703 fingerprint ticks reported by two or more clients, none differ); `m_w4` (W4 W4b W4d-W4i)
  8 of 8 passed on the first run (`scen_m_w4.log`, `run_20261118_164106`; 202 fingerprint ticks compared, none differ); `m_w7`
  (W7 W7b-W7g) 7 of 7 passed on the first run (`scen_m_w7.log`, `run_20261118_170813`; 974 fingerprint ticks compared,
  none differ). So 21 of 21, no repeat needed; the gate opened at 2.9-5.3 cores each time. Every mysqld of the runs
  logged "Shutdown complete"; no process of this stage is left.

**The merge's result**: every check green on the merge's code (79f99a51; the later commits notes only): builds, ctest
83/83 twice, det 4004f056 / 396cb219 four times, st 17/17 in both languages, the menu scripts d1-d8 (d1 on its repeat),
the PC's F1 20 of 20 identical with int-021's, both APKs, 21 of 21 scenarios. No fix commit was needed.

### Left after the merge

- int-021 moved on after the merge: 52ab8240 (notes only, `docs/ROUND_021_NOTES.md`) at the end of this stage; its fix
  stage ships 0.2.1. The next merge takes its newer head (or main once 0.2.1 is there).
- The protocol bump (51) is the next stage: `kSimMathAwaitsProtocolBump` false (or gone) and the protocol numbers
  raised (online 50 -> 51, LAN `kProtocol` 43 with it, the relay's accepted range); Android's refusals of online, LAN with
  another machine and the cloud backup and the LAN hello's own tag go with it (`cpu_gate.hpp`); the README's and
  PLAYER_GUIDE's "a CPU with AVX2 and FMA3" requirement for online play no longer holds (the self-test is the gate).
- Android has no HTTPS transport (`HttpWorker`: WinHTTP on Windows only, `online/http.hpp` `kHttpsTransport`): online
  play, the online forms and the cloud backup on the Thor need one (by the platform's own API through JNI, with the
  server pins), as the UX line's notes say: the FMA3 gate was only the reason the screens named.
- The console F1's Online page does not know main's I1b features (Go along, the arrival prompt, the player card); needed
  once Android may go online (docs/CONSOLE_MENU.md).
- `--env DW4_NO_ERROR_BOX=1` through `dw4args`: int-021's R6 moved the pre-scan in `main()` before everything and it
  reads `--env` wherever it stands, on every platform (Android's arguments are the dw4args); not checked on a device in
  this stage (no device use).
- The menu scripts' batch of three shares one exe folder and its `settings.ini` (d1's first run here): give each run its
  own folder (harness only).

### How to run (det51)

Scripts in `build/m51/` (gitignored), copies adapted from int-021's `build/r021/`: `bld.cmd DIR TESTING [dev|nodev]`
(Release, Ninja, -j6; the main checkout's FetchContent sources) through `builds.sh dev rel plain` (BelowNormal,
`logs/bld_NAME_N.log`); `ctest.cmd DIR`; `checks.sh det st_en st_de` (det.sh twice on `off/dw4_det51_off.exe`, the save
state suite `build/m51/st` on `off/dw4_det51_st.exe`, German with `build/m51/lang`: the committed `data/lang/de` plus the
main checkout's git-ignored `local/lang/de/game.tsv`); `menu.sh [d1 ... d8]` (`tools/menu/run.sh d` on `menu/exe`);
`f1cmp.sh shots NAME EXE` / `f1cmp.sh compare A B` (int-021's exe copied to `ref/`); `apk.sh` (both APKs); `scen.sh LOG
ARGS...` (run.py, mysqld 3770, ports 61000-61099) and `marathon.sh [BATCH...]` (`m_smoke`, `m_w4`, `m_w7`, also
`m_new021`; the gate `gate.ps1` before every batch, one repeat of a batch's failures, two infrastructure retries; `touch
build/m51/marathon_stop` stops before the next batch). `android/local.properties` names the SDK and the main checkout's
`build/Release/_deps` (gitignored).

## Stage 2: the protocol bump and the gate (lane gate, 18.11.2026)

Branch `det51-gate` from `feat-android-det51` 8dde6cb3, worktree `DW4_PC-wt/det51-gate`; scripts, builds and logs in
`build/g51/` (gitignored); own mysqld ports 3775-3777, test ports 61100-61149 (scenarios 61100-61139, LAN checks and
ctest's `netplay` 61140-61149), loopback only. No device and no emulator in this lane. Not merged, not pushed.

What changed (docs/ANDROID.md "Online and LAN play since protocol 51", docs/CONSOLE_MENU.md "The Online page"):

1. **Online protocol 51** on the client (`kOnlineProtocol`), the server (`WorldProtocol.Version` = the relay's floor),
   the production example (`Play:MinimumProtocol` / `CurrentProtocol` 51), DEPLOY.md 9.4 (no migration; server first),
   the server's README, SEAMLESS.md 19.16's old-clients line, the test tools (`run.py` `WORLD_PROTOCOL`,
   `character_test.py`, `relay_spike_test.py`, `dw4online_client.cpp`) and the server's protocol tests (50 is refused
   now: the version gate, the status, the login, the world entry, the relay handshake). A 50 client gets the normal
   "Update required"; a 51 client at a relay of 50 closes with a text naming the protocol (`session.cpp`, before: "The
   relay refused the connection (protocol).").
2. **The gate**: `online_refusal_for(https_transport, android, self_test_failure)` and `lan_refusal_for(android,
   self_test_failure)` (`cpu_gate.hpp`): the HTTPS transport (online only), then the math self-test, on every platform.
   Gone: `kSimMathAwaitsProtocolBump`, `kProtocolBumpRefusal`, `kSelfTestRefusal` (now `self_test_refusal`, naming the
   computer or the device), `kAndroidLanRefusal`, `kPcLanAndroidRefusal`, `kCpuRefusal`, the loopback rule. Kept until
   the transport lane: `kAndroidRefusal` (now the transport's text, keyed on `kHttpsTransport`), the cloud refusal.
3. **LAN protocol 44**, one hello tag `GDJEB2`; `lan_hello_problem`, `lan_rejection_text`, `lan_refused_note` (the
   update texts in both host directions, the host's waiting line).
4. **The console F1's Online page**: the lobby's screens as the PC's F1 Online tab has them, through the same lobby,
   `OnlineUiState` and requests (`F1Actions::online_lobby`, `online_ui`, `room_live`); the player card's pages; the
   hint bar's `ok_hint` / `back_hint`; a UI test run's keys reach the console (`console_key_of`). The PC's F1 is
   unchanged (`online_ui.cpp` only exports its words: `online_play_time`, `online_clears_text`, the name tables).
5. **Tests**: `online_cpu_gate` (48 checks: the rules of both platforms through their arguments, the hello's texts),
   the new ctest `netplay` (25 checks: the hello over loopback, the way an adb tunnel arrives: a host of this build
   against a 0.2.1 PC's and an earlier Android build's bytes, a guest of this build against a 0.2.1 host's
   rejection, two games of this build starting a session), scenario `D51a` (a protocol 50 client at a 51 server: its
   "Update required"; a 51 client plays), UI scenarios `ui/console_screens`, `ui/console_card`, `ui/console_goalong`
   (the console page by the console's keys against the loopback server). Docs: ANDROID.md, CONSOLE_MENU.md,
   PLAYER_GUIDE.md, README.md.

The PC F1 Online items and their console rows: docs/CONSOLE_MENU.md "The Online page" (the table).

### Checks of stage 2

(Filled in as they run; logs in `build/g51/logs/`.)

- **dev build** (DEV=ON, tests) at f3581189 / 119fc704's code: ctest 83 of 84 at the first run (`ctest_dev_1.log`):
  the new `netplay` test's own two waits were too short (the host's rejection and the guest's hello go out at the
  next pass, not at once); fixed in the test, then `netplay` 25 checks passed, `online_cpu_gate` 48.
- **Builds at edcf576c** (Release, Ninja, -j6, BelowNormal): `dev` (DEV=ON, tests; `bld_dev_5.log`, md5 8fb357d7),
  `rel` (DEV=OFF, no tests; `bld_rel_3.log`, md5 a1da1087, 139 compiler warnings as int-021's and det51's), `plain`
  (DEV=OFF with tests; `bld_plain_3.log`). No error.
- **ctest** 84 of 84 in `dev` (`ctest_dev_2.log`) and in `plain` (`ctest_plain_1.log`): det51's 83 plus `netplay`.
- **det.sh** twice on a copy of `rel` (`det.log`): all four runs 4004f056 / audio 396cb219 (the run folders with their
  WAVs in the main checkout's work/dref/checks/det removed afterwards).
- **The PC's F1** (`f1cmp.sh`, CONSOLE_MENU.md's P0 set, 20 pictures): against det51's own pictures of its stage 1
  (taken in det51's folder) 14 identical, 6 different (Saves, Settings and its Screen2 / Graphics sections: the
  pictures show the run folder's path, whose worktree name differs); det51's `rel` (f6cd9be9) shot in this
  worktree's folder against this `rel`: 20 of 20 bytewise identical (`f1cmp_here.log`).
- **The console menu's scripts d1-d8** (`menu.sh`: each script on its own exe folder beside the committed `lang/de`,
  three at a time; det51's shared folder raced): 0 failed expects in all eight at the first run (`menu_d.log`).
- **LAN between two PC games on loopback** (`lan.sh`, hidden 900-frame test runs, ports 61141-61143; the old game:
  det51's `rel` f6cd9be9, LAN protocol 43 = 0.2.1's hello) (`lan.log`): this build with itself: the session started,
  both final fingerprints 8124226a5d836cbf; this host, the old guest: the guest stops with "Rejected: Your game is
  older than the host's: update it to play together (LAN version 43, the host's 44).", the host's line "Waiting for
  players: 1 of 2. A player with an older game could not join: it needs an update (LAN version 43, yours 44)." until
  "Nobody joined in time."; the old host, this guest: the guest stops with "Rejected: The host's game is older than
  yours: the host needs an update to play together.".
- **The server** (`srv.sh`): the solution's Debug build without error; unit tests 718 of 718 (`unit.log`);
  integration tests (own mysqld 3776, SQL SHUTDOWN afterwards): first run 156 of 158 with 2 failures (`it_1.log`:
  the ticket test still read the entry's protocol as 50, fixed in 60ff0c79; one migration lock timeout while the
  menu scripts and F1 pictures ran beside it), second run 4 failures "DW4ONLINE_TEST_PORTS has no free port left"
  (`it_2.log`: 40 ports were too few for the suite), third run with 61100-61149: 155 passed, 3 skipped, 0 failed
  (`it.log`).
- **APKs** (`apk.sh`: `android/gradlew-dw4.sh --offline --no-daemon -Pdw4.nativeJobs=6 --max-workers=1` at idle
  priority in DW4_PC's own Gradle user home, no download) at 60ff0c79: `assembleProfile -Pdw4.abis=arm64-v8a` (the
  Thor; 10 min, 12.1 MB, md5 908913ae) and `assembleDebug -Pdw4.abis=x86_64` (the emulator; 10 min, 26.1 MB, md5
  df3cfa13); each with `libmain.so`, `libSDL3.so` and the committed `lang/de` (no game.tsv); `libmain.so` holds the new
  LAN texts and no "GDJEB2/android", and no path of the build machine's profile. Copies in `build/g51/apk/`. No device.
- **Scenarios** (`marathon.sh`, `logs/marathon.log`: run.py under `python -I`, `--parallel 1`, BelowNormal, the load
  gate before every batch; own mysqld on 3775 from this worktree's `tools/online_test/.work`, test ports
  61100-61139, loopback only; the client `scen/dw4_g51_dev.exe`, a copy of `dev`, md5 8fb357d7): `m_smoke` (W1 W4c
  W10 W31 S22b RGJ1) 5 of 6 at the first run (`scen_m_smoke.log`, `run_20261118_190912`; 565 fingerprint ticks
  compared, none differ): W1 failed under load, not by the protocol: both clients reached the lobby only after their
  scripts' start times (`epoch>=@80` / `@100` were past when they got there, the machine was slow), so b arrived
  while a's instance was still in its entry scene ("The scene did not end in time; you play this stage on your own.")
  and hosted its own; its repeat waited at the load gate from 19:54 (the machine was busy: about 7 cores at
  normal priority) and was moved behind the UI batch.
- **Stopped on 18.11 at about 20:55** (the user's machine lagged under the test load while they played): the
  marathon's UI batch never ran a scenario: `ui/console_goalong/scenario.json` was not valid JSON (`\.` in a pattern),
  so run.py stopped while loading the UI scenarios (fixed in 2504d0fe). The x86_64 APK of c1b4c18f was cut off (its
  copy in `build/g51/apk/` is still 60ff0c79's); the arm64 one of c1b4c18f was built (md5 7afbf3d8; 22 MB because the
  incremental packager keeps the old file's space, the same libraries inside).

### Resume (19.11.2026, after the reboot)

Nothing of the earlier run was left running (no mysqld on 3775-3777, no client, no Gradle). New limits: one heavy job
at a time, idle priority, native builds -j4, Gradle `-Pdw4.nativeJobs=4`, at most 3 game processes, a load gate that
takes one cheap sample a minute and gives up after 20 minutes (`build/g51/gate1.ps1`: `Win32_Processor.LoadPercentage`
below 40 % twice in a row and 6 GB free; `marathon1.sh` ends the marathon when it gives up). run.py starts its
processes at idle priority with `DW4_TEST_IDLE=1` (dffb02bc).

- **Builds** at c1b4c18f's code (`bld_*_7.log`, -j4, idle): all three up to date (dev 0ba8479e = the scenarios' client,
  rel 6317b3a7, plain ea3d7144).
- **det.sh** twice on `rel` 6317b3a7 (`det.log`; edcf576c's run kept as `det_edcf576c.log`): all four runs 4004f056 /
  audio 396cb219.
- **ctest** at c1b4c18f's code, idle: 84 of 84 in `dev` (`ctest_dev_3.log`) and in `plain` (`ctest_plain_3.log`).
- **Scenarios not run** (`marathon1.sh m_d51 m_ui m_w22 m_w1`, `logs/marathon.log`): the load gate gave up twice
  after 20 minutes (12:00-12:20 and 12:21-12:41: load 60-100 %, at the end 3.7 GB free; the machine was busy), so no
  scenario started and the marathon ended (`scen_m_d51_gate.log`). Not run in this lane:
  D51a (a 0.2.1 client's "Update required" at a 51 server; the server side of it is in the integration tests: 50 is
  refused by the version gate, the status, the login, the world entry and the relay handshake), the UI scenarios
  `ui console_screens console_card console_goalong` (the console Online page against the loopback server, never run:
  the JSON error first, then the gate) and the PC's `ui card goalong`, W22 and W1's repeat.
- **The x86_64 APK** of c1b4c18f not built again (Gradle beside the user's games: the lag of 18.11 ~21:00 came while
  the APKs built); the arm64 APK of c1b4c18f compiled the same native sources for Android.

### Left after stage 2

- Run, with the machine free: `build/g51/marathon1.sh m_d51 m_ui m_w22 m_w1` (D51a; the console Online page's three
  UI scenarios, the first runs of them, so their scripts may still need work; the PC's ui/card and ui/goalong; W22;
  W1's repeat), then the x86_64 debug APK (`apk.sh`, it builds both).
- Android online play still waits for the HTTPS transport (`kHttpsTransport`, `kAndroidRefusal`, the cloud refusal):
  the transport lane; the integrate stage merges both.
- Not merged, not pushed; no device and no emulator in this lane.

## Lane det51-transport: the Android online transport (18.11.2026)

Branch `det51-transport` from `feat-android-det51` 8dde6cb3, worktree `DW4_PC-wt/det51-transport`; scripts, builds and
logs in `build/t51/` (gitignored); own resources: mysqld 3778-3779, loopback ports 61150-61199, the emulator AVD
`dw4cux33` only (headless), no Thor. The lane `det51-gate` (protocol 51, the gate, the LAN tag, the console F1's Online
parity) runs beside it; both touch `online/cpu_gate.hpp`: this lane's rule is "refused only without an HTTPS
transport" (`online_refusal_for(https_transport, development_server, self_test_failure)`, `cloud_refusal_for
(https_transport)`), the bump's gate (`kSimMathAwaitsProtocolBump`) and the LAN rules are left as they were for
`det51-gate` to change.

### The map (what the PC client uses)

- REST: `HttpWorker` (`online/http.cpp`), one worker thread per user (the lobby, the cloud panel, the achievement queue,
  the world run), WinHTTP: TLS 1.2/1.3, automatic proxy, timeouts 5/5/15/15 s, an answer cut at 8 MB, the pinned path
  (unknown CA and CN ignored, the SPKI pin compared in the `SENDING_REQUEST` callback before any request byte).
- The relay: plain TCP to the API's host on the port of `GET /status` (`online/transport.cpp`, POSIX already for
  Android), a one-time HMAC ticket from the REST side; no TLS on the relay.
- Pins: a CMake step into `dw4_online` (`DW4_ONLINE_PINS` / `local/online_pins.txt`), the development override
  `DW4_ONLINE_SERVER` / `DW4_ONLINE_PIN` in `DW4_ONLINE_DEV` builds (loopback only).
- The token: DPAPI (`online/token_store.cpp`), `saves/online/<account>.token` (Android: `private_root()`).

### The change

- `online/http.hpp`: `HttpsExchange`, `set_https_backend`, `https_transport()`, `request_url`, the limits as constants
  both transports use; `HttpWorker::perform` keeps the shared rules (no pins: fail closed before the backend; a pin
  mismatch is no answer; an empty error gets one; the body limit) and calls the backend, else the platform's own
  (`perform_platform`: WinHTTP, unchanged apart from the constants).
- `online/token_store.hpp`: `TokenProtector` (format, protect, unprotect), `platform_token_protector()` (DPAPI, format
  1), `set_token_protector`, `tokens_remembered()`; the file header written little endian explicitly (the same bytes
  as before on both platforms); a file of another format is not read.
- Android: `OnlineHttps.java` (HttpsURLConnection, a pin TrustManager, TLS 1.2/1.3 only, the timeouts, the system
  proxy, cancel on `onStop`), `OnlineTokens.java` (Android Keystore AES-256-GCM, server and account as associated
  data, format 2), `platform_android.cpp` (`android_register_online_transport`: the classes through the app's class
  loader, global references, the backend and the protector; called first in `main()`), `DW4Activity` (`onStop` /
  `onStart`), `-Pdw4.onlineDev=true` in `android/app/build.gradle`.
- Gates and texts: `online_refusal_for(https_transport, ...)`, `cloud_refusal_for(https_transport)`,
  `kNoTransportRefusal`; `kAndroidRefusal` and `kAndroidCloudRefusal` gone; `online_refusal_first()` = no transport;
  *Remember me* only where `tokens_remembered()` (the online screens, both cloud panels), "on this device" on
  Android; "This PC cannot play online" / "This device ..." (`kThisMachineStart`); the console F1's Online page: the
  gate's refusal and "Log in, register and play from the title menu's Online.".
- Tests: `tests/online_transport_tests.cpp` (new ctest `online_transport`), `tests/online_cpu_gate_tests.cpp` for the
  new rules.

### Checks (as they ran)

- PC builds `dev` / `rel` / `plain` in `build/t51` (Release, Ninja, -j6, BelowNormal): no error, `rel` 139 warnings as
  before; ctest 84/84 in `dev` and `plain` (the new `online_transport`: 41 checks).
- The emulator (`dw4cux33`, `-read-only`, the x86_64 debug APK with `-Pdw4.onlineDev=true`, md5 5b21b291, the stack of
  `build/t51/t51_server.py` on mysqld 3778 and HTTPS 61150 / relay 61151 through `adb reverse`): the account forms
  (register with the recovery code, log out, a wrong password, log in with Remember me), Play to the world's home
  through the relay and back, the remembered login in a new process (the Keystore token, format 2), the cloud backup's
  upload (revision 1, the server's SHA-256 the GCI's) and download into an empty card folder (byte-identical), a wrong
  pin (refused in the handshake, nothing sent, the key the TrustManager computed = run.py's openssl pin), a silent
  server (the 15 s timeout), HOME during a hanging request (cancelled at once), `--env DW4_NO_ERROR_BOX=1` through
  dw4args (no box). Details in docs/ANDROID.md "The online transport", "Checks (18.11.2026)".

### The stop and the resume (18. / 19.11.2026)

- 18.11 at about 20:55 the main session stopped this lane (the user's PC lagged under that evening's test load).
  `pipe2` (the gate, ctest of the second builds, det.sh, the final x86_64 APK) was still waiting in its gate then:
  none of its steps had run. The emulator had been stopped at 20:13. The PC restarted on 19.11 at 10:08.
- The resume (19.11): no process of the lane was left (no emulator, mysqld, server, Gradle; with the emulator gone no
  `adb reverse` tunnel either); the AVD's stale `multiinstance.lock` (18.11 19:15, no emulator running) removed.
  Nothing redone: the commits up to 088346e9 and the emulator checks above stand.
- The resume's checks (`build/t51/pipe3.sh`, logs `pipe3.log`; idle priority, one heavy step at a time; the load gate
  `gate3.ps1` of the hard limits: one sample a minute (the CPU the processes at normal priority used over that minute,
  the free memory), open below 7 cores with enough free memory, giving up after 20 minutes; native builds -j4, Gradle
  `-Pdw4.nativeJobs=3` with `-Dorg.gradle.jvmargs=-Xmx1024m`):
  - the second builds (code 5713e751; the commits after it are docs only) are current: a no-op Ninja build in `dev`,
    `plain` and `rel` compiled nothing (`bld_*_3.log`);
  - ctest 84 of 84 in `dev` and `plain` (`ctest_dev_3.log`, `ctest_plain_3.log`; `online_transport`,
    `online_cpu_gate`, `online_api` passed);
  - det.sh twice on a copy of `rel` (md5 c0227c72): all four runs 4004f056 / audio 396cb219 (`det.log`);
  - the APKs (`apk_prof.log`, `apk_devx86.log`; offline, DW4_PC's own Gradle home, no download): profile arm64-v8a
    with `-Pdw4.onlineDev=false` (the player's build type; the first Android build of the transport with the
    development override off; 4 min 25 s, 12.0 MB, md5 a32835c5) and debug x86_64 with `-Pdw4.onlineDev=true` (the
    emulator's; 3 min 16 s, md5 728efaa6; 47.9 MB on disk, its 11 entries 25.8 MB as the earlier one's); each with
    `libmain.so`, `libSDL3.so` and the committed `lang/de` (no game.tsv); no compiler warning in a file of this lane.
    Copies in `build/t51/apk/`.
- Not re-run: the emulator checks on the final code. They ran on the APK 5b21b291 (code 0c192a01); 5713e751 changes
  only the cloud test run's report line (`DW4_MENU_CLOUD` runs: the action's answer kept when the refresh after it
  clears the panel's line; on 18.11 the line came out empty and the server's revision proved the upload). Skipped
  under the hard limits (the emulator alone takes 2 GB of memory) for a test harness line.

### Left after this lane

- The protocol bump (51) and the LAN rules are the lane `det51-gate`'s: on this branch `kSimMathAwaitsProtocolBump`
  is still true, so its builds (PC and Android) play online only against a development build's loopback test server;
  `kAndroidLanRefusal` / `kPcLanAndroidRefusal` ("... comes with a later update.") and PLAYER_GUIDE's LAN line stay
  until then. Both lanes change `online/cpu_gate.hpp` / `.cpp` and `tests/online_cpu_gate_tests.cpp`: when they meet,
  this lane's `https_transport` argument replaces the platform argument of `online_refusal_for` and
  `cloud_refusal_for` (Android has a transport now); the LAN functions keep theirs.
- The console F1's Online page: only the gate's refusal and the pointer to the title menu's Online; main's I1b
  features (Go along, the arrival prompt, the player card) there are `det51-gate`'s.
- The Thor: not used in this lane. A Thor check against a loopback test server (through `adb reverse`) needs an
  arm64 APK built with `-Pdw4.onlineDev=true` (`apk.sh prof` builds the player's build type with the override off).
- Pins for a player APK: as on the PC, the APK takes the pins from `local/online_pins.txt` of the checkout that builds
  it (or `-DDW4_ONLINE_PINS`); a worktree without that file builds an APK that refuses every server (fail closed, as
  this lane's APKs). Neither Gradle nor `build.ps1` has a switch for `DW4_ONLINE_REQUIRE_PINS` yet.

## Stage 3: the integration and the device checks (19.11.2026)

Branch `feat-android-det51` (worktree `DW4_PC-wt/det51`); scripts, builds and logs in `build/i51/` (gitignored; the PC
builds stay in `build/m51/`); own mysqld 3770 (scenarios) and 3771 (the server's integration tests), loopback ports
61000-61099 (scenarios 61000-61039, LAN 61040-61049). Not merged into main, not pushed.

### The merges

1. **main c67f77d6** (release 0.2.1 as shipped on 18.11: int-021 after 2f44debd is the server's version 0.2.1, run.py's
   180 s mysqld window and notes; the fix stage's code was in 2f44debd already): `--no-ff`, no conflict (3c5c9394).
2. **det51-gate 4ddd201d** (protocol 51, the self-test gate on every platform, LAN 44 with one hello tag, the console
   F1's Online page with the PC's screens, D51a and the console UI scenarios, run.py's `DW4_TEST_IDLE`): no conflict
   (8f06bf0a).
3. **det51-transport 18cc9d4d** (the HTTPS transport for Android: `javax.net.ssl` through JNI with the pins, the
   Keystore login, the online forms and the cloud backup open on Android): seven conflicts (347d55d7):

| File | Resolution |
| --- | --- |
| `online/cpu_gate.hpp` / `.cpp` | `online_refusal_for(https_transport, android, self_test_failure)`: the gate's signature (`android` names the machine "device" in the self-test's text) with the transport's rule: no transport, `kNoTransportRefusal` ("Online play is not available in this build (it has no HTTPS transport).") on every platform; `online_cpu_refusal()` asks `https_transport()` (the run-time answer: WinHTTP, the registered Java backend) instead of `kHttpsTransport`. Gone: `kAndroidRefusal`, `kAndroidCloudRefusal`, `kSimMathAwaitsProtocolBump`, `kProtocolBumpRefusal`, `kSelfTestRefusal`, `kCpuRefusal`, the LAN texts of the UX line. `cloud_refusal_for(https_transport)` as both lanes had it |
| `tests/online_cpu_gate_tests.cpp` | `this_machine`: the build's rule with `https_transport()`; `online_rules`: no transport refused on both platforms, then the self-test's texts (PC, device); no "later update" in the online texts |
| `src/game/console_pages.cpp` | the gate's Online page (the PC's screens; `F1Actions::has_lobby` is gone); both includes. Its *Remember me* follows `online::tokens_remembered()` (the gate's page had "Android keeps no login") and shows the platform's note (`remember_note()`, now shared with `online_ui.cpp`: the Keystore's text on Android, DPAPI's on the PC) |
| `docs/ANDROID.md` | the status paragraph names both lanes and the integration; the gate's section without "until the transport comes"; the transport's section with the integrated gate |
| `docs/CONSOLE_MENU.md` | the gate's Online row and table; the refusal is `kNoTransportRefusal` of a build without a transport, *Remember me* by `tokens_remembered()` |
| `docs/ROUND_DET51_NOTES.md` | both lanes' sections one after the other |

Also PLAYER_GUIDE's "The Android version plays online once it has its own connection ..." now says it plays online,
LAN and the cloud backup with the PC's rules.

### The Android client mode of the scenario harness

`tools/online_test/run.py --android-client b --adb ADB --adb-serial SERIAL` plays client `b` of a game scenario on the
device (`adb_client.py`): the PC client's arguments mapped onto the app's test run (the `dw4args` extra of a
debuggable `DW4_ONLINE_DEV` APK with `files/dw4args.allow`; `--mute` always; every test switch as `--env`), its script,
campaign card and card folder in `files/dw4test/<run>` of the app's internal storage (`run-as`; the user's
`settings.ini`, saves and disc are never written: a `--smoke-test` run reads no settings and writes no profile), the
scenario's loopback server through `adb reverse` (the API's and the relay's port), the app's logcat lines (tag DW4) as
the client's log, its online log and card folder copied back, the tunnels and the folder removed afterwards. Its
password has no spaces (the extra is split at white space). New scenarios for a mixed pair: `A51g` (go along: W31's
first part with two clients) and `A51L` (W4's co-arrival, then 40,000 sealed ticks together: the long run).

### Checks of stage 3 (as they ran)

Load limits of 19.11: one heavy step at a time, idle priority, native builds -j4, Gradle `-Pdw4.nativeJobs=4`, at most
3 game processes. The load gate is `build/i51/gate2.ps1`: one sample a minute of the machine's processor time
(`Win32_PerfFormattedData_PerfOS_Processor`, `_Total`) and the free RAM, open after two samples below 40 % with 6 GB
free, giving up after 20 minutes. (`Win32_Processor.LoadPercentage`, the sample of the lanes' `gate1.ps1`, read 71-76 %
on this machine while its processor time was 7-17 % and no game ran: the gate lane's two give-ups of 19.11 may have
come from that reading as much as from the user's games.)

- **Builds** (`build/m51/dev` and `rel` incremental, -j4, idle; `logs/bld_*_1.log`): no error; `dev` md5 b348d4ea
  (the scenarios' client), `rel` 103b65ab.
- **ctest** in `dev`: 85 of 85 (`logs/ctest_dev_1.log`; int-021's 81, `msl_math`, `msl_math_vectors`, `netplay` 25
  checks, `online_transport` 41; `online_cpu_gate` 49 checks).
- **det.sh** twice on a copy of `rel`: all four runs 4004f056 / audio 396cb219 (`logs/det.log`).
- **The Thor** (lock `DW4_PC-wt/thor.lock`; awake, no keyguard, "stay on while plugged in" already set by its owner;
  the clock 1.7 s ahead of the PC's): md5 of every file of the app's external files and internal folder before the
  first action (`build/i51/thor/md5_*_before.txt`: the disc copy, `settings.ini`, the saves, the language pack); the
  arm64 profile APK with `-Pdw4.onlineDev=true` (`apk.sh profdev`, md5 36e0a557, later 3ea52cdc) by `install -r` while
  the app was not running (the same versionCode 460000 and debug key as the installed one); the files unchanged after
  the install.
- **W4 with the Thor as b** (`scen_thor.sh`: run.py `--android-client b`): the co-arrival in stag0101 and 4,020 shared
  ticks, all 68 net fingerprints equal, but the relay logged 6 `statehash_mismatch` and a `checkpoint_suspect`
  (every STATEHASH of the shared visit from tick 724 on). The tick states of both (`DW4_TRACE_TICKSTATE_DUMP`, the
  device's copied back; `tools/online/tickstate_diff.py`): only the Lua section differed, at byte 3677, the collector's
  heap estimate and threshold (196,280 / 196,000 bytes): a loaded chunk's count used `sizeof(Proto)`, 160 bytes with
  MSVC x64 and 152 with libc++ (std::string 32 vs 24 bytes), 37 prototypes x 8 bytes. Fixed in 2bfa3f27 (fixed sizes,
  the MSVC values, a static_assert on that build; `lua4_tests` 511 checks with the new one). Again with the fixed APK
  (3ea52cdc): **W4 passed**, 68 fingerprint ticks, none differ, no `statehash_mismatch`, 4,020 shared ticks.
- **A51g** (go along, the Thor as b): **passed** (237 s): the offer, b's notice, its request, stamp and barrier, b
  joined a at dng204b1's entrance; 104 fingerprint ticks compared, none differ, 6,120 shared ticks.
- **W1** (the arrival prompt, the Thor as b): first run: every expected line of the game (the gate form preselecting
  a's row, b's join at the entrance, b on a's story and home on its own), 101 fingerprint ticks, none differ, 6,000
  shared ticks; failed only on the harness's "b: no online card file" (the device's online folder was not copied back:
  f8744f2d). Its repeat: again 101 fingerprint ticks, none differ, 6,000 shared ticks, but b's gate plan timed out
  (`prompt plan-timeout`, `plan_wait` 1.0 s) and b arrived through the loading form instead of the gate form. The
  relay logged b's PLAN at 104,099.8 ms and its withdrawal (CHOICE back) at 111,735 ms: the Thor's game thread did not
  run for about 7.6 s right after its PLAN (the timeout is decided on the wall clock before the waiting OPTIONS is
  read). Not explained in this stage; a likely suspect is the test runs' heavy output (`DW4_ONLINE_TRACE=1`) through
  logcat, where a busy logd blocks the stdout pipe (A51L's b also had one 2.1 s step). Left open.
- **A51L** (the long run, the Thor as b): 40,020 sealed ticks (11 minutes) together, 668 fingerprint ticks compared,
  none differ, no `statehash_mismatch`; failed only because a's script waited for 40,600 sealed ticks while b left at
  40,000 (fixed in 9c79c64f, not run again).
- **LAN PC <-> Thor** (`build/i51/lan_thor.sh`, 900 frames, the Thor's run through `dw4args`, `adb reverse` /
  `adb forward` to loopback port 61040-61042): the PC hosts, the Thor joins: both "final fingerprint
  8124226a5d836cbf"; the Thor hosts, the PC joins: both 8124226a5d836cbf (the value of the gate lane's PC <-> PC
  run); both machines' data hash 1c693d45198dd6c1 (the PC's Dolphin extraction, the Thor's ISO). The Thor hosts, the
  0.2.1 release game (int-021's `rel`, LAN 43) joins: the PC "Rejected: Your game is older than the host's: update it
  to play together (LAN version 43, the host's 44)." (exit 1), the Thor's waiting line "A player with an older game
  could not join: it needs an update (LAN version 43, yours 44)."
- **The forms and the cloud backup on the Thor** (`build/i51/thor_forms.sh`: `i51_server.py`, this worktree's server
  with run.py's throw-away certificate and its own mysqld on 3770, HTTPS and relay through `adb reverse`; the transport
  lane's `ui_forms` script): the gate open over the pinned HTTPS; *Register* with *Remember me* (the recovery code
  screen), *Log out*, a wrong password answered "User name or password is wrong.", *Log in* with *Remember me*, *Play*:
  the relay's WELCOME (member 1), the home instance, *Leave*: "You went offline.". F1 > Saves > Cloud backup
  (`DW4_MENU_CLOUD`) with k5's checkpoint in slot A: "Uploaded: cloud backup revision 1."; the download into an empty
  card folder: "Cloud backup revision 1 is now your local save (slot A)."; the file pulled from the device is the
  uploaded one (SHA-256 03c6ede2..., 90,176 bytes).
- **The console F1 on the Thor**: a test run with `DW4_OPEN_MENU=1 DW4_MENU_PAGE=online` opened F1 at Online
  ("menu: page online (opened)"; a test run without `--online-ui` has no online screens, the page says so), the Back
  key closed it ("menu: closed (the Back key)") and opened it again ("menu: open (the Back key)"). With the online
  screens (`--online-ui`, `ui/console_screens` without its pictures, `build/i51/thor_console.sh`): welcome, the login
  form with its *Remember me* row (the script's three Downs to *Log in*: the row is there under Android's rules too
  since the transport; the script was updated), home, Settings and B, Account and B, *Play* (the world at
  home), the playing screen, *Go offline* with its question: "You went offline.", every step as the script expects.
- **The release game at the head** (`rel` again, BLD_N=2): md5 799e95ff; det.sh twice: all four runs 4004f056 / audio
  396cb219.
- **ctest at the head** (`dev` again, BLD_N=3, md5 92607023): 85 of 85 (`logs/ctest_dev_3.log`; `lua4` with the
  collector count's check).
- **dw4_det for arm64-v8a** (`build/i51/detelf.sh`: the direct NDK build of docs/ANDROID.md "The det runs on
  Android", 4 jobs, idle): did not compile at first: the UX line's context loss test (`DW4_TEST_CONTEXT_LOSS`,
  2b8fd054) is in an `SDL_PLATFORM_ANDROID` block of `game_main.cpp` while its EGL headers were only included for the
  app (58fb35f5 includes them for every Android build). Then: stripped md5 708c6684. **det_android.sh on the Thor**
  twice: all four runs 4004f056 / audio 396cb219, the PC's pair (`/data/local/tmp/dw4c` removed afterwards).
- **The emulator** (`build/i51/emu/emu_smoke.sh`, dw4cux33 headless `-read-only`, port 5594; the x86_64 debug APK with
  the development override, `apk.sh devx86`, md5 94dfe96c): booted in 28 s, `install -r`, the app started with
  `dw4args --mute`: "math self-test: passed", the intro's stages, the Back key opened the console F1 ("menu: open (the
  Back key)") and closed it ("menu: closed (the Back key)"), logcat without a fatal line; the emulator stopped by
  `emu kill`.
- **The player's APK at the end** (`apk.sh prof`: arm64-v8a profile, the development override off, built at 071c73b7
  = the code of 58fb35f5; md5 3c42fe9c, 12,112,283 bytes; `libmain.so`, `libSDL3.so`, the committed `lang/de`, no
  game.tsv) installed on the Thor by `install -r` for the owner's hand check. It has no server pins (this worktree has
  no `local/online_pins.txt`), so it refuses every server until a pinned build; LAN and offline play as usual.
- **The Thor's files afterwards**: `files/dw4test` and `files/dw4args.allow` removed, no tunnel left
  (`adb reverse --list` / `adb forward --list` empty), `/data/local/tmp/dw4c` removed; the md5 of every file of the
  external files (the disc copy, `settings.ini`, `profile.dat` / `.bak`, `savedata.dat`, the language pack) and of
  the internal folder are the ones before the first action. The app made its key for remembered logins in the
  Android Keystore during the forms run (no file; the owner's first *Remember me* uses the same key).
- Gradle stopped (`--stop`: no daemon), the emulator stopped, no mysqld, server, client or gate of this stage left;
  the tick state dumps and the det WAVs deleted.

### The result of stage 3

The goal holds on the integration branch: the Thor and a PC play online in one instance (W4, A51g's go along, W1's
arrival prompt, 11 minutes of A51L) with every net fingerprint equal and, after the Lua count's fix, every STATEHASH
equal; LAN in both host directions with the same final fingerprint; an older PC game is told to update; the forms,
*Play*, the cloud backup and the console F1's Online page work on the Thor against the loopback server; the det pair
4004f056 / 396cb219 on the PC and the Thor. Fixes of this stage: 2bfa3f27 (the Lua count), 58fb35f5 (dw4_det's EGL
headers), the harness's Android client and its corrections, A51g / A51L, `ui/console_screens`' Remember me row.

### Left after stage 3

- W1's repeat on the Thor: the game thread stood still for about 7.6 s right after the gate's PLAN (the 1.0 s plan
  wait ran out, the loading form came instead of the gate form; the session agreed). Find the stall (first suspect:
  the test runs' `DW4_ONLINE_TRACE=1` output through logcat blocking stdout; A51L's b had a 2.1 s step too), then W1
  on the Thor again.
- A51L once more with a's corrected script (9c79c64f; the run of this stage failed only on that).
- Not run in this stage (the hard limits' short stages): st en/de, the console menu's d1-d8 and the PC F1 compare
  against int-021, the PC-only scenario batches (smoke, W4, W7, W10, the join set), D51a, the PC's console UI
  scenarios (console_screens, console_card, console_goalong: console_screens ran on the Thor), ui card / goalong,
  W22, the server's unit and integration tests (the gate lane's run of 18.11 stands: this stage changed no server
  code), the arm64 debug APK.
- The release stage: the server's version (still 0.2.1 with protocol 51) and the player APK's pins
  (`local/online_pins.txt` of the building checkout; no Gradle switch for `DW4_ONLINE_REQUIRE_PINS`).
- `gate1.ps1` of the lanes samples `Win32_Processor.LoadPercentage`, which reads far above the real processor time
  on this machine: use `build/i51/gate2.ps1`'s sample.

### How to run (stage 3)

Scripts in `build/i51/` (gitignored): `p1.sh` (gate, builds dev + rel in `build/m51`, ctest, det), `p3.sh` (gate,
dev, named tests, APKs), `p4.sh STEP...` (rel, prof, profdev, devx86, debug64, detelf, detthor, emu), `apk.sh`,
`detelf.sh`, `gate2.ps1`; the Thor: `tg.sh NAME SCENARIO... [--no-build]` (gate, then `scen_thor.sh`: run.py with
`--android-client b`, mysqld 3770, ports 61000-61039), `lan_thor.sh LABEL pchost|thorhost PC_EXE PORT [FRAMES]`
(61040-61049), `thor_forms.sh` and `thor_console.sh` (`i51_server.py`: the loopback stack, ports 61060-61099),
`thor_run.sh` (one test run of the app), `thor_md5.sh TAG`; the emulator: `emu/emu_smoke.sh APK`. Take
`DW4_PC-wt/thor.lock` first, md5 the app's files, install only with `install -r` while the app is not running.

## Stage 4: the review's findings (19.11.2026)

The review of stage 3 (f0f07ee8) named 14 findings; each was checked against the code first. Scripts and logs in
`build/i51/` (`p5.sh` and on), the same resources and limits as stage 3.

### Fixed

| Finding | Fix |
| --- | --- |
| `adb_client.py` left `files/dw4args.allow` on the device (twice in the review), and an early stop (an argument the extra cannot carry, `--screenshot`, an adb error) left the folder and the tunnels | b2e2f3f4: the file is made right before `am start` and removed first in the `finally`; the folder, the tunnels made and the logcat reader in the same `try`; the app force-stopped only when the run started it |
| `OnlineHttps`: a request registered before its connection existed was not cancelled by `onStop` (AOSP's `disconnect()` does nothing then) | de481f94: `connect()` explicitly, the background flag read again right after it |
| `OnlineHttps`: no limit for the name lookup and for sending (HttpURLConnection's write timeout is none) | de481f94: a watchdog closes the connection after 2 x 5 s for lookup and connect and 15 s for the body (WinHTTP's limits); "the server did not answer in time" |
| `java_https` wiped the fields but not the body (a login's password) | 9d5d8f9d: the body's array wiped too; the comment says what cannot be wiped (the Java Strings) |
| CharacterSync: a lost answer (status 0, e.g. `onStop`'s cancel) with a newer save waiting sent the newer save on the old revision: 409, "saved on another PC", uploads stopped | 6752dea8: the lost save goes again first (`resend_`; the server's replay rule answers it), the newer one after it; `online_character_tests` `lost_answer_with_a_newer_save_waiting` |
| The Lua host's `V<x,y,z>` strings from the host's printf, read back by sscanf (a NaN: "-nan(ind)" vs "nan", another heap count) | 0c982675: `dw4::sim::vector_text` / `parse_vector_text` (to_chars / from_chars); `msl_math_tests` `vector_rules` (the NaN text; the parser against UCRT's sscanf over 30,000 texts) |
| "this PC" / "another PC" in the online character's, the cloud's and the relay's texts on Android; the device name "DW4_PC"; the refusal banner's doubled start | 0fd4e2a5: `online/machine_words.hpp` ("this device" on Android, "another PC or device", the device name "DW4_PC Android"); the banners show the refusal alone |
| The recovery code's Copy without the sensitive flag | dcfa7057: `copy_secret`: Android `ClipDescription.EXTRA_IS_SENSITIVE` (DW4Activity.copySecretText), Windows the clipboard history / cloud exclusion formats |
| PLAYER_GUIDE promised LAN "whichever hosts" while a player cannot start LAN on Android | 8f6c629f: PLAYER_GUIDE and ANDROID.md say LAN starts on Android only through a developer's adb run for now (a Host / Join page is left) |

### Not changed (left, with the reason)

- **A Host / Join page for Android** (the review's first finding, should_fix): a feature (an address field, the
  runtime start of the test runs' `DW4_MENU_HOST` / `DW4_MENU_JOIN` path, its UI test), not a fix of this stage; the
  docs no longer promise it.
- **The lifecycle during a world session** (HOME, screen off, the app switcher, a context loss while in an instance;
  should_fix, not verified): needs a test run that sends the app to the background mid-session (the emulator: the
  Thor's rules allow no HOME key on the owner's device); the relay's LagLeave (10 s) and idle timeout (60 s) decide
  what a long pause means. Not run in this stage.

### Checks of stage 4 (as they ran)

- **The load gate** (`gate2.ps1`) waited 16 minutes at first (the machine was busy: 2 GB free), then opened.
- **Builds** at 5dfc4a49 (`build/m51/dev` and `rel` incremental, -j4, idle; `logs/bld_*_5.log`): no error; `dev` md5
  1278c936, `rel` 37badd04.
- **ctest** in `dev`: 85 of 85 (`logs/ctest_dev_5.log`; `online_character` 325 checks with the lost answer's,
  `msl_math` 151 with `vector_rules`: the parser equals UCRT's sscanf over the 30,000 texts).
- **det.sh** twice on a copy of `rel`: all four runs 4004f056 / audio 396cb219 (the vector texts' change keeps the
  pair).
- **The console F1's Online page on the PC** (`p6.sh ui`: run.py `ui console_screens console_card console_goalong`,
  the `dev` client 1278c936 with `DW4_MENU_STYLE=console` and Android's menu rules, mysqld 3770, ports 61000-61039;
  `logs/scen_s4_ui.log`): **3 of 3 passed**, the first runs of all three: console_card (b's card page: Report, its
  reasons, Griefing, Remove with its question; 95 s), console_goalong (b and c go along by the offer's row into
  dng204b1; 536 s), console_screens (12 s).
- **The console menu's scripts d1-d8** (`menu.sh` on `rel` 37badd04): 0 failed expects in all eight.
- **The PC's F1 pictures** (`f1cmp.sh`, 20 pictures, all shot in this worktree's folder): the head's `rel` against
  stage 3's (799e95ff, after the transport's merge) 20 of 20 identical, against the gate lane's (6317b3a7, before it)
  20 of 20 identical.
- **The Thor** (lock `DW4_PC-wt/thor.lock`; awake, no keyguard; the md5 of the app's files before the first action,
  `thor/md5_*_s4_before.txt`, the same as stage 3's after): the arm64 profile APK with the development override at
  5752830f's code (`apk.sh profdev`, md5 b9600871, 3 min) by `install -r` while the app was not running; the files
  unchanged after the install.
  - **The forms and the cloud backup** (`thor_forms.sh` without its F1 part; the new HTTPS path: the explicit
    `connect()`, the watchdog, the device name "DW4_PC Android"): register with Remember me, log out, the wrong
    password, log in, Play (the world at home), leave: every step as expected; the cloud upload "Uploaded: cloud backup
    revision 1.", the download "Cloud backup revision 1 is now your local save (slot A)."; the file pulled from the
    device is the uploaded one (SHA-256 03c6ede2..., 90,176 bytes).
  - **The recovery code's Copy** (`thor_copy.sh`, `thor_ui_copy.txt`: a new account, the console F1's registered
    page, A on Copy, Down, A on I saved it): "online: the recovery code is in the clipboard (kept out of the clipboard
    history)" (DW4Activity.copySecretText returned true), then home and logged in.
  - **A51g with the Thor as a** (`scen_thor_a.sh`: run.py `--android-client a`; the PC's b joins the Thor's instance
    by the gate and goes along to the Thor's dng204b1 entrance, so the PC restores the Thor's states): **passed**
    (265 s on the device), 133 fingerprint ticks compared, none differ, 7,860 shared ticks, no `statehash_mismatch`;
    the harness's new cleanup left nothing on the device (`files/` held only `saves/` afterwards).
  - **LAN into a stage** (`lan_thor2.sh`: `--stage stag0101` on the host, the guest starts the host's stage, 3,000
    frames, the stage started at frame 342 with 2 members): the Thor hosts, the PC joins: both final fingerprint
    b4a4e2831e936e21; the PC hosts, the Thor joins: both b4a4e2831e936e21; the data hash 1c693d45198dd6c1 on both.
- **The emulator** (`emu/emu_smoke.sh`, dw4cux33 headless `-read-only`; the x86_64 debug APK with the development
  override, `apk.sh devx86`, md5 1ea355dc): booted in 30 s, `install -r`, "math self-test: passed", the intro's
  stages, the Back key opened and closed the console F1, no fatal line; stopped by `emu kill`.
- **The player's APK at the end** (`apk.sh prof`: arm64-v8a profile, the override off, built at f3eeac7d = the code of
  5dfc4a49; md5 d79629b3, 12,120,339 bytes; `libmain.so`, `libSDL3.so`, the committed `lang/de`, no game.tsv)
  installed on the Thor by `install -r`. No server pins (no `local/online_pins.txt` here), as stage 3's.
- **The Thor's files afterwards**: the md5 of every file of the external files (the disc copy, `settings.ini`, the
  saves, the language pack) and of the internal folder are the ones before (`thor/md5_*_s4_after.txt`); `files/`
  holds only `saves/`, no `dw4args.allow`, no `dw4test`; no tunnel; `/data/local/tmp` empty; the lock removed. The
  Copy test put a throw-away loopback account's recovery code into the device's clipboard and its *I saved it*
  cleared it again when the app could read it back (not checked from the shell).
- Gradle stopped (no daemon), no mysqld, server, client, gate or emulator of this stage left; the F1 pictures, the
  menu runs' folders, the scenario run folders and the exe copies deleted.
- (Bisecting: `tests/msl_math_tests.cpp` does not compile from 0c982675 to 3045a093, two literals had a raw tab and
  newline; 000269e6 fixed them. The game and the other tests build at every commit.)

### The result of stage 4

Every finding was checked; the real ones are fixed at their root with tests where a test can show them (the lost
answer's resend, the vector texts' parser and NaN text), the rest by runs: the harness leaves nothing on the device,
the Android HTTPS path with its new connect check and watchdog carries the forms, Play and a 90 KB cloud upload, the
Copy is marked sensitive on the Thor. The console F1's Online page passed its three UI scenarios on the PC for the
first time (console_card, console_goalong, console_screens), d1-d8 and the PC F1 pictures are unchanged after the
transport's merge. The mixed gaps of stage 3 are closed in part: a PC restored the Thor's states (A51g with the Thor
as a: 133 fingerprint ticks, none differ) and LAN PC <-> Thor ran into a stage in both host directions with one
fingerprint. The det pair stays 4004f056 / 396cb219 on the PC.

### Left after stage 4

- A Host / Join page for LAN on Android (the docs say LAN starts there only through adb for now).
- The lifecycle during a world session (HOME, screen off, the app switcher, a context loss in an instance): a test
  run that sends the app to the background mid-session, on the emulator (the relay's LagLeave 10 s, idle 60 s).
- From stage 3, not run again: W1 on the Thor (the 7.6 s stall after the gate's PLAN), A51L with its corrected
  script; D51a, W22, a 51 client at a 50 relay, st en/de, the server's tests (no server code changed), the arm64 debug
  APK, det_android.sh on the Thor after the vector texts' change (finite values keep their text; the mixed runs'
  STATEHASHes agree).
- The release stage: the server's version (0.2.1 with protocol 51), the player APK's pins.

## Stage 5: closing checks (19.11.2026)

The open checks of stages 3 and 4, in this order: det on the Thor at the head, W1's stall and A51L, the PC's checks,
the lifecycle on the emulator. Scripts and logs in `build/i51/` (`p8.sh`, `emu/emu_life.sh`, `st/`,
`starve_probe.py`), the same resources and limits as stages 3 and 4. Not merged into main, not pushed.

### W1's stall of stage 3 was the PC

Stage 3's W1 repeat (`run_20261119_145933`, still in `tools/online_test/.work`) read as if the Thor's game thread
had stood still for 7.6 s after its gate PLAN. The run's own logs say otherwise:

- the relay's world log: b's PLAN at 104,099.8 ms; then b's CHOICE back (the plan-timeout's withdrawal), its HEADING
  and BARRIER and its CHOICE join (the loading form's answer, the relay's PROMPT_HOLD before it) all between 111,735
  and 111,739 ms, although b sent them over 6.6 s (its online log: the timeout at 15:01:24.931, the park at 15:01:28.669, the
  loading form at 15:01:31.577, device clock): b's frames reached the relay late and in one burst, and the OPTIONS
  for the PLAN did not reach b within the 1.0 s plan wait;
- b's online log: 935 passes a second, the longest pass 15 ms in the 10 s window of the timeout: its game thread ran;
- a's online log (the PC client): a window of 19 s instead of 10 with "longest pass 12917 ms" ending at 15:01:28.946,
  the relay's quiet stretch inside it. Every other long pass of the det51 runs (1.2 to 6.1 s: W10, W4c, W7f on
  18.11, A51L's a on 19.11) is a PC client's; the Thor's b never had a pass of 1 s.

So the PC's test processes stood still: run.py starts the clients, the server and the relay at idle priority beside
the owner's programs (`DW4_TEST_IDLE=1`, the hard limits), and the machine left them waiting. The logcat suspect is
ruled out by size: a whole W1 run writes about 38 KB of the app's lines (A51L's 11 minutes about 130 KB), nowhere
near a pipe's 64 KB, and liblog's writer socket does not block on a busy logd. Nothing in the game to fix: b's
fallback (the press goes out, the loading form) is the design. What changed: run.py notes every client that stood
still for 2 s or longer in one pass (`stall_notes`: "a stood still: N pass(es) of 2000 ms or longer, the longest
...": wall-clock rules may have failed by the machine's load; `test_run_verdicts.py`), and `starve_probe.py` (an
idle-class process that logs its own late wake-ups) ran beside this stage's Thor runs. Raising only the server's
class to below normal (it uses little processor time) would keep the relay's clock steady; not done, the hard limits
say idle.

### The lifecycle steps of the harness

`adb_client.py` runs a client's `"android_lifecycle"` steps (run.py hands them over as the spec's `"lifecycle"`):
each `{"after": REGEX, "do": [ACTION, ...]}` once, in order, at the first line of the client's log after the
previous step's that matches; actions `home`, `front` (am start of the singleInstance activity: the running one comes
back), `screen_off`, `screen_on` (with the emulator's keyguard dismissed), `switcher`, `wait SECONDS`, each logged
as `adb-client: lifecycle: ACTION` before it is sent. Only on an `emulator-` serial: with any other serial the run
stops before it touches the device (a device's HOME and power keys are its owner's). `test_adb_lifecycle.py` (6
tests, a fake adb): the refusals, and the steps once, in order, at their lines. Scenario `A51b` (`requires`
`android_emulator`): W4's co-arrival, then b's HOME and back after 3 s, the screen off and on after 3 s, the app
switcher and back after 3 s while sealed (each return with a lost OpenGL context: `DW4_TEST_CONTEXT_LOSS=background`),
then HOME for 15 s, longer than `Relay:LagLeaveSeconds` (10 s): the relay's `lag_leave`, b's notice "You were taken
out of the group; you continue on your own and meet again at the next stage." and b playing on alone; a plays on as
host.

### Checks of stage 5 (as they ran)

- **The Thor** (lock `DW4_PC-wt/thor.lock`; awake, no keyguard, the app not running; the md5 of the app's files before
  the first action, `thor/md5_*_s5_before.txt`, the same as stage 4's after; the installed APK was stage 4's player
  APK d79629b3):
  - **det at the head** (`p4.sh detelf detthor`): `dw4_det` for arm64-v8a built from e1d04eaa (`detelf.sh`, 4 jobs,
    idle; stripped md5 7127c89e: the vector texts' change 0c982675 is in it), `det_android.sh` twice: all four runs
    4004f056 / audio 396cb219, the PC's pair; `/data/local/tmp/dw4c` removed.
  - the arm64 profile APK with the development override (stage 4's `apk.sh profdev`, b9600871, the head's code: only
    notes changed since 5dfc4a49) by `install -r` while the app was not running; the files unchanged after it.
  - **W1** (`tg.sh s5_w1 W1 --no-build`, the Thor as b, with `starve_probe.py` beside it): **passed**: the gate form
    preselected a's row ("prompt open form=gate ... rows=[1:...:loading:1:stag0101]") and b joined at the entrance; 101
    fingerprint ticks, none differ, 6,000 shared ticks; the longest pass of either client 153 ms; the probe: no
    wake-up later than 300 ms.
  - **A51L** with a's corrected script (`tg.sh s5_a51l A51L --no-build`): **passed**: 40,020 shared ticks (11 minutes),
    668 fingerprint ticks compared, none differ, no `statehash_mismatch` or `checkpoint_suspect`; the longest pass 25
    ms; the probe: no late wake-up.
  - **The end** (`thor_final.sh`): the player's profile APK (the development override off; stage 4's `apk.sh prof`
    d79629b3, the head's code) by `install -r` while the app was not running; the md5 of every file of the external
    files (the disc copy, `settings.ini`, the saves, the language pack) and of the internal folder are the ones
    before (`thor/md5_*_s5_after.txt`); `files/` holds only `saves/`, no `dw4args.allow`, no `dw4test`; no tunnel;
    `/data/local/tmp` empty; the lock removed.
- **The emulator** (`p8.sh emu`: `emu/emu_life.sh`, dw4cux33 headless `-read-only`, port 5594, booted in about 30 s;
  the x86_64 debug APK with the development override, stage 4's `apk.sh devx86` 1ea355dc, the head's code, by
  `install -r`; run.py `--android-client b --adb-serial emulator-5594`, mysqld 3770, ports 61000-61039; stopped by
  `emu kill`):
  - **A51b**, first run: everything as expected but the context loss: a test run without pictures opens no window,
    so there was no OpenGL context to lose (no "lifecycle: test:" line); the scenario's b got `DW4_RENDER=1` (a test
    run that draws, hidden on the PC; on the device its own window) and the expectation of "the OpenGL context was
    recreated".
  - **A51b**, second run: **passed** (82 fingerprint ticks compared, none differ, 4,860 shared ticks). HOME: "lifecycle:
    in the background", the Java side's "online: the app went to the background: HTTPS requests are cancelled until
    it is back (0 running)"; back after 3 s: "HTTPS requests go out again", "lifecycle: test: the OpenGL context
    destroyed in the background (DW4_TEST_CONTEXT_LOSS)", "the OpenGL context was recreated", "the game goes on", and
    b stayed in the stage group and caught up (its sealed ticks went on; a counted present=2). The screen off and on:
    the same. The app switcher: only the focus went (`onWindowFocusChanged(false)`, `onPause` / `onResume` when it
    came back); SDL pauses in `onStop`, so the game ran on in the switcher, as in a split screen. HOME for 15 s: the
    relay's `lag_leave` (why `streak`, 10.1 s; the first run's `lag_debt`, 10 s), b's "online-trace: alone", the
    notice "You were taken out of the group; you continue on your own and meet again at the next stage.", b played on
    alone, a "b left the group" and "a played on as host". When b left the room its online character went up again
    over HTTPS (revision 2, the server accepted it). No fatal line, no crash. The relay raised b's input delay after
    each return (`delay_event`: 2 to 9 ticks without drawing, up to 15 with the emulator's software GL drawing) and
    lowered it only slowly; b's frame log notes "b stood still" for the times the app was in the background (run.py's
    new note, expected there).
- **W22** (`p8.sh w22`, the protocol 48 client `dw4_old48_dev.exe` e527c2cf, the gate lane's copy): **passed**: "online:
  Update required: the server needs a newer version of the game.", `/api/v1/rooms` 410.
- **D51a** (int-021's DEV build `build/r021/dev`, 2c34346b, online protocol 50, as the old client): first run a
  harness error ("seed_story needs a card for the room's creator a": the refused old client is the first client,
  without a card); with k5 for a (it only seeds its account's story; the client is turned away before it reads it):
  a's "dw4_021_dev: online: Update required: the server needs a newer version of the game." as expected, but b's
  script did not finish: the scenario's 1,500 frames end in the title (b reaches home at frame 1,958); 4,000 frames.
  Again (`p8.sh d51a`): **passed**: a's "Update required", b home on this build.
- **A 51 client at a 50 relay** (new scenario `D51b`, `requires` `old_server`; run.py `--server-root` int-021's
  `server/DW4Online`, its Debug build of 18.11 there, relay protocol 50, `--server-has-story`): **passed**: the client
  stops at its start with "online: The server runs another version of the game's online protocol (this game's is
  51): the game or the server needs an update." (the 0.2.1 relay's ERR protocol); its script never ran.
- **The save state suite** (`p8.sh st`: int-021's private copy of the suite in `build/i51/st`, a copy of the head's
  `rel` 37badd04, three runs at a time at nice 19): English 17 of 17 and German 17 of 17 identical after loading
  with a loaded state (German: int-021's local language pack, game.tsv b96952d3, 4,515 texts, 0 rejected).
- **The server** (`p8.sh srv`: `srv.sh sln unit it`, idle; the first run of the server's tests in det51 since the
  gate lane's of 18.11): the solution's Debug build 0 warnings, 0 errors; unit tests 718 of 718; integration tests
  (own mysqld 3771 from a fresh `build/i51/it-mysql`, test ports 61050-61099, SQL SHUTDOWN afterwards) 155 passed, 3
  skipped, 0 failed (58 s).
- **The harness's own tests**: `python -m unittest discover -s tools/online_test -p "test_*.py"` 24 of 24 (the new
  `test_adb_lifecycle.py` 6, `test_run_verdicts.py` 13 with the stall note's).
- Afterwards: no emulator, mysqld, server, client, gate or Gradle of this stage left (Gradle did not run: the APKs of
  stage 4 are the head's code); the det WAVs, the server tests' artifacts and their mysqld data, the save state runs,
  the exe copies and this stage's scenario run folders deleted.

### The result of stage 5

Every open check of stages 3 and 4 ran and passed: the det pair 4004f056 / 396cb219 on the Thor with a `dw4_det` of
the head (the vector texts' change in it); W1 on the Thor (the gate form, 101 fingerprint ticks equal) and A51L with
a's corrected script (40,020 shared ticks, 668 fingerprint ticks, all equal, no STATEHASH mismatch); D51a, W22 and
the new D51b (old clients and an old server, each side told what to update); the save state suite 17 of 17 in both
languages; the server's unit and integration tests. W1's stall of stage 3 was not the Thor and not logcat: the PC's
idle-priority test processes stood still (a's 12.9 s pass, the relay's quiet 7.6 s), so nothing in the game changed;
run.py now names such passes. The lifecycle during a world session ran on the emulator for the first time (A51b):
back from HOME, the screen and the app switcher within the lag rule's 10 s b stays in its stage group, a lost
OpenGL context comes back, HTTPS requests are held in the background and go out again; away 15 s, the relay takes b
out with a clear notice and b plays on alone. Fixes of this stage are in the harness only (09c24c03, 7419a4ca,
8c418596).

### Left after stage 5

- A Host / Join page for LAN on Android (stage 4's; the docs say LAN starts there only through adb for now).
- After a return from the background the relay raised b's input delay (2 to 9 ticks, up to 15 with the emulator's
  software drawing) and brought it down only slowly; whether a player on a real device feels that after a short HOME
  needs a device run (the Thor's rules allow no HOME key; the owner could try it by hand).
- An HTTPS request in flight at `onStop` was not provoked in A51b (0 running at each stop): the cancel of a running
  request (stage 4's de481f94) has not run on a device yet; the upload after the long pause went through.
- The scenario harness starts the server and the relay at idle priority with `DW4_TEST_IDLE=1`; a starved relay
  breaks wall-clock rules for every client (W1's plan wait). Below normal for the server alone (little processor
  time) would keep its clock steady; the hard limits say idle, so it is left as it is.
- Not built in this stage: the arm64 debug APK. The scenario run folders of stages 1 to 4 (`tools/online_test/.work`,
  about 300 MB) were left for their owners.
- The release stage: the server's version (0.2.1 with protocol 51), the player APK's pins.

## Stage 6: the review of stage 5 (19.11.2026)

The review of 9ff10b61 named 13 findings (one blocker, two should_fix, ten minor); each was checked against the code
first (the four the review had not verified too). Scripts and logs in `build/i51/` (`p9.sh`), the same resources and
limits as stages 3 to 5. Not merged into main, not pushed.

### Fixed

| Finding | Fix |
| --- | --- |
| No way to require the server pins for a Gradle-built APK: one built without `local/online_pins.txt` refuses every server and builds without an error (stage 4's and 5's player APK d79629b3 is one) | 088866ef, 1935b546: `-Pdw4.requirePins=true` stops the build without pins (Gradle's own check, then `DW4_ONLINE_REQUIRE_PINS=ON` for CMake, passed only then so the other builds keep their `.cxx` folder); Gradle logs "DW4Online server pins: N", the game logs "online: N server pin(s) in this build" at start-up on every platform |
| `CMAKE_CONFIGURE_DEPENDS` on the pins file only while it exists: a build folder configured without it never configured again when it appeared (verified with the SDK's CMake 3.31.6 and Ninja in a scratch project: adding the file left the old value) | 088866ef: `file(GLOB ... CONFIGURE_DEPENDS)` on its path; the same scratch project: adding, editing and removing the file each re-run the configure step, an unchanged file does not |
| The server's version 0.2.1 with protocol 51; DEPLOY.md 9.4 "the release after 0.2.1" | 6feaf5c4: DW4Online 0.2.2 (`Directory.Build.props`), DEPLOY.md names 0.2.2 (9.4 and the protocol lists) |
| The game's version 0.46.0 (versionCode 460000) for protocol 50 and 51 alike | 3033f982: 0.47.0 (versionCode 470000). 0.2.0 and 0.2.1 kept 0.46.0 because their protocol was the same; this release changes the online (50 -> 51) and the LAN protocol (43 -> 44), so the exe's `--help`, `controllers.log`, the client version sent to the server (`Play:MinimumClientVersion`) and the APK now tell the builds apart |
| server README's `/world/enter` row: 426 below 50 | 6feaf5c4: below 51 |
| The production example's Play comment pointed to DEPLOY.md 9.3 | 6feaf5c4: 9.4 |
| `adb_client.py`: a "front" could reach the emulator after the run's force-stop (no lock, no join); a crashed app was started anew by "front" and the run ended only at the timeout (verified: the new tests below fail on 9ff10b61's `adb_client.py`) | 2f953b45: a step's stop check and adb call under a lock that the run's end takes to set the stop, the steps' thread joined; "front" only while this run's app process (its pid from `am start` on) runs, else "front not sent: this run's app process N is gone"; the main loop ends the run when that pid is gone (also when another one runs) |
| `adb_client.py`: the lifecycle steps went to any `emulator-` serial (the owner's emusync33 / dw4thor33 have such serials too) | 2f953b45: only an emulator whose `adb emu avd name` is `--lifecycle-avd` (dw4cux33); anything else stops before a key is sent |
| A51b: any `lag_leave` satisfied the expectation; an early one (a short absence) was found only through b's stalled script at the timeout | 2f953b45: run.py's scenario key `relay_count` (exactly N world log events of a kind; A51b: one `lag_leave`), and b's three short phases `fail stagechange,present<=1`: b alone after a short absence fails at once |
| PLAYER_GUIDE: "PCs and the Android version play LAN sessions together, whichever hosts" against the next bullet (no Host / Join on Android) | 4212efda: one bullet: the same math since LAN 44, no Host / Join in the app yet, Android not released |
| Save states of 0.2.1 may replay inexactly after the math change, no text said so | 4212efda: PLAYER_GUIDE's save states paragraph (another version's state may replay differently; the game says "the replay differs from the saved session"); for the release texts: a line in the 0.2.2 release notes and changelog (below) |
| DW4Activity: `copySecretText` between `showTextInputAgain`'s Javadoc and its method | 3a90a7cc |

Tests: `test_adb_lifecycle.py` 10 (4 new: the AVD's answer, another emulator touches nothing but `emu avd name`, no
"front" for a gone process and the run's end within seconds, the end waits for a slow key event and sends no step
after it; the three new run tests fail on 9ff10b61's `adb_client.py`), `test_run_verdicts.py` the count (`relay_count`
on A51b's scenario.json); the harness's tests 30 of 30.

### Not changed (left, with the reason)

- **The blocker: the "player APK" is the profile build** (`initWith debug`: debuggable, the SDK's debug key; `release`
  has no signing configuration; RELEASE.md and the release script are phase F). Not fixable in this stage: phase F
  needs the project's own release key, which the owner makes and keeps outside the repository. The decision written
  down instead (docs/ANDROID.md "Release signing (phase F) and the players", the build types' comment): no release
  carries an Android version before phase F, 0.2.2 included (README already says the Android version is not released;
  superseded: the owner decided that 0.2.2 ships the APK, docs/ROUND_INT_022_NOTES.md);
  the profile APK is the owner's test build. Phase F has to plan the key change: an uninstall, which removes
  `Android/data/org.dw4pc.game` (the disc copy, the saves) unless the system's keep-data question
  (`hasFragileUserData`) is answered yes, so the saves are copied first.
- **The Thor's APK** stays stage 4's profile APK d79629b3 (the Thor was not needed for a fix of this stage). It has no
  server pins, so it refuses every server; and as a protocol 51 client it could not play on a server of protocol 50
  (the live one until 0.2.2's server is installed) anyway. LAN and offline play as usual. A pinned player build is
  `apk.sh`'s profile with `-Pdw4.requirePins=true` in a checkout that has `local/online_pins.txt`.
- **The release texts** (written outside the repository at the release, as 0.2.1's): a line that save states made
  with 0.2.1 or before may replay differently in 0.2.2 (the math change; the game says "the replay differs from the
  saved session"), the game's version 0.47.0 beside the release number 0.2.2, and that 0.2.2 has no Android version
  (superseded: 0.2.2 ships the APK, the owner's decision; the release texts are docs/changelog/0.2.2.txt, see
  docs/ROUND_INT_022_NOTES.md).

### Checks of stage 6 (as they ran)

`p9.sh pc pins apk srv emu` at 1935b546, each step behind `gate2.ps1` (each opened after 61 s; processor time 12-18 %,
12.5-13 GB free); about 16 minutes in all.

- **PC** (`build/m51/dev` and `rel` incremental, -j4, idle; `logs/bld_*_9.log`): no error, the configure step's
  "Re-checking globbed directories" (the pins file's glob) before each build; `dev` md5 af88d0a5, `rel` b5636232;
  `rel --help`: "Digimon World 4 PC 0.47.0". **ctest** in `dev` 85 of 85 (`logs/ctest_dev_9.log`). **det.sh** twice on
  a copy of `rel`: all four runs 4004f056 / audio 396cb219.
- **`-Pdw4.requirePins=true`** in this worktree (no `local/online_pins.txt`): the build stopped in Gradle's
  configuration after 10 s with "dw4.requirePins: no DW4Online server pins in ...local/online_pins.txt"
  (`logs/apk_reqpins.log`).
- **The APKs** (`apk.sh prof devx86`; the native builds incremental in their old `.cxx` folders, 1 min each): both
  log "DW4Online server pins: 0 (local/online_pins.txt): the online client refuses every server"; versionCode 470000,
  versionName 0.47.0, debuggable; `libmain.so`, `libSDL3.so`, the committed `lang/de`, no game.tsv. The player's build
  type arm64-v8a (`prof`, the override off) md5 186584f6, 12,120,747 bytes (built, not installed: the Thor was not
  needed); the emulator's x86_64 debug APK with the override (`devx86`) md5 28a001e0.
- **The server's solution** (Debug): 0 warnings, 0 errors; `DW4Online.Server.dll` product version 0.2.2. Its unit
  and integration tests were not run again (only the version property changed since stage 5's 718 / 155).
- **The emulator** (`emu/emu_life.sh`, dw4cux33 headless `-read-only`, port 5594, booted in 26 s, `install -r` of
  28a001e0, stopped by `emu kill`): **A51b passed** with the new harness and scenario: the AVD check let it through
  (dw4cux33), b's start-up lines "math self-test: passed" and "online: 0 server pin(s) in this build: online play
  refuses the server until a build with them", the four lifecycle steps in order, b's three short phases sealed
  (present 3: the slots' mask; the script's condition counts members), "relay logged 1 x lag_leave as the scenario
  counts", 82 fingerprint ticks compared, none differ, 4,860 shared ticks; after the long pause b solo (present 2: its
  own slot) and a "b left the group" (present 1).
- **The harness's own tests**: 30 of 30 (`test_adb_lifecycle.py` 10, `test_run_verdicts.py` 15).
- Afterwards: no emulator, mysqld, server, client, gate or Gradle daemon of this stage left; this stage's scenario
  run folder (with its throw-away certificate), the det WAVs and the det exe copy deleted.

### The result of stage 6

Every finding was checked; twelve are fixed at their root, the fixable ones with a test that shows them (the
lifecycle race, the crashed app's restart and the AVD check fail on 9ff10b61's harness; `relay_count`; the pins glob
in a scratch CMake project against a control without it; `-Pdw4.requirePins` stopping a build without pins). The
blocker is a decision instead of a fix: Android stays out of 0.2.2 until phase F, written down in ANDROID.md. The game
is 0.47.0 and the server 0.2.2; the det pair stays 4004f056 / 396cb219, ctest 85 of 85, A51b passes on the emulator
with the stricter checks.

### Left after stage 6

- Phase F before any APK for players: the project's release key (the owner's), RELEASE.md and the release script, the
  key change (an uninstall; the saves kept first), then a player APK with `-Pdw4.requirePins=true` in a checkout with
  `local/online_pins.txt`. A build of that kind with pins has not run (it needs the pins file and a full native build
  in a new `.cxx` folder).
- The Thor keeps d79629b3 (0.46.0, versionCode 460000, no pins: offline and LAN only). Once a 0.47.0 APK of this
  branch is on it, APKs of main (still 0.46.0) install there only as a downgrade (`install -r -d`, a debuggable build)
  until main has the branch.
- From stage 5, unchanged: a Host / Join page for LAN on Android, the input delay after a return from the background
  on a real device, an HTTPS request in flight at `onStop`, the relay's clock at idle priority, the arm64 debug APK.

### How to run (stage 6)

`build/i51/p9.sh STEP...` (gitignored): `pc` (gate, builds dev + rel with BLD_N=9, the exe copies, `--help`, ctest,
det.sh), `pins` (Gradle with `-Pdw4.requirePins=true`: must stop without pins), `apk` (`apk.sh prof devx86`), `srv`
(`srv.sh sln`), `emu` (`emu/emu_life.sh` with the devx86 APK and A51b); `logs/p9.log`. The harness's tests:
`python -I -m unittest discover -s tools/online_test -p "test_*.py"`.

## Stage 7: the LAN page (19.11.2026)

The owner's decision: 0.2.2 gets a LAN Host / Join entry in both F1 menus (the PC's ImGui F1 and Android's console F1);
until now LAN started only from `--host` / `--join` on the PC's command line and not at all on Android. Scripts and logs
in `build/i51/` (`p10.sh`, `lan_menu.sh`, `lan_thor_menu.sh`), the same resources and limits as stages 3 to 6. Not
merged into main, not pushed.

### What may start at run time (the reading)

- `--host` / `--join` run the lobby before the main loop (`game_main.cpp`: a status window, 30 minutes, then the
  session's start stage); the test runs' `DW4_MENU_HOST` / `DW4_MENU_JOIN` (what the old F1 Online tab's Host / Join
  did until ddd994d3) start the same `NetSession` inside the loop: `net.in_lobby()` pauses the game (no steps), and
  `begin_session` makes a fresh engine at the title (`stagis10`) with the host's start (cheats, rebalancing, loading,
  randomizer) and the session's card copies (the host's slot A as Card A, the first guest's slot A as Card B, in a temp
  folder). So a running offline game survives the wait and ends at the session's start: what was not saved in the game
  is lost; the save file itself is untouched (the session plays copies, `end_session` writes the own card back only
  when the session changed it). Any time offline is possible; online (a world session, or the online screens starting
  one) is not: the existing rules keep the two apart (F1 Online shows the session instead of the screens, the title's
  Online entry and panel are hidden while a LAN game waits or runs; the panel only since stage 8: it stayed open over
  F1's Host or Join until then).
- The guest's `connect` blocked (up to about 21 s on Windows for an address where nobody answers), which a menu
  cannot do over a running game.

### The design (one model, two menus)

- `src/game/lan_page.hpp/.cpp` (no ImGui, SDL or sockets): the form (port, default 52040 as `--host`; players 2-4;
  the address), `parse_target` (`address`, `address:port`, a host name; IPv4 only) and `parse_port` (1024-65535) with
  the players' texts, the locks (the machine's math self-test refusal, "Go offline first: online play and a LAN game do
  not run at the same time.", "Leave Data Overflow first.", a game under way), the question while an offline game runs
  past the title ("Host a LAN game?" / "Join a LAN game?": the game ends when the session starts, progress since the
  last save is lost), the requests (host, join, cancel, leave) that game_main carries out once per pass, each phase's
  lines (idle, hosting with "Waiting for players: n of m" and "Others join with ADDRESS[:PORT].", joining, playing),
  the last error under the button that met it, and a `lan: ...` trace line per change.
- `netplay.cpp`: the guest's connect runs without blocking (`connect_state`: select on Windows, poll elsewhere; 10 s),
  the lobby says "Connecting to A:P..." / "Connected to A:P; waiting for the host's answer...", and the errors are
  the players' texts: "Nobody is hosting at A:P: check the address and the port, and that the host waits for
  players.", "Nobody answered at A:P: check the address, that both machines are on the same network, and that the
  host's firewall lets the game in.", "Cannot find "NAME" on the network: ...", "Cannot host on port P: another program
  may use it. Choose another port." (the rejections' update texts as before). `local_addresses()`: the IPv4 addresses
  to tell the others (Windows: `GetAdaptersAddresses`, adapters with a gateway first; Android: `getifaddrs`).
- PC: F1 > Online, a *LAN game* header below the online screens (closed; `DW4_MENU_EXPAND` opens it,
  `DW4_MENU_SECTION=LAN` opens and scrolls to it); while a LAN game waits or runs the tab shows the LAN page instead of
  the screens (the old direct-session lines and buttons are gone). `online_ui.cpp` `draw_lan_page`.
- Console (Android): Online > *LAN game ›* (offline, right below *Network indicator*), the sub-page `online/lan`
  (number keyboard for the port, a plain text field for the address on the system keyboard, *Players* as a choice);
  while a LAN game waits or runs the Online page itself shows the LAN page. A new phase moves the focus to its button
  (Cancel, Leave; back to Join or Host after an error, the error as that row's red line).
- game_main: `lan::Facts` every pass (the session, the lock facts, `game_running` = a started game or a stage that is
  not a menu stage), the requests (a test run hosts on loopback only: no firewall prompt), the session's start closes
  F1, the wait's and the error's message over the game only while F1 is closed, settings.ini `[lan] port` / `address`
  (written once used). A test run counts its `--smoke-test` frames from the session's start (`frame = 0` in
  `begin_session`) and stops its steps there exactly, so two machines whose menus started the session at different
  frames play the same steps and compare their final fingerprints.
- Test drivers: the menu script's `waitlog MS TEXT` (until a log line since the last expect holds TEXT);
  the online UI script's `menu lan`, `lan-host`, `lan-join`, `lan-cancel`, `lan-leave`, `wait-lan`, `expect-lan` (the
  calls of the PC page's buttons); run.py's `lan_fingerprint` (a UI scenario's clients end with the same final
  fingerprint); scenario `ui/lan`; menu scripts `tools/menu/scripts/l1_lan_host.txt` / `l2_lan_join.txt`.

### Checks of stage 7 (as they ran)

Each heavy step behind `gate2.ps1`. The gate gave up twice (20:06-20:27 and 20:27-20:48: the machine was busy, 8.6 GB
in use by another program, 2.2 GB free) and opened at 20:58; everything below ran after that, except one PC pair (`pc2`, two test
processes for 7 s at 20:27) that my command chained right after a give-up without the gate.

- **Builds** (`p10.sh`, `build/m51/dev` and `rel`, -j4, idle, BLD_N=10): no error; at c2abf045 `dev` efb125a1 and
  `rel` 351d3cca, at 74170831 `dev` 6a39c776 and `rel` 09f4a5c4.
- **ctest** in `dev`: 86 of 86 at both heads (new: `lan_page` 63 checks; `netplay` 35 checks with the nobody-hosting
  case, the host's Cancel while a guest waits and `local_addresses()`'s form; `console_glyph` with `waitlog`).
- **det.sh** twice on a copy of `rel`, at both heads: all four runs 4004f056 / audio 396cb219.
- **The console F1's LAN pair on the PC** (`lan_menu.sh`, rel, Android's menu rules, l1 hosts on 61046, l2 first
  joins 61047 where nobody hosts, then 61046; 1800 frames from the session's start): both runs "final fingerprint
  eba7f1888c0b7fca", 0 failed expects (at c2abf045 and at 74170831 with Enter for A); the guest's lines "lan: joining:
  Connecting to 127.0.0.1:61047...", "lan: error: Nobody is hosting at 127.0.0.1:61047: ...", "lan: joining:
  Connected to 127.0.0.1:61046; waiting for the host's answer...", "lan: playing as player 2 of 2"; the host's
  "lan: 2 network address(es) besides loopback", "lan: hosting on port 61046: Waiting for players: 1 of 2".
- **The PC's F1 Online tab** (`run.py ui lan`, the dev build efb125a1 at c2abf045, mysqld 3770, ports 61000-61039 and
  61044/61045): **passed**: a hosted on 61045 from the tab's LAN page, b's malformed address ("is no address") and the
  empty port 61044 ("Nobody is hosting at 127.0.0.1:61044") under Join, then b joined; "LAN final fingerprints: a
  d75b53dc8b5b5d7, b d75b53dc8b5b5d7". Pictures of the header, the wait (Cancel, "Others join with 127.0.0.1:61045.")
  and the error under Join looked as intended.
- **The PC F1 picture compare** (`f1cmp.sh`: stage 6's release b5636232 against rel 351d3cca, 20 pictures): 18
  identical; only `100_Online` and `231_Online` differ, in one row's box (the closed *LAN game* header below the online
  screens). The header open (`DW4_MENU_SECTION=LAN`) at both sizes: the form as designed.
- **The menu scripts d1-d8** (`menu.sh`, rel 351d3cca beside the committed `lang/de`): all eight "done, 0 failed".
- **The APK** (`apk.sh prof`: arm64-v8a profile, the development override off, debuggable; no pins: "DW4Online server
  pins: 0"): at 74170831 md5 1eab8a7a, 12,169,675 bytes, versionName 0.47.0; `libmain.so`, `libSDL3.so`, the committed
  `lang/de`, no game.tsv. (A first one at c2abf045, f32e0197, was replaced.)
- **The Thor** (`thor7.sh`: lock `DW4_PC-wt/thor.lock`; awake, no keyguard; the app not running; the md5 of the app's
  files first, `thor/md5_*_s7_before.txt`; `install -r` of the profile APK over 0.46.0, the files unchanged by it):
  - First attempt (APK f32e0197): the virtual pad's A went back a page on the device (its hint bar showed GameCube
    colours, "Z Category": a test run without settings.ini has a controller style whose confirm is another face
    button), so neither script reached the LAN page; the PC host of the second direction then waited in its lobby
    without frames and the script waited for it: I stopped that PC test process by its PID. Fixes: l1 / l2 press Enter
    for A (74170831), `lan_menu.sh` / `lan_thor_menu.sh` run the PC with `timeout 360`. The same attempt showed the
    PC guest's "The host left; playing on alone." for a connection that ended before any start (nothing behind the
    tunnel's port): now "The host closed the connection before the game started: it stopped waiting for players."
  - **The Thor hosts** (APK 1eab8a7a, `lan_thor_menu.sh thorhost`: l1 on the Thor through the dw4args extra, the Back
    key, Online, LAN game, the port 61046 typed, Host; the PC's l2 through `adb forward tcp:61046`): **passed**: both
    "final fingerprint eba7f1888c0b7fca", 0 failed expects on either side; the Thor's "lan: 2 network address(es)
    besides loopback" (getifaddrs on the device), "lan: hosting on port 61046: Waiting for players: 1 of 2",
    "online: started as player 1 of 2, delay 3 (the LAN page)".
  - **The PC hosts** (`pchost`: the PC's l1; the Thor's l2 through `adb reverse tcp:61046`, the address typed into the
    text sheet: "menu: edit lan.address active (frame 2)", "text input: a plain text field, the system keyboard"; first
    127.0.0.1:61047 with the error under Join, then 61046): **passed**: both "final fingerprint eba7f1888c0b7fca", 0
    failed expects; the Thor's "lan: playing as player 2 of 2".
  - The PC <-> PC pair, the Thor hosting and the PC hosting end with the same fingerprint: the session's start from
    either menu plays the same 1800 steps from the title on every machine.
  - **The end** (`thor_final.sh`): `install -r` of 1eab8a7a again (the player's profile APK of the head's code), the
    md5 of every file of the external files (8) and of the internal folder (1) the ones before, `files/` holds only
    `saves/`, `/data/local/tmp` empty, no tunnel (`adb reverse --list` / `adb forward --list` empty), the app not
    running, the lock removed.
- **The harness's own tests**: 30 of 30.
- Afterwards: no game process, mysqld, server or Gradle of this stage left; the pictures (F1 compare, the LAN pairs,
  the Thor's shots), the menu runs' exe copies and folders, the det exe copy and this stage's scenario run folder
  deleted; the logs stay in `build/i51/logs` and `build/i51/lan`.

### The result of stage 7

Both F1 menus host and join a LAN game: the PC's F1 Online tab (a *LAN game* header, or the page itself while a game
waits or runs) and Android's console F1 (Online > *LAN game*), one model with the same texts, locks and question. A
running offline game is warned of and asked about before it ends at the session's start; online play and LAN stay
apart; the address and the port are remembered in settings.ini `[lan]`; a join no longer blocks the game and its
errors say what to check. Checked: unit tests, the PC pair through the console F1, the PC's F1 Online tab (`ui lan`),
the Thor hosting and joining (the address typed on its text sheet) against a PC, all with equal final fingerprints;
the PC F1 pictures unchanged but the Online tab's new row; d1-d8, ctest 86 of 86, det 4004f056 / 396cb219.

### Left after stage 7

- Not run in this stage: P1 (the expanded and scrolled F1 pictures), the save state suite, the online scenarios
  (nothing of the online session changed), the server's tests (no server change), the emulator, a LAN game between two
  machines over a real network (the rules allow loopback and adb tunnels only): the firewall question Windows asks a
  host that listens on every adapter (a test run listens on loopback), "Nobody answered at ..." after 10 s (needs an
  address that drops the connect; only the refused connect ran) and a host name's lookup (it would ask DNS) did not run.
- `ui lan`, d1-d8 and the F1 picture compare ran at c2abf045; since then only netplay's guest text and the scripts
  changed (no menu code).
- The PC's LAN page was driven through its buttons' calls (the online UI script's `lan-*` commands), as the online
  screens' UI scenarios are, not by ImGui clicks.
- `F1Actions::end_session` / `net_close` are no longer called by either menu (the LAN page's requests replaced them):
  left for a clean-up.
- A test run on the Thor without settings.ini puts the menus' confirm on another face button than the virtual pad's
  South (A went back a page): seen, not looked into (the owner's settings decide on the device).
- The release signing (phase F) and the passages about 0.2.2 without Android: not this stage's (int-022 corrected the
  passages: 0.2.2 ships the APK, the owner's decision).

### How to run (stage 7)

`build/i51/p10.sh STEP...` (gitignored): `dev` (gate, the dev build with BLD_N=10, the named tests), `rel`, `ctest`,
`det`; `build/i51/p11.sh STEP...`: `lanpc` (`lan_menu.sh LABEL EXE [FRAMES]`: l1 / l2 on the PC), `ui` (`scen.sh ...
ui lan`), `f1` (`f1cmp.sh` against stage 6's release, plus the open header), `menu` (d1-d8), `apk` (`apk.sh prof`);
the Thor: `thor7.sh PC_EXE` (lock, wait while the app runs without us, md5, `install -r`, `lan_thor_menu.sh LABEL
thorhost|pchost PC_EXE [FRAMES]` for both directions on port 61046, `thor_final.sh`). The menu scripts:
`tools/menu/scripts/l1_lan_host.txt`, `l2_lan_join.txt`; the UI scenario: `tools/online_test/ui/lan`.

## Stage 8: the review of the LAN page (19.11.2026)

The review of feed7ba6 named ten findings (one blocker, four should_fix, five minor); each was checked against the code
first (the seven the review had not verified too: all of them hold as described; the fourth's question, whether DW4
saves per player into A and B, was not run, the fix does not depend on it). Scripts and logs in `build/i51/` (`p12.sh`,
`p13.sh`, `lan_menu2.sh`, `thor8.sh`), the same resources and limits as stages 3 to 7. Not merged into main, not pushed.

### Fixed

| Finding | Fix |
| --- | --- |
| Blocker: a guest that left the lobby after its hello (the page's Cancel, then Join again) left `left_from_[slot] = 1` on the host and, through kLeave, on the other guests; the next guest got the same slot, the host dropped its inputs (`kInput`) and `ready` / `take` counted the slot as gone from step 1: the session parted at once | `netplay.cpp`: a leave before the start frees the slot (`joined_` false, no `left_from_`, no kLeave; the host's message "Player n left before the start."), a hello resets its slot's `left_from_`, a guest's kStart clears `left_from_` (the start's mask decides who plays). `netplay_tests` `guest_rejoins` (four players: a guest cancels after its hello while another one waits, a new guest takes the slot; every machine's input of steps 1-8 on every machine): on feed7ba6's `netplay.cpp` it fails at "step 1 on machine 1: the delay's empty input for player 2" |
| Online and LAN mixed: the online screens over the title (`title_online`) stayed open over F1's Host / Join; their *Play* opened a world session beside the LAN lobby, their pause stopped this machine's steps for everyone | game_main: the screens over the title close while a LAN game waits or runs ("lan: the online screens over the title closed (a LAN game waits or runs)"); `take_ready` refuses a world start beside a LAN game (`session_failed`: "Leave the LAN game first: online play and a LAN game do not run at the same time."). `ui lan`'s b opens the screens before its join and expects them closed. Stage 7's reading ("the title's Online entry and panel are hidden") held for the entry only |
| The on-screen keyboard begun twice a frame in F1's Online tab (`draw_online_screens` and `draw_lan_page` both call `keyboard_popup`): every key twice | `keyboard_popup` draws once a frame (`Keyboard::drawn_frame`). `ui lan`'s b edits the address on the keyboard while the online screens are drawn (gate open): one X deletes one character |
| After *Leave* the machine played the session's game on with its own cards: a guest's pad steered player 1, an in-game save would have written the session's players into the own slots A and B; the page and PLAYER_GUIDE promised the own save | *Leave*: `end_session` (the own save back when the session changed it), then `offline_title` (the title with the own cards, as after an online session), F1 closes, "lan: left the LAN game: back to the title with your own save". `kLeaveText`, PLAYER_GUIDE and CONSOLE_MENU say so |
| The tests missed the page's own code: `ui lan` called `LanPage` directly, no run asked with a game running, none left, none cancelled after the hello and joined again, no test of settings.ini `[lan]` | `ui lan` drives `draw_lan_page` through ImGui with the controller's keys (the UI script's new `lan-form`, `lan-address`, `lan-focus`, `expect-lan-address`, `expect-lan-asked`, `wait-lan PHASE SECONDS TEXT`): a plays in stag0101 (`--stage`), *Host* asks, A on the focused *Cancel*, then Left and *Host*, three players; b (the screens over the title, the keyboard, *Join*, *Cancel* once "Joined as player 2", *Join* again by the moved focus); c joins as player 3 and leaves (*Stay* focused, then Left and *Leave*; run.py's client key `lan_leaves`). The console: `l3_lan_running.txt` (a game in stag0101: the dialog, Enter keeps *Cancel*, Left and *Host*) and `l4_lan_leave.txt` (600 steps, *Leave the LAN game*: Enter keeps *Stay*, Left and *Leave*: the title). `controls_tests` `lan_section` (nothing written before use, the roundtrip, the ranges) |
| minor: a host name's lookup (`getaddrinfo`) in the game's thread, leading zeros read as octal, an IPv6 address answered "is no address" | `parse_target`: IPv4 numbers only (no names, no leading zeros), an IPv6 address "LAN games play over IPv4 only: type the host's IPv4 address, e.g. 192.168.1.20 (its LAN page shows it)."; `lan_page_tests`. `--join NAME` on the command line keeps names (its lobby runs before the loop) |
| minor: the PC's question focused its *Host* (the form's button's id), *Leave* was the primary button; the console's comment "as on the PC" did not hold | The question's buttons have their own ids; the focus goes to *Cancel* / *Stay* (asked in two frames, as the online screens' leave prompt); *Leave* red; a new phase moves the focus to *Cancel* / *Leave the LAN game* / back to *Join* or *Host*, as the console does (only when the page was on screen the frame before) |
| minor: "What you saved goes back to your own save" is wrong for players 3 and 4; the trace lines logged the typed address | `kSavesNote` and the playing lines (`kNoSaveNote` for players 3 and 4); the trace shows the joined address as `<address>` (`lan: joining: Connecting to <address>:61047...`, `lan: error: "<address>" is no address: ...`; `lan_page_tests` `typed_not_traced`); l2 and `ui lan` wait for the new lines |
| minor: the save file read from disk every pass while waiting; a save state could be loaded while waiting (its game then ended at the start without the question) | The host's Card A is read once when it starts hosting (`lan_host_card`; the game is paused while it waits), a guest builds none; `can_load` refuses while a LAN game waits ("No state loads while a LAN game waits for its players: Cancel the wait first."). Not run by a test |
| minor: iphlpapi linked by `#pragma comment` for MSVC only; Android listed mobile data and VPN addresses | CMake links `iphlpapi` (`dw4_game`, `dw4_netplay_tests`), the pragma gone; `local_addresses()` on Linux / Android lists only the local network's interfaces (`lan_interface`: wlan, wl, eth, en, ap, swlan, br, rndis, usb) when one is up, else the others; `netplay_tests` checks the names |

### Checks of stage 8 (as they ran)

At f6823b17, each heavy step behind `gate2.ps1`. The stage ran in three sittings (19.11 evening; 20.11 after the PC's
reboot; 20.11 again): `p14.sh` ended at once (exit 4, nothing run), and the first `ctest` of `p15.sh` started just
before its session ended: 84 of 86 tests "Exit code 0xc0000142" (no test process could start once that session's
console was gone; the two already running passed). That run was stopped by its PIDs and `p15.sh ctest ui menu lanpc
apk` ran again.

- **Builds** (`build/m51/dev` and `rel`, -j4, idle, BLD_N=14): no error; `dev` 4f2e83ba, `rel` 78d8e100.
- **det.sh** twice on a copy of `rel`: all four runs 4004f056 / audio 396cb219.
- **ctest** in `dev`: 86 of 86 (new: `netplay` `guest_rejoins` and `lan_interface`, `lan_page` IPv4 and
  `typed_not_traced`, `controls` `lan_section`).
- **The PC's F1 Online tab** (`run.py ui lan`, `dev` 4f2e83ba, ports 61000-61039 and 61044/61045): **passed**: a 32,
  b 43, c 31 script steps, all exit 0; "LAN final fingerprints: a d75b53dc8b5b5d7, b d75b53dc8b5b5d7". The pictures:
  the question over a running game with the focus on *Cancel*; c's *Leave the LAN game?* with *Leave* red, the focus
  on *Stay* and the players 3 and 4 line.
- **The PC F1 picture compare** (`f1cmp.sh`: feed7ba6's release 359073bd against rel 78d8e100, 20 pictures): 20
  identical.
- **The menu scripts d1-d8** (`menu.sh`, rel 78d8e100 beside the committed `lang/de`): all eight "done, 0 failed".
- **The console F1's LAN pairs on the PC** (rel, Android's menu rules): l1 / l2 (`lan_menu.sh`, 61046): both "final
  fingerprint eba7f1888c0b7fca", 0 failed expects; l3 / l4 (`lan_menu2.sh`, 61048): the host in stag0101 "dialog
  confirm 'Host a LAN game?' -> Cancel", then "-> Host", "final fingerprint eba7f1888c0b7fca" after "Player 2 left
  the session."; the guest "'Leave the LAN game?' -> Stay", then "-> Leave", "lan: left the LAN game: back to the
  title with your own save"; 0 failed expects on either side.
- **The harness's own tests**: 30 of 30.
- **The APK** (`apk.sh prof`: arm64-v8a profile, the development override off, debuggable; no pins, as before:
  "DW4Online server pins: 0"): md5 8aabb946, 12,177,643 bytes, versionName 0.47.0; `libmain.so`, `libSDL3.so`, the
  committed `lang/de`, no game.tsv.
- **The Thor** (`thor8.sh` with rel 78d8e100: lock `DW4_PC-wt/thor.lock`; awake, no keyguard; the app not running;
  the md5 of the app's files first, `thor/md5_*_s8_before.txt`; `install -r` of 8aabb946 over stage 7's 0.47.0, the
  files unchanged by it):
  - **The Thor hosts** (l1 on the Thor, l2 on the PC through `adb forward tcp:61046`) and **the PC hosts** (l1 on
    the PC, l2 on the Thor through `adb reverse tcp:61046`, the address typed): both directions "final fingerprint
    eba7f1888c0b7fca" on both machines, 0 failed expects.
  - **l3 / l4** (61048): the Thor in stag0101 asks before it hosts (Cancel, then Host) and the PC leaves to the
    title; then the PC asks and hosts and the Thor leaves ("lan: left the LAN game: back to the title with your own
    save" in the Thor's log): 0 failed expects on every side, the host's "final fingerprint eba7f1888c0b7fca".
  - **The end** (`thor_final.sh`): `install -r` of 8aabb946 again (the player's profile APK of the head; the
    installed file's md5 the local one), the md5 of every file of the external files (8) and of the internal folder
    (1) the ones before, `files/` holds only `saves/`, `/data/local/tmp` empty, no tunnel (`adb reverse --list` /
    `adb forward --list` empty; the script's "1" counts adb's empty line), the app not running, the lock removed.
- Afterwards: no game process, gate or Gradle of this stage left; the pictures (F1 compare, the LAN pairs, the Thor's
  shots), the menu runs' exe copies and folders, the det exe copy and this stage's scenario run folders deleted; the
  logs stay in `build/i51/logs` and `build/i51/lan`.

### The result of stage 8

The ten findings are fixed with a test each where one can run: a guest that cancels after its hello and joins again
plays its own slot from step 1 on every machine; *Leave* goes back to the title with the own save; the online screens
over the title close while a LAN game waits or runs and their *Play* starts nothing beside it; the on-screen keyboard
once a frame; the PC's question and *Leave* focus *Cancel* / *Stay* as the console does; IPv4 numbers only; the texts
for players 3 and 4; no typed address in the log. The PC page is now driven through ImGui by `ui lan`, the console's
question with a running game and its *Leave* by l3 / l4, on the PC and against the Thor in both directions.

### Left after stage 8

- Not run: whether DW4 saves per player into Card A and B in a multiplayer game (the fourth finding's question; the
  fix sends the player to the title, so it does not depend on it); the state-load refusal while a LAN game waits (no
  test); `lan_interface` on a device with Wi-Fi and mobile data both up (the unit test checks the names; the Thor's
  test runs host on loopback and log only the count); a LAN game over a real network (the firewall question, "Nobody
  answered at ..." after 10 s); the emulator, the online scenarios, the server's tests, the save state suite, P1.
- `--join NAME` on the command line still looks names up (its lobby runs before the game loop, nothing freezes).
- `F1Actions::end_session` / `net_close`: still unused by either menu (stage 7's clean-up).
- The release signing (phase F) and the passages about 0.2.2 without Android: not this stage's (int-022 corrected the
  passages: 0.2.2 ships the APK, the owner's decision).
