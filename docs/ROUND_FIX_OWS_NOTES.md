# Round fix-ows (an own window's sound): notes

Branch `fix-own-window-sound` from main a5c9cc1f (release 0.2.3: game 0.48.0, online protocol 52, LAN 45). The owner's
report of 2 December 2026: online, in an instance, the pause menu has no sound any more. Nothing is pushed or merged
into main.

## 1. Commits

| Commit | What |
| --- | --- |
| 8e276201 | trace only: DW4_TRACE_SOUND names every started sound's owner ("owner N", -1 the instance's) and logs once per sound when this machine's output leaves one out ("mix drops ..."); the build of this commit is the "before" build of every comparison below |
| bc3e83e7 | the fix (section 3), the ctest, SEAMLESS.md 5.3's picture-and-sound paragraph |
| ad138309 | the online scenarios OWS1 and OWS2, these notes |
| 3f8e9535 | the review's findings (section 8): a repeat lock per member, the output's filter by the sound a voice started for (`sndf::Mirror::Tag`), the tests through the real mixer |
| after it | section 8 of these notes |

## 2. The reproduction

All runs hidden and muted, one game at a time (two for the loopbacks), idle priority, behind the load gate. Scripts
and logs in the worktree's local `build/ows` (gitignored): `ows.sh`, `repro/repro.sh`, `loop.sh`, `online.sh`,
`lan_ows.sh`.

**Single-process runs** (`repro/repro.sh`): a direct dng101b1 start (`--stage dng101b1 --loading fast`), 2400 frames,
`DW4_TRACE_SOUND`, `DW4_TRACE_FINGERPRINT=60`, `DW4_TRACE_NET=1` and the audio dump. Player 1 opens START at frame
900 and presses DOWN, DOWN, UP, A (a page), B, B (closed); in the two-player cases player 2 does the same 600 frames
later. The online rules come from the test variables `DW4_ONLINE` (the present members) and `DW4_CAM_LOCAL` (this
machine's member, the output's listener): `solo` is a one-member instance (the member's own window, as online alone),
`duo0` / `duo1` two members with both windows, heard from slot 0's / slot 1's machine; `off` is offline; `hub` the
lobby stagML11 with the online rules (a hub: no own windows; the direct start shows the lobby's opening talk, whose
window sounds, i_talkwn and i_talkky, are counted there; the lobby's START window is the online scenario OWS2's).

| Case | Window sounds before (owner) | Window sounds after (owner) | Output drops after |
| --- | --- | --- | --- |
| off | 14 (-1) | 14 (-1), the same lines | 0 |
| solo | **0** | 14 (slot 0) | 0 |
| duo0 | **0** | 14 (slot 0) + 14 (slot 1) | 14: slot 1's, on slot 0's machine |
| duo1 | **0** | 14 (slot 0) + 14 (slot 1) | 14: slot 0's, on slot 1's machine |
| hub | 6 (-1) | 6 (-1), the same lines | 0 |

The window's 14 sounds offline: WINDOW_OPEN (the frame i_stbase / i_messwn and the menu i_stmenu01), CURSOR_MOVE
three times, CURSOR_DECIDE, CURSOR_CANCEL twice and WINDOW_CLOSE of the cursor i_stcursor02 and the menu, every one a
cue of the model's SE set (beSeInfo: `sound subcommand queued CURSOR_MOVE of i_stcursor02#0`). In the own window
(before) the copies are made (`DW4_TRACE_SCENES`: `own copy i_stbase@0#0`, `i_stcursor02@0#0`, ...) and the cursor
moves (`DW4_TRACE_SELECT`), but no cue is ever queued: the window is silent on every machine, alone and with others,
host and guest alike (slot 0 and slot 1 the same).

The audio dumps: offline `75d55e30`; solo and duo before `23cd5907` (the same run without the window's sounds); after
the fix solo and duo0 give `75d55e30`, the offline audio to the sample (slot 1's window is left out on slot 0's
machine), duo1 `14fc9239` (slot 1's own window only). Offline and hub: audio, fingerprints and net fingerprints equal
before and after.

The ctest before the fix (the fix's tree with `Engine::own_copy_slot` answering -1 for every name, which gives the
old behaviour):
`window sounds: slot 0; slot 1; ...` and `Online test failure: own menus: slot 0's window starts WINDOW_OPEN as slot
0's own`.

## 3. The cause and the fix

The START window outside the hubs is the member's own since round 63 (SEAMLESS.md 5.3): its window models and cursors
are copies named `name@slot` (`copy_name`, src/engine/online_scenes.cpp:56; `ModelCtrlManager::add_copy`
src/engine/model_ctrl.cpp:278, `ActionManager::add_copy` :2961, `SelectCtrlManager::add_copy` src/engine/ui.cpp:676).
The window's sounds are cues of the models' SE sets, which are keyed by the original's name. Line numbers of
a5c9cc1f:

1. **The cues never start.** An action start calls `SoundManager::action_started(engine, ram.info_name, ...)`
   (src/engine/model_ctrl.cpp:3340), which looks the set up under the copy's name (`se_sets_.find(model)`,
   src/engine/managers_core.cpp:1303): no set, no MODELCTRL SETSOUND, no sound subcommand, no sound. This is the
   reported bug.
2. **A copy's sounds had no owner.** The copy's sound subcommands play in `ModelCtrlManager::update_sounds`
   (src/engine/model_ctrl.cpp:2197) and a cursor copy's CURSOR_NG in `SelectCtrlManager::update` (src/engine/ui.cpp:772,
   857 / 866), both outside the member's `SceneScope`, so `scene_scope()` is -1 there (managers_core.cpp:1725 / 1880):
   once (1) is fixed, the window's sounds would have played on every machine.

The suspects of the report, checked: the scope's and the listener's numbering agree (scope = the slot = `view_slot`,
duo0 / duo1 above, for slot 0 and slot 1); the listener follows `set_online` / `set_view_slot` (online.cpp:337,
online_scenes.cpp:92) and is right in every run; no muted or presentation-only path and no HostView gain is involved
(after the fix the solo output equals the offline output bit for bit).

The fix (bc3e83e7):

- `Engine::own_copy_slot` / `own_copy_source` (online_scenes.cpp): the member and the original's name of a copy's name.
- `SoundManager::action_started` looks a copy's set up under the original's name; the copy queues the cues.
- `SoundManager::OwnSounds`: while a copy's sound subcommands play (`update_sounds`) and while a cursor copy updates
  (`SelectCtrlManager::update`), the sounds started belong to the copy's member (`SoundManager::sound_owner`: that
  slot, else the scene scope as before). A copy's BGM or ambience start is kept out like a scope's.
