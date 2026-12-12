# Round int-025 (release candidate 0.2.5): notes

Branch `int-025` from main 2ec5c46d (the server's restart warning on top of release 0.2.4: game 0.49.0, online
protocol 53, LAN 45, DW4Online 0.2.5, schema 14). 0.2.5 was prepared as a server-only release; before anything went
out it became a full one: the restart warning together with the dungeon floor map, the start weapons and the comfort
round. Nothing is pushed, tagged or merged into main; the owner signs.

## 1. Commits

| Commit | What |
| --- | --- |
| 50cb91b8 | comfort (docs/ROUND_COMFORT_NOTES.md): a volume each for music, effects and voices, and movies; the crash report with its notice; the GameCube save import on Android; the "4" icon; `game.log` readable while the game runs |
| aa3cbbb4 | the dungeon floor map (docs/ROUND_FIX_MAP_NOTES.md): the original's two map classes, so the map scrolls and shows every player's marker; online each machine's picture is centred on its own member |
| 0221b565 | the start weapons (docs/ROUND_WEAPON_NOTES.md): Break and Sell, while every form keeps a weapon it can use |
| 833cd656 | the protocols and versions (section 2), the server's floor and example settings, the tests and the online tools |
| dd265835 | the release docs: `docs/changelog/0.2.5.txt`, RELEASE.md, DEPLOY.md 9.7, PLAYER_GUIDE.md, ANDROID.md, DEVELOPMENT.md, SEAMLESS.md, the server README; the release notes test |
| after it | these notes, two wordings in RELEASE.md |

Each of the first three is its round's branch as one commit. They touch some of the same files
(`src/engine/online.cpp`, `include/dw4/engine/managers.hpp`, `CMakeLists.txt`, PLAYER_GUIDE.md) in different places;
the only conflict was RELEASE.md's list of waiting items, where both sides stayed.

## 2. Protocols and versions

- **Online 53 -> 54, LAN 45 -> 46.** Two of the changes are inside the simulation that every machine runs on the same
  sealed pads:
  - the floor map: `j_map<floor>` gets a new place every step and the `j_mapcur` cursors open, move and close. Their
    places and sequences are in the fingerprint, the net fingerprint and the tick state's hash, so a 0.2.4 game (the map
    at its origin, the cursors waiting) parts from a 0.2.5 one at the first floor map;
  - the start weapons: the same presses break or sell a weapon that 0.2.4 refuses, so the folders and bits differ.

  0.2.4 is in players' hands, so both numbers go up and neither side meets the other: online "Update required" (the
  server's version gate and the relay's floor), on LAN the text that names the side which has to update.
- **The comfort round** changes nothing in the simulation or on the wire: the volumes are applied in the mixer's
  output, at 100 without touching a sample.
- **The formats stay**: the snapshot 44, the tick layout 3 (`tick_state_version` 44003), the save schema 14.
  `git diff 2ec5c46d HEAD` is empty for `tick_state.cpp`, `save_state.cpp` and `server/DW4Online/sql`. The values in a
  snapshot change (the map's and the cursors' places), its layout does not, so nothing asks for a new number. By
  its format a save state of 0.2.4 loads (not run here); when its recorded presses walked through a floor map or a
  start weapon's Break, the replay differs and the game says so.
- **Versions**: game 0.50.0 (versionCode 500000: the minor follows the protocol, RELEASE.md), DW4Online 0.2.5 (from
  2ec5c46d), no migration.
- **Server values** (DEPLOY.md 9.7): `Play:MinimumProtocol` 54, `Play:CurrentProtocol` 54,
  `Play:MinimumClientVersion` "0.50.0", `Play:CurrentClientVersion` "0.50.0"; the way back: 0.2.4's 53, 53, "0.49.0",
  "0.49.0".
- **The server-only path** of RELEASE.md stays for later server releases. `tests/test_release_notes.py` had 0.2.5 as
  its example of one; it now checks that exactly the releases whose table row says "server zip only" carry the
  `SERVER ONLY: ` line (none so far).

## 3. Checks

On 833cd656 unless another commit is named; the commit after it changes docs, `tests/test_release_notes.py` and a
comment in `scripts/release_notes.ps1` only.

| Check | Result |
| --- | --- |
| builds | dev (DEV=ON, tests) from an empty tree on the three merged rounds (0221b565), rebuilt with the bump; rel (Release, DEV=OFF) from an empty tree: no errors, 151 / 138 warning lines (int-024: 150 / 137) |
| ctest | 77 of 77 on 0221b565 and again with the bump (`netplay` and `online_cpu_gate` with the new cases: a 0.2.4 guest and a 0.2.4 host are refused on LAN, each side reads who has to update) |
| det | newgame_dng101b1, 6000 frames, twice with rel, muted: 20 lines `4004f056`, audio `396cb219` in both runs, math self-test passed; "DW4_PC 0.50.0, online protocol 54" in the log |
| Python | `unittest discover -s tests` 62 (as `release.ps1` runs it, the changed release notes test with the docs of the next commit), `unittest discover -s tools/online_test` 30, `test_run_verdicts.py` 15, `cli_tests.py`, `catalog_cli_tests.py`: OK |
| server | offline restore; unit tests 737 of 737; integration tests against an own database on loopback: 159 passed, 3 skipped (`EndToEndTests`: they need the built WinHTTP client or the certificate store), 0 failed. A 53 client gets 426 `client_outdated` with `minimumProtocol` 54 at the login and at `world/enter`, and `ERR protocol` from the relay |
| APK | a debug arm64-v8a build with the NDK, offline: built without an error (25,865,759 bytes), `org.dw4pc.game` 0.50.0 / 500000, the assets exactly `lang/de/{game.tsv,language.ini,textures.tsv}` and `lang/pal_map.tsv`; not installed anywhere |
| dry run | `release.ps1 -DryRun -CompareWith` the 0.2.4 zip, on dd265835, the previous release from a copy of 0.2.4's `manifest.json`, stand-ins for the key file and the pins file: every check ok but the clean tree (these notes were not committed yet; run again on their commit); 0.50.0 / 500000, online 54 / LAN 46, "protocol changed yes (53 -> 54)", the four server values of section 2 |

