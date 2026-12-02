# Round int-023 (pre-integration for 0.2.3): notes

Branch `int-023` from main c26a1f2c (game 0.47.0, online protocol 51, LAN protocol 44). The owner's decisions of
2 December 2026: release 0.2.2 is skipped (the draft signed from c26a1f2c is never published); the next release 0.2.3
is main with `feat-de-022` (the game's own PAL import), `remove-data-overflow` (Data Overflow removed) and
`feat-pause-loadout` (the pause menu's loadout, still being built; it comes later with the protocol bump to LAN 45 /
online 52 and the version bump). This round merges the first two only: no version bump, no changelog file for 0.2.3,
no protocol change. Nothing is pushed or merged into main. Section 7 is the next stage on the same branch: the merge of
`feat-pause-loadout`, tick layout 3, the hint's row, the versions 0.48.0 / 0.2.3 and the release candidate's checks.

## 1. What merged

| Commit | What |
| --- | --- |
| 49b15320 | `git merge --no-ff` of `remove-data-overflow` at e3f6cd72 (docs/ROUND_REMOVE_DO_NOTES.md): the run engine, its hooks, the host files, the F1 Gameplay tab, `--overflow-run`, the test variables, the tests, `dw4_overflow_probe` and the four Data Overflow docs removed; tick layout 2 writes the removed hitbox fields' bytes as constants (online 51 unchanged) |
| 57bcae70 | `git merge --no-ff` of `feat-de-022` at c84b8e82 (docs/L10N_PS2.md 8-10): the import of the official German, Spanish and Italian text from the player's own PS2 PAL disc (`src/i18n/pal_import.cpp`, `src/game/pal_import_job.cpp`), the map `data/lang/pal_map.tsv`, the F1 and console language rows, the first start's offer, the packaging rules |
| b78ff586 | docs: RELEASE.md's waiting items (section 2 below) |
| 7353a266 | docs: these notes; L10N_PS2.md 9's note on the tab count and its console picture |
| after it | docs: the review's fixes (section 6): the player docs name 0.2.3, the skipped 0.2.2 in the developer docs and RELEASE.md's run |

Both branches start at c26a1f2c, so each merge brought only its own commits (11 and 10).

## 2. Conflicts and how they were resolved

Git reported no conflict in either merge. Ten files were changed on both sides; each was read after the merge for
both sides' facts:

- **CMakeLists.txt**: remove-data-overflow took out the run engine's sources, the three test executables (15 test
  names) and `dw4_overflow_probe`, and the host files from `dw4_game`; feat-de-022 added `src/i18n/pal_import.cpp`
  to `dw4_engine`, `pal_import` to the engine test suites, `src/game/pal_import_job.cpp` to `dw4_game`, the
  `pal_import_job` test and the install rule (`pal_map.tsv` in, `*-pal` out). Different hunks; the result has no
  Data Overflow line and all PAL lines.
- **src/engine/online.cpp**: the `DW4_OVERFLOW*` names left the forbidden and the presentation lists;
  `DW4_PAL_IMPORT` / `DW4_PAL_DIR` joined the presentation list.
- **src/game/game_main.cpp**: the removal's hunks (meta file, run switch, lobby NPC, fades, the Gameplay tab,
  `--overflow-run`) and the import's (`offer_pal_import` at the first start's picker, `PalImportJob`, the paths,
  `DW4_PAL_IMPORT`, the language row's button and status, the outcome's poll) touch different places; the compiler
  checked the calls of both (no error, no new warning).
- The F1 pieces each came from one side only: the console's Gameplay one-shot (`console_menu.cpp`) and
  `Settings::overflow_npc` (settings) from the removal, the General page's import row (`console_pages.cpp`,
  `f1_actions.hpp`) from the import; Gradle, `cmake/copy_lang.cmake` and the package scripts from the import only.