- The output's filter is one predicate, `SoundManager::heard_here(owner)`, which `mix_frame` uses for the streams and
  the sfp voices as before; `held_sounds()` lists the held sounds with their owners (tests).

What changes where: offline, in LAN sessions and in the hub stages no copy and no scope exists, so nothing changes
(det.sh, the save state suite). Online the own windows' cues now start, in every member's simulation alike, with the
member as owner; the wire, the tick layout and the server are unchanged. The NPC talks and map recorders (the other own
scenes) use `i_*` copies the same way (their talk window i_talkwn is not one of the shared overlays), so their window
sounds were silent online too and start now by the same code; no run of a talk was made here.

## 4. The test

ctest `online`, scenario 6 "dng101b1 own menus" (two members open their own windows 200 frames apart, a third joins
meanwhile; a second engine and a joiner restored with both windows open must agree): every sound the game starts is
recorded with its owner (`held_sounds`). New checks: each window starts WINDOW_OPEN, CURSOR_DECIDE, CURSOR_CANCEL,
CURSOR_MOVE and WINDOW_CLOSE as its member's own; no CURSOR_* sound of the instance while only own cursors run (the
joiner's digivolution prompt, the shared overlay i_zzstchgwn, is an instance cursor and plays the instance's); the
output's filter fed with those real owners plays each window sound on its member's listener alone and every sound with
no listener (offline). Before: fails (above). After: `window sounds: slot 0 CURSOR_CANCEL CURSOR_DECIDE CURSOR_MOVE
WINDOW_CLOSE WINDOW_OPEN; slot 1 ...; 36 own sounds, 0 cursor sounds of the instance without an instance cursor`,
40,258 online checks passed (the second engine and the joiner agree with the window sounds in the state).

