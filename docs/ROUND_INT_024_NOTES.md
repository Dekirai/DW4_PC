# Round int-024 (release candidate 0.2.4): notes

Branch `int-024` from main a5c9cc1f (release 0.2.3, published: game 0.48.0, online protocol 52, LAN 45, DW4Online
0.2.3, schema 14). Release 0.2.4 is 0.2.3 with the own-window sound fix of `fix-own-window-sound`
(docs/ROUND_FIX_OWS_NOTES.md): online, a member's own windows (the START menu, the talk window of an NPC talk or a map
recorder) play their sounds again, on that member's machine alone. Nothing is pushed, tagged or merged into main; the owner signs.

## 1. Commits

| Commit | What |
| --- | --- |
| 510f74da | `git merge --no-ff fix-own-window-sound` at c85006fc (5 commits, all from a5c9cc1f): the sound trace's owners, the fix, OWS1 / OWS2, the review's repeat lock per member and the output's filter by the voice's sound (`sndf::Mirror::Tag`), the fix's notes. No conflict: the branch starts at a5c9cc1f |
| 7dc8cfe6 | online protocol 53: `kOnlineProtocol` (src/game/online_run.hpp, the history comment), the server's `WorldProtocol.Version` 53 (and RelayHub's handshake comment), `deploy/appsettings.Production.example.json` (MinimumProtocol / CurrentProtocol 53 and the comment), the server's unit tests (the refused protocols up to 52, the status 53, a 0.2.3 client with 52 gets `UpgradeRequired` / `client_outdated`), the e2e and online-test protocol numbers (`relay_spike_test.py`, the WinHTTP client, `run.py`'s `WORLD_PROTOCOL`, `character_test.py`), D51a's expected `"minimumProtocol": 53` and D51b's comment, the server README |
| f017f5ca | the versions: `project(DW4_PC VERSION 0.49.0)` (versionCode 490000; the Gradle comment), `Directory.Build.props` 0.2.4 |
| 9813ec66 | the docs: `docs/changelog/0.2.4.txt`, RELEASE.md, DEPLOY.md 9.6, PLAYER_GUIDE.md, ANDROID.md, DEVELOPMENT.md, SEAMLESS.md |
| cf114db5 | the Android build: the fix's `Mirror::Tag` (nested in `sndf::Mirror`, with member initializers, used in Mirror's own default argument and members) moves before Mirror as `MirrorTag`, `Mirror::Tag` its alias. MSVC took the nested form; the NDK's clang refuses it ("default member initializer for 'serial' needed within definition of enclosing class 'Mirror'"), so the APK of 9813ec66 did not build (section 4). The fix round built no APK. Same layout, same code: the Windows programs differ from 9813ec66's in their link time stamp only |
| after it | these notes |

## 2. Protocols and versions

