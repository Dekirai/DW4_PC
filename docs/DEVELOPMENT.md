# Development

Everything developer-facing about DW4_PC: what the port is technically, the
repository layout, building and testing on Windows, the validation rules, the
test-run switches and the online client. Players find their guide in
[PLAYER_GUIDE.md](PLAYER_GUIDE.md); the landing page is the
[README](../README.md).

For the extra form's build input, animation workflow and access rules, see
[Adding playable forms](../tools/forms/README.md).

## Contents

- [What the project is](#what-the-project-is)
- [Reconstruction status](#reconstruction-status)
- [Repository layout](#repository-layout)
- [Building on Windows](#building-on-windows)
- [Local validation](#local-validation)
- [Tests](#tests)
- [Test runs](#test-runs)
- [Feature notes and test switches](#feature-notes-and-test-switches)
- [Online development](#online-development)
- [Online server (DW4Online)](#online-server-dw4online)
- [The contract with the server](#the-contract-with-the-server)
- [Release builds and the server pins](#release-builds-and-the-server-pins)
- [Release packages](#release-packages)
- [Further documentation](#further-documentation)

## What the project is

A native PC port project for **Digimon World 4 (USA, GameCube, `GDJEB2`)**.

The game and engine are reconstructed as authored C++20 source from the
original `main.dol` and game data: the original `be*` managers, their
messenger, the embedded Lua 4 stage scripts and the Alchemy (IGB) scene graphs
run natively. No emulator, recompiled PowerPC code or original executable
bytes are part of this repository. Users supply their own copy of the game.
Builds and tests run locally; GitHub Actions is disabled (see
[Local validation](#local-validation)).

**It is not yet a complete or 1:1 playable reconstruction.** The game is
playable from a new game to the cleared game (automated story runs, also
without test cheats, see [ORIGINAL_BASELINE.md](ORIGINAL_BASELINE.md)), but
smaller managers are still missing.

Contributor rules (English everywhere, no game data in Git, no hosted
workflows, the validation expected per change) are in
[AGENTS.md](../AGENTS.md).

## Reconstruction status

What runs today:

- Boot flow: company logos, opening movie stub, title screen with
  "Press Start", Game Start / Option menu and the attract-demo timeout.
- New game: the four-panel character select (join prompt, Create/Call
  Digimon, partner selection with hologram preview, status window, START),
  `gameStart.lua` and the hand-off to the Home lobby, with the name entry
  reel and, once unlocked, the difficulty choice. Call Digimon loads a
  character from a memory card box.
- Memory card saves: the lobby's save NPC opens the save room (slot A/B,
  creating or formatting the game file, the four save boxes with status
  windows, overwrite check, timed write). The save lives in one file,
  `saves/savedata.dat` next to the program (see
  [PLAYER_GUIDE.md](PLAYER_GUIDE.md#saves)); GameCube saves from Dolphin,
  GCMM, GameShark, MaxDrive / Action Replay and memory card images import from
  the F1 menu's Saves tab.
- Lobby areas (`stagML11`, Central Area, Shop Area, Commander Room):
  first-visit story scenes, dialogs with portraits and prompts, talking to
  NPCs, walking, jumping, floor gates with the confirmation dialog and stage
  changes.
- The stage-select pad to Death Valley and its practice tutorial: lesson
  texts, enemy generators (GENERATER), weapon attacks with the original hitbox
  queue, FIGHTCALC damage, critical hits and damage reactions, the guard and
  hold-A attack chains, stage-end demo cameras and the following lessons.
- Death Valley combat: the original AIM enemy AI, enemy attacks and damage,
  player defeat with the bit capsule, EXP and level-ups with the HUD meters,
  hit effects, and item drops from the generator tables (bits picked up on
  contact, disks, key items and rolled equipment picked up with A, one
  floating item name per player, and only that item is picked up).
- Quick panels (L disks, R techniques, Z status, Y emergency heal), MP
  techniques with magic damage, and the START status window with its equipment
  page: weapon sockets (the original only reordered them; the port gives the
  START menu the Digi-Lab's loadout: equip from the device folder, swap two
  sockets, remove from sockets 2 and 3, with a live weapon package load; chip
  pockets), armor and sub slots, the device folder list with pages,
  level/skill checks and stat previews; the folder page (break, sort and give
  devices, Y's quick equip from the device list; break with a count, sort and
  give disks; give bits; a host notice when a full folder refuses a pickup)
  and the skill page (forms, weapon
  skills, techniques). [ROUND_PAUSE_LOADOUT_NOTES](https://github.com/Dekirai/DW4_PC/blob/027be8840cf67befdf05f7c28290fd0e807b28c3/docs/ROUND_PAUSE_LOADOUT_NOTES.md) has the details.
- Lobby programs: weapon, armor and chip shops with their level-based stock
  and stat previews, the disk shop, selling, the junk shop with bit donations,
  the bank (devices and bits), the X data keeper (stats, from 0.3.0 at the
  port's own prices of `boost_price.hpp` and up to 100 points at once, and chip
  upgrades), the appraiser for unknown devices and the Digi-Lab: digivolution
  into the forms reached (each form keeps its level, EXP, skills and stat ups),
  the strongest usable weapon equipped, then the evolution scene; the card
  keeper opens booster packs (three cards drawn by their weights, named in
  their rarity colours) and shows the album of the 50 cards.
- Status effects of players and enemies: poison ticks, sleep, stun, bind,
  attack and power down (plus the speed/power up, refract and metal commands)
  with the original FIGHTCALC chances and times, their DOWN/UP values in the
  stat recalculation and damage, and the icons above the model; the support
  techniques (heal, heal all, cure, speed and power up, refract, raise: a
  defeated player's bit capsule brings the player back, and with it the bits
  and part of the EXP lost at the defeat) and the weapon and technique skill
  growth with the skill up panel; the status quick panel lists the active
  effects, and the cure and raise disks work.
- The loading screens of every stage change (the "Licensed by Nintendo" screen
  at boot, the area title screens before stages and dungeons) with their
  minimum play time, and the box camera: the camera pivot follows the players'
  centre and each camera box of the stage turns and distances the camera,
  blended in as the players cross into it; camera shakes.
- The opening movie after the logos and in the title's attract mode: the
  Sofdec file's program stream is split natively; its MPEG-1 video is decoded
  with pl_mpeg and its ADX sound plays through the sound mixer, with the
  original's 30 Hz movie frames, Sofdec's start and end and its disc reads; A
  or START skips it.
- Music and ambience: the stage sound lists' BGM and ambience streams are the
  CRI ADX files of ndmw.afs, decoded natively (loop points, volume, the
  fade-out before a change) and played through SDL3 audio.
- Sound effects: the CRI Sound Factory banks (the common allse.sfp and each
  stage's banks) with their request sequences, drum-program splits and DSP
  ADPCM samples, triggered by menus, scripts and the models' SE sets (the
  sounds each action plays, such as jumps, landings, footsteps and swings).
- Rendering of original models, textures, skinned and animated actors (Enbaya
  clips) with the weapon parts on their bones, UV animations, text from the
  original fonts and the HUD layers, the projected character shadows (the
  shadow proxy meshes drawn from a light above the players onto the stages'
  receiver meshes), the stages' light sets and the particle effects (torches,
  warps, hits).

Collision follows the original HITLANDMODEL queries and HITLANDDELIVER
responses (walls, floors, falling and landing, the players' limit circle),
including rides on boats, trains and moving platforms and the conveyor,
quicksand and slippery floors; many smaller managers are still missing. See
[ROADMAP.md](ROADMAP.md) and [ORIGINAL_BASELINE.md](ORIGINAL_BASELINE.md).

## Repository layout

| Part | Contents |
| --- | --- |
| `include/dw4`, `src` | `dw4_core`: IGB documents, packages and resources, textures, meshes, skinning, Enbaya animation, Lua 4 bytecode, pads and motion primitives |
| `include/dw4/engine`, `src/engine` | `dw4_engine`: frame step, messenger and demo manager, Lua host, scene graph, and the reconstructed managers (stage loader, scene/layer/camera, model control, actions, text, menus, title, character select, floor mats, collision) |
| `src/game` | `dw4_game`: SDL3 window, OpenGL renderer, input mapping, settings and the F1 menu, the save store and GC save import, online sessions, Discord Rich Presence, name tags, achievements |
| `tools` | `dw4_inspect` (IGB inspection), `dw4_catalog` (logical resource catalog), `dw4_texpack` (texture export for pack authors), `remaster/` (4x upscaling pipeline for texture packs), `verify_game.py` (read-only game identification), `flicker.py` and `blend_report.py` (presentation dumps), `online/` (the generators and checks of the data shared with the online server) |
| `tests` | Asset-free tests for the core formats, the engine, the online client and the tools |
| `cmake` | CMake includes of the root CMakeLists.txt: `third_party.cmake` (the pinned FetchContent sources, one list for the PC and the Android build), `copy_lang.cmake` (the language packs next to the PC program), `trim_build_paths.cmake` (no build-machine path in the binaries) and `android.cmake` (its Android path) |
| `android`, `src/android`, `tools/android` | The Android port in progress (AYN Thor): the Gradle wrapper around the root CMakeLists.txt, which builds the game itself as `libmain.so` into the APK, phase A's device probe (`src/android`) and the programs and scripts for `adb shell` runs on a device (`tools/android`, e.g. gles_check); see [ANDROID.md](ANDROID.md) |
| `data` | Committed data that is not game data (language pack manifests and picture hashes; `data/online`: the online definitions and golden vectors that the client and the server share) |
| `docs` | Format and module notes; `docs/research` keeps the reverse-engineering notes (DOL addresses, recovered behavior) |

The engine design is described in [ARCHITECTURE.md](ARCHITECTURE.md), the
working method and next steps in [PORTING_STRATEGY.md](PORTING_STRATEGY.md).

## Building on Windows

Requirements: Windows x64 and Visual Studio with *Desktop development with
C++* (MSVC, CMake, Ninja). CMake 3.24 or newer, C++20, no vcpkg. SDL3, Dear
ImGui, pl_mpeg, stb and Zstandard are fetched by CMake at pinned commits and
checksums (the first configure needs internet access; the pins are listed in
[THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md)).

```bat
powershell -ExecutionPolicy Bypass -File scripts\build.ps1 -Jobs 4
```

This configures `build\Release` (Ninja), builds everything and runs the tests
(`ctest --output-on-failure`). The script finds Visual Studio with `vswhere`,
imports its compiler environment into its own process only (it writes
`build\compiler-env.cmd` and does not change the global PATH) and uses
Visual Studio's CMake when present. Builds never start the game.

| Switch | Effect |
| --- | --- |
| `-Configuration Debug\|Release\|RelWithDebInfo` | Build type and folder (`build\<Configuration>`, default Release) |
| `-Jobs N` | Parallel build jobs (1-64, default 4) |
| `-CoreOnly` | Skips the SDL/OpenGL runtime (`DW4_BUILD_APP=OFF`) |
| `-Package` | Installs into `dist\DW4_PC` the release layout ([Release packages](#release-packages)): one self-contained `DW4_PC.exe` (static C++ runtime, only system DLLs), `dw4_catalog.exe`, the licenses, the player docs and the language packs, ready to copy anywhere; what an earlier `-Package` installed there that the layout no longer has is removed (`scripts\install_dist.ps1`), files the game wrote there (saves, `settings.ini`) stay |

The game builds as `dw4_game.exe` (in `build\<Configuration>`); the install
step renames it to `DW4_PC.exe`, the release's single entry point.
`Play-DW4-Game.cmd` starts `build\Game\dw4_game.exe` (a separately configured
build folder; `build.ps1` does not create it) with an optional stage name.

A build without `DW4_ONLINE_DEV` (the release game) is a Windows program: no
console window opens with it (`DW4_GAME_CONSOLE` OFF, PE subsystem 2). Its
lines go to a pipe or file its starter gave it (test runs, `> out.txt`), else
to `saves\game.log` next to the program (the start before:
`saves\game.previous.log`). Started from a console (cmd, PowerShell; the
prompt does not wait for a Windows program), `--help` and the tools print
there; a run that plays the game prints one line there naming the log and
leaves the console (`FreeConsole`), so that console's Ctrl+C or its closing
does not end it; `src/game/program_output.hpp`. A batch file (such as
`Play-DW4-Game.cmd`) waits for the game as before. Development builds keep the
console; `-DDW4_GAME_CONSOLE=ON` gives any build one.

CMake options:

| Option | Meaning |
| --- | --- |
| `DW4_BUILD_APP` | Build the game runtime (SDL3 / OpenGL / ImGui); default ON on Windows |
| `DW4_STATIC_RUNTIME` | Link the C++ runtime statically (default ON): a clean Windows needs no Visual C++ redistributable |
| `DW4_ONLINE_DEV` | Online client development build (the loopback test server allowed, see [Online development](#online-development)) |
| `DW4_ONLINE_SCENARIOS` | A folder of online test scripts that the ctest `online_script` loads, too (default: none) |
| `DW4_GAME_CONSOLE` | `dw4_game` as a console program (default at a build folder's first configure: ON with `DW4_ONLINE_DEV`, else OFF: a Windows program without a console window) |
| `DW4_ONLINE_PINS`, `DW4_ONLINE_PINS_FILE`, `DW4_ONLINE_REQUIRE_PINS` | The server's certificate pins (see [Release builds](#release-builds-and-the-server-pins)) |
| `DW4_TEST_DATA` | Game data for the tests that need it (skipped without) |
| `BUILD_TESTING` | CTest targets (default ON) |

Targets besides the game: `dw4_inspect`, `dw4_catalog`, `dw4_texpack`,
`dw4_l10n` (language pack tool, [L10N.md](L10N.md)), `dw4_world_probe` and
the test programs.

## Local validation

GitHub Actions is disabled for this repository at the owner's request. Hosted
workflows must not be restored or dispatched without a new explicit request.
Source pushes remain part of the development workflow. The former hosted build
definition remains recoverable in repository history.

The native source port is the active local validation scope:

- Core, engine and runtime: use `scripts/build.ps1 -Jobs 4`, which runs CTest
  after building. Add `-CoreOnly` for portable-core changes. Engine and
  graphics changes require hidden `dw4_game --smoke-test` checks (a finite run
  with an app-rendered screenshot, see [Test runs](#test-runs)).
- The DolRecomp/ModernGekko experiment was removed from the source tree; it
  remains in Git history only. Do not continue that build or optimization
  queue.
- Core CTest success alone does not validate complete original gameplay.
  Builds never start an interactive game. Keep generated builds, packages and
  original game data out of Git.
- Historical test records of the former core are kept in
  [research/VALIDATION.md](https://github.com/Dekirai/DW4_PC/blob/027be8840cf67befdf05f7c28290fd0e807b28c3/docs/research/VALIDATION.md); they do not establish
  engine gameplay.

## Tests

- **CTest** (run by `build.ps1`): asset-free tests of the core formats, the
  engine pieces, settings, saves, online code and tools; the tests that need
  game data take it from `DW4_TEST_DATA` and are skipped without it.
  `online_script` loads the scripts of `tests/online_scripts`, which together
  use every word of the online test driver (`src/game/online_script.hpp`): a
  new action or condition needs a line there, and
  `tests/test_online_scripts.py` names the words without one.
  `-DDW4_ONLINE_SCENARIOS=DIR` adds a folder of scenarios.
- **Python tests** (not in CTest): `python tests/cli_tests.py
  <dw4_inspect.exe>`, `python tests/catalog_cli_tests.py <dw4_catalog.exe>`,
  `python tests/test_verify_game.py`, `python -I tests/test_ps2_pal_import.py`
  (the PAL PS2 text importer on synthetic ISO / AFS / IGB containers) and
  `python -I tests/test_pal_map.py` (the PAL import's map; with
  `DW4_L10N=<dw4_l10n.exe>` also the game's own import on the same discs,
  byte for byte, docs/L10N_PS2.md 8; `scripts/release.ps1` sets it).
  `python -I tools/pads/test_analyze_pads.py` tests the reader of pad
  recordings (docs/SEAMLESS.md 6.13.9).
  `python tests/test_release_run.py` runs the preflight of
  `scripts/release.ps1` on a made-up checkout with stand-ins for every tool
  and key ([RELEASE.md](RELEASE.md) 3).
- **Game checks:** hidden `--smoke-test` runs with screenshots, the automated
  story runs and the determinism references below.
- **Online:** the client's tests need no server (see
  [Online development](#online-development)).

## Test runs

`dw4_game --smoke-test FRAMES` runs fixed steps as fast as the machine runs
them, without a picture unless one is asked for. Test runs read no
`settings.ini`; they take their options from the command line and the
environment. `DW4_NO_ERROR_BOX=1` (also as `--env DW4_NO_ERROR_BOX=1`, wherever
it stands on the command line; and the `--smoke-test`, `--convert-rvz`,
`--import-save`, `--save-info`, `--export-presence-art` and `--export-web` modes) keep the
error message box away; the reason still goes to stderr. Example:

```bat
dw4_game.exe --data GAME --stage stagml11 --smoke-test 600 --screenshot lobby.bmp
```

### Command line options of test runs

- `--smoke-test FRAMES` (fixed steps as fast as the machine runs them; without
  a picture, see below).
- `--input SCRIPT` (lines `frame BUTTON [duration [player]]`):
  - BUTTON A, B, X, Y, Z, L, R, START; UP, DOWN, LEFT, RIGHT, which set the
    D-pad bit and push the main stick fully (the scripts' combined direction,
    unchanged so older scripts, the determinism references and the campaign
    checkpoints keep their meaning; a GOTO / SEEK steering or a `STICK`
    replaces the push); DPAD_UP, DPAD_DOWN, DPAD_LEFT, DPAD_RIGHT for the
    D-pad alone; `STICK:x,y` / `CSTICK:x,y` for the main stick / C-stick at raw
    device values -128..127; several joined by `+`; the quick panels' cursor
    takes the D-pad and the C-stick, walking the main stick.
  - `frame GOTO x z [duration]`, `frame SEEK duration [model-prefix]` and
    `frame SEND CATEGORY COMMAND [arguments|- [row]]`.
  - `SEEK duration mat:matz02` walks a route onto a mat and confirms its
    prompt, `SEEK duration explore:matz02` plays through the stage to it: it
    fights enemies (hovering ones from a ledge its swing reaches them from,
    turrets in the gaps between their volleys; on a moving ride such as the
    stag0103 boat only those it can strike from the ride, guarding against a
    shot just before it lands), picks up items, steps on the other mats and
    explores until the way is open.
  - `0 SEEK duration campaign` plays the story from the boot logos (the
    campaign bot, below).
  - Offline and LAN play only, unless the build has `DW4_ONLINE_DEV`: without
    it online play is refused while `--input` or a menu script plays the
    pads, and there is no `--online-script` or `--online-ui` (ctest
    `scripted_pads`).
- `--screenshot FILE.bmp`, `--screenshot-frames N,M`, `--flag N=V`,
  `--stage NAME`, `--loading original|fast`, `--card-dir GCI_ROOT`,
  `--save-file FILE`.
- `--load-state FILE` (start from a save state file; with
  `DW4_STAGE_STATES=dir` a test run leaves one at every stage start,
  `<frame>_<stage>.dw4state`, and the campaign driver's memory beside it,
  `<frame>_<stage>.mem`, which `--load-state` reads back;
  `DW4_CHEATS_FROM_ENV=1` replaces the state's test cheats by the
  environment's from the loaded frame on, and `DW4_LEVEL_ON_LOAD=n` /
  `DW4_DISKS_ON_LOAD=record:count,...` set player 1's level and disk counts on
  the loaded state, to try a later stage at the level and with the supplies a
  no-cheat run would bring there).

### The campaign bot

`0 SEEK duration campaign` plays the story from the boot logos: a new game,
then the story objectives in order up to the staff roll, see
`src/game/campaign.cpp`; the dng310 fortress is planned over its floors'
regions and the flags that open their doors, the Lucemon fight by a boss
routine; without `DW4_ONE_HIT` it casts its first technique while the MP lasts
(MP disks when it runs out) and puts the strongest devices found on at the
Digi-Lab (PWR Medals into the chip pockets of a weapon of rank 1+), and
without `DW4_GOD` it also guards against enemy blows and touches (measured
against the body's real height, its HIT boxes), heals with HP disks from the L
panel (the smallest disk that makes the missing HP up within 10 % of the
maximum; with Y at once while blows leave no gap, outside the boss stages only
below 20 % while it holds a Recovery, which Y takes first; in a boss stage the
biggest blow of the visit keeps the heals early), uses heal gates, the X-Data
shop's refill and Gate Disks, sells the weaker devices and restocks at the disk
shop (HP Disks L and Recovery too with bits to spare, every bit's worth before
the last boss, Daemon's three stages with no lobby between them; each lobby
errand waits until no other errand's shop or bank program runs, and one that
stalls is left until the next lobby room), goes back to restock on the way to
an objective when its heals were down to half a stock already as it entered
the stage (twice an objective; never from a stage behind the stag0304 cannon
climb, `kGauntlets`), donates at the junk shop and wears the Filter Board it
then sells while the way ahead crosses stag0303's swamp fog (`kProtections`),
buys stronger devices at the weapon and armor shops, takes the fire the dng308
/ dng309 cell walls need from a fire PWR Medal (stagML13 chip shop) in the
pocket of a rank 1+ weapon (weapon shop, whose stock is rolled anew on each
visit) instead of the Guilmon form, which begins at level 1, and the thunder
dng412's scrap walls need from a thunder PWR Medal in its place, keeps its bits
in the bank while it is out of the lobby (a defeat leaves them in the bit
capsule) and takes them out once per stay before the shops, recovers its bit
capsule with a Raise Disk after a defeat and trains in the area's field below
an objective's gate level (a Gate Disk escape raises that level like a defeat
unless the visit set a story flag never seen before: then it restocks and
comes back, at most eight times per objective; where the panel refuses the
Gate Disk, stagBS01 and Daemon's stages, the objective is taken up again and
the fight goes on; after a defeat in a field it trains in the area before
while short of HP disks).

With real blows it strikes the stag0103 boat's towers in passing, fights
e_mammos off its arena's wall and Apokarimon from its dais, dodging the blast
pillars, guards against shells in flight and turret beams (also in its
aggressive windows), fights turrets (a swing the moment the last one ends,
inside their hit reaction), leaves structures that heal themselves (the area 3
poison plants) and the ground round them alone unless an objective's gimmick
stands behind them (the stag0301 levers: the plant struck down for the moment
its body leaves the way, `Objective::wanted`), crosses a field to its exit
striking only the enemies that come near, crosses a floor that gave way under
it before (dng310f3's fading tiles) without a stop and keeps the spot a fall
began from off its routes for a while, chases no enemy over moving platforms,
holds waves away from pits and quicksand sinks (an enemy off the sand is
walked to), takes no guard with a pit, quicksand or a deep drop behind it (a
wall before the drop ends the push), fights MaloMyotismon, dng412b4's knight (off
its homing orbs, struck where its walk will carry it when the swing lands) and
Daemon's forms by boss routines (the second form's blast rings walked off from
its wind-up on, swings only; the last form struck from a spot outside the
shape of its body boxes, kept out of the way its flights and sideways slides
will sweep and off the orbs it sets out), guards shots still queued on their
shooter and slow homing shots by their speed, walks away from a body after two
touch guards that blocked nothing, cures poison with Cure Disks, keeps off and
leaves alone structures seen blowing up where they stand (stag0401's mines),
steps on stag0403's floor switches in the solution's order by the states their
buttons show (one it was thrown back onto, which turned it off again, is
stepped off and on once more; `DW4_MAT_SWITCH`), hunts the members of waves
whose clearing powers or opens something even while crossing a field
(stag0304's switches; all of stag0404's tower), at the last stand (Daemon's
chain from stag0401 to stagBS06, no shop on the way) sells every device not
worn, keeps the HP Disks L and Recovery for the last form, farms stag0201 for
the bits of a full stock before an attempt it cannot pay and gives a stalled
boss stage of the chain up (no guard, no heal: the defeat starts the chain
anew), and dodges Lucemon's bomb rows from their markers (omens: a blast's
rings known before its boxes exist); a field step that stalls for 180000
frames leaves the field and comes back.

Checkpoints and segments: with `DW4_CAMPAIGN_CHECKPOINTS=dir` it saves the
game like a player at nine points of the story where it returns to the lobby
(the save Digi-Elf in stagML12, `kCheckpoints`) and copies Card A to
`dir/<checkpoint>`, with `DW4_CAMPAIGN_LOAD=1` it calls the saved character of
Card A at the title instead of starting a new game, so a story run can be
split into segments that start from such saves and run side by side (memory
card saves stay valid when the engine changes, save states do not);
`DW4_CAMPAIGN_STOP=1` ends a run once it has saved its first checkpoint or the
story is done, `DW4_CAMPAIGN_STOP=end` only at the story's end.

### Runs without a picture

A test run draws no pictures unless it needs them: without `--screenshot` /
`--screenshot-frames`, `DW4_TEXTURE_PACK` or `DW4_DUMP_TEXTURES` it opens no
window and no OpenGL context, decodes no movies and mixes no sound (unless
`DW4_AUDIO_DUMP`); with the faster collision queries and route planning a
campaign or survey run simulates about ten times faster than before (a
campaign segment 530 -> 5300 frames/s, four side by side 295 -> 3400 frames/s
each). The scene is still traversed after every step exactly as for a picture
(`Engine::traverse_scene`: animation clocks, motion combiners and recorded
matrices advance there), so such a run plays the same frames as one that draws
them: the fingerprints, logs and stage states are identical. `DW4_RENDER=1`
draws the pictures anyway in a hidden window (the old behaviour;
`DW4_TRACE_SHADOW` needs it); the last frame's draw list is collected once at
the end for the `draws` count and `DW4_DRAW_DUMP` (every item's node, picture,
states, bounds, draw order, runtime colour and first vertex colour, then each
player's quick panel flag).

### Test-run environment variables

- `DW4_GOD` keeps players alive, `DW4_ONE_HIT` makes player hits defeat their
  target, `DW4_INFINITE_MP` keeps MP full.
- `DW4_DEVICES=type:record:rank:value,...`, `DW4_DISKS=record:count,...` and
  `DW4_BITS=n`, `DW4_XDATA=n`, `DW4_LEVEL=n` and `DW4_FORMS=species,...` fill a
  new player's folders, level and forms; `DW4_BOXES=n` sets how many loot
  boxes a new player has opened (the record's bytes 1-3: the next box is
  No. n + 1, its content the one any machine draws for that number; like
  the others it is in `online_forbidden_env`, `src/engine/online.cpp`, so an
  online session does not start while it is set);
  `DW4_FLAG_FOLDER=item,...` gives key
  items (story progress items such as boss IDs); `DW4_DIFFICULTY=n` sets the
  difficulty (0-2) before the first stage loads.
- `DW4_CARD_RECORD=FILE.gci:N` makes player 1 the character of save box N (as
  the character select loads it; FILE may be a `savedata.dat`).
  `DW4_CARD_DIR` (like `--card-dir`) plays on a GCI folder; test runs use GCI
  folders (`saves/GC/USA` next to the program). `DW4_CARD_A` / `DW4_CARD_B`
  set what the card slots hold (as `[data] card_a` / `card_b`).
- `DW4_ENTRY=n` starts a test run's first stage at player point group n (as
  when arriving from another exit), `DW4_PLAYERS=n` joins n players.
- `DW4_OPEN_MENU=1` opens the F1 menu (`DW4_MENU_TAB=Saves` on that tab,
  `DW4_MENU_IMPORT=FILE` with that file's import preview, also the console
  menu's Saves > *Import a GameCube save* page),
  `DW4_MIGRATE_FROM=<GCI root>` (with `--save-file`) copies that root's
  `Card A` / `Card B` saves in as a first start copies `saves/GC/USA`.
- `DW4_PLAY_RULES=0..127` sets the play rules of the next stage load (the bits of
  `dw4/engine/play_rule.hpp`: 1 the new fight rules, 2 the fast game menus, 4
  the services at Security Holes, 8 no digivolution film, 16 bank overflow,
  32 banking Bits on departure, 64 lobby digivolution). A test run without it
  plays the original (0), whatever settings.ini says. Online the shared rules
  are fixed at 87 and form equipment sets are disabled. `DW4_AIM_HELP=1` sets the aim help's bit in
  the players' pads, `DW4_AREA_QUESTION=1` leaves an exit's question out.
- `DW4_FAST_LOADING=1` loads with the fast loading option (`--loading
  original|fast` overrides it), `DW4_TRACE_LOADTIME=1` prints for every stage
  load the frames to the stage start and to player 1's control and the real
  time the load's frames took (`=2` every frame of the load with the loader
  state).
- `DW4_WINDOW=WxH` and `DW4_WIDESCREEN=1` size test windows,
  `DW4_SMOKE_STAGES=n` ends a test run once the n-th stage has loaded.
- `DW4_TRACE_SELECT`, `DW4_TRACE_TEXT`, `DW4_TRACE_PLAYER`, `DW4_TRACE_HIT`,
  `DW4_TRACE_EXPLORE` and `DW4_TRACE_CAMPAIGN` log menu cursors, text, player
  state, hits, the exploring bot's targets and the campaign driver's menu
  answers, heals, guards and trainings (`DW4_TRACE_GUARD` every enemy attack
  box the guard looks at, `DW4_TRACE_HITBY` the attack boxes near the player at
  every blow it takes); `DW4_TRACE_STATS` every player status calculation,
  `DW4_TRACE_PANEL` the quick panels' selected line whenever it changes;
  `DW4_TRACE_SCRIPT=1` (or a script name) logs script runs and
  `DW4_TRACE_SEQ=<model>` a model's sequence changes (`DW4_DUMP_SEQ=<model>`
  lists all its sequences with their commands).
- Campaign test aids: `DW4_CAMPAIGN_IDLE=n` lets go of the controls for n
  frames once player 1 has control, a run from the same save played on from
  another moment; `DW4_FARM_FIELD=<stage>` and `DW4_FARM_TEST=1` pick and force
  the last stand's farming.
- Campaign research reports (they change the stage):
  `DW4_CAMPAIGN_REGIONS=wall,...` prints a stage's regions with those
  HITLANDMODEL walls closed and what each wall joins, `DW4_CAMPAIGN_REACH=...`
  what is reached from the player (or `DW4_CAMPAIGN_REACH_FROM` points) as
  walls are switched off; `DW4_CAMPAIGN_STALL_DUMP=1` lists the enemies'
  control, freeze, HP and sequence once a campaign step has lasted 20000
  frames.
- `DW4_TRACE_FINGERPRINT=N` prints the state fingerprint (and a hash of the
  random generator) every N frames: two runs of the same input script must
  print the same lines, so the first differing line is the first frame where a
  run diverged.
- `DW4_FIXED_RANDOM=<hex>` makes every draw of the game's random generator
  return that constant (the Dolphin side: AR `0421EB40 3C60hhhh`,
  `0421EB44 6063llll`, `0421EB48 4E800020`), for frame-exact comparisons of
  fights. `DW4_CLOCK_FILE=<path>` with lines `<frame> <world ns>` sets the
  world clock to that value in the step that reaches the frame (the other
  frames keep adding one field), so a port run can replay the clock a Dolphin
  run logged, jitter included.
- `DW4_STATE_TEST=N` checks save states: save at frame N, load at the end and
  compare every frame again; `DW4_STATE_FILE=path` also sends the state through
  a file.
- `DW4_TEST_CRASH=N` (test runs only) crashes at frame N through a null
  pointer, `N:abort` through `abort()`, `N:call` through a call of a null
  function pointer: the crash report's check (below).
  `DW4_NO_CRASH_HANDLER=1` installs no crash handler at all (any run: for a
  debugger, a sanitizer build or Windows' own error reporting).
- `DW4_TEST_APPEARANCE=1` uses a temporary jade tint and brass finish in a
  local test run. Compare a picture from `--stage stag0101 --loading fast
  --smoke-test 680` with and without this variable. No character file is
  required. Network sessions ignore the preview.
- `DW4_TEST_GL_RESET=[status]FRAME[:stuck|:nocontext|:noshader|:memory][,...]`
  (test runs only) makes the game believe in a reset of the graphics driver at those
  frames ("A graphics reset" below). Nothing touches the driver: the answer
  of `glGetGraphicsResetStatus` is made up, the new context is a real one.
  `:memory` makes up a `GL_OUT_OF_MEMORY` instead of a reset. `status5` is
  the fifth frame of a screen before the game (the LAN lobby of `--host` with
  `DW4_RENDER=1`), not one of the game's.
  `DW4_NO_RESET_NOTIFICATION=1` (any run) asks for an ordinary context.
- `DW4_TEST_MINIMIZED=FROM-TO` (test runs only) treats the window as
  minimised for those presents: the scene is not drawn then, all else goes on.
- `DW4_GESTURE=ID[:FRAME[:SLOT]],...` (test runs only) asks for a gesture
  as the wheel does, without a device: ID 1 to 12 (`src/game/gesture_table.cpp`),
  FRAME the frame it is asked for (300 without one), SLOT the player's slot
  0 to 3 (this machine's own player without one). Each entry asks once, and
  the usual rules hold: the figure has to stand, the lobby's gestures need a
  lobby, a gesture that plays and stays is stopped by asking for it again. The
  run prints the answer and a line when a gesture starts and ends
  (`[312] gesture 2 (Wave) starts, slot 0`, online with the step of the visit,
  `, tick 940`, the same on every machine; other members' too); a run with a
  menu script prints these lines too, and when the wheel opens and closes. A
  run with it must have the same fingerprints as the run without. An online
  instance does not refuse it. `DW4_GESTURE=watch` asks for nothing and only
  prints the lines.

### Dev presentation tools

Test runs only, off unless set (`src/game/dev_present.hpp`). A test run
normally runs one step per pass and never blends, so it cannot show what a
high refresh rate with smooth motion presents.

- `DW4_DEV_PRESENT=HZ` presents at a fixed virtual refresh instead: every pass
  adds 1/HZ s to the step accumulator and runs the steps it covers, exactly as
  interactive play does with the real clock, and smooth motion blends as there
  (HZ above 75).
- `DW4_DEV_SETTINGS=FILE` takes the window (`width`, `height`, `widescreen`,
  `msaa`, `smooth_motion`), `loading` and `skip_intro` from a copy of a
  `settings.ini` (only read; with `skip_intro` the run boots at the title like
  the player's), `DW4_DEV_SMOOTH=0|1`, `DW4_DEV_WIDESCREEN=0|1`,
  `DW4_DEV_MSAA=n` and `DW4_DEV_WINDOW=WxH` override single values.
- `DW4_DEV_DUMP=FROM-TO[,FROM-TO...]` with `DW4_DEV_DUMP_DIR=dir` writes every
  picture presented during those steps (`present_NNNNNN.png`, counted over the
  run) and a line per present in `presents.csv` (step, blend factor, and what
  the blend did: items blended, unmatched, too far, swapped occurrences, jumps,
  sequence wraps, palettes, texture matrices, camera and the camera's change in
  this and the previous step); `blend_NNNNNN.txt` lists the items the blend
  flagged. `DW4_DEV_PICTURES=0` writes only the CSV and the blend lists (fast,
  whole routes).
- `DW4_DEV_IDS=1` adds an item-id picture per present (`ids_NNNNNN.png`: RGB =
  draw list index + 1, the list drawn again without blending and
  multisampling) and `items_NNNNNN.txt` (index, node, kind, IGB file and
  object, texture, flags, translation, 3x3, UV scroll, placement and sequence
  phases), so every pixel names its draw item.
- `DW4_DEV_HIDE=pat,...` leaves items out whose node or texture name contains a
  pattern, or a category (`:blend`, `:opaque`, `:2d`, `:3d`, `:skinned`,
  `:particles`, `:texmatrix`, `:shadow`), for A/B runs.
- `tools/flicker.py DUMP_DIR` (numpy, Pillow) finds flicker in such a dump:
  pixels that leave their value for one to three presents and come back (and,
  with item ids, pixels whose draw item does that), a heat map, the hot regions
  and the items owning them; `tools/blend_report.py DUMP_DIR` groups the
  blend's flagged items (`wrap`: a sequence that wrapped, stepped or whose
  clock went back, drawn as it is; `jump`: a change far larger than the step
  before that no sequence marked, still blended; `swap(near)`: blended from
  another occurrence's place; `texture_jump`: a texture matrix drawn as it is
  while its model blends).

Example, the lobby after loading a save at 144 Hz:
`DW4_DEV_SETTINGS=settings_copy.ini DW4_DEV_PRESENT=144 DW4_DEV_DUMP=4790-4800
DW4_DEV_DUMP_DIR=dump DW4_DEV_IDS=1 dw4_game --data GAME --card-dir CARDS
--input load.txt --smoke-test 4800`, then `python tools/flicker.py dump`.

## Feature notes and test switches

Implementation notes and test switches of the player features described in
[PLAYER_GUIDE.md](PLAYER_GUIDE.md).

### Fast loading measurement

In the automated story run (the r25c segments, 183-185 stage changes) the
loads take 90,913 frames (25 minutes) with the original timing and 2,825
frames (47 seconds) with Fast. The real time a load's frames take on the PC is
about the same either way (the same files are parsed and the same scripts run,
10-35 ms in the longest frame of a load), so a Fast stage change is over in
about a third of a second.

### Randomizer

Randomized games are not the original game (`Cheats::original()`), so they
count as their own category wherever that matters. The save bond is described
in [SAVES.md](SAVES.md#randomizer-bond-pc-option).

For rules 2, test with `DW4_RANDOMIZER=4242,light`,
`DW4_RANDOMIZER=4242,full`, `DW4_RANDOMIZER=4242,chaos` or a shared
code such as `DW4_RANDOMIZER=63-4242`. A seed must be in 1 to 2147483647.
The decimal prefix adds individual enemy draws (1), dungeon entrances (2),
elements (4), weapon shop offers (8), field links (16) and dungeon keys
(32) to per-place loot, start weapons and wave draws. Prefixes 0, 2 and
3 represent Light, Full and Chaos. The host sets world options. Starting
weapons apply only to character creation.
`DW4_RANDOMIZER=seed[,enemies[,zones[,drops]]]` keeps the legacy rules 1
for reproducible tests. A bare seed enables each-enemy draws, the current
entrance rule and the old whole-table shuffle. The numeric `zones` field
selects 1 for the round 48 entrance table or 2 for the current one.
`DW4_CARD_DIR` places `randomizer.ini` in the
GCI root as `--card-dir` does. `DW4_RANDOMIZER_SWEEP=1` makes every enemy
generator of the stage spawn its wave in turn and logs one `sweep` line per
generator (models, problems such as a missing hit script, a sound without a
bank, a model that did not start or one the watchdog removed);
`DW4_RANDOMIZER_SWEEP=static` starts no wave and logs one `check` line per
enemy generator instead: whether it is shuffled (else why not), the floor
under its spawn points (none, a pit, quicksand) and what a pool family meets
that the generator's own does not (no hit script, hovering above the swing, a
smaller climb or a deeper drop of its land cylinder; wider bodies and a missing
entry sequence are noted). `DW4_RANDOMIZER_SWEEP=near` is the sweep with player 1
beside each wave, so that the camera has it in view.

Rules 2 change the kind of a drop while keeping the equipment group,
grade and all original rolls for colour and Mods. The per-place table and
20 sample seeds are in `tests/randomizer_rules2.txt`. A released table
belongs to its rules number. Preserve it when adding a later rule.
The `randomizer_loot` test reads the actual generator lists with
`DW4_TEST_DATA`, weighs them for each player count and difficulty,
and reports the value of 10,000 seeds and the frequency of each weapon
skill. Its totals describe generator weights, not a particular player's
route. It also checks each roll against the original with the same fight
random numbers.

For Cores the busiest three places of each area draw three different
kinds. The next three draw from a fresh deck, followed by any remaining
places. This keeps a seed from favouring one price across the largest
sources. Quest dungeons, the fortress and boss rooms draw independently.
The other seven equipment groups and the start weapons use separate
draws. Rules 1 never consult this table.

The pre-release comparison used seeds 1 through 10,000 and all three
difficulties together, from 63,506 equipment lists in 243 files. Each
range is the total selling price relative to the original game.

| Players | Before grouping the Core draws | Rules 2 |
|---|---|---|
| 1 | 95.7–103.7% | 96.7–102.8% |
| 2 | 94.9–104.0% | 96.1–103.6% |
| 3 | 95.1–104.0% | 96.2–103.4% |
| 4 | 95.9–103.5% | 96.8–102.7% |

One seed used to fall below 95% with two players. All sampled totals now
fall within 95–105%. A single difficulty can vary more, from 94.0% to
105.3% in this sample. The measured shares by weapon skill were Blunt
21.02%, Slash 20.89%, Stab 21.09%, Bash 20.96%, Shot 8.04% and Crush
8.00%. Shot and Crush have only heavy lines. The largest relative
difference from even draws within the light and heavy groups was 0.82%
for a skill. In 81,920 paired equipment rolls every colour, rank and
+value was identical. These checks cover loot rolls and generator
weights, independent of how often players visit each area.

For a quick join check use `dw4_tick_state_tests DATA --randomizer`.
The guest rebuilds a Full host's stage without the host's character
options and compares 300 steps. A checkpoint cannot supply another
world even when its options would be legal in some other game.

`DW4_TRACE_ENEMIES=1` (test runs, `enemy_watch.hpp`) looks every generated enemy
up in the scene after each step and prints one `watch` line per life: how many
frames it had no body to be seen, in which sequence and why (`not-in-scene`,
`switched-off`, `faded`, `tiny`, `culled`, `below-floor`), how many of them lay
in the camera's view and how far the nearest player was; `stray` lines name
other models outside the scene (techniques), `aimap` lines the ranges of the AI
maps. It changes nothing in the game. An enemy farther from every player than
its AI map reaches goes to `SQ_SILENT` and is `switched-off` there: that is the
original's.

### Name tags

They are drawn by the PC host over the game picture (ImGui, under the F1 menu)
from the players' state after each step, the camera the picture used and the
widescreen widening; nothing is added to the game's scene, so the simulation,
save states, online sessions and the Dolphin comparisons are the same with
them on. The tag sits just above the head: one unit above the form's head
height, measured for each of the 16 forms from the drawn figure in its stance
(the head with its horns, ears, a collar or wings close to it; weapons held up
and wing tips further out are left out), over the head joint (followed
smoothly sideways, at most 3.5 units from the Digimon's position). Raised arms
and weapons do not move it; when the head itself rises (a jump, the leap of a
charged attack, the bounce of a run) the tag goes up with it at once, so the
head never pushes through the bars, holds that height for half a second (a run
keeps it steady at the stride's top) and then eases back down (a model of no
known form: above its highest joint, else part of its bounding box). It
follows the smooth motion above 60 fps and fades with the distance from the
camera (pad input off hides it during demos and cutscenes). A player counts as
hidden when the depth buffer just drawn is nearer than three points just above
its head (the stage's collision cannot tell, it holds invisible walls); its
tag then turns faint over a few frames. The text uses Windows' Segoe UI Bold
(else Arial Bold, else ImGui's scalable font); the F1 menu keeps its own.
Players beyond the four local slots (online players) are handed in by the
netcode (`OverheadLabels::set_remote_players`) and drawn the same way when
they are in the same stage.

Test runs: `DW4_LABELS=all` and `DW4_TRACE_LABELS=N` (every N frames the
labels' head point and its height above the feet, screen position, the feet's
screen position, the distance and whether the last picture hid the player, for
the 1280x960 test window or `DW4_WINDOW`, without a window too; ` away` and
` (mark)`: the AFK mark, below); `DW4_MSAA=n`
gives a test run's hidden window the multisampling of a player's settings
(screenshots). Which tags show is one rule (`LabelRule`, `label_visible`):
the mode, the own tag's switch (`[hud] own_label`) and whether the engine's
online rules are on (also `DW4_ONLINE` test runs), where the own tag shows also
while nobody else is there. `DW4_LABELS=others` is auto without the own tag,
as is a `settings.ini` of 0.2.10 or earlier with `overhead_labels=others`,
which `Settings::parse` carries over. Online the own tag names the account
(`OverheadLabels::set_own_name`; the slots' members speak for the others only).
`DW4_LABELS=settings` takes both from the test run's own `settings.ini`. Tags
that overlap stack by their heads' height on the screen, the lowest keeping its
place; `LabelStacking` holds the order and the stacked pairs of the last
picture, so swaying figures do not make them jump. A name's colour is decided
in `label_name_colour` alone.

### AFK mark

After five minutes without any input an animated "zzZ" floats over the
player's Digimon, on the own screen and on everybody else's (release 0.3.0;
online only, presentation only). `idle_tracker.hpp` keeps the time, from this
machine's real devices and not from the sealed pads (typing in the chat is an
input, being pushed by an enemy is none); its header says what counts: the
stick's dead zone is `gamepad_input`'s, a mouse has to move 40 window units
within a second. The loop feeds it every event before the chat box, F1 or a
binding capture takes it, and what is held once a pass. Who is told, and how:
[SEAMLESS.md](SEAMLESS.md) 12. Which labels carry the mark is one rule too,
`mark_shown`.

A development build (`DW4_ONLINE_DEV`) shortens the time with
`DW4_AFK_SECONDS=N` (0: never away). In a test run what the scripts press or
push on the own pad counts as the controller; a script's `idle` step is no
input. The words to wait for in a client's output:

- `online: away (no input for N s)` and `online: back (KIND)`, KIND one of
  `pad`, `keyboard`, `mouse`, `touch` and `chat`;
- `DW4_TRACE_LABELS=N`: ` away` after a label's name and relation while its
  player is away, ` (mark)` at the line's end while the mark shows. A tag that
  does not show says `(hidden)`, with the mark over it or not (a window open
  on the player's side: the mark alone).

### Next LV in the HUD

`hud_next_level.hpp` (0.2.6): "Next LV: <amount>" under each visible panel's
level, that panel's player's EXP still needed (the status window's rule:
`----` at level 999). Presentation only: `present_scene` inserts the lines
into a copy of the presented list right after each panel's level digits
(`NumberCtrlManager::geometry_node("lvnm", slot)`), in the game's NORMAL font
(`game_font.hpp`), never into the engine's list.
Play: `settings.ini [hud] next_level` (`next_level_mode.hpp`; online by
default, F1 > Display "Next level in the HUD"; the row is locked when the
font lacks a glyph of the line, `NextLevelHud::known_missing`, checked every
picture). Test runs: `DW4_NEXT_LEVEL=off|online|everywhere` (default off, so
the reference pictures stay); `DW4_DRAW_DUMP` lists the engine's list,
without the lines.

### The comfort update (0.3.2)

Everything the port adds to the HUD, the Next LV line too, goes through one
list (`hud_insert.hpp`): draw items right after an anchor in a copy of the
presented list, never in the engine's. The pieces beside a panel stand in its
own space (`hud_panel_items.hpp`), after its HP digits
(`NumberCtrlManager::geometry_node("hpnm", slot)`). The switches stand in one
table (`comfort_options.hpp`: settings.ini, both F1 menus, the variables of test
runs). Test runs leave all of them off whatever settings.ini says, so the
reference pictures stay; a variable set to anything but `0` and `off` turns its
switch on. ctest `comfort_*` holds the rules.

- **Charge bar** (`hud_charge_bar.hpp`, `DW4_CHARGE_BAR=1`): the charge of a
  held attack, read after the step from the player model's sequence and wait
  (`SQ_ATCK1`: `Atck02` charging, `Atck03` full) and its action's "WAIT" timer.
- **Arrows to team mates** (`team_arrows.hpp`, `DW4_TEAM_ARROWS=1`): drawn by
  the host over the picture from the name tags' own labels (`OverheadLabels`),
  so they know nobody the tags do not. `edge_marker` finds the place at the
  picture's edge, `place_marks` keeps every mark clear of the boxes the other
  overlays report in the frame (`hud_zones.hpp`; a new overlay reports its own
  box there). A mark takes over from the name tag of its member (`unmarked`).
  `DW4_TRACE_LABELS=N` prints the marks too.
- **Icons and needs** (`stat_icons.hpp`, `item_needs.hpp`, our pictures in
  `stat_art.hpp`; `DW4_STAT_ICONS=1`, `DW4_ITEM_NEEDS=1`): the icons are made at
  draw time in the renderer's split of a laid-out text line, as the controller
  pictures are, so the engine's text, the disc's strings and the translations
  stay as they are. The needs line is an insert behind the description it
  belongs to. The icons' sheet is painted by a worker at the program's start,
  or it would hold up the first picture with an icon. Read whole columns
  (`DatabaseManager::texts`) in what runs while a picture is made: `text()`
  goes through the table for every cell. `equipment_needs.hpp` reads the tables of
  `meets_equipment_requirements` (`subwnd.cpp`), which alone decides; with
  `DW4_TEST_DATA` ctest `comfort_icons` holds the two together for every row and
  form at three levels. Both take the player's own level and skill, also from a
  guest whom the level sync lowers (the status window shows the lowered level).
  `DW4_TRACE_PROMPTS=1` prints the lines that got icons.
- **Weapon window** (`hud_weapon_window.hpp`, `DW4_WEAPON_WINDOW=1`): opened by
  the observe-only port event `weapon_switched`. It gives way to everything that
  takes its place over the panel (`weapon_window_blocked`): with two or more
  players also to a keeper's sign (`i_stpnl06`, `sign_box_stands`). The cells are
  read once per press. `weapon_element` repeats the element rule of `recalc_player`
  (`combat.cpp`) for each weapon's own rank: a change there belongs here too.

**Play rules** (0.4.0; `dw4/engine/play_rule.hpp`): what the update changes in
the simulation hangs on one byte, `Cheats::play_rules`. A stage load latches it
(`Engine::play_rules()`), so a change in the menu waits for the next stage, a
save state and its replay keep theirs (snapshot 49; an older state plays the
original), and everybody in a stage has the same one: online always the four
bits of `kOnline`, on LAN the host's (`SessionStart::play_rules`). With the byte
0 the original rules apply. The film's bit is never shared online: the own
choice (the personal lobby options) counts only while its player is alone. The
aim help is each player's own and part of their pad (`pad_button::aim`);
`Engine::step` takes the bit out before anything reads the buttons, or no check
for one button alone would hold any more, and keeps it for the step
(`Engine::aim_help(slot)`). The settings, both menus, the presets, the first
start after the update and the locks stand in one table, `kPlayRows`
(`play_options.hpp`); ctest `play_rules` and `menu_ops` hold the contract.

**Results after a boss** (0.3.2; `run_tracker.hpp` counts, `hud_results.hpp`
shows; `DW4_RESULTS=1`): the panel is a port HUD part like the others, but it
must also stand while a script hides the HUD, as some bosses' ends do for a
message after the cheer (`WN00`: the quest clock; `WN01`: the players' panels
and the boss's bar). So it is no neighbour of the HP digits: it keeps their
layer's placement (projection, view, depth) from the first picture of the stage
and goes into the list where `WN01` ends (`HudInsert::at`), over the HUD and
under every window and fade. Three parts are tested alone (ctest `hud_results`):
when it stands (`ResultsScene`, read by `results_scene`, and
`HudResults::step`), what stands where (`results_layout`, pixels of the 640 x
480 picture) and the places in the list. Everything is two meshes, made once a
result. In a build with `DW4_ONLINE_DEV`,
`DW4_RESULTS_PREVIEW=four|one|two|joined|split|widest` shows an invented result
in every stage once the control has come back and lists all of them in both
menus.

**Lobby fast travel** (`dw4/engine/lobby_travel.hpp`, the window
`subwnd_travel.cpp`, the page *Players* `subwnd_travel_players.cpp` with
`travel_players.hpp`; `DW4_LOBBY_TRAVEL=1`): the places, their story rules and
four spots each stand in one table in `lobby_travel.cpp`. With an empty table
`travel::offered()` is false: the button does nothing, and the menus and the
hint leave it out. ctest `lobby_travel_*` needs `DW4_TEST_DATA`: it holds the
story rules against the disc scripts' conditions, stands on every spot in every
story state, arrives at every place, goes every way inside each part, opens the
window at every step around the end of a trip, and checks the button, the window,
the keepers' signs, save states and couch co-op. `tools/menu/comfort.sh BUILD OUTDIR
travel` plays it in the game; the online scenario CF2 travels by places and by
players.

A jump from one keeper's sign to another's stops for two steps off every sign,
still in the dark (`jump`): the signs are floor mats that share one arrow, panel
and text line per player, and `MATCTRL` runs the scripts of all mats that change
in one step in the order of its list, not old before new.

F1's *Open fast travel* presses the button on player 1's pad (`FedPress` in
`travel_host.hpp`; a UI test run's presses go the same way). The press is
counted in steps and dropped when another engine takes over. Never time such a
press by `Engine::frame()`: that number goes back with every loaded state, new
session and console restart. `travel::would_open` tells the row whether the
press would open the window. `tools/menu/comfort.sh BUILD OUTDIR press` counts the
button in the pad log around a loaded state.

A trip starts while the windows run, before the players of the same step. So
`leave` itself switches the pads off: the trip's own records do it one step
later, and START in between opened the status window over the trip.

That the pictures only look: ctest `comfort_observe` (with `DW4_TEST_DATA`)
plays once with all of them and once without and compares every step's
fingerprint, `tools/menu/comfort.sh BUILD OUTDIR` does the same with the game
itself in a dungeon, in the lobby's windows and with two players on a keeper's
sign, and keeps pictures of both, and the online scenario CF1 has them on one
machine only.

### 3D weapon preview (0.3.2)

`weapon_preview.hpp`: beside a list with weapons a panel with the 3D model of
the weapon in the row under the cursor, turning, and its name. Presentation
only: `present_scene` hands the frame's list to `WeaponPreview::add`, which
returns a copy with the panel behind the list's windows. There are three parts:
the engine's question, the setting and the panel.

**The question** (`SubWindowManager::weapon_row(engine, view_slot)`,
`managers.hpp`): which weapon stands under the cursor of the window this picture
shows. That is the member's own window if it runs, else the shared one, never
another member's: those run on every machine. Four answers:

| Answer | Meaning | The panel |
|---|---|---|
| none | no list with a weapon is open | closes |
| not settled | the lines may still show the row before (a page turn, B, the item menu, Break, a sale) | repeats its last picture, never opens |
| settled, no weapon | a Core, a Board, a chip, a gap, an empty socket, an unidentified weapon | an empty frame |
| settled, a weapon | a copy of the device, and the weapon records around the row to load ahead | the model and its name |

- "Not settled" names no weapon on purpose: in those steps the cursor's number
  and the list do not belong together (-1 after B, one past the end after Break
  on the last row, another device after Give).
- Every window answers itself (`Window::weapon_row` in `subwnd_windows.hpp`; the
  default passes its children's answer on, and none once the window closes). A
  list builds its answer with `make_weapon_row`, the only place that knows the
  rules; while its lines are old it passes -1 as the line. A new window with
  weapons overrides `weapon_row`, tests its own `state` there and needs nothing
  else.
- It only looks. `Engine::get` gives a non-const pointer even from a const
  engine, so an answer reads through the const `player_slot` and `find_child`.
- An unidentified weapon never leaves the engine, not in `around` either: its
  +N and Mods are real already and the game hides them.

**The setting** (`weapon_preview_look.hpp`): `settings.ini [hud] weapon_preview`,
`alone` (the weapon by itself, the default), `held` (in the hands of the player's
own Digimon) or `off`; one choice for the shops and the inventory, F1 > Display
"Weapon preview" (`menu_choices.hpp`, `ops::set_weapon_preview`; not in the
comfort table, which holds on / off switches). `HostView::weapon_look()` gives it
to every picture anew, so a change acts at once. The panel opens, closes and
turns on the game's time, which the open F1 menu holds offline; a changed look
therefore skips the opening and the closing. The extra form
(`extra_forms.hpp`) has no figure on the disc and its actor is an Agumon, so
`held` shows its weapon alone. Test runs:
`DW4_WEAPON_PREVIEW=alone|held|off`, off without it whatever settings.ini says
(the reference pictures stay).

**The panel**:
- It asks anew for every picture. Between two pictures only a copy of the last
  settled answer stays (the device and its player), never a row number and
  nothing of the engine's.
- Four places (`WeaponRow::Place`, `weapon_panel`), each the free field beside
  the window's own frames: `prices` (the shops' lists: 170 units wide in
  widescreen, 70 in 4:3), `list` (221), `menu` (the same, lower: the item menu
  stands above it) and `sockets` (170). Between `list` and `menu` the panel
  only changes its height; any other change of place opens it anew.
- The window is the title box's mesh of the same picture
  (`polySurfaceShape202`) stretched; without it (a mod's windows) there is no
  panel.
- The name is laid out by the panel itself (`shown_weapon_name`, shared with
  the weapon window of the HUD): the lists' font and size, the row's colour,
  the display language. One line, two in a panel under 150 units, none under 90
  (the 4:3 shop, where the row's own text stands beside it).
- The packages load on a worker thread below the game's priority, the cursor's
  first, then its neighbours'; a weapon that is not there yet leaves its place
  empty (the name stands there at once), never another one in it. At most 40
  stay: a row, everything around it and the Digimon always fit. They stay until
  this member's window closes, not only the list, so nothing loads twice
  between a socket and its list; what the worker finishes after that is thrown
  away. `GlRenderer::forget_document` drops the textures.
- At most one package is built, or a third of one idle motion measured, per
  picture: a form's first weapon of a kind comes three pictures later. A
  package that cannot be read, built or drawn is reported once on stderr and
  not tried again until the window closes: its row keeps the frame and the name.
- A graphics reset ("A graphics reset" below) needs nothing here: the panel has
  no OpenGL object of its own, the renderer makes its meshes and textures again
  at the next draw. Check it with `DW4_TEST_GL_RESET` while a list is open: the
  next picture is the same but for the notice. (The stats' pictures are one
  texture of the renderer: `forget_context` and `relieve_memory` drop it.)
- Texture packs: `note_stage` hands the preview's documents to the streamer with
  the stage's, and a new model waits up to three pictures for their scan.
- The size: a weapon is measured over its own motion, a form with its weapon
  over the whole idle motion, both as circles around the axis they turn about,
  so the whole turn stays in the panel whenever the row was chosen. In the
  shops' narrow 4:3 panel a weapon as broad as it is long stays small: its turn
  is as wide as the panel.
- `DW4_TRACE_WEAPON_PREVIEW=1`: load times, the place, the row and its weapon at
  every change with what the picture did and its cost, every picture over 1 ms,
  and a sum when the window closes. `DW4_WEAPON_PREVIEW_DELAY=ms`: the worker
  takes that much longer for every package.
- Couch co-op: one window at a time pauses the stage; `held` shows the Digimon
  of the player who opened it (`WeaponRow::player`).
- ctest `weapon_row` checks the answers against the windows' own text lines,
  `weapon_preview` the panel against the list it stands beside (parts `shop`,
  `caption`, `alone`, `held`, `damaged`, `late`, `windows`).

### The lexicon's pictures (0.3.2)

`lexicon_pictures.hpp`: a small picture of each kind of enemy the player has
met, for the list, and the large turning figure of the entry that is open. No
picture comes with the game: both are made on the player's device from their
own disc, and never leave it.

- **One model a kind** (`lexicon_model_source`): the main body of
  `lexicon_data.hpp`, Daemon as he is met first. The table also names the
  smallest file of the disc with that model: a dungeon's package (2.5 to 5 MB)
  or, for four of them, a file of its own.
- **When a kind is met** the running stage holds its model already. `met` puts
  the kind in a queue; `pass` takes one a second out of it, none while a scene's
  camera runs (a boss's entrance) or a stage loads. A kind whose model is not in
  the stage waits for a page.
- **When a page asks** (`small`, in every picture in which it shows the kind) a
  kept picture is read first; one that is missing is made from the file of the
  table. One at a time, on a worker thread below the game's own.
- **The steps** of one picture are spread over passes: read or find the model
  (worker), build the nodes, draw, read the pixels back three pictures later
  through a buffer, write the file (worker). At most one step in a pass.
- **The folder**: `cache/lexicon/<hash of the disc's data>-<look>/NN.png` beside
  the saves, 192 x 192, about 50 KB each. It may be deleted at any time. A file
  that is cut, damaged or of another size is made again. `kLook` counts the
  look: raise it when the pictures change, and older ones are not read any
  more. Test runs (`--smoke-test`) name no folder: nothing is read
  or written.
- **The turning figure** (`large`) is drawn anew in every picture that asks for
  it, at the size asked for (at most 1024 pixels each way), from the stage's own
  model where it stands there, else from the table's file. It is measured over
  its whole idle motion first, as the weapon preview's, so no moment of a turn
  leaves the picture. Another kind takes over its texture; eight pictures
  without a question and it goes, with its nodes, its textures and the
  renderer's target.
- **Memory**: one small picture is 200 KB on the GPU; those that are on disk go
  five seconds after the last page asked. Of the disc's packages the worker
  holds one at most, and none once no page misses a picture; a figure's own
  hold on its package ends on the worker too.
- `GlRenderer::draw_figure` draws a list of items into a framebuffer of its own
  with twice the pixels each way and brings it down into a texture with smaller
  levels. The figure's textures are kept under an owner of their own, not under
  the stage's records. Every OpenGL state a pass relies on stands as before
  afterwards; no shadow map, no sharpening and no count of a picture. A size the
  driver refuses is not asked for again.
- **A lost context**: the renderer's `forget_context` drops its part,
  `context_lost` the textures; the small ones are read or made again when a page
  asks, the figure is drawn again in the next pass.
- ctest `lexicon_pictures` (game data and an OpenGL 3.3 context, a hidden
  window): all 34 kinds, the folder, the turning figure at 16 moments each, the
  window's picture and the state before and after, a lost context after every
  step, damaged files of the disc, the time of one picture. `lexicon_pictures_gles`
  is the same with an OpenGL ES 3.0 context, Android's way through the renderer.
  `--only NAME` runs one part, `--pictures FOLDER` writes the pictures as files.

### Online chat (PC keys, box, emotes, notice)

`chat_overlay.hpp` (0.2.6): with an online world session, no F1 menu and no
title screen, `settings.ini [chat] key` (T) opens the input line and keypad
`/` opens it with "/"; while it is open every key down and the typed text are
the line's (F1 and F11 pass), the own pads stay neutral (`read_live_input`
is not called, so the sealed record holds neutral pads, a normal input), and
when it closes `HostView::pad_latch` waits until every key is up, so the
Enter that sent a line never presses A. The rules without SDL or ImGui are
in `online/chat_ui.hpp` (`InputLine`, `box_view`: wrap, fade, the channel
filter, scrolling, `Unread` and `NoticeQueue`), tested by `chat_tests`. Since
0.2.8 the box, notice and online screens use the same scalable UI font.
Windows prefers Segoe UI Semibold, Android Roboto Medium. Both fall back
to ImGui's scalable font. The text size setting still scales the HUD box.
The engine, sealed record and fingerprints never see the display changes.

While typing, Ctrl+1 through Ctrl+8 insert `:smile:`, `:laugh:`, `:wink:`,
`:love:`, `:sad:`, `:wow:`, `:angry:` and `:cool:` in that order. The
F1 and touch chat's **Send emote** buttons and the console menu's
**Online > Chat > Emotes** page send one face into the selected channel
and preserve the draft. The codes are plain text for history, filtering,
reports and the relay's character limit. `chat::emote_text` collapses a
recognised code in a player's message to one display cell before wrapping.
`ChatInk` in `chat_draw.hpp` measures and draws the face inline. Names,
admin notices and relay replies stay literal. In dev builds
`DW4_CHAT_PREVIEW=idle|typing|notice|faded` draws the box with sample lines
without a session (the placement's hidden screenshots); `follow` draws the
question of protocol 58 ("Follow kim to Dry Land?").

The pad's and the Thor's chat (CH4, `online/chat_page.hpp`: the quick
phrases, the log as a page, the card's lines, the channel buttons, `Keys`
the chat's own on-screen keyboard) is tested by `chat_tests` too; the pages
are `draw_chat_section` (online_ui.cpp: the PC's F1 Online tab, and with
`touch` the second screen's Chat tab) and the console menu's Online > Chat
(console_pages.cpp, the keys modal in console_menu.cpp). Dev builds:
`DW4_CHAT_PREVIEW=page|page_card|page_keys|page_phrases|page_party` fills them with
`chat::sample_log` without a session (with `DW4_OPEN_MENU=1
DW4_MENU_TAB=Online`, the console menu's `DW4_MENU_PAGE=online/chat#chat.write`
and `DW4_MENU_DIALOG=keys:chat.write`, `DW4_MENU_PAGE=online/chat/emotes#chat.emote.1`
for the picker, or `DW4_SCREEN2_OVERLAY=1
DW4_SCREEN2_TAB=chat`). The party's pages (P2: `draw_party_section`, the
console menu's `online/party`) take `page_party`: a party of three the
player leads (one member offline), an open invite and an invite sent;
`page_card` greys kim's *Invite to party* with a reason.

### Gestures

Twelve body motions a player may ask his Digimon for ("Wave", "Dance"),
from the wheel, F1 > Gestures, the second screen's Gestures tab or, online,
the chat (`/wave`, `/gesture wave`). All of them are put together from the
clips every player form already has. A gesture is a picture only: in the
simulation the Digimon stands, and nothing of a gesture is in a save, a
snapshot, a tick state, a hash or a sealed input. The game itself ends one,
by leaving the standing sequence (a step, a hit, a talk). Fight Pose is the
form's battle stance (`wait` of the `p_` package), but for 19 pairs of form
and weapon class that clip is the towns' stand (`m_`) as well: there it is the
guard (`GestureRow::other_classes`; `gesture_pose` compares the clips).

| File in `src/game` | What it does |
| --- | --- |
| `gesture_table` | the rows: clips, rhythm, blends, the labels and the chat's words; an id is never used again |
| `gesture_pose` | from a row and a moment to a figure's bones, on the form's own clip database (never the engine's) |
| `gestures` | the running engine's players: who shows what since when, when it ends, the poses for the picture |
| `gesture_link.hpp` | between `gestures` and the other machines of an online instance or a LAN game, in the order of the main loop |
| `online/session_gestures.cpp` | the session's part: what goes to the relay and when, what is kept of the others (SEAMLESS.md 12.2) |
| `gesture_wheel`, `gesture_wheel_draw` | the wheel: its logic without a device or a window, and its drawing; `host_view.cpp` reads the devices |
| `gesture_ui`, `gesture_page` | the buttons all pages show; the PC's F1 tab and the second screen's tab (the console menu: `console_pages.cpp`) |
| `ghost_figures` | the forms' packages, read once for both, and the lobby's figures of other members |
| `online/gesture_name` | the lobby: a gesture as a made-up clip name in PRESENCE2, so the server needs no change |

The picture takes the poses as `Engine::render`'s `PictureOverrides`, a
parameter the engine does not keep. The main loop (`game_main.cpp`) reads the
wheel before anything else takes the pads and keeps the wheel's player
neutral (never through the menu's pause or `pad_latch`), calls
`Gestures::after_step` after every single step, and fills the buttons and
asks for the poses once a pass, after the steps and before the picture. A
loaded state, another engine and the start or end of a session clear them.
While the wheel's key has it open, the window holds the mouse pointer
(`hold_gesture_mouse`, never in a test run).

The settings are `[gestures]` in `settings.ini`: `key`, `pad`,
`show_others`, `wheel` (eight ids, clockwise from the top), `key1` to
`key8` and `hint_seen`. Without a device: `DW4_GESTURE` above, and
`DW4_SCREEN2_OVERLAY=1 DW4_SCREEN2_TAB=gestures` for the second screen's tab.
Tests: `gesture_pose`, `gestures`, `gesture_wheel`, `gesture_name` and
`online_gestures`.

The members of an instance see each other's gestures through
`Gestures::take_outgoing` and `apply_remote`; `gesture_link.hpp` ties them to
the online session (GESTURE and GESTURE_OF since protocol 63) or to the LAN session
(message 9 since LAN protocol 53, `kGesture`, slot u8 | op u8 | gesture u8 | step
u64). A LAN message carries the player's slot like an input, because the host
passes a guest's on to the other guests; it believes a guest its own slot
only. No step waits for a gesture: a message that comes late starts its
gesture in the middle, one that never comes shows nothing, and no fingerprint
knows of either. With `DW4_ONLINE_TRACE` an online session prints
`gesture ...` for what it sends and `gesture_of ...` for what it hears.

### Online appearance

The wire sends LOOK_OF (0xA3, member and style as two little-endian u32 values)
and ENTRANCE_OF (0xA4, member as u32). The style uses the masks in
data/online/looks.json. The two high flags for the gesture grant and the
first-choice hint belong only to the local member. Both messages are
informational. A WELCOME clears styles and queued entrances. Chat lines keep
the public style as it stood when the line arrived.

LobbyLooks appends a single depth-tested streamed mesh before rendering.
The own position and the visible remote figures are independent of labels.
The renderer can skip the mesh completely. It never writes to the engine,
input, saves or snapshots. The gesture loader opens s_ only for Show-off and
Power Up. It samples scene rotations by bone name, discards scene travel
and keeps the base form's bone lengths. Big Finish uses the existing p_ clips.

The tests online_wire, online_session, chat, labels, ghosts, gestures,
gesture_pose, gesture_name, menu_ops and online_website cover these paths.
For manual comparison use two local clients in stagML11. Turn off name
tags on the second one, move both across the steps and repeat with
[hud] other_looks disabled on only one client. An arrival should play once.
A warp must cut the trail. Compare the net fingerprints again in a field.

### Discord Rich Presence

The program talks to the Discord app over its local pipe (`discord-ipc-0..9`)
with its own small client. The default `[discord] client_id` is
`1560921673354453093`, the Discord application whose name shows as
"Playing ...".

The pictures are the application's art assets, which its owner uploads once:
Discord Developer Portal > Applications > the application > Rich Presence >
Art Assets > *Add Image(s)* (PNG or JPG, at least 512x512, 1024x1024
recommended; the file name without extension becomes the key, lower case). The
keys the game uses:

| Key | Shown for |
| --- | --- |
| `logo` | title and menu screens (the large picture) |
| `area_home_server` | Home Server: Commander Room, Main Lobby (Terminal, Central, Shop Area), Digivolution |
| `area_practice` | Death Valley: Practice Stage |
| `area_death_valley` | Death Valley: Goblin Pass, Abyss of Grief, Numenume River, Doom Dome |
| `area_death_valley_dungeons` | Humid Cave, Cliff Dungeon, Dome Base |
| `area_dry_land` | Dry Land: Mummy Desert, Grief Wasteland, Train Line, Station X, Power Plant |
| `area_dry_land_dungeons` | Sand Labyrinth, Ancient Ruins, Virus Lab |
| `area_venom_jungle` | Venom Jungle: Gekogeko Land, Mangrove Forest, Venom Swamp, Dread Note |
| `area_venom_jungle_dungeons` | Geko Path, Vine Tunnel, Vein, Dread Bridge |
| `area_machine_pit` | Machine Pit: Battle Arena, Mechanical Core, Core Area |
| `area_machine_pit_dungeons` | Mecha Nest, Electro Mine |
| `area_apocalymon` | Apokarimon Space (boss) |
| `area_belphemon` | Demon Shift (boss) |
| `area_lucemon` | Hades Obelisk (boss) |
| `area_zone_x` | Zone X (boss) |
| `area_fortress` | Fortress: Guard Room, Rotating Hall, X Digimon Lab, GobGob Room |
| `area_quests` | the quest dungeons (Barbarian Cave ... Cursed Dungeon) |
| `form_agumon`, `form_veemon`, `form_guilmon`, `form_dorumon`, `form_weregarurumon`, `form_hkabuterimon`, `form_wargreymon`, `form_clangemon`, `form_beelzemon`, `form_alphamon`, `form_bkwargreymon`, `form_ipdramonfm`, `form_ipdramonpm`, `form_metalgarurumon`, `form_gallantmoncm`, `form_susanomon` | the 16 forms (the small picture) |

`dw4_game.exe --data <game data> --export-presence-art <folder>` writes
suggested 512x512 pictures for the `logo` and `area_*` keys from your own copy
of the game (they stay on your PC; upload them under their file names): `logo`
is the title logo on a transparent square, each `area_*` picture the stage
picture its loading card shows in the middle of the loading screen (the card's
picture quad, without the name and "Now Loading" strip of the same texture),
upright, centre-cropped to a square without stretching. The form pictures are
yours to choose.

### The website's game data (`--export-web`)

`dw4_game.exe --data <game data> --export-web <folder>` writes the pictures and tables that a profile on the
project's website shows, from your own copy of the game; they never go into the repository or a release:

- `art/forms/<model>.png`: the 16 faces, 64x64, cut from the 4x4 grid of `charaicon.png` (stagis10's
  `usa_pack.igb`, else stagis12's) in the order agumon, vmon, girumon, dorumon, angelr, alpha, beelzeb,
  hekabut, weregaru, wargrey, impdrafm, impdrapm, dukecrim, susanoo, metalgaru, bwargrey;
- `art/forms_full/<model>.png`: the staff roll's renders, 256x256 (stagis20's `aus_pack.igb`, the texture
  named like the model without `p_`, Alphamon's `alpha8.png`), brightened by 255 / their brightest channel;
- `art/icons/<name>.png`: the NORMAL font's glyphs of `bectext.igb` for the item names' icons (weapon ∈,
  armor1 ∋, armor2 ∨, chip ∧, xdata ¶, fire ⊂, ice ⊃, thunder ∪, dark ∩, equipped ⊆), white with the glyph as
  alpha, on a square;
- `art/cards/card_NN.png` and `art/cards/back.png`: the album's cards, 128x128, `card01.dds` ... `card50.dds`
  of stagis11's `aus_pack.igb` (card NN is the card table's row NN-1; each texture is the whole face the
  album's model `j_shcardNN` shows) and `card00.dds`, the blank card `j_shcard00` the album shows for a
  missing one; all 51 or none (a disc without them keeps the names);
- `data/game_data.json` format 1: every `beDBManagerInfo` table of dng101b1's `usa_pack.igb` and the `card`
  table of stagis11's `aus_pack.igb`, each beDataBase group as it is (`char`, `short`, `int`, `float`, `bool`
  as the raw byte, `string`); a 7-bit ASCII cell byte for byte, any other through the game's text decoding
  (device names keep their leading icon glyph);
- `data/stat_check.bin` and `data/stat_check.json`: the status values' reference: 1,024
  records made by a fixed-seed generator (every form as current, the level bands' edges, boosts 0 / typical /
  huge / negative, every device record of the four tables in each role (W1, Board, Core, a power pocket, a
  main pocket: the first pass of each role keeps every record in place; the generator reads the roles back
  from the records it made and fails the export if a pair is missing), `+N` 0..2047, gaps, indices past the
  folder, odd kinds,
  records past their tables, a chip twice, HP 0 and above the maximum, skills and levels on the techniques'
  thresholds), encoded with `save::encode`, and what the game's own `GameSystem::apply_record` /
  `recalc_player` computed for each on a headless `Engine` with the tables of dng101b1's `usa_pack.igb`: HP, MP,
  the maxima, the stats, the resistances, NEXTEXP, WAZALIST, and for every reached form `form_stats` and the
  WAZALIST it has at its own level without equipment (`src/game/web_stat_check.cpp`, about 1 s). Another
  implementation of these formulas can be checked against them;
- `preview.html`, a local contact sheet, and last `manifest.json` (format 1, the
  exporter, `exportedAt`, the `dataHash` clients send, the tables, every file's key, size, SHA-256 and
  picture size).

Every texture comes from the decoder bottom row first and is flipped upright. The exporter checks shinka's
16 `MODEL_NAME` rows against the partner order, the needed tables (shinka, weapon, armor1, armor2, abChip,
pcTech, card, conItem), 16 faces and 10 icons with alpha, square card pictures, all 51 or none; a failed check writes no manifest and exits 1.
Every file is written, read back and compared (a picture must decode to its own pixels) and the manifest gets
the hash of what the file must hold: a file that cannot be written whole (a full disk, a locked file of an
earlier export in the same folder) is a problem, so no manifest and exit 1, never an old or cut file with a
matching hash.
`DW4_WEB_EXPORT_PROBE=1` instead writes every texture of the source stages upright and a list of their
textures and tables into `<folder>/probe` (to check the sources). The ctest `web_export` runs it twice on
`DW4_TEST_DATA` and checks the folder, then once with a folder in the place of `data/game_data.json` (exit 1,
no manifest) (`tests/web_export_check.cmake`).

Test runs talk to Discord only through `DW4_DISCORD_PIPE=<pipe name prefix>`
(a test pipe, never the real app; `dw4_presence_tests --serve <pipe> <seconds>
[ready|silent|header|deaf]` is a fake Discord that prints what it gets:
`ready` answers like Discord, `silent` takes the connection and never answers,
`header` answers with a message header and no payload, `deaf` answers and then
stops reading) and `DW4_TRACE_PRESENCE=1` prints each new activity.

### Achievements

They come from a few observe-only hooks in the reconstructed game logic (boss
death scripts and defeat flags, level ups, digivolutions, new techniques,
cards, quest goals, player defeats, critical hits, enemy defeats, story flags,
weapon fusions, loot boxes, pickups a full folder refused;
`engine/port_events.hpp`) plus the players' state after each step
(`achievement_player`). The engine
collects these events only while the host asks for them, never reads them
back, and they are in neither the state fingerprint nor a save state. Nothing
unlocks in test runs or while the campaign bot or a scripted walk plays.

What the F1 tab, the controller menu and the notices show of them (hidden
entries, those only the server can unlock, the totals, one notice for many
unlocks) is `src/game/achievement_view.*`, without a window, so its test
(`ctest -R achievement_view`) covers both menus.

A new achievement goes into both tables of `src/game/achievements.cpp` (the
rule list and its online form) behind its siblings, and into the server's
catalogue; `dw4_achievements_tests --export data/online/achievements.json`
writes the file that both sides' tests compare. Ids never change. An entry
marked `online_only` has a counter that only the server writes: the game lists
it, but has no rule for it. `saves/profile.dat` keeps the lines a version does
not know, so an older game does not lose a newer one's unlocks.

The four story bosses set their story flag again at every defeat, so
`boss_defeated` comes for each of them (`extra` 1: fallen before in this story,
which is no second finish); the title restores the same flags without a defeat.
The tracker counts a boss once per stage visit.

Side quests 2 and 5 are done when their player goes back to the lobby through
the goal (`port_stage_left`): the story flags behind them are set earlier, in
quest 2's opening scene and at every trade of quest 5.

Test runs: `DW4_ACHIEVEMENTS=1` (with `DW4_PROFILE=<file>` to keep the
profile) and `DW4_TRACE_EVENTS=1` (every event as it happens).

### Counting for the Digimon Lexicon and the results after a boss

Both read the same events after a step of the own game and change nothing in
the engine (`observe_counts` in `game_main.cpp`).

- **The lexicon** (`src/game/lexicon.*`, keys in `lexicon.hpp`): a kind is met
  when one of it stands in the picture (`lexicon_sight.*` looks once a second
  of live steps, not during a scene or a talk), falls or is won against. A
  defeat counts for the player whose hit was the last, a win for everybody who
  was there. A kind's places are marked per difficulty, not in a shuffled run.
  With cheats, or after a loaded save state, meetings and places still count,
  defeats and wins do not; a bot, a scripted walk and a replay count nothing.
  Switching the achievements off does not switch the lexicon off.
  `lexicon_start` takes over what an older profile knows (the dungeon bosses,
  Numemon, the number of earlier defeats); the profile's lines stay readable
  for older versions.
- **The results** (`src/game/run_tracker.*`, facts by `run_step.*`): a run
  goes from the first floor of a dungeon to the last blow on its boss, a tower
  together with the final behind it, and stands still in the lobby and in the
  field. Going along into a dungeon somebody else has begun starts a run "since
  you joined", also from an earlier floor of the own one. The own row always
  counts; another member's only if they were in every
  step of the run on this machine (`RunRow::counted`). The time says "from the
  start" only when the first floor began with a fresh dungeon (none of the
  flags 100-299 set). The first side quest's time is the clock on its screen.
  A monster of `/spawn`, crates, turrets and poison count for nobody.
- **The best times** (`src/game/best_times.*`): `RunResult::ranked` says
  whether a result's time may be one: from the start, never outside the
  dungeon, no closed `AchievementGate` in any step (cheats, rebalancing, a save
  state, a bot) and no staff operation applied to anybody in the stage since
  its first step (`RunStep::staff_ops`). The number of players is the most at
  once. A time is a counter of the profile with the rule "lowest",
  `run.<dungeon>.<difficulty>.<players>.v<rules>[.random]` in milliseconds, cut
  to the tenth that is shown; every version since 0.2.9 writes such a line
  back unread. `kRunRules` is the number of the rules the fights had: **a
  release that changes the fights counts it up**, so its list begins empty and
  the older times stay in the file. The keys never go to the server.
- **Another member's own row** (`RunTotals`): `own_totals` is what this machine
  can tell of a result, `take_totals` puts another member's into it;
  `RunTracker::update` and `HudResults::refresh` show it. Nothing sends them yet.

A test run prints each change of the lexicon as `[frame] lexicon KEY VALUE`,
with `DW4_TRACE_EVENTS=1` also every result; a new best time prints its line.
In a build with `DW4_ONLINE_DEV`, `DW4_TEST_BEST_TIMES=1` lets a scripted walk
with cheats set one. `dw4_best_times_tests` needs no game data.
`dw4_run_tracker_tests` and `dw4_run_step_tests` need no game data,
`dw4_enemy_counts_tests` hits a real enemy through the game's own scripts and
`dw4_boss_counts_tests` every boss once (`dw4_boss_counts_tests DATA dng308b3`:
only that stage's).

### Graphics options

Test runs read no settings.ini and take `DW4_TEXTURE_QUALITY`,
`DW4_TEXTURE_FILTER`, `DW4_LOD_BIAS`, `DW4_SHARPEN`, `DW4_SHADOW_QUALITY` and
`DW4_TEXTURE_MEMORY` ([TEXTURES.md](TEXTURES.md#graphics-options)).
`texture_memory` in settings.ini accepts 32-8192 MiB; the F1 menu offers 512
MiB to 4 GiB.

### Texture pack tools

Test runs take `DW4_TEXTURE_PACK=dir` and `DW4_DUMP_TEXTURES=dir`;
`DW4_TRACE_TEXTURES=1` prints each stage's texture memory and streaming
figures.

For pack authors, the development tool `dw4_texpack export --data ROOT --out
DIR` writes every texture of the game data at once (not only those a play
session draws) under the same names, with a manifest of formats, palette
variants, alpha, materials, languages, stages, UV use and atlas cells
([TEXTURES.md](TEXTURES.md)). Keep its output on your machine.
`tools/remaster` turns that export into a 4x pack with super-resolution models
and an edge reconstruction for lettering, and compares the result in hidden
game runs ([tools/remaster/README.md](../tools/remaster/README.md)).

### Controllers

The quick panels take the D-pad and the C-stick only, as the original does
(8034A24C).

How the Switch 2 Pro Controller works: the game reads the controller itself,
the way Steam does on Windows: the buttons through Windows' HID driver on its
interface 0, the start commands (taken from SDL's own Switch 2 driver) through
WinUSB on its interface 1; each connected controller becomes an SDL pad with
the controller's ids, so the pictures, the bindings and the player slots treat
it like any other.

Details: [ROUND_PADS_NOTES.md](https://github.com/Dekirai/DW4_PC/blob/027be8840cf67befdf05f7c28290fd0e807b28c3/docs/ROUND_PADS_NOTES.md),
[ROUND_SW2WIN_NOTES.md](https://github.com/Dekirai/DW4_PC/blob/027be8840cf67befdf05f7c28290fd0e807b28c3/docs/ROUND_SW2WIN_NOTES.md) (the Switch 2 Pro Controller;
[ROUND_LIBUSB_NOTES.md](https://github.com/Dekirai/DW4_PC/blob/027be8840cf67befdf05f7c28290fd0e807b28c3/docs/ROUND_LIBUSB_NOTES.md) the earlier libusb round).

### Crash reports

`src/game/crash_report.hpp`. On Windows an unhandled exception (a stack
overflow in any thread among them), `abort()`, an uncaught C++ exception (the
main thread's `std::terminate`; in other threads the `abort()` it ends in, as
the UCRT keeps the terminate handler per thread: with the exception's text
either way), an invalid CRT parameter or a pure virtual call writes into
`crash\` next to the program: first an entry in `crash.log` (version, commit,
the exception, the place as `module+offset` and a stack walk of up to 32
frames as `module+offset`, also from address 0 after a call through a null
pointer) and the marker `pending.txt`, then a copy of that run's
`saves\game.log` as `.log` (when the run logged there), a minidump
`dw4_crash_<UTC date>_<time>.dmp` (threads, registers, stacks and modules; no
heap, and of the stacks only what a stack walk reads: every aligned 8 bytes
that do not point into a module's image or a dumped stack are zeroed before
the dump is closed, as the main thread's stack always holds `run()`'s frame
with the online account forms and the cloud backup's login; a dump that
cannot be filtered is deleted, `MiniDumpFilterMemory` leaves x64 stacks
unfiltered; so no save or account data) and the entry's last line: the report's files or why
one is missing (`no dump (error N)`, `no log copy (error N)`); the marker then
names the dump or the copy (it stays `crash.log` when neither could be
written). One report per run: a thread that crashes while another writes the
report waits for the process's end (a minute at most). A stack overflow's
report is written by a thread of its own, made at the install (it only
waits): the faulting thread has a few KB of stack left. (`saves\game.log` is
open for others to read, not to write, while the game runs,
`src/game/program_output.cpp`: the copy and an editor need that; a second game
started from the same folder meanwhile writes no log, as before.) On Android
a signal handler (SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT, SIGTRAP; on its
own stack) writes `crash/dw4_crash_<date>_<time>.txt` under the app's files
folder (the signal, the registers pc / lr / sp, a backtrace as
`library+offset`), the same `crash.log` entry and marker, then hands the
signal on to Android's own handler (debuggerd's tombstone stays). Its first
line and the marker use `write(2)` and arithmetic only; `crash.log`'s entry
and the registers (`dladdr`, the linker's lock) and the backtrace (the
unwinder's locks) are not async-signal-safe and come after them, the
backtrace last. The next start shows a 20-second notice
with the file's name and prints `crash report: ...` into the log; the five
newest reports are kept. Release builds make no PDB, so the offsets and the
dump name no function; only a PDB of the release's own build would: a later
build of the same commit with a PDB links differently (`/DEBUG` turns
`/OPT:REF`, `/OPT:ICF` off and incremental linking on) and a newer compiler
moves the code too. Until a release keeps its build's PDB (privately: a PDB
names the build machine's folders), its offsets are found by reading that
release's `DW4_PC.exe` around them.
`DW4_NO_CRASH_HANDLER=1` installs no handler (the run logs `crash report: no
handler in this run`; the notice of an earlier crash still shows; Android's
test runs pass it as `--env DW4_NO_CRASH_HANDLER=1`, which is read before the
handler would be installed); `DW4_TEST_CRASH` above crashes on purpose;
`tests/crash_report_tests.cpp` checks the names, the notice and the clean-up
(also beside file names the ANSI code page cannot hold) and on Windows the
handler itself in child processes that crash on purpose (a write through a
null pointer with and without a game log to copy, one whose dump cannot be
written, a call through a null function pointer, an exception leaving a
`std::thread`, a stack overflow in the main and in a worker thread, two
threads crashing at once, text on the stacks of the crashing main thread and
of a waiting worker: the dump keeps no 8 characters of it in a row, but the
return addresses into the program).

Each entry of `crash.log` holds the run's graphics line as well
(`src/game/graphics_facts.hpp`), the one the game log starts with and repeats
when F1 closes on other settings: the card, the driver, the window, the
display's rate, anti-aliasing and vsync as asked and as granted, the frame
limit, the preset with its values, whether a texture pack is in use and
whether the context tells about resets. It holds no folder and no pack's
name.

`crash/running.txt` (Windows; not in test runs) is the mark of a run, held
open while the game plays and removed at its normal end. Many drivers end the
program themselves after a reset, without an exception, so no report is
written: the mark that stays is all there is. The next start then shows a
notice and logs the old run's graphics line. The file also counts troubled
runs in a row (left marks and resets, each reset written at once); from two
on the start offers a window, vsync, 60 pictures per second, no
anti-aliasing, no smooth motion and the Original graphics
(`use_safer_graphics`), before the window opens. Return and Escape start as
before: a mark also stays when the Task Manager ended the game. A shutdown
or sign-out with the game open is a normal end (`RunMark::watch`). A second
game from the same folder leaves the first one's mark alone.

### A graphics reset

Windows restarts the graphics driver when the card does not answer for about
two seconds; every OpenGL object of every program is lost then.
`open_game_window` asks for a context that is lost with a reset and says so
(`GL_ARB_robustness`), and for an ordinary one, at the same anti-aliasing,
where the driver refuses that. The loop asks `glGetGraphicsResetStatus` once
per pass, before its first OpenGL call, and `src/game/gl_reset.hpp` decides:

1. The log gets `graphics reset: ...` with whose commands it was (this
   game's, another program's, unknown), the stage, the frame and the time.
2. It waits up to two seconds for the driver.
3. A new context replaces the lost one and `rebuild_graphics`
   (`host_view.hpp`) makes every object again, the way Android does after a
   lost context. The player sees a notice and the game goes on.
4. When any of it fails, or at a second reset within five minutes, the game
   ends in the normal way: settings, achievements and the online character
   are saved and the room is left, all without an OpenGL call
   (`forget_graphics`), then a message says why. The exit code is 4, and no
   update is installed after it.

The screens before the game (the LAN lobby, a conversion) ask as well and
make the menus' graphics again (`keep_window_context`). While a picture is
drawn nothing may fail because its context is gone: every shader program is
made in `GlRenderer::create_objects`, inside the guarded rebuild, never at its
first use (only OpenGL ES' depth probe is, which catches its own failure).

This answers a reset; it does not prevent one. What a driver does after a
real one is the driver's: some end the program before it can ask.
`tests/gl_reset_tests.cpp` runs every way through the guard with a made-up
driver and clock. The game's own side is checked with `DW4_TEST_GL_RESET`.
The online tests GR1 (the group goes on) and GR2 (no new context: the
character is saved, the room is left, exit code 4) do so in a room.
Never provoke a real reset for a test.

What the renderer does so that it asks less of a driver: a picture's particle
quads are packed into one vertex and one index buffer
(`stream_geometry.hpp`), a skinning palette is never read outside its
texture, no texture is sampled while it is drawn into, a minimised window
draws no scene, and without a frame limit the loop is held at 360 pictures
per second or twice the display's rate, whichever is more (`held_rate`). The
OpenGL error flag is read once per second in every run. After a
`GL_OUT_OF_MEMORY` the meshes, the unused textures and the game's own ones go
(what is drawn is made again, so nothing that failed stays broken) and the
texture budget is halved for the rest of the run; the next time comes 60
pictures later at the earliest, then 120 and so on (`ReliefClock`).

### The icon

`tools/icon/make_icon.py` (Pillow) draws the program's icon from its own
construction: our own "4", a heavy italic "4" with a closed top in the shape
language and the colours of the "4" in the Digimon World 4 title logo (a pale
yellow face warming to orange at the foot, a thin dark keyline, a thick blue
rim with bevelled facets, a blue counter). It is drawn from the script's
numbers (stem, cross bar, diagonal, slant, rim), never traced from or built
on the logo; no picture or texture of the game is used, committed or
packaged. The script writes every icon file: `src/game/res/dw4_pc.ico` (16 to
256 px; 16 to 32 px a plainer "4" with less slant, no facets or keyline, so it
stays readable; `src/game/res/dw4_pc.rc` puts it into `DW4_PC.exe`, whose
first icon SDL also takes for the window), Android's adaptive icon
(`res/mipmap-anydpi/ic_launcher.xml` with vector foreground (the face's
gradient as an `aapt:attr` gradient), background (blue-violet, lighter in the
middle) and monochrome layers; no bitmaps, the app needs Android 13) and
`tools/icon/dw4_icon.svg` (the same "4" as SVG). `make_icon.py --preview
FILE.png` also draws every size on a dark and a light ground and the Android
icon under two masks. Change the script, never the generated files.

## Online development

A development client is a build with `-DDW4_ONLINE_DEV=ON` in a build folder of
its own (for example `build\OnlineDev`). Only such a build takes a server from
the environment: `DW4_ONLINE_SERVER=127.0.0.1:<port>`, a loopback address and
nothing else, and `DW4_ONLINE_PIN=<pin>`, the base64 SHA-256 of the public key
in that server's certificate. A release build ignores both and knows the
project's server only. The test server such a client plays against, and the
scenarios with several real clients, lie with the server's project.

This repository tests the client without a server:

- the online tests of CTest (`tests/online_*.cpp`, `tests/chat_tests.cpp` and
  others). `tests/online_fake_hub.hpp` stands in for the relay, and the golden
  vectors in the tests and in `data/online` hold the bytes both sides must agree
  on;
- the ctest `online_script` checks the language of the scripted online runs
  (`src/game/online_script.hpp`), which drive real clients in a test run;
- a LAN session needs no server and runs the same lockstep: two copies on one
  PC, `--host --players 2` and `--join 127.0.0.1`
  ([PLAYER_GUIDE.md](PLAYER_GUIDE.md#lan-and-direct-play)).

The design of the seamless online co-op is [SEAMLESS.md](SEAMLESS.md) (section
19 for the world without rooms): 19.7 the arrival prompt and who arrives with
whom, 19.6.7 what the others see when a host's connection drops.

The Android app reaches a loopback server of the PC from the emulator (or a
device) through `adb reverse` of its HTTPS and relay ports: an APK built with
`-Pdw4.onlineDev=true` (a `DW4_ONLINE_DEV` build) takes
`--env DW4_ONLINE_SERVER=127.0.0.1:<port>` and `--env DW4_ONLINE_PIN=<pin>`
in a test run's `dw4args`. Its HTTPS goes through the platform's
`javax.net.ssl` with the same pinning rules, its relay link is the same TCP
code ([ANDROID.md](ANDROID.md), "The online transport").

## Online server (DW4Online)

DW4Online, the project's server (accounts, the online character, the relay,
the website), is developed as a separate project that is not public. This
repository builds, tests and releases the game without it, and it owns what
both sides must agree on:

- the online protocol: `kOnlineProtocol` in `src/game/online_run.hpp`
  and [SEAMLESS.md](SEAMLESS.md) 6 with its appendices;
- the shared data in `data/online`. A file there is changed here first, with its
  generator in `tools/online` where it has one, and the server takes the new
  file over ([The contract with the server](#the-contract-with-the-server));
- the golden vectors in `tests/` and `data/online`: a change of the bytes shows
  as a failed test.

A change of the messages, or of what a tick of a shared session computes, raises
the online protocol. A game whose protocol the server does not admit says
"Update required", so such a change is released only together with a server that
knows it ([RELEASE.md](RELEASE.md)).

Comments and older notes also name design notes that are not in `docs/`: they
lie with the server's project.

## The contract with the server

What the game and its server must agree on is in `data/online`, and the game
has the originals. `data/online/contract.sha256` is the manifest: every shared
file with its SHA-256; the first 12 digits of its own SHA-256 are the
contract's id. The server's side works on the same bytes. Not shared:
`session_values.txt` (the game's own) and `stage_graph.json` (the server's own).

- `wire.json`: `kOnlineProtocol` and the lowest protocol the relay admits, the
  message types, limits, reserved user names, the settings hash and the golden
  bytes of every message. ctest `online_wire` holds the game's code to it, the
  server's `WireGoldenTests` the relay's; a vector only one side knows fails.
- `characters.json`: the requests, answers and refusals of the up to four online
  characters' addresses, by hand. ctest `online_characters`, and a test of the
  server.
- `achievements.json`, `areas.json`, `chat_charset.txt`, `lexicon.json`,
  `lexicon_stats.json`, `record_golden.json`, `spawn_monsters.txt`,
  `staff_golden.txt`, `story_golden.json` and `story_sets.json`: tables and
  golden vectors, each with a test on both sides (`staff_golden.txt`: ctest
  `staff_golden`, with the game data). `lexicon.json` is the Digimon Lexicon's
  list (`src/game/lexicon_data.cpp`), `lexicon_stats.json` one example of the
  field `kinds` of `POST /stats` and what the server keeps of it (ctest
  `lexicon`).

After a change on purpose, in this order:

```bat
rem 1. The changed file: for wire.json (its "minimum" and "refused" by hand),
build\Release\dw4_online_wire_tests.exe --write data\online\wire.json
rem    for the achievements,
build\Release\dw4_achievements_tests.exe --export data\online\achievements.json
rem    for the Digimon Lexicon's list,
build\Release\dw4_lexicon_tests.exe --export data\online\lexicon.json
rem    for the staff tools' effects on a character (GAME: the extracted disc).
build\Release\dw4_staff_golden_tests.exe --write GAME
rem 2. The manifest.
cmake -DWRITE=1 -P tests/contract_check.cmake
rem 3. The server's side, until its tests are green again.
```

ctest `contract` is red while a file is not the one the manifest names.
`contract_peer` compares the manifest with the server's checkout that
`DW4_SERVER_DIR` names and is skipped without it; with `DW4_CONTRACT_STRICT=1`
(a release) a missing or different one is an error. The server's `ContractTests`
do the same the other way round with `DW4_GAME_DIR`. The files have LF line ends
in every checkout (`.gitattributes`). After a merge conflict in `wire.json` or
the manifest take either side and write both anew.

## Release builds and the server pins

Player builds connect only to the project's server and take its certificate
pins from the build: `local/online_pins.txt` (not in Git; one base64 SHA-256 of
the server's public key per line, the key in use first, then the spare, `#`
starts a comment) or `-DDW4_ONLINE_PINS="<in use>,<spare>"`. The pins come from
whoever runs the server. A build without them refuses the server ("Online play
is not available in this build yet"). The Android app's native build is the
same root `CMakeLists.txt`, so an APK takes the pins the same way from the
checkout that builds it. Release
packages are meant to be configured with `-DDW4_ONLINE_REQUIRE_PINS=ON`, which
makes missing pins a configure error (`build.ps1` has no switch for it; pass it
to CMake). A build from the public source therefore plays offline and over LAN
only.

The online client and server compare versions: the client asks the server's
status and refuses to connect when the server's minimum protocol or minimum
version is newer ("Update required ..."); the game's version is the CMake
project version (`DW4_PC_VERSION`).

No path of the build machine ends up in the binaries: every build cuts the
checkout, the build folder and the FetchContent source folders off `__FILE__`
(`cmake/trim_build_paths.cmake`: `/d1trimfile:` for MSVC,
`-fmacro-prefix-map` for GCC and Clang; SDL's release asserts read
`sdl3-src/src/...`). The configure step warns when a dependency's sources lie
outside those folders. A release package's executables can be checked with
`grep -a -o -E "Users[/\\][ -~]+" DW4_PC.exe` (no output). Release builds
make no PDB; a build with one (RelWithDebInfo) names the PDB's absolute path.

## Release packages

The game's release zip is `DW4_PC-<release>-windows-x64.zip`. The release
number is `DW4_PC_RELEASE` in `CMakeLists.txt`, the game's own version the CMake
project version beside it; the table in [RELEASE.md](RELEASE.md) lists both for
every release.
`cmake --install` produces exactly its layout:

| Path | From |
| --- | --- |
| `DW4_PC.exe` | `dw4_game` (renamed) |
| `dw4_catalog.exe` | the mod authors' path finder ([PLAYER_GUIDE](PLAYER_GUIDE.md) "Content mods") |
| `README.md`, `LICENSE`, `THIRD_PARTY_NOTICES.md` | the repository root |
| `licenses\` | SDL, Dear ImGui, stb, Zstandard (from the fetched sources), enbrip, pl_mpeg |
| `docs\PLAYER_GUIDE.md` | the player docs only; README and the guide link every other doc on GitHub |
| `tools\verify_game.py` | the copy check of PLAYER_GUIDE "Game data" |
| `lang\<code>\language.ini`, `textures.tsv`, `game.tsv` | every pack in `data/lang`; `game.tsv` only as the committed fan translation in the shipped form (no English text, [L10N.md](L10N.md) 2) |
| `lang\pal_map.tsv` | the PAL import's map, `data/lang/pal_map.tsv` byte for byte: places, positions and hashes, no text of the disc ([L10N_PS2.md](L10N_PS2.md) 8) |

No `dw4_inspect`, no developer docs, no PDB, never a pack of the PAL import
(`data/lang/<code>-pal`: the official text a player imports from their own
disc). The zip is made by

```bat
powershell -ExecutionPolicy Bypass -File scripts\package_windows.ps1 -Version 0.2.1
```

It configures `-BuildDirectory` (default `build\Package`) as the release game
(Release, `DW4_ONLINE_DEV` and `BUILD_TESTING` OFF, `DW4_GAME_CONSOLE` OFF,
`DW4_ONLINE_REQUIRE_PINS` ON: the pins of `-CMakeArgs
"-DDW4_ONLINE_PINS=<in use>,<spare>"`, else of `-PinsFile FILE`, else of
`local/online_pins.txt`; `-NoPins` makes a test package without any pins, not
even `local/online_pins.txt`'s, that plays offline and over LAN only; both pin
variables are passed on every run, so a value of an earlier run never stays in
a reused build folder's CMake cache), builds `dw4_game` and `dw4_catalog`,
installs into a fresh
`<build>\package\DW4_PC-<version>-windows-x64` and checks it: exactly the
files above (the language files must be tracked in git), a `game.tsv` only
as the committed fan translation's shipped form, byte for byte
(`scripts/lang_rules.ps1`: its title line, the header row `id, english_hash,
translation, flags`, no English or notes column, no comment after the header,
the bytes of `data/lang/<code>/game.tsv` as committed), `lang/pal_map.tsv`
as the committed map, byte for byte and of map rows only
(`Test-PackagedPalMap`; `release.ps1` checks the zip and the APK with it
too), no
PDB / ILK / EXP / LIB, no file that names a profile folder (`Users/` or
`Users\`, ASCII or UTF-16) or a PDB path, `DW4_PC.exe` a Windows program (PE
subsystem 2) without a C++ runtime DLL (`dumpbin /dependents`) that holds
exactly the pins of their source. Only then it
writes `-OutputDirectory` (default `dist`)`\DW4_PC-<version>-windows-x64.zip`
(the files at its root, `/` separators) and `<zip>.sha256` (`sha256sum -c`
reads it) and lists the zip's content and the pins with their source (public
values: compare them with the ones the server's operator gave you). It refuses a checkout with changes to
tracked files (`-AllowDirty`) and an existing zip (`-Force`); `-CMakeArgs`
passes more configure options (for example `FETCHCONTENT_SOURCE_DIR_*` to
build without downloads), `-Jobs N` the build's parallel jobs.

Since 0.2.2 (its signed draft; 0.2.3 is the first published release made this
way) a release is made by `scripts\release.ps1`
([RELEASE.md](RELEASE.md)): it calls `package_windows.ps1` for this zip (the
same layout and content rules, with the release's commit compiled in) and
builds the Android APK from the same commit.

## Further documentation

| Document | Content |
| --- | --- |
| [ARCHITECTURE.md](ARCHITECTURE.md) | Engine layers, frame step, messenger, managers, scene graph, collision |
| [PORTING_STRATEGY.md](PORTING_STRATEGY.md) | Working method, research tooling, next steps |
| [ROADMAP.md](ROADMAP.md) | Acceptance gates and their evidence |
| [ORIGINAL_BASELINE.md](ORIGINAL_BASELINE.md) | The original game's systems and their state |
| [SAVES.md](SAVES.md) | Save files, card states, GC save import, the character record |
| [TEXTURES.md](TEXTURES.md) | Texture decoding, graphics options, texture pack format 2, `dw4_texpack` |
| [L10N.md](L10N.md), [LOCALIZATION.md](LOCALIZATION.md), [L10N_PS2.md](L10N_PS2.md) | Display languages and language packs; the PAL PS2 release's German text |
| [SEAMLESS.md](SEAMLESS.md) | The online co-op design: the client and the protocol |
| [ANDROID.md](ANDROID.md), [CONSOLE_MENU.md](CONSOLE_MENU.md) | The Android port in progress (AYN Thor) and its console-style F1 menu |
| [Research archive](https://github.com/Dekirai/DW4_PC/tree/027be8840cf67befdf05f7c28290fd0e807b28c3/docs/research) | Reverse-engineering notes (DOL addresses, recovered behavior) |

## Historical notes

The [original research](https://github.com/Dekirai/DW4_PC/tree/027be8840cf67befdf05f7c28290fd0e807b28c3/docs/research) and [round reports](https://github.com/Dekirai/DW4_PC/tree/027be8840cf67befdf05f7c28290fd0e807b28c3/docs) are preserved in the 0.7.0 snapshot. To read a file mentioned in an older source comment, use its original path with `git show 027be884:docs/research/VALIDATION.md` or `git show 027be884:docs/ROUND_PADS_NOTES.md`.

## Repeat rides and Mod counts on drops

### Story

The two permanent unlocks belong to the save that owns the story. The
Normal ride must reach the point-zero exit. In `StageCtlManager` observe
the scripted NEXTSTAGE before remapping, ignoring an already named target.

| Route | Exit | Flag | Other requirements |
| --- | --- | --- | --- |
| NumeNume River, stag0103 | stag0104, matz00 | 894 | All ten rescues, 89 through 98 |
| Train, stag0203 | stag0205, matz04 | 895 | Power Plant arrival |

Normal rescuing the last elf also sets 896. This rules out the older-save
inference if the boat sinks after that rescue. Only 894 then proves arrival.
On saves predating this change the best available evidence is the first
Normal boss clear and ten rescues (708 and 714 through 723), or the Normal
Power Plant switches (801). A Normal game can also use its active fields.
These older saves have no record of the precise order of events.

### Repeating a ride

Hold D-pad Down alone for 60 consecutive simulation ticks after gaining
control. All present players must agree. Release, opening a panel or losing
control breaks the hold. Timed runs disable it. The HUD renders a short
reminder and brings it back as soon as someone votes.

Before taking the named boat exit, the simulation sets just the missing
rescue flags in the active difficulty. Keep flag 99 untouched. The usual
story merge and stage barrier carry the change through. No extra drops,
switches, bosses or completion credit are awarded. The train goes straight
to the Power Plant entrance. Use matching clients and server (online 67,
LAN 57). The vote is in the tick checkpoint and fingerprint. Earlier
recorded steps do not have bit 32 and cannot trigger the new ride logic.

### Drop names

Match the actual ITEM label to ITNAMEFONT and draw its rolled Mod count
next to the existing text. Only identified weapons and boards qualify.
The minimum filters the number alone. It never changes pickups or inventory.
The native options, desktop HUD and console HUD share one local setting.

### Checks

- `ride_skip` uses the real cage hit script, both exits, four difficulties,
  solo and party input, a checkpoint one tick before skipping, the online
  story merge and control after entry. Test with extracted game data.
- `comfort_hud` exercises the label on a generated weapon and verifies a
  hidden count still allows pickup. `menu_ops`, `console_nav` and `i18n`
  cover the settings and text.
- For a manual session, try one rider holding early, then both. Leave
  the room and reload the story. Verify ten rescues only on the intended
  difficulties and confirm the train left the switches alone.