## 5. Checks (bc3e83e7)

- **Builds**: `rel` (Release, DEV off, game md5 `ff4585f9`) and `dev` (DEV on, tests, game md5 `2dcadfdd`), no errors;
  no warning in a changed file (the C4996 getenv warnings and assets.cpp's C4457 as before).
- **ctest** (`dev`, `-j1`): 74 of 74 (int-023's count).
- **det.sh** twice (`rel`): every run 20 lines, md5 `4004f056`, audio `396cb219`.
- **The save state suite**: 17 of 17 identical after loading.
- **Python**: `unittest discover` in tools/online_test, 30 tests OK.
- **LAN loopback** (`lan_ows.sh`, two hidden games on loopback, the host's player 1 opens START in dng101b1 and moves
  the cursor, the guest joins as player 2; the build before the fix on both sides, then the fix on both sides): every
  run 40 fingerprint lines md5 `4d17168b` on host and guest, final fingerprint `cba8128773cc91ce`; 52 sound lines on
  each side (the window's 14 sounds among them, owner -1: LAN plays the original window, heard on both machines), 0
  differing lines before / after, audio `74784727` on all four, no drop, no desync.
- **Online loopback** (`loop.sh`: tools/online_test/run.py with real hidden `DW4_ONLINE_DEV` clients, this worktree's
  server built with `--no-restore` after an offline restore, an own mysqld on 3781, test ports 61200-61239; "online
  protocol 52" in the logs). New scenarios: **OWS1** (a, the instance's host, slot 0, and b, its guest, slot 1, in
  stag0101: a opens its own window and browses its pages, then b) and **OWS2** (a alone: the lobby's window, a hub
  stage, then its own window alone in stag0101); both with `DW4_TRACE_SOUND` and `DW4_AUDIO_MIX` (the mixer runs
  without a device).
  - Before (the build of 8e276201): OWS1 fails as it should: after the two met, 0 window sounds on either machine (a
    and b shared 3180 ticks with equal fingerprints, the windows opened and closed).
  - After (bc3e83e7): **OWS1, OWS2, PL1 and J1 passed** (4 of 4). OWS1: each machine starts both windows' 19 sounds
    each (a's as owner 0, b's as owner 1); a's output leaves out b's 19, b's output a's 19 (plus 2 tails of a's sounds
    after their sfp entries were freed); no "mix drops" of a machine's own; a+b 3180 ticks equal, no statehash
    mismatch. OWS2: the lobby window's sounds are the instance's ("of i_stcursor02#0", owner -1), the window alone in
    stag0101 starts its 19 as a's own, nothing left out. PL1: `[9136] player 0 arms w_dagger01` on a and b, 4020 ticks
    equal. J1: b joined from a checkpoint, 4020 ticks equal, no statehash mismatch.

## 6. Release 0.2.1, compatibility

**0.2.1 has the same bug.** v0.2.1 (c67f77d6) contains round 63 with the same code: `action_started` looks up
`se_sets_.find(model)` (src/engine/managers_core.cpp:1300), called with the copy's name (src/engine/model_ctrl.cpp:3438),
copies named by `copy_name` (online_scenes.cpp:56), the subcommands played outside the scope (model_ctrl.cpp:2217).

**Client only.** No protocol, wire, tick layout or server change. Mixing builds of protocol 52: the window's cues draw
nothing from the SNDF's random value (`DW4_TRACE_NET`: the net fingerprints of solo, duo0 and duo1 are equal before and
after the fix), so a fixed and an unfixed client stay together in an instance; their tick states differ after the first
own-window sound (the play serials and the sfp entries are part of `SoundManager::tick_state`). A local scenario
(OWS1 with b on the build before the fix through run.py's `--old-game-exe`, not committed) shows it: a and b shared
3180 ticks with equal net fingerprints, no desync, but the relay logged 3 statehash mismatches and marked the
instance's checkpoints suspect (a join there goes the classic way). Since 0.2.3 is not published yet, the fix can
ship with it (the drafts rebuilt) without a protocol bump.

## 7. Left

- Mixed builds: a client of the fixed build and one of 0.2.3 as drafted (both protocol 52) play together but disagree
  on the tick state hash after the first own-window sound (section 6). The drafts of 0.2.3 should be rebuilt with the
  fix before the owner's device test and the publication; a protocol bump (53, server and client) is only needed if
  builds without the fix are already in players' hands.
- The sfp voice filter reads the game's current sfp entry, while the audio's copy of the SNDF plays a few frames
  behind: the tail of a sound whose entry the game already freed keeps that entry's last owner (correct, seen as the
  two extra drops in OWS1), but a tail whose entry a new sound of another owner took at once follows the new owner for
  those frames. Inaudible in the runs; the exact fix would carry the owner through `sndf::Mirror`'s calls. (Done in
  3f8e9535, section 8.)
- The repeat guard of SOUND PLAY (a sound effect of the same name within 50 ms is ignored, `se_recent_`) is one for the
  whole instance: two members' windows playing the same sound within three frames give the second member none. As the
  original (one window at a time); not changed. (Changed in 3f8e9535, section 8: a lock per member.)
- NPC talks and map recorders (own scenes) take the same code path; no run of one here. The Android build carries
  the same engine code; no APK was built (no device test here). (Both tested in the ctest since 3f8e9535, section 8.)

## 8. The review's findings (3f8e9535)

Each finding was checked against the code before a change; all four are real, none was skipped.

| Finding | Verdict | Fix |
| --- | --- | --- |
| a. The ctest does not test the output: it fed `heard_here` the owners itself, so a swapped slot or a removed filter in `mix_frame` passed | real: scenario 6 called `heard_here` directly, no test ran `mix_frame` online | the tests render through the real mixer (below) |
| b. SOUND PLAY's 50 ms repeat lock (`se_recent_`) is one for the instance | real (section 7 had left it): two members' sounds of one name within three frames gave the second none, and an own sound swallowed an instance sound the other machines hear | a lock per member |
| c. No test of the NPC talks and map recorders | real: no run of either | ctest cases for both |
| d. The filter should carry the owner through `sndf::Mirror` | real, and worse than section 7 said: a SEQ_SET of a running sequence (0xB038) keys its voices off and sets their sequence to 0, so the filter (which looked at sequences 4.. only) played every such tail on every machine; a tail whose sfp entry another member's sound took followed the new owner | `sndf::Mirror::Tag` |

**b. The repeat lock** (`SoundManager::play`, src/engine/managers_core.cpp): a member's own sound effect (started inside
its scope or for its own copies, `sound_owner` >= 0) is locked under `name@slot`; it waits for the instance's lock of
the name (that sound plays on its machine too) and its own, and never swallows another member's sound or the
instance's. The instance's sounds keep the original's lock by the plain name, so offline, LAN and the hubs (no own
sounds there) are bit for bit as before (det.sh, the repro, the LAN loopback below). `se_recent_` is already a map by
string in the tick state, so the **tick layout stays 3**. Online the tick state changes after the first own sound
(`CURSOR_MOVE@0` instead of `CURSOR_MOVE`), so a build with it and one without disagree on the state hash: protocol 53
in the next stage (no protocol or version bump here).