- **Online 52 -> 53.** The fix changes the tick state's values, not its layout: after the first own-window sound the
  play serials, the sfp entries and the repeat locks (`se_recent_`, now `CURSOR_MOVE@0` for slot 0's own sound) differ
  from an unfixed build's. ROUND_FIX_OWS_NOTES.md 6 measured it: a fixed and an unfixed client of the same protocol
  share an instance with equal net fingerprints, but the relay logs statehash mismatches and marks the instance's
  checkpoints suspect. 0.2.3 is published, so its clients are in players' hands: 0.2.4 raises the protocol, and the
  server's floor refuses 0.2.3 (section 4, D51a). The wire, the tick layout (3, `tick_state_version` 44003) and the
  snapshot (44) are unchanged; no rule asks for more.
- **LAN stays 45.** LAN sessions have no own windows (every sound's owner is -1, the original window, heard on both
  machines), and the instance's sounds keep the original's lock by the plain name, so the LAN simulation is the same as
  0.2.3's. Measured in section 3: the published 0.2.3 exe and the 0.2.4 build play LAN together in both roles, bit for
  bit as two 0.2.3 games.
- **Versions**: game 0.49.0 (versionCode 490000: the minor follows the protocol, RELEASE.md), DW4Online 0.2.4, schema
  14 (`git diff v0.2.1 HEAD -- server/DW4Online/sql` is empty; the last migration is `0014_reports.sql`): no migration.
- **Server values** (DEPLOY.md 9.6): `Play:MinimumProtocol` 53, `Play:CurrentProtocol` 53,
  `Play:MinimumClientVersion` "0.49.0", `Play:CurrentClientVersion` "0.49.0"; the way back: 0.2.3's 52, 52, "0.48.0",
  "0.48.0". Only the protocol constant, the version, the tests and the docs change on the server.
- **Where the bug came from**: round 63 (ef45412c, 31 October 2026) made the windows a member's own copies
  (`name@slot`), whose sound lookup missed the original's SE set. The first server release with it was DW4Online 0.1.4
  (04 November 2026, client protocol 46); the published 0.2.1 and 0.2.3 have it. Offline, local co-op, LAN and the
  online lobby (a hub: the original window) always had the sounds.

## 3. The LAN proof (0.2.3 against 0.2.4)

`lan24.sh`: two hidden, muted games on loopback (ports 61231-61234), idle priority; a direct dng101b1 start with
`--host` / `--join`, 2400 frames, the host's player 1 opens START at frame 900 and moves the cursor, opens a page and
closes it (`build/ows/repro/menu1.txt`, the fix round's LAN input), `DW4_TRACE_SOUND`, `DW4_TRACE_FINGERPRINT=60` and
the audio dump on both. `rel023` is `DW4_PC.exe` from the published `DW4_PC-0.2.3-windows-x64.zip` (SHA-256
`162f2b50...c542`, the manifest's `exe_sha256`; "DW4_PC 0.48.0, commit a5c9cc1f, online protocol 52" in its log),
`rel024` this round's Release build ("0.49.0, online protocol 53"). The sound lines are compared without the new
"owner" field of 0.2.4's trace.

| Run | Host / guest | Fingerprints (host, guest) | Sound lines | Audio (host, guest) |
| --- | --- | --- | --- | --- |
| r023 | 0.2.3 / 0.2.3 | 40 lines `4d17168b`, `4d17168b`, 0 differ | 52 `bffede72` both; 32 window sounds; 0 mix drops | `74784727`, `74784727` |
| h024g023 | 0.2.4 / 0.2.3 | the same | the same | the same |
| h023g024 | 0.2.3 / 0.2.4 | the same | the same | the same |
| r024 | 0.2.4 / 0.2.4 | the same | the same | the same |

Every run: "lan: playing as player 1 of 2" / "2 of 2", both exit 0, the last fingerprint [2400] `cba8128773cc91ce`
(random `20ae925e7128374f`) on all eight machines. LAN 45 stays: 0.2.3 and 0.2.4 play LAN games together.

## 4. Checks on the release candidate

On 9813ec66 and, after the Android fix, on cf114db5; hidden and muted (the audio checks write the mixer's output into
files), idle priority, one heavy step at a time behind the load gate (it never gave up; it held the steps while the
machine was busy with other work), at most two game processes at a time, `-j4`; local scripts in the worktree's
ignored `build/ows/i24` (`rc.sh` / `rc3.sh` and their steps, `lan24.sh`, `online.sh`, `srv.sh`, `apk.sh`, `pkg.ps1`,
`relcheck.ps1`, `dry.ps1`, `st/st_seq.sh`, `menu_run.sh`, `s2/rcscan.py`). The Release build `rel` was first built on
f017f5ca with the docs of 9813ec66 not yet committed (`git diff f017f5ca 9813ec66` touches docs only). After
cf114db5 `rel` and `dev` were built again (incrementally): their `dw4_game.exe` differ from 9813ec66's in 4 bytes each,
the link time stamp in the COFF header and in the debug directory, so the runs on 9813ec66's programs (st, the menu
scripts, LAN, the online scenarios) hold for cf114db5; ctest, det, the import, the package, the APK, PL1's repeat and
the server's tests ran on cf114db5 itself. The notes' commit after it changes this file only.

| Check | Result |
| --- | --- |
| builds | rel (Release, DEV=OFF) and dev (DEV=ON, tests) from empty trees: no errors, 137 / 150 warning lines (int-023's numbers); dev023 (a5c9cc1f by `git archive`, DEV=ON, `dw4_game` only: "0.48.0, online protocol 52") for D51a; the rebuilds after cf114db5: no errors |
| ctest | 74 of 74, on 9813ec66 and on cf114db5 (`sfp` with the fix's mixer tests, `online`, `tick_state`, `netplay`) |
| Python | `test_pal_map.py` 7, `test_ps2_pal_import.py` 18, `test_lang_rules.py` 13, `unittest discover -s tests` 58 (as `release.ps1` runs it), `unittest discover -s tools/online_test` 30, `test_run_verdicts.py`, `cli_tests.py`, `catalog_cli_tests.py`: OK |
| det | the det.sh pair (its script `newgame_dng101b1`, 6000 frames, one run after the other, muted) twice in English: 20 lines `4004f056`, audio `396cb219` in all four runs, math self-test passed, on 9813ec66 and again on cf114db5; the pair with *Deutsch (PAL)* (`DW4_LANGUAGE=de-pal`, the packs of the import below): the same in both runs |
| the import | the game's own import from the PS2 PAL image (`DW4_PAL_IMPORT`): de-pal 4545 rows (4377 official, 168 fan), es-pal 4328, it-pal 4400, 0 failed their hashes; `game.tsv` md5 `6f1d22c8` / `312893ea` / `50c49996`, int-023's. The first run (rc.sh) ended before the import did: without int-023's screenshot frames the 700 smoke-test frames ran unpaced in under a second (a fault of this round's script, not of the game); `rc3.sh` repeats int-023's run, the pictures deleted unseen |
| st | the save-state suite 17 of 17 identical after loading (English) |
| menu scripts | d1-d8 and e1: done, 0 failed expects each; the pictures deleted |
| LAN | section 3: 0.2.3 and 0.2.4 in both roles, bit for bit as two 0.2.3 games |
| server | restore from the global packages folder only (offline); unit tests 718 of 719 at the first run: `OnlineStoryQueueTests.Counter_only_revisions_are_written_at_most_once_per_interval` (expected 1 write, got 2), a wall-clock test (a 2 s interval, 100 ms and 700 ms waits) that ran while other programs loaded the machine; the file is unchanged since 57568ec3 and the server's code since 0.2.3 only in the protocol constant. The repeat on cf114db5: 719 of 719 |
| online | `run.py` against this worktree's server (WorldProtocol 53), own mysqld 3782, ports 61200-61239, loopback, hidden `DW4_ONLINE_DEV` clients of `dev` ("0.49.0, online protocol 53"), `DW4_TRACE_SOUND`: **OWS1** passed (a+b 3180 ticks equal, no statehash mismatch; each machine started both windows' 19 sounds, played its own member's 19 and left out the other's 19); **OWS2** passed (a alone: the lobby's window is the original's, owner -1; in the one-member instance its own window's 19 sounds, owner 0, all played, 0 left out); **J1** passed (b joins from a checkpoint, 3960 ticks equal); **PL1** failed at the first run and passed on the repeat (below); **ui newchars** (the character-save scenario) passed: a's uploads r1-r5 with the leaving save, b's r1-r3, the server returns both records |
| old client | **D51a** with `--capabilities old_client --old-game-exe` dev023: the 0.2.3 game ("0.48.0, online protocol 52") gets "Update required: the server needs a newer version of the game." and never enters the world, while a 0.49.0 client plays at home; `/api/v1/status` 200 with `"minimumProtocol": 53`. (A release build of 0.2.3 cannot reach a loopback server: the pins and the fixed endpoint; dev023 is the same code with `DW4_ONLINE_DEV`) |
| package | `package_windows.ps1 -Version 0.2.4 -NoPins` (clean tree, cf114db5): 17 files, the same names as the published 0.2.3 zip; `lang/pal_map.tsv`, `lang/de/game.tsv`, `language.ini`, `textures.tsv` byte for byte the committed files; no `-pal`; `README.md` and `docs/PLAYER_GUIDE.md` the commit's; `DW4_PC.exe`: "0.49.0" once, "0.48.0" never, the hint's bytes and the notice's title, no Data Overflow string |
| APK | Gradle debug arm64-v8a, offline, `GRADLE_USER_HOME` DW4_PC's own, 4 native jobs: on 9813ec66 **failed** (clang, cf114db5's reason); on cf114db5 built (25,702,081 bytes); assets exactly `lang/de/{game.tsv,language.ini,textures.tsv}` and `lang/pal_map.tsv`, the committed files byte for byte; versionCode 490000, versionName 0.49.0; `libmain.so` with 0.49.0, the hint's bytes, the notice's title, no Data Overflow string; the clang warnings the old ones (SDL's OpenSL and sensor, `u8path`, a switch, a format string, sndf.cpp's `bank`, from October) |
| release rules | `release.ps1`'s `Test-PackageFiles` / `Test-PackagedLanguage` and its asset list: the zip and the APK pass; a zip with another `lang/de/game.tsv`, one with `lang/de-pal/game.tsv` and one without the map are refused |
| dry run | `release.ps1 -DryRun -CompareWith <the main worktree's published 0.2.3 zip>` (every stream into a file), on cf114db5 with a clean tree and again on the notes' commit: every check ok, "Dry run: every check passed"; 0.49.0 / 490000, online 53 / LAN 45; **the previous release 0.2.3** (build 0, protocol 52, commit a5c9cc1f) found by itself in `dist/release/0.2.3/manifest.json` (this worktree's ignored copy of the published manifest, byte for byte); **protocol changed yes (52 -> 53)**; `DW4Online-0.2.4.zip`; the server values `Play:CurrentClientVersion` / `MinimumClientVersion` 0.49.0, `CurrentProtocol` / `MinimumProtocol` 53; the changelog's first line gets the run's date. With `-PreviousManifest` that manifest named: the same. (The zip comparison of `-CompareWith` runs in a real run's output step only; the package check above compared the names.) Before the notes were committed the run stopped at the clean-tree check only, as it should |

**PL1's first run.** Both clients stood still for up to 4.2 s at a time (exec max 4.1 s, backlogs 39 / 44; run.py's
own warning "wall-clock rules may have failed by the machine's load"; another program had started at that minute and
held the machine), and a's scripted presses in its own status window landed on other rows (Armor Slot and Sub Slot
instead of Weapon Slot), so the equip and the swap never happened: the expected texts, `arms w_dagger01` and a's
leaving upload were missing. The instance itself stayed equal (68 fingerprint ticks, 0 differ). The repeat on
cf114db5's dev build alone on the machine: passed (68 ticks, 0 differ; `w_dagger01` on both; the leaving upload checked
by the server's RecordValidator, nothing flagged). The fix touches no input or menu path; int-023 and the fix round
passed PL1 at the first run.