- **Docs** (README, PLAYER_GUIDE, ANDROID, RELEASE, L10N, DEVELOPMENT, CONSOLE_MENU; SEAMLESS changed on one side
  only): separate hunks, both facts kept. README: the extras without Data Overflow, the German bullet with the PAL
  import, *Updating* keeps `data\` (the imported languages); PLAYER_GUIDE's file table: `saves\overflow.dat` left
  unused beside `data\lang\` (the imported languages); CONSOLE_MENU: the General row with the import, the P0 note
  "7 since Data Overflow's Gameplay tab was removed"; RELEASE: the package lists with `lang/pal_map.tsv` and the
  waiting section of the removal.

Changed by this round (docs only):

- **RELEASE.md 2, *Waiting for the next release notes***: the Data Overflow item's either/or ("if that release is
  0.2.2 itself ... if the signed 0.2.2 draft is published ...") is settled by the owner's decision: players update
  from 0.2.1 straight to 0.2.3, whose notes also carry `docs/changelog/0.2.2.txt`'s items without its Data Overflow
  item and words, and 0.2.3 raises the game's version above 0.47.0. A second item waits for the PAL import's line.
  `docs/changelog/0.2.2.txt` itself is unchanged (no changelog work in this round).
- **L10N_PS2.md 9**: its F1 picture record (eight tabs) says that the Gameplay tab is gone, and that its "console
  menu's General page" picture showed the Saves page: `DW4_MENU_TAB=General` is no one-shot name
  (`ConsoleMenu::opened` knows Settings, Controls, Saves, Online, Cheats, Achievements, Debug; Gameplay went with the
  removal), so the console menu opened on its default page. Section 4 compares the real General page.

**Nothing of feat-de-022 refers to Data Overflow.** Its own files (the PAL code and tests, `tools/l10n/`,
`scripts/lang_rules.ps1`, the package scripts, Gradle, the menu scripts d1, d3 and e1, L10N_PS2.md) name neither the
mode nor the Gameplay tab; its menu script steps (`expect focus general.pal_import` after `general.language`) are on
the console's General page, which never had a Gameplay entry. The removal's sweep
(`git grep -i -E 'data overflow|overflow_(run|host|lobby|profile|text|screens|driver|probe|director|rules)|OverflowRules|sim_ui|presentation_actor|SURVIVAL|DW4_OVERFLOW|port_hitbox|talk_box'`
outside docs/ROUND_*_NOTES.md and docs/changelog/) finds on the merged head the same 21 lines in the same files as
on remove-data-overflow alone (ANDROID.md's records, PLAYER_GUIDE.md's "left unused" lines, RELEASE.md's waiting
item, ROADMAP.md's record, two research notes' "survival", `campaign.cpp`'s story bot "Survival").

## 3. Protocols, versions, players' files

Unchanged: game 0.47.0, online protocol 51, snapshot 44, tick layout 2, LAN protocol 44, the server (schema 14).
Neither branch changes a protocol (ROUND_REMOVE_DO_NOTES.md 3; the PAL import is presentation only and keeps the
English text on the wire, L10N.md). Players' files stay as they are: `saves/overflow.dat` and its siblings and
`settings.ini`'s `[overflow]` are no longer touched; imported packs live in `data/lang/<code>-pal/` of the game's
folder, which no package carries and an update leaves alone. The official PAL text is never committed or packaged:
only `data/lang/pal_map.tsv` (places, positions and hashes) is, and the fan translation `data/lang/de/game.tsv`
ships as before.

## 4. Checks on the merged head

On 57bcae70's code (b78ff586, 7353a266 and the review fixes change docs only), hidden and muted, at idle priority, one heavy step at
a time behind the load gate (which never gave up), at most two game processes at a time; Release builds with MSVC
and Ninja, `-j4`; local scripts in the worktree's ignored `build/`.

| Check | Result |
| --- | --- |
| builds | rel (Release, DEV=OFF, no tests) and dev (DEV=ON, tests): no errors; 137 / 150 warning lines, as on remove-data-overflow alone (feat-de-022's 138 / 151 held the deleted `director.cpp`'s one); none in a file either branch changed |
| ctest | 73 of 73 passed (remove-data-overflow's 71 plus `pal_import` and `pal_import_job`) |
| Python | `test_pal_map.py` (7, with `DW4_L10N`: the game's import on the synthetic discs), `test_ps2_pal_import.py` (18), `test_lang_rules.py` (13): OK; `unittest discover -s tests` as release.ps1 runs it (52): OK; `test_run_verdicts.py`, `cli_tests.py`, `catalog_cli_tests.py`: exit 0 |
| det | the det.sh pair (`newgame_dng101b1`, 6,000 frames, `--mute`) twice in English: 20 fingerprint lines `4004f056`, audio `396cb219` in all four runs; the pair with *Deutsch (PAL)* (the packs imported below): the same in both runs |
| the import | the game's own import (`DW4_PAL_IMPORT`, the F1 Settings tab open) of the owner's PS2 PAL image, read in place, into a scratch folder: `de-pal` 4,544 rows (4,377 official, 167 fan), `es-pal` 4,328, `it-pal` 4,400, no hash failure, each "the map's reference file byte for byte"; md5 `7c652c81` / `312893ea` / `50c49996` as in L10N_PS2.md 9-10, `pal_map=bbc1176540af0239`. Refused with their sentences: a file of zeros, a CHD stand-in, the GameCube USA image, a folder. The same packs without `pal_map=` were named as imported by an earlier version (log, F1, console) |
| st | the save-state suite 17 of 17 identical after loading in English, and 17 of 17 with *Deutsch (PAL)* (4,544 texts, none rejected) |
| menu scripts | d1-d8 and e1 (console F1, hidden, muted, two at a time): done, 0 failed expects each (d1, d3 and e1 step over the import row); the General page script with the import row focused, with the new packs and with the outdated ones: 0 failed expects |
| F1 pictures | against main's rel (`DW4_PC.exe` of the 0.2.2 draft zip, built from c26a1f2c; it prints that commit): the eight old tabs and Settings at Graphics and Second screen and Online at LAN, at 100 % 1280x960 and 231 % 1920x1080, plus the console menu with `DW4_MENU_TAB=General` and `=Gameplay` (24 pictures each). Identical: 1 (console `General`: the default Saves page in both). The 14 pictures of Controls, Saves, Online, Cheats, Achievements, Debug and Online at LAN differ only inside the tab bar (7 tabs, no Gameplay); Settings by the tab bar and below the Language row (the import button and its line move the rest down); Graphics and Second screen by the scroll bar only (the page is one row longer); `DW4_MENU_TAB=Gameplay` shows the Settings tab now (byte for byte this build's Settings picture) and the console's Gameplay one-shot the default page (main: General). The real console General page (`DW4_MENU_TAB=Settings`) differs only below the Language row (the import row). Pictures looked at and deleted |
| LAN | two game processes on loopback each time. The menu scripts L3 / L4 (L3 hosts on 61048 from F1 while its run plays stag0101, L4 joins, the session plays from the title, L4 leaves after about 600 steps together, L3 plays on alone): this build with itself and main's rel as host with this build as guest: started as player 1 and 2 of 2, no desync, no failed expect. A command-line session in the story stage (`--host --players 2 --stage stag0101` / `--join 127.0.0.1`, 3,000 steps, fingerprints every 300): this build with itself and main's rel as host: both in stag0101, host's and guest's 11 fingerprint lines equal (the same md5 in both pairs), no desync |
| package | `scripts/package_windows.ps1 -NoPins` dry run (`-Version 0.2.3`, a clean checkout): 17 files, the 0.2.2 layout plus `lang/pal_map.tsv`; `lang/pal_map.tsv` and `lang/de/game.tsv`, `language.ini`, `textures.tsv` byte for byte the committed files; no `<code>-pal`, no Data Overflow file; README.md and PLAYER_GUIDE.md name `saves/overflow.dat` / `[overflow]` only as left unused and describe the import. `DW4_PC.exe` holds none of "Data Overflow", "Simulator Keeper", "overflow.dat", "DW4_OVERFLOW", "overflow-run", "Sim Bits", "Plug Lab", "Show the simulator NPC" (main's rel: 43 hits) |
| APK | Gradle debug arm64-v8a, offline, 4 native jobs: builds; assets exactly `lang/de/game.tsv`, `language.ini`, `textures.tsv` and `lang/pal_map.tsv` (the committed files byte for byte), no `-pal`, no Data Overflow string in `libmain.so`. One new clang warning from feat-de-022: `std::filesystem::u8path` is deprecated in `DW4_PAL_DIR`'s test-run line, the form of `DW4_LANG_DIR`'s line before it; the others are in code neither branch changed |
| release rules | `release.ps1`'s own `Test-PackageFiles` / `Test-PackagedLanguage` (taken from the script) and its list of the APK's assets: the zip and the APK pass; refused: a zip with another `lang/de/game.tsv`, one with `lang/de-pal/game.tsv` beside the committed files (a stand-in text) and one without the map |

## 5. Not run

- The import on the Android emulator or a device (L10N_PS2.md 10 names the same gap), det on Android, the Thor.
- An online loopback run (the server and the online format are unchanged; ROUND_REMOVE_DO_NOTES.md 3 holds the
  tick state's byte check, which the removal's C5 made).
- `pal_map.py` again on the owner's disc (the map is feat-de-022's committed file; the import's md5 shows it unchanged
  in use), the Deutsch (PAL) screenshot tour of L10N_PS2.md 9 and `release.ps1 -DryRun`.

## 6. The review of int-023 and its fixes

The review of 7353a266 made four findings, all about the skipped 0.2.2 in the docs. Each was verified before the fix;
all four are real (the fourth in part, see there). The fixes change docs only: no code, no script, no version, no
protocol.

| Finding | Verified | Fix |
| --- | --- | --- |
| 1. The player docs the zip carries (README.md, docs/PLAYER_GUIDE.md: CMakeLists.txt's `install(FILES)`) present 0.2.2 as a published release ("since release 0.2.2, Android", "0.2.2 brings the German translation", "0.2.2 changed how the game computes its math", "released with 0.2.2"), and neither RELEASE.md's waiting items nor these notes said that they must name 0.2.3 | Yes: README.md 39, 132, 150 and PLAYER_GUIDE.md 11, 465, 955; developer docs alike (ANDROID.md's release record and "Release signing and the players", L10N.md 12 / 59 / 230, CONSOLE_MENU.md's d8 line, LOCALIZATION.md, L10N_PS2.md 9, DEVELOPMENT.md "Release packages", RELEASE.md's table, its first release-signed APK paragraph and section 4 step 5, which the README sends players to) | The six player lines and RELEASE.md section 4 step 5 name 0.2.3. The developer docs keep what happened on 0.2.2 and say that its signed draft was never published and 0.2.3 is the first published release with it; a paragraph under RELEASE.md's table says what "from 0.2.2" means for players. Round records (docs/ROUND_*_NOTES.md, `docs/changelog/0.2.2.txt`, ANDROID.md's phase F list, SEAMLESS.md) stay as written. RELEASE.md's Data Overflow waiting item says the player docs name 0.2.3 already and that the release-number lines (step 4 and the server values with protocol 51, DEPLOY.md 9.4) change with the protocol bump to 52 |
| 2. PLAYER_GUIDE.md's file table and RELEASE.md's example notes line name `overflow.dat.economy1`, which only 0.2.2's Plug Lab recount writes | Yes: a3b935af (the recount) is not an ancestor of v0.2.1 (`git merge-base --is-ancestor`); v0.2.1's `overflow_profile.cpp` writes `overflow.dat`, `.bak` and `.damaged` only (and the atomic write's temporary file); `git grep economy1 v0.2.1 -- src` finds nothing, c26a1f2c two lines | The file table reads `(.bak, .damaged)`; the example line "(with its .bak, and a .damaged copy if there is one)"; the waiting item says no notes line names a file only the draft wrote |
| 3. README.md's PAL bullet links `docs/L10N_PS2.md` relatively, a file the zip does not carry | Yes: the only relative README link out of the package layout; every other developer doc is an absolute GitHub link | An absolute link like the others (`.../blob/main/docs/L10N_PS2.md`, on main since before c26a1f2c) |
| 4. `release.ps1` takes the newest `manifest.json` below its release in `dist/release/` as the previous release; a checkout that keeps the 0.2.2 draft's folder there would make a 0.2.3 run compare with the draft; RELEASE.md did not say to move it | Yes, by running release.ps1's own lines (cut from the script's text) read only: on a `dist/release/` with the draft's manifest, a 0.2.3 run takes 0.2.2 / c26a1f2c / protocol 51 as its previous release, and that manifest wins over `-PreviousProtocol 50`; on an empty folder: none, protocol 50. So `previous_release`, the zip comparison and the fallback notes' commit list would name the draft. Not so: `-UpdateTest` reads nothing from `dist/release/` (it updates whatever APK its device has installed), and the server values come out the same (protocol 52 differs from 50 and 51 alike: the minimum client version is the new game version) | RELEASE.md step 2 and its parameter table: `-PreviousProtocol 50` for 0.2.3 as well (0.2.1 has no manifest), and before the 0.2.3 run the draft's folder leaves `dist/release/` (keeping or deleting it is the owner's choice), or the run uses a worktree without it; the table marks 0.2.2 as not published; the waiting item points to step 2. `release.ps1` is unchanged |

Checks (docs only, so no build, no game process and no package run: the zip installs README.md and PLAYER_GUIDE.md
byte for byte, and section 4's package dry run holds for the rest):

- A local check of the packaged docs (README.md, docs/PLAYER_GUIDE.md, THIRD_PARTY_NOTICES.md): no "0.2.2", no
  "economy1", `package_windows.ps1`'s profile-folder rule (ASCII and UTF-16 views), every relative link inside the
  package layout, and every link to the repository's docs to an existing file and heading. On 7353a266 it reports
  exactly the findings' eight lines (README.md 39, 70, 132, 150; PLAYER_GUIDE.md 11, 89, 465, 955); on the fixes' commit
  none.
- release.ps1's choice of the previous release, as in finding 4.
- `git grep` of "0.2.2" outside the round notes, the changelog and the release-notes test: what is left names the draft
  as such, a round's record, the server's current version (`Directory.Build.props`, DEPLOY.md: the bump's lines) or
  `tools/menu/scripts/d8_touch_fixes.txt`'s comment (a test script, left as it is).

Not run for the fixes: the package dry run and `release.ps1 -DryRun` (section 5).

## 7. The release candidate 0.2.3 (feat-pause-loadout merged, tick layout 3, 0.48.0 / 0.2.3)

The same day, on `int-023` at aadd6e15: `feat-pause-loadout` at dc3083d2 (docs/ROUND_PAUSE_LOADOUT_NOTES.md; LAN 45,
online 52, the server's WorldProtocol 52) merged, Data Overflow's tick-state bytes dropped, the hint's row carried into
the translators' catalog and the PAL map, the versions and the release docs. Nothing is pushed, merged into main or
signed; the owner signs (7.8).

### 7.1 Commits

| Commit | What |
| --- | --- |
| ae801dc2 | `git merge --no-ff` of `feat-pause-loadout` (dc3083d2): its 21 commits (7.2) |
| 0c4c1b71 | engine: tick layout 3 without the removed hitbox fields' constant bytes (7.3) |
| 152b4c4b | l10n: `data/lang/pal_map.tsv` made again for the fan file with the hint's row (7.4) |
| cc6e657a | `release.ps1`: a release that was never published is never the previous one; `docs/changelog/0.2.2.txt` marked (7.6) |
| 0c85d08c | the release commit: game 0.48.0, DW4Online 0.2.3, `docs/changelog/0.2.3.txt`, RELEASE / DEPLOY / ANDROID / PLAYER_GUIDE / DEVELOPMENT (7.5, 7.6) |
| dd55e37c | `release.ps1`: one "previous release" line when `-PreviousManifest` names an unpublished release (the dry run's finding, 7.7) |
| after it | these notes; L10N_PS2.md 8's md5 of the new import |

### 7.2 The merge

Git stopped on three files; every other file both sides changed merged cleanly and was read for both sides' facts.

- **src/game/game_main.cpp**: the port events' collect expression. The removal had taken
  `overflow_lobby.wants_port_events()` out, the pause loadout added `|| !options.smoke_frames` (the full-folder notice,
  ROUND_PAUSE_LOADOUT_NOTES.md 4.4): the result keeps the notice's term and no Data Overflow part. The pause loadout's
  other hunks (`folder_notice.hpp`, the refused pickup's toast) merged as they were.
- **docs/RELEASE.md**: the table kept the unpublished 0.2.2 row and its paragraph and got the 0.2.3 row; *Waiting for the
  next release notes* kept the Data Overflow, PAL import and pause loadout items (all three went into the notes in
  0c85d08c, 7.6).
- **docs/PLAYER_GUIDE.md**: the Android line names 0.2.3 (int-023's review) and "since LAN version 44" (the pause
  loadout's: this release plays 45).
- Merged without a stop: CMakeLists.txt (the `pause_loadout` test beside the PAL tests), `data/lang/de/game.tsv` (the
  pre-merge file plus the hint's row `3d746c6d9dab9278`: the branch's file byte for byte), SEAMLESS, DEPLOY (9.5), the
  server's README and production example (52), ANDROID, DEVELOPMENT, L10N. Nothing of the pause loadout refers to Data
  Overflow; the removal's `git grep` sweep finds only the lines section 2 names and the new tick layout comments.

### 7.3 Tick layout 3 (online protocol 52)

`remove-data-overflow` kept layout 2 for protocol 51 (ROUND_REMOVE_DO_NOTES.md 3, option A): 26 constant bytes per
MODELCTRL hitbox and an empty second box list per model RAM, written and checked through `TickArchive::same`. 0.2.3 goes
to protocol 52 anyway, so 0c4c1b71 drops them: `kTickLayout` 3 (`tick_state.cpp`, the rule "the snapshot's version
times 1000 plus the layout"), `tick_state_version()` 44003. The snapshot version stays 44: the snapshot's bytes
(`save_state.cpp`) are untouched, as by the three merged branches (a save state of 0.2.1 loads; ANDROID.md's det51 rule
"the state format and `kSnapshotVersion` are unchanged"). The writer and the reader lose the same calls, so the state
applied is the same as with layout 2; only the constant bytes are gone (the largest state of the tests about 1.3 MB).
A layout 2 checkpoint is refused in the header ("a tick state of another version", CHECKPOINT_BAD reason version);
protocol 51 clients cannot reach a 52 relay anyway.

- **Tests**: `tick_state_tests` checks the version (44003), that a header of this layout decodes and that one of layout 2
  or 4 is refused in the header. The whole test (dev, game data): 155 checks, 0 failures: seven scenarios with 313
  states (all idempotent), 309 divergence trials equal, 31 rebuilds equal to the end of their runs (up to 3,688 steps),
  the classic joiner equal at 36 states, the stage change restore at 3.
- **Peers and joiners at 52** (online, 7.7): J1 (a joiner from a checkpoint) passed; PL1J, a local variant of PL1 with
  a joiner (b joins a's instance from a checkpoint taken after a's equip and swap), passed; JR passed on its repeat
  (its first run's checkpoint resync parted, 7.7). ctest `online` (scenario 6b's joiner after the swap) passed.
- Docs: SEAMLESS.md 6.13 ("Versioning": how the version is made, layouts 2 and 3), `online_run.hpp`'s protocol 52 note.

### 7.4 The hint's row: the translators' catalog and the PAL import

- **The local full catalog** (the main worktree's `local/lang/de/game.tsv`, git-ignored): one row appended,
  `Select an Item.   {Y} Equip` / `Wähle ein Item.   {Y} Ausrüsten` with a notes cell (a port text outside the corpus);
  the 690,395 bytes before it are byte for byte the old file (md5 `b96952d3` before, `7a4ead56` after;
  `game_fan.tsv` beside it untouched). `dw4_l10n ship` with the ship glossary: the catalog without the row gives the
  pre-merge `data/lang/de/game.tsv`, with the row the merged one, each byte for byte (4,515 and 4,516 rows, 0 rejected).
- **The PAL map**: the map's rules (L10N_PS2.md 8) say it follows the shipped fan file and is made again after a new
  `data/lang/de/game.tsv`. `tools/l10n/pal_map.py` on the owner's PS2 PAL image (read in place; the corpus, overrides
  and glossary of feat-de-022's run): with the pre-merge fan file the committed map byte for byte (the inputs are the
  same); with the merged one a map that differs only by the `fan` line (`16019b14...`), the German `language` line (4,545
  rows) and one `fan` row for `3d746c6d9dab9278` at the German rows' end. German: the hint is a fan row (the disc has no
  such text); Spanish and Italian: English, as every text their disc lacks (their lines unchanged). The tool's replay
  gives each catalog byte for byte. `pal_map=60d094d2cfc9db26` since then.
- **The game's own import** (`DW4_PAL_IMPORT`, the release candidate's rel build): `de-pal` 4,545 rows (4,377 official,
  168 fan), `es-pal` 4,328, `it-pal` 4,400, 0 hash failures, each "the map's reference file byte for byte" and `cmp`-equal
  to the tool's file: md5 **`6f1d22c8`** / `312893ea` / `50c49996` (German new; Spanish and Italian as before). Refused
  with their sentences: a file of zeros, a CHD stand-in, the GameCube image, a folder; the same packs without `pal_map=`
  were named as imported by an earlier version.

### 7.5 Versions (RELEASE.md 2 step 1, ANDROID.md "Version", the preflight's checks)

| What | Value | Where |
| --- | --- | --- |
| game | 0.48.0 | `CMakeLists.txt` `project(DW4_PC VERSION 0.48.0)`, the only place |
| Android | versionCode 480000, versionName 0.48.0 | computed by `android/app/build.gradle` from CMake (its comment names 480000) |
| release number, server | 0.2.3 | `server/DW4Online/Directory.Build.props` |
| online protocol | 52 | `kOnlineProtocol` (the pause loadout), the server's `WorldProtocol.Version` 52 |
| LAN protocol | 45 | `netplay.cpp` `kProtocol` (the pause loadout) |
| snapshot | 44 (unchanged) | `kSnapshotVersion`; the tick state 44003 (7.3) |
| schema | 14 (unchanged) | no SQL file since 0014 (`git diff v0.2.1 HEAD -- server/DW4Online/sql` is empty): no migration |

`release.ps1 -DryRun` checks them (7.7): VERSION 0.48.0 and versionCode 480000, release number 0.2.3, online 52 and the
relay's 52, LAN 45, the server values `Play:CurrentClientVersion` / `MinimumClientVersion` "0.48.0" and
`Play:CurrentProtocol` / `MinimumProtocol` 52 (the protocol changed: 50 -> 52).

### 7.6 Changelog, docs and the previous release

- `docs/changelog/0.2.3.txt` (the placeholder date, which the run replaces): what players get since 0.2.1: the items of
  `0.2.2.txt` without Data Overflow (Android with the test-build move, without "Data Overflow" in its file list; PCs and
  Android together; the LAN page; the German fan translation; save states of 0.2.1), the online character's lost-answer
  fixes of int-022 (6752dea8, a93a6a5d, 32625eff), the PAL import, the pause loadout (Weapon Slot, quick equip, the disks'
  Break, the full-folder notice, the Commander Room's help), Data Overflow removed with its files left unused.
- `docs/changelog/0.2.2.txt`: "NEVER RELEASED: ..." as its second line. The release tooling's test wants the first line
  in the form `Changelog (...) - DW4_PC 0.2.2` (`test_the_committed_draft_has_the_form`), so the mark stands right under it.
- **The previous release**: `release.ps1` took the newest `manifest.json` below its release in `dist/release/`; in the
  main worktree that is the unpublished 0.2.2 draft, which then won over `-PreviousProtocol 50` (finding 4 of section 6).
  cc6e657a solves it in the script instead of a step around the folder: `$neverPublished = @('0.2.2')`; such a manifest
  is skipped there (the preflight's line says so) and `-PreviousManifest` may not name one (a FAIL). The draft's folder
  stays where it is. `tests/test_release_notes.py`: the script's own lines on made-up `dist/release` folders (only the
  draft: none and protocol 50; 0.2.1 and the draft: 0.2.1; 0.2.4 with 0.2.3 and the draft: 0.2.3; the draft named by
  hand: refused) and every listed release marked in its notes; the five new tests fail on the script before cc6e657a.
  On the main worktree's real `dist/release` (read only, the script's lines as in section 6): previous none, protocol
  50, skipped 0.2.2; the draft's 7 files untouched.
- RELEASE.md: the numbers (0.48.0 / 480000 / 0.2.3 and the snapshot and tick-state versions), the table, the waiting
  items moved, step 2 (the draft's folder stays; `-CompareWith` the main worktree's 0.2.1 zip), step 4 and the server
  values for 0.2.3, the parameter table. DEPLOY.md: 9.4 says that no server ran protocol 51 (0.2.2 never published);
  9.5 is DW4Online 0.2.3, from 0.2.1's protocol 50 to 52 in one update with the client version settings "0.48.0" and the
  way back to 0.2.1's values; the protocol, rollback and migration lists. ANDROID.md (the version, release 0.2.3 and the
  Thor's one-time move), PLAYER_GUIDE.md (test-build owners), DEVELOPMENT.md (the versions); README.md already had the
  test-build move for 0.2.3 (section 6).
- The GitHub release body: a draft in the worktree's ignored `build/i23/RELEASE_NOTES_0.2.3.md` (the 0.2.1 one's form;
  the website address left as the placeholder `WEBSITE_ADDRESS_HERE`), not committed. RELEASE.md step 4 names the run's
  `CHANGELOG_0.2.3.txt` as the release text; the draft is the shorter player version if the owner prefers it.

### 7.7 Checks on the release candidate

On 0c85d08c (dd55e37c changes `release.ps1`'s message and its test only; the dry runs and the Python tests ran on it
again), hidden and muted, idle priority, one heavy step at a time behind the load gate (it never gave up), at most two
game processes at a time; Release builds with MSVC and Ninja, `-j4`; local scripts in the worktree's ignored `build/i23`
(`rc.sh` / `rc2.sh` steps, `walk/walks.sh`, `lan.sh`, `srv.sh`, `online.sh`, `dry.ps1`, `s2/rcscan.py`).

| Check | Result |
| --- | --- |
| builds | rel (Release, DEV=OFF) and dev (DEV=ON, tests) from empty trees: no errors; 137 / 150 warning lines, as before the merge |
| ctest | 74 of 74 (int-023's 73 plus `pause_loadout`); `tick_state` alone: 7.3 |
| Python | `test_pal_map.py` 7 (with `DW4_L10N`), `test_ps2_pal_import.py` 18, `test_lang_rules.py` 13, `unittest discover -s tests` 57 (with the release notes' 13), `unittest discover -s tools/online_test` 30, `test_run_verdicts.py`, `cli_tests.py`, `catalog_cli_tests.py`: OK |
| det | the det.sh pair twice in English: 20 lines `4004f056`, audio `396cb219` in all four runs, math self-test passed; the pair with *Deutsch (PAL)* (the packs of 7.4): the same in both runs |
| the import | 7.4: the game's import byte for byte as `pal_map.py`, md5 `6f1d22c8` / `312893ea` / `50c49996`; the four refusals and the outdated note |
| st | the save-state suite 17 of 17 identical after loading in English, 17 of 17 with *Deutsch (PAL)* ("4545 texts, 0 rejected") |
| menu scripts | d1-d8 and e1 (console F1, Android's rules): done, 0 failed expects each; the General page script with the import row (new and outdated packs): 0 failed expects |
| pause-loadout walks | `rel`, no pictures, traces against the pause-loadout round's runs: Weapon Slot 839 lines, disk Break 346, quick equip 565 (English) and 669 (German, misses empty, "4516 texts, 0 rejected"): 0 differing lines each; `player 0 arms w_axe01` at 2,321; the Digi-Lab: fingerprints 75 lines `b89c75d4`, texts 316 lines `c65519db` (the c26a1f2c baseline) |
| LAN | two hidden `rel` games on loopback (ports 61230-61232), the host's player 1 plays the walk: equip into socket 3 and the swap 1 <-> 3 mid-stage, Remove, the refusal: guest player 2 of 2, 68 fingerprint lines equal (md5 `729379e4`, the pause-loadout round's), 839 trace lines equal, `player 0 arms w_axe01` at 2,324 on both, no desync; the quick equip (58 / 565 lines equal) and the disks' Break (50 / 346) likewise. The guest's picture (Agumon with the axe) looked at and deleted |
| server | restore from the global packages folder only (offline); unit tests 719 of 719 |
| online | `run.py` against this worktree's server (WorldProtocol 52, built `--no-restore`), own mysqld 3779, ports 61200-61239, loopback, hidden `DW4_ONLINE_DEV` clients of `dev` ("online protocol 52", 0.48.0): **PL1** passed (68 ticks compared, 0 differ; `player 0 arms w_dagger01` on both; a's leaving upload revision 2; no character flagged, no audit warning; b's picture: a's Veemon with the dagger, looked at and deleted); **J1** passed (b joins from a checkpoint, READY checked, 3,960 ticks equal); **PL1J** (local, not committed: PL1 with a joiner) passed: a swapped at solo tick 3,166, the checkpoint at 4,802, b joined from it (READY checked at 4,816), 7,020 ticks equal; **JR** failed once, passed on the repeat (below); **ui newchars** (the character-save scenario of int-022) passed: a's uploads r1-r5 with the leaving save, b's r1-r3, no conflict |
| package | `package_windows.ps1 -Version 0.2.3 -NoPins` (clean tree): 17 files; `lang/pal_map.tsv`, `lang/de/game.tsv`, `language.ini`, `textures.tsv` byte for byte the committed files; no `-pal`, no Data Overflow file; `DW4_PC.exe`: "0.48.0" once, "0.47.0" never, the hint's bytes and the notice's title, no Data Overflow string |
| APK | Gradle debug arm64-v8a, offline, 4 native jobs: built (25,674,889 bytes); assets exactly `lang/de/{game.tsv,language.ini,textures.tsv}` and `lang/pal_map.tsv`, the committed files byte for byte; `libmain.so` with 0.48.0, the hint's bytes, the notice's title, no Data Overflow string; the clang warnings the old ones (SDL's OpenSL, `u8path`, a switch) |
| release rules | `release.ps1`'s own `Test-PackageFiles` / `Test-PackagedLanguage` and its asset list: the zip and the APK pass; a zip with another `lang/de/game.tsv`, one with `lang/de-pal/game.tsv` and one without the map are refused |
| dry run | `release.ps1 -DryRun -PreviousProtocol 50 -CompareWith <the main worktree's 0.2.1 zip>` (every stream into a file): every check ok, "Dry run: every check passed"; commit dd55e37c, 0.48.0 / 480000, online 52 / LAN 45, previous none (protocol 50), protocol changed 50 -> 52, `DW4Online-0.2.3.zip`, the server values above, the changelog's first line. With `-PreviousManifest` the draft's manifest: one FAIL "names release 0.2.2, which was never published" |