**d. The sound of a voice** (include/dw4/sndf.hpp, src/sndf.cpp): `Mirror::Call` carries a `Tag` (the play id and the
member) with each recorded SEQ_SET; the copy keeps each sequence's tag and every voice takes the tag its sequence had
when the voice started (by `Voice::id`, the allocation), and keeps it to its end. A fresh copy takes the tags of the
sfp entries the game holds (a freed entry keeps its owner). `mix_frame` decides per voice by the voice's tag. Only the
audio's copy reads the tags; the game's driver, the tick state and the wire are unchanged.

**a and c. The tests** (tests/online_tests.cpp, tests/sfp_tests.cpp):

- `Listening`: after every step the engine's audio is rendered as the online client renders it (one field of samples
  through `SoundManager::render`, as `GameEngineLink::advance_music`), with the owners the run gave and the engine's
  view slot as the listener. `SoundManager::keep_output_sounds` notes the output's verdict on each sound where it is
  made: "played" after its samples went into the mix, "left out" where the filter skips it. Every sound must be
  played on its member's machine (and the instance's everywhere) and left out on the other's, never both.
- Own menus (scenario 6): slot 0 presses START A B DOWN A B B B from frame 1500, slot 1 START DOWN UP DOWN A B B B
  from 1700, 120 frames apart, so the windows differ in sequence and timing. Each own sound must answer a press of its
  own member within 36 frames (the cursor moves 1 / 3). The run is made twice, heard from slot 0's machine and from
  slot 1's (rendering is presentation: the fingerprints of both runs agree). Slot 0's machine plays 18 own window
  sounds (1 CURSOR_MOVE) and 256 of the instance and leaves out 14 of the other window; slot 1's machine 14 (3
  CURSOR_MOVE), 256, and leaves out 18.