## 5. Not run, left

- No Thor, no emulator: the APK was only built and its content checked; no det on Android, no update test (0.2.4
  over 0.2.3 with the same key), no PC-Thor LAN, no listen on real speakers of two machines in one instance. These are
  the owner's device check (RELEASE.md 2 step 4, section 6 steps 2 and 4: before the publication).
- Not run: the online batches W*, S*, JR, D51b and the other J scenarios, the F1 picture comparison,
  `release.ps1 -TestSign`. (The server's integration tests ran after the review: section 7.)
- D51a's and D51b's descriptions still tell their round's story (release 0.2.1, protocols 50 / 51); their checks
  expect 53 now.
- Two failures under load, both passed on the repeat: PL1 (section 4) and the server's wall-clock test
  `Counter_only_revisions_are_written_at_most_once_per_interval`. Neither touches the fix; both are timing-bound.
- The GitHub release text: a draft in the worktree's ignored `build/ows/RELEASE_NOTES_0.2.4.md` (0.2.3's form), not
  committed; RELEASE.md step 4 names the run's `CHANGELOG_0.2.4.txt` as the release text, the draft is the shorter
  player version.
- `docs/changelog/0.2.4.txt` keeps the placeholder date: the real run writes the run's date into its first line.

## 6. The owner's next steps

