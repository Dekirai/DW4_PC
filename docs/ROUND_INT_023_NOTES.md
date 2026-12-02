# Round int-023 (pre-integration for 0.2.3): notes

Branch `int-023` from main c26a1f2c (game 0.47.0, online protocol 51, LAN protocol 44). The owner's decisions of
2 December 2026: release 0.2.2 is skipped (the draft signed from c26a1f2c is never published); the next release 0.2.3
is main with `feat-de-022` (the game's own PAL import), `remove-data-overflow` (Data Overflow removed) and
`feat-pause-loadout` (the pause menu's loadout, still being built; it comes later with the protocol bump to LAN 45 /
online 52 and the version bump). This round merges the first two only: no version bump, no changelog file for 0.2.3,
no protocol change. Nothing is pushed or merged into main.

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