- Own talks: the two map recorders of stag0101 (talks 1021-1304 and 1321-1544), heard from both machines: each talk's
  WINDOW_OPEN, CURSOR_DECIDE (4 / 3) and WINDOW_CLOSE are its member's, played on its machine and left out on the other;
  the recorder's own WINDOW_OPEN2 / WINDOW_CLOSE2 and the PC_SUBURI sounds are the instance's and played on both. The
  NPC trades of dngq5b1v: slot 1 trading alone, heard from slot 0's machine (its 6 left out), and both members at
  once, heard from slot 1's machine (slot 0's 6 left out, slot 1's 4 played). No own sound outside its member's talk.
- `own_sound_locks`: CURSOR_MOVE played by slot 0's scope, slot 1's scope and the instance at one frame (each twice),
  again 6 frames later (instance first) and again 6 frames after that: `+++... +.. ++` (each starts once; an own sound
  waits for the instance's lock; after the 50 ms both own locks are free).
- sfp `mirror_tags`: a long sound of entry 4 tagged {7, slot 0}, then the game gives sequence 4 a new sound {8, slot
  1}: the tail keeps {7, 0} with sequence 0 beside the new voices' {8, 1} for 36 frames.
- Mutation checks (local, each mutant built, run and restored): the member's slot swapped in `sound_owner` fails 25
  checks; the filter removed (streams and voices) 16; a filter that notes "left out" but mixes all the same 10; the
  lock by name only 2; a tail that takes its sequence's current tag fails the sfp test.

**Checks (3f8e9535)**:

- **Builds**: `rel` (game md5 `84ec1a7b`) and `dev` (`327b7b52`), no errors; no new warning (C4996 getenv,
  assets.cpp's C4457 and button_art.cpp's C4244 as before).
- **ctest** (`dev`, `-j1`): 74 of 74; online 40,294 checks, sfp 3,320 checks.
- **det.sh** twice (`rel`): every run 20 lines, md5 `4004f056`, audio `396cb219`.
- **The repro** (section 2, the dev build): the sound traces and fingerprints of off, solo, duo0, duo1 and hub are
  line for line those of bc3e83e7; audio off / solo / duo0 `75d55e30`, duo1 `14fc9239` as before.
- **LAN loopback** (`lan_ows.sh`): 40 fingerprint lines md5 `4d17168b` on host and guest, final fingerprint
  `cba8128773cc91ce`, 52 sound lines each, 0 differing from the first fix's run, audio `74784727` on both, no drop.
- **Online loopback** (`DW4_TRACE_SOUND`, `DW4_AUDIO_MIX`, protocol 52): **OWS1, OWS2 and PL1 passed** (3 of 3).
  OWS1: each machine starts a's 19 window sounds (owner 0) and b's 19 (owner 1); a's output leaves out b's 19, b's
  output a's 19, each once and named, none of its own (the two extra tail drops of section 5 are gone: a tail is its
  sound's); a+b 3180 ticks with equal fingerprints. OWS2: a's 19 own sounds, nothing left out. PL1: a's 41 own window
  sounds, none left out on a, all 41 left out on b; 4020 ticks equal. No statehash mismatch.

**0.2.1**: both bugs of b and d are in 0.2.1 already (`se_recent_[name]` and the filter by the entry's current owner,
v0.2.1 managers_core.cpp:1648 / 2084), for the sounds started inside an own scene (talks, recorders); the window sounds
themselves were silent there (section 6).

**Left**: protocol 53 (server and client) for the tick state change of b, next stage. A real-hardware listen with two
machines (the loopback runs are hidden and muted, the output checked by traces and dumps).