In PowerShell, one command per line; the interactive runs need no redirection (the real run asks for the key's
password in the console).

1. **Sign** in the worktree of `int-024` (clean, `HEAD` the notes commit). The previous release 0.2.3 comes from
   `dist\release\0.2.3\manifest.json` (the copy of the published manifest; leave it there):

       powershell -ExecutionPolicy Bypass -File scripts\release.ps1 -DryRun -CompareWith <main worktree>\dist\release\0.2.3\DW4_PC-0.2.3-windows-x64.zip
       powershell -ExecutionPolicy Bypass -File scripts\release.ps1 -CompareWith <main worktree>\dist\release\0.2.3\DW4_PC-0.2.3-windows-x64.zip

   Output: `dist\release\0.2.4\` (the zip, its `.sha256`, the APK, `SHA256SUMS.txt`, `manifest.json`,
   `CHANGELOG_0.2.4.txt`) and the server's `DW4Online-0.2.4.zip`. The history as it is or squashed is the owner's
   decision before this step (the push publishes every commit since main).
2. **The Thor, offline and LAN** (RELEASE.md 2 step 4: before anything goes to the players; the server is still
   0.2.3's): `adb install -r dist\release\0.2.4\DW4_PC-0.2.4-android-arm64.apk` (or open the APK on the device), never
   uninstall: the same release key, the app's folder stays. Check that the files are still there (the disc copy, both
   save slots, the save states, the settings) and that the game plays; then LAN with the PC running the signed
   `DW4_PC-0.2.4-windows-x64.zip` of the same run (and, if wanted, with a 0.2.3 PC: LAN stays 45). The online part
   waits for step 3: the live 0.2.3 server admits protocol 52 only (its relay answers a 53 game with `ERR protocol`,
   the game says "The server runs another version of the game's online protocol (this game's is 53)"). A problem here
   stops the release: nothing is public and the server is untouched; the fix is a new commit and a new run of step 1.
3. **The server** (DEPLOY.md 8 and 9.6): note the four current values (0.2.3's 52, 52, "0.48.0", "0.48.0"); the
   backup; `Play:MinimumProtocol` / `CurrentProtocol` 53, `Play:MinimumClientVersion` / `CurrentClientVersion`
   "0.49.0"; `DW4Online-0.2.4.zip`; no migration (schema 14); `/api/v1/status` says `"minimumProtocol":53`. The way
   back: the four noted values and 0.2.3's server zip. From here until step 5 a 0.2.3 player gets "Update required"
   and finds no newer release: steps 4 and 5 follow at once.
4. **The online check**, right after the server update and before the publication, with the signed builds of step 1
   (the PC's zip of step 2, the Thor's installed APK): both in one instance of a field (not the lobby, whose windows
   are the original's). Each one's START menu (opening, the cursor, choosing, going back, closing) and the talk window
   of an NPC talk and of a map recorder sound on its own machine and not on the other. Not a failure: the map
   recorder's own opening and closing and the strike that starts a talk are the instance's sounds and play on both
   machines, as in 0.2.3 (docs/ROUND_FIX_OWS_NOTES.md 8, "Own talks"). A problem here: the way back of step 3, and
   nothing is public yet.
5. **Publish**, right after step 4: in the main worktree `git merge --ff-only int-024`, the tag `v0.2.4`, the push
   of `main` and the tag; copy `dist\release\0.2.4` of the `int-024` worktree into the main worktree's
   `dist\release\`. The GitHub release `v0.2.4`: the text `CHANGELOG_0.2.4.txt` or the draft; the assets the zip, its
   `.sha256`, the APK and `SHA256SUMS.txt` (not the server zip).

## 7. The review of the release candidate and its fixes

The review of b433271c had four findings; each was checked before anything changed, and all four are real. Two of
them are one defect (the device check's place). The fix is a120b348 (docs only) and this section; no code, script,
test or server file changed, so builds, ctest, det, the LAN proof and the online scenarios of section 4 stand.

| Finding | Checked | Fix |
| --- | --- | --- |
| The Thor's check came after the publication (section 6 had it as step 4, after step 3's tag, push and GitHub release), against RELEASE.md 2 step 4 ("before the clients go out ... a problem found here is fixed by a new commit and a new run before anything goes to the players"); the offered alternative "right after step 1" included the online part | real: before the server update a 0.2.4 game cannot play online. The live 0.2.3 server's relay takes only its own protocol (RelayHub's handshake: `protocol != Wire.WorldProtocol` answers `ERR protocol`), and the game shows "The server runs another version of the game's online protocol (this game's is 53)" (session.cpp). The arm64 code has run nowhere yet, so this check is the release's only test on real hardware and of the fix by ear | section 6: 1 sign; 2 the Thor's update (files kept), its play and LAN with the signed PC zip, while the server is still 0.2.3's; 3 the server; 4 the online check PC + Thor with the signed, unpublished builds; 5 the publication. A problem in 2 stops the release with nothing public and the server untouched, one in 4 takes step 3's way back. RELEASE.md's 0.2.4 line names the same order. (Reported twice by the review: both entries are this row) |
| The integration tests changed by 7dc8cfe6 (`Status_health_and_version_gate`: 52's login gets 426 `client_outdated`; `Enter_refuses_old_clients_maintenance_a_missing_relay_and_foreign_game_data`: 46-52 get 426 with `minimumProtocol` 53 at world/enter and at the login; `The_handshake_takes_only_world_tickets_at_the_worlds_protocol`: 48-52 get `ERR protocol` at the relay; `The_production_example_refuses_a_room_client`: the example's CurrentProtocol 53) were never built or run | real: section 4 ran the unit tests only, and `release.ps1` builds neither test project | run now (below): built without a warning, 155 passed, 3 skipped, 0 failed; the four tests above among the passed |
| The changelog, the GitHub draft, RELEASE.md, these notes (the introduction and section 6) and PLAYER_GUIDE.md counted the map recorder among the windows whose sounds only their member hears | real: the fix round measured otherwise (docs/ROUND_FIX_OWS_NOTES.md 8, "Own talks", and the ctest's `talk_sounds` in tests/online_tests.cpp): the talk window's sounds (`i_talkwn@N`, `i_talkky@N`, the portrait and the floor map copies) are the member's; the recorder's own WINDOW_OPEN2 / WINDOW_CLOSE2 (the model `n_recorder`) and the strike PC_SUBURI are the instance's and play on every machine, as in 0.2.3. The device check would have taken them for a failure | the texts name the talk window of an NPC talk or a map recorder and say that the recorder's own opening and closing and the strike that starts a talk stay everyone's: `docs/changelog/0.2.4.txt`, RELEASE.md 2 step 4, PLAYER_GUIDE.md (online play, "Menus do not pause"), these notes, the draft `build/ows/RELEASE_NOTES_0.2.4.md` (ignored). DEPLOY.md 9.6 and `WorldProtocol`'s comment speak of "the own windows" of talks and recorders, which is right as written: unchanged |

**Checks after the fix** (local scripts in `build/ows/i24`: `it.sh`, `pkg2.sh`, `relcheck_zip.ps1`; idle priority,
the load gate before each heavy step, which opened after 5 and 1 minutes):

- **The server's integration tests** (`it.sh`, on a120b348, the server's code that of b433271c): `dotnet test
  tests/DW4Online.Integration.Tests --no-restore` against an own mysqld on 3783 (its own data folder, loopback only,
  shut down by SQL SHUTDOWN afterwards), `DW4ONLINE_TEST_PORTS` 61200-61239, the test collections one after the other
  (40 ports: in parallel the suite once ran out of ports a minute old, ROUND_DET51_NOTES.md, the checks of stage 2):
  155 passed, 3 skipped (`EndToEndTests`: two need the built C++ WinHTTP client, one the certificate store; the
  same three as in the pause loadout's run), 0 failed, 3 min 9 s. The build of the three changed files: no warning,
  no error.
- **The package dry run** (`pkg2.sh`: `package_windows.ps1 -Version 0.2.4 -NoPins` from an empty tree, -j4, a clean
  a120b348): exit 0, 17 files, the names of cf114db5's package; only `docs/PLAYER_GUIDE.md` changed in size (72,883 ->
  73,020 bytes); `README.md` and `docs/PLAYER_GUIDE.md` the commit's bytes; `DW4_PC.exe` names 0.49.0 once and 0.48.0
  never. release.ps1's zip rules (`relcheck_zip.ps1`, section 4's `relcheck.ps1` without the APK): the zip passes, the
  wrong `game.tsv`, the `de-pal` pack and the zip without the map are refused. The APK was not built again: its
  assets are the language files only, which the fix does not touch.
- **`release.ps1 -DryRun`** (every stream into a file), with `-CompareWith` the published 0.2.3 zip, plain and with
  `-PreviousManifest`, on a120b348 and again on this section's commit: every check ok, "Dry run: every check passed";
  0.49.0 / 490000, online 53 / LAN 45, the previous release 0.2.3 (protocol 52, a5c9cc1f) from
  `dist/release/0.2.3/manifest.json`, protocol changed yes (52 -> 53), the changelog's first line gets the run's date.

**Left after the review**: the open points of section 5 (no Thor, no emulator; the batches W*, S*, JR, D51b, the other
J scenarios, the F1 comparison and `-TestSign` not run; D51a / D51b's descriptions; the two timing-bound failures that
passed on the repeat; the draft release text; the changelog's placeholder date), the integration tests excepted.