## 4. Left

- **Not run in this round**: the online loopback scenarios (the rounds' own runs of MAP1, MAP2, MAP3 and WD1, WD2
  passed with protocol 53 on both sides; their notes), D51a with the published 0.2.4 as the old client, LAN loopback
  with 0.2.4 and 0.2.5 (the refusal is checked by ctest `netplay` with raw sockets), the save state suite, the Windows
  package (`package_windows.ps1`; the real run builds and checks it).
- **The dry run's stand-ins**: the key file's and the pins file's own checks were not made with the real files; step 1's
  dry run makes them.
- **The owner's device check**: no Android device had this build.
- The server package made before the bump (`DW4Online-0.2.5.zip`, online protocol 53, its folder beside it) has the
  release's name but not its protocol. It is not the release: only the zip in `dist/release/0.2.5/` of the signing run is.
- `docs/changelog/0.2.5.txt` keeps the placeholder date: the real run writes the run's date into its first line.
- From the rounds: another member's marker leaves the map's frame when he is far away; a planned server stop still
  holds a co-op member with "Connection lost, reconnecting..." until the server is back (decided for a later client
  release, RELEASE.md's waiting item).

## 5. The owner's next steps

In PowerShell, one command per line; the real run asks for the key's password in the console.

1. **Sign** in the worktree of `int-025` (clean, `HEAD` the branch's last commit), not in the main worktree (its
   `dist\` holds the older `DW4Online-0.2.5.zip`, which the preflight refuses). The previous release comes from a copy
   of the published `manifest.json` in this worktree's ignored `dist\release\0.2.4\`:

       powershell -ExecutionPolicy Bypass -File scripts\release.ps1 -DryRun -CompareWith <main worktree>\dist\release\0.2.4\DW4_PC-0.2.4-windows-x64.zip
       powershell -ExecutionPolicy Bypass -File scripts\release.ps1 -CompareWith <main worktree>\dist\release\0.2.4\DW4_PC-0.2.4-windows-x64.zip

   Output: `dist\release\0.2.5\` (the zip, its `.sha256`, the APK, `SHA256SUMS.txt`, `manifest.json`,
   `CHANGELOG_0.2.5.txt`, the server's `DW4Online-0.2.5.zip`).
2. **The Thor, offline and LAN**, while the server is still 0.2.4's: `adb install -r
   dist\release\0.2.5\DW4_PC-0.2.5-android-arm64.apk` (or open the APK on the device), never uninstall. The files are
   still there (the disc copy, both save slots, the save states, the settings), the new icon, the three volumes (F1 >
   General > Sound), F1 > Saves > *Import a GameCube save* with the device's own file picker; a dungeon's map recorder:
   the map follows the player and shows the marker; break an unequipped practice weapon. Then LAN with the PC running
   the signed zip of the same run; a 0.2.4 PC must be refused with the update text. A problem here stops the release:
   nothing is public and the server is untouched; the fix is a new commit and a new run of step 1.
3. **The server** (DEPLOY.md 8 and 9.7): note the four current values (0.2.4's 53, 53, "0.49.0", "0.49.0"); the
   backup; the new values 54, 54, "0.50.0", "0.50.0"; `DW4Online-0.2.5.zip` of step 1's folder; no migration. The
   running 0.2.4 cannot warn its players yet: pick a moment with nobody online. Then `/api/v1/status`: `"version":"0.2.5"`,
   `"minimumProtocol":54`, `"restart":null`; the warning's own check without a stop (*Admin > Server*, 9.7). The way
   back: the four noted values and 0.2.4's server files. From here until step 5 a 0.2.4 player gets "Update required"
   and finds no newer release: steps 4 and 5 follow at once.
4. **The online check** with the signed builds of step 1, the PC and the Thor in one instance of a dungeon: each one
   reads the map recorder and sees the map centred on his own Digimon with both markers while they are close; one
   breaks or sells a practice weapon; both play on together. A problem here: the way back of step 3; nothing is public
   yet.
5. **Publish**, right after step 4: in the main worktree `git merge --ff-only int-025`, the tag `v0.2.5`, the push of
   `main` and the tag; copy `dist\release\0.2.5` of this worktree into the main worktree's `dist\release\`. The GitHub
   release `v0.2.5`: the text `CHANGELOG_0.2.5.txt`; the assets the zip, its `.sha256`, the APK and `SHA256SUMS.txt`
   (not the server zip).