**JR's first run.** The checkpoint resync after the test hook's desync (b at tick 2,500): the relay sent b the
checkpoint of tick 1,800, b rebuilt and replayed 721 ticks to its READY at 2,520 (which does not judge), and at 2,580 b
parted again; the relay marked the checkpoint path suspect (`desync_rebuilt`), resynced b the classic way (READY at
3,180) and both were equal for the 4,020 ticks after it. The scenario fails on the STATEHASH mismatch at 3,000, which
fell between the two resyncs. The repeat with the same build passed (READY at 2,520, one differing tick), as JR did in
int-022, where it passed at its first run: this is the first JR failure seen (section 8.1, finding 4). The two runs
differ in their play (another state size at 1,800, 80 against 47 fight and drop lines in b's log); a state that the
checkpoint does not carry in some fights or drops would explain it, as round 021's W5s ("the checkpoint rebuild's
STATEHASH gap ... repeat passed") was explained, but nothing measured shows it, and the merged branches are not ruled
out by a run. Not tick layout 3 by reading: its reader and writer lose the same constant bytes and apply the same
values; J1, PL1J and the ctest rebuilds pass. Players would see "Lost sync with the group - catching up again..." once
more and play on equal. Left open (7.9; four more runs in 8.3).

Pictures: the LAN guest's, PL1's, two of the import and console runs, one of `ui newchars` looked at; all deleted.

### 7.8 The owner's next steps

Replaced by 8.4 after the review (the Thor before anything is published, no online round on its test build, the shell).

1. **Sign**, in the worktree of `int-023` (clean, `HEAD` the notes commit after dd55e37c), with the
   history as it is or squashed first (RELEASE.md 2: the push publishes every commit since main):
   `powershell -ExecutionPolicy Bypass -File scripts\release.ps1 -DryRun -PreviousProtocol 50`, then the same without
   `-DryRun` (optionally `-CompareWith` the main worktree's `dist\DW4_PC-0.2.1-windows-x64.zip`); it asks for the key's
   password. Output `dist\release\0.2.3\` of this worktree.
2. Main: `git merge --ff-only int-023`, the tag `v0.2.3`, the push; copy `dist\release\0.2.3` to the main worktree's
   `dist\release\` (the 0.2.2 draft's folder stays; the script skips it).
3. The server (DEPLOY.md 8, 9.4, 9.5): backup, `Play:MinimumProtocol` / `CurrentProtocol` 52 and
   `Play:CurrentClientVersion` / `MinimumClientVersion` "0.48.0" (note 0.2.1's values first), `DW4Online-0.2.3.zip`,
   `/api/v1/status` `"minimumProtocol":52`; only then the clients.
4. The GitHub release `v0.2.3`: `CHANGELOG_0.2.3.txt` (or the draft of 7.6), the zip, its `.sha256`, the APK,
   `SHA256SUMS.txt`.
5. The Thor: once from the debug test build to the release APK (RELEASE.md 4, README *Android*): backup with `adb pull`,
   a disc image in `Download/`, uninstall (keep no data), install the release APK, first start, the files back without
   `lang/de/game.tsv`, log in again; then ROUND_PAUSE_LOADOUT_NOTES.md 6.4's list on the device.

### 7.9 Not run, left

- No Thor, no emulator: the APK only built and its content checked; no det on Android, no update test, no import on
  Android; no PC-Thor LAN.
- The server's integration tests (the server changed only its version number since the pause loadout's 155 passed),
  the online batches W*, S*, D51a / D51b and the other J scenarios, the F1 picture comparison, mixed LAN with older
  builds (the pause loadout round's), `release.ps1 -TestSign`.
- JR's first failure (7.7): an occasional checkpoint resync that parts again; worth a look with the tick-state diff
  (`DW4_TRACE_TICKSTATE_DUMP`, `tools/online/tickstate_diff.py`) in a round of its own (8.3: four more runs passed).
- `tools/online_test/scenarios/D51a` / `D51b` comments still say "this build (protocol 51)" (scripts the round did not
  run; their expectations are 52 since the pause loadout).

## 8. The review of the release candidate and its fixes

The review of e5790c78 made ten findings; two pairs name the same defect (3 and 5: `SHA256SUMS.txt`; 1 and 8: the
online round before a test build's uninstall), and two concern the integration report's owner steps rather than a file
(8 and 9; 8.4 replaces them). Each was checked against the code, the tags and the docs before the fix. Nine are right;
finding 4 is right in what it says about the notes, and its suspicion (a cause in the merged branches) stays open (8.3).

### 8.1 The findings and their fixes

| Finding | Verified | Fix |
| --- | --- | --- |
| 1, 8. README.md and RELEASE.md 4 step 1 (and 7.8 step 5) ask to play online once before a test build's uninstall, so nothing waits to go up; the Thor's build cannot reach the live server at any point | Yes. Android reaches the server only since online protocol 51 (ANDROID.md "The online transport": before it, "no way to reach the DW4Online server at all"); v0.2.1's relay answers every handshake whose protocol is not its own 50 `ERR protocol` (`RelayHub.cs`, `protocol != Wire.WorldProtocol`); after the server update the version gate refuses protocol 51 and the game 0.47.0 (`VersionGate.cs`, 426, "Update required"). One detail the review did not name: v0.2.1's HTTP gate is a floor only, so the Thor's 0.47.0 TEST APK (protocol 51, the server's pins) can log in there and use the cloud backup; but online unlocks come only from rooms (`online_achievements.hpp`) and the online character's saves go up at room entries (SEAMLESS.md), which the relay refuses, so nothing of it waits | README.md step 1 without the online round (no test build could play on the online server, so nothing waits) and step 5 without "unsent online unlocks"; RELEASE.md 4 step 1: why a test build before 0.2.3 has nothing waiting and cannot play online before the uninstall, and that only a later debug build (0.48.0 or newer, with the pins) that played on the public server plays once more first; the GitHub draft's test-build line likewise; 8.4 replaces 7.8 step 5 |
| 2. DEPLOY.md 8's rollback after a protocol raise names only the two protocol settings; 9.5 (four values) is right | Yes. v0.2.1's `VersionGate.Check` compares `Play:MinimumClientVersion` with the client's version (the file is unchanged since v0.2.1); a "0.48.0" left in the file answers every 0.2.1 client (0.46.0) 426 | Section 8's paragraph: the client versions back to the old release's values as well (note all four before the update), what a left "0.48.0" does, and `/api/v1/status`'s `client` block (`minimumVersion`, `currentVersion`, v0.2.1's `StatusEndpoints.cs`) to check |
| 3, 5. `SHA256SUMS.txt` always carries the server zip's line, but the GitHub release's assets (RELEASE.md 2 step 4) are the zip, its `.sha256`, the APK and `SHA256SUMS.txt`: `sha256sum -c` beside the downloads fails ("FAILED open or read", exit 1) | Yes: `if ($serverInfo) { $sums += ... }` in `release.ps1`; the unpublished 0.2.2 draft's `SHA256SUMS.txt` (the main worktree, read only) has the third line | At the root, in the script, not by a step around it (the owner signs from the new head anyway): `SHA256SUMS.txt` names the zip and the APK only; the server zip's SHA-256 stays in `manifest.json` (`server.package`) and in the changelog's file list, whose line now reads "Server (the server operator's package, not a download for players): ...". Test `test_the_sums_name_the_players_downloads_only` (`tests/test_release_notes.py`: the script's own lines on made-up packages with the server zip beside them; exactly the two lines, LF ends, every line checkable beside the downloads); it fails on the script before the fix. RELEASE.md step 4 and the file table, the script's head comment; the GitHub draft names the check |
| 4. 7.7 files JR's first failure under round 021's W5s, "as in int-022"; but int-022's JR passed at its first run, and no online loopback ran between int-022 and this candidate: the first JR failure seen, with the merged branches not ruled out | Right about the notes: int-022's join set passed 8 of 8 at the first run (ROUND_INT_022_NOTES.md 4), and section 5 of these notes ran no online loopback; "the class of W5s" was an argument, not a measurement. (7.7's "as in int-022" meant the repeat's pass, not a failure there.) The cause is not known | No code change (nothing points at a line). 7.7 says it is the first JR failure seen and that its cause is open; JR repeated on the candidate's code with tick-state dumps: 8.3 |
| 6. The APK 0.48.0 never ran on a device or the emulator (the pause loadout, the quick equip with the Thor's Y picture, the PAL import through `content://`); the real run's det gates start `dw4_det`, never the app; 7.8 puts the Thor's first test after the GitHub release, and ROUND_PAUSE_LOADOUT_NOTES.md 6.4 has no PAL import item | Yes: `release.ps1` runs `dw4_det` by `adb shell` on the emulator (and with `-Device` on a device), no APK UI; ANDROID.md's PAL import line says "not yet on a device or the emulator"; 7.8 step 4 before step 5 | RELEASE.md 2 step 4: before the clients go out, the release APK runs on a real device (the first start with the disc import, what the release changed on Android: for 0.2.3 the PAL import from `Download/` by F1 > General and by the first start's offer, the pause loadout and the quick equip with the Y picture, LAN with a PC; best before the server update, online right after it), since an APK players have cannot be taken back; ANDROID.md's PAL import line points there; 8.4 puts the Thor before the merge, the push and the GitHub release, with the import items added to 6.4's list (the pause-loadout notes stay as written) |
| 7. Neither the changelog nor the GitHub text says that online play no longer needs AVX2 / FMA3 | Yes: v0.2.1's README "Online play" row ("a CPU with AVX2 and FMA3") and its message "This PC cannot play online: ..." (`online_ui.cpp`, `screen2.cpp`); edcf576c ("online play needs no CPU feature any more") | `docs/changelog/0.2.3.txt`'s "PCs and Android play together" item says so; the GitHub draft has a bullet "Online play on more PCs" |
| 9. The integration report's owner steps are PowerShell (`*>`, `;`) but say "a console"; in cmd `*` reaches `release.ps1` as `-TestAbis` and the dry run fails | Yes as described (the report's steps, not a committed file; 7.8's own commands use neither `*>` nor `;`). Not repeated here: the review's probe stands | 8.4 says PowerShell, gives one command per line and no redirection for the owner's interactive runs (the console is no pipe; the real run asks for the password there) |
| 10. DEVELOPMENT.md's "Release packages" table claims `cmake --install`'s exact layout but lacks `lang\pal_map.tsv` | Yes: CMakeLists.txt's install rule (`PATTERN "pal_map.tsv"`, `*-pal` excluded), `package_windows.ps1`'s expected list, RELEASE.md 1; 17 files in the zip | The row `lang\pal_map.tsv` (the committed map byte for byte, no text of the disc), "never a pack of the PAL import", and the package check's `Test-PackagedPalMap` (which `release.ps1` runs on the zip and the APK too) |

Also: the variable of the tick-state dump is `DW4_TRACE_TICKSTATE_DUMP` (7.9 and the integration's open points said
`DW4_TICKSTATE_DUMP`); 7.9 names it right now.

### 8.2 Checks

On d8b5a7a2 (the fixes' commit), hidden, idle priority, one heavy step at a time behind the load gate (it never gave
up), at most two game processes at a time; local scripts in the worktree's ignored `build/i23` (`jr.sh`, `rc.sh pkg`,
`dry.ps1`, `rev/docs_check.py`).

| Check | Result |
| --- | --- |
| release tooling's tests | `tests/test_release_notes.py` 14 of 14; the new `test_the_sums_name_the_players_downloads_only` fails on e5790c78's `release.ps1` (its third line, the server zip); `unittest discover -s tests` as `release.ps1` runs it: 58, OK (4 skipped: the ones that need `DW4_L10N`, which this round did not build; nothing they test changed); `unittest discover -s tools/online_test`: 30, OK |
| dry run | `release.ps1 -DryRun -PreviousProtocol 50 -CompareWith <the main worktree's 0.2.1 zip>` (every stream into a file): every check ok, "Dry run: every check passed"; commit d8b5a7a2, 0.48.0 / 480000, online 52 / LAN 45, previous none (protocol 50), protocol changed 50 -> 52, `DW4Online-0.2.3.zip`, the server values "0.48.0" / "0.48.0" / 52 / 52. The dry run never reaches the output step, so the test above runs the changed lines |
| package | `package_windows.ps1 -Version 0.2.3 -NoPins` (clean tree): 17 files; `lang/pal_map.tsv`, `lang/de/game.tsv`, `language.ini`, `textures.tsv` byte for byte the committed files; no `-pal`; `README.md` and `docs/PLAYER_GUIDE.md` byte for byte the commit's (the README with the new step 1) |
| packaged docs | section 6's check of README.md, PLAYER_GUIDE.md and THIRD_PARTY_NOTICES.md (profile-folder rule, links inside the layout and to the repository's docs): no problem |
| finding 9 | a scratch script with `release.ps1`'s parameter head, called from cmd with `*> out.log`: `TestAbis='*'` arrives, as the review says |
| JR | 8.3 |

Not run, because nothing they build or read changed (`git diff e5790c78 d8b5a7a2 -- src android data CMakeLists.txt
cmake tools server/DW4Online/src server/DW4Online/tests` is empty): ctest, det.sh, st, the walks, LAN, the APK and its
content, the server's tests. DEPLOY.md is a file of the server package's `deploy` folder; the server package was not
built again (the real run builds it).

### 8.3 JR repeated

JR four times on the candidate's code (the dev game of d8b5a7a2, `DW4_ONLINE_DEV`, whose code is e5790c78's; the
server of the same worktree, WorldProtocol 52; own mysqld 3779, ports 61200-61239, loopback), as `JRd`: a local,
untracked copy of the scenario whose two clients also write their tick states at every STATEHASH
(`DW4_TRACE_TICKSTATE_DUMP`; `DW4_TRACE_TICKSTATE_EVERY=30` wrote nothing, as a checkpoint resync is no join), removed
after the runs. **4 of 4 passed**, each the same way: the relay's checkpoint of tick 1,800 (88,964 to 90,452 bytes:
the runs' play differs a little), b's injected desync found at 2,520, b resynced from that checkpoint, READY at 2,520
with the checkpoint, one differing fingerprint tick before it (allowed), 4,680 equal ticks after it; the twelve
STATEHASH states of a and b (ticks 692 to 7,200) equal by `tools/online/tickstate_diff.py` in every run; b's log 46 or
47 fight and drop lines. The failing run of 7.7 took the same checkpoint and READY tick but parted at 2,580, with 80
such lines: its course did not come back. So on this code JR has failed once in six runs (7.7's two, these four); the
cause stays open. Not run: JR on aadd6e15 (protocol 51, its own server build) or on main, since a comparison of passing
runs says nothing about a failure that did not repeat. A round of its own would run JR (and J1, W5s) until a failure
with the dumps on and compare a's and b's states at the first STATEHASH after the resync. Until then it is a known
risk of the release: a player whose checkpoint resync parts again sees "Lost sync with the group" a second time, and
the classic resync repairs it (7.7).

### 8.4 The owner's next steps (replace 7.8)

In PowerShell (not cmd: there `*>` hands `*` to the script as `-TestAbis`, and `;` separates no commands), one command
per line. The interactive runs need no redirection: the console is no pipe, and the real run asks for the key's
password in it.

0. **Decide** before signing: the history as it is or squashed (RELEASE.md 2: the push publishes every commit since
   main, and a later squash needs a new run).
1. **Sign** in the worktree of `int-023` (clean, `HEAD` the notes commit after d8b5a7a2):

       powershell -ExecutionPolicy Bypass -File scripts\release.ps1 -DryRun -PreviousProtocol 50
       powershell -ExecutionPolicy Bypass -File scripts\release.ps1 -PreviousProtocol 50

   (optionally `-CompareWith` the main worktree's `dist\DW4_PC-0.2.1-windows-x64.zip`). Output: `dist\release\0.2.3\`;
   its `SHA256SUMS.txt` has two lines, the zip and the APK.
2. **The Thor, before anything is published** (RELEASE.md 2 step 4 and 4). Its test build (the 0.47.0 TEST APK,
   protocol 51) can play online neither now (the live server's relay speaks only 50) nor after step 3 (52 and
   "0.48.0"), so nothing of it waits to go up: no online round. Back up the app's folder with `adb pull`, put the
   GameCube disc image and the PS2 PAL image into `Download/`, uninstall (keep no data), install the release APK of
   step 1. At the first start pick the PS2 PAL image first: the offer to import Deutsch / Español / Italiano (PAL)
   comes before it asks for the GameCube disc; then the GameCube image. Put the files back without
   `lang/de/game.tsv`. Then on the device: ROUND_PAUSE_LOADOUT_NOTES.md 6.4 items 1 to 9 (item 8: LAN with the PC's
   0.2.3 zip) and the PAL import: F1 > General > Language > Deutsch (PAL) shows the official text; F1 > General >
   *Import from a PS2 PAL disc...* again from `Download/` finishes with its status line; the GameCube image picked
   there is refused with its sentence. Something wrong: nothing is published yet; a fix is a new commit and a new run.
3. **The server** (DEPLOY.md 8 and 9.5): note the four current values first (0.2.1's `Play:MinimumProtocol`,
   `CurrentProtocol`, `MinimumClientVersion`, `CurrentClientVersion`); the backup; 52, 52, "0.48.0", "0.48.0";
   `DW4Online-0.2.3.zip`; `/api/v1/status` says `"minimumProtocol":52`. The way back is section 8's rollback with all
   four values.
4. **Online right after**: the Thor (log in again) and a PC with the 0.2.3 zip in one instance (6.4 item 10).
5. **Main**, in the main worktree: `git merge --ff-only int-023`, then the tag `v0.2.3` on that commit, then the push of
   `main` and the tag; copy `dist\release\0.2.3` of the `int-023` worktree into the main worktree's `dist\release\`
   (the 0.2.2 draft's folder stays; the script skips it).
6. **The GitHub release** `v0.2.3`: the text `CHANGELOG_0.2.3.txt` or the draft (`build/i23/RELEASE_NOTES_0.2.3.md`,
   with the website's address for `WEBSITE_ADDRESS_HERE`); the assets the zip, its `.sha256`, the APK and
   `SHA256SUMS.txt` (not the server zip). Steps 3 to 6 in one go: in between a 0.2.1 player gets "Update required" and
   finds no newer release.

### 8.5 Not run, left

- JR's failure of 7.7 (8.3): cause open, once in six runs on this code.
- As 7.9: no Thor, no emulator (the device check is step 2 of 8.4), no det on Android, no update test, no PC-Thor LAN;
  the server's integration tests, the online batches W*, S*, D51a / D51b and the other J scenarios, the F1 picture
  comparison, mixed LAN with older builds, `release.ps1 -TestSign`.
- PL1J (PL1 with a joiner) is still a local scenario (`build/i23/pl1j`), not committed; D51a / D51b's comments still
  say "protocol 51".
- The owner's decisions: the history as it is or squashed; the website's address in the GitHub draft.
