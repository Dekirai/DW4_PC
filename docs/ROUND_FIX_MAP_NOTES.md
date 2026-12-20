# Round fix-map (the dungeon floor map's own marker): notes

Branch `fix-dungeon-minimap` from main c6360575 (release 0.2.4: game 0.49.0, online protocol 53, LAN 45). The owner's
report: in dungeons the minimap seems to work no more, you no longer see where you are yourself (seen online in an
instance, on 0.2.3 or earlier). The round changed no version or protocol constant; release 0.2.5 merges it as one
commit and raises the protocols (online 54, LAN 46, docs/ROUND_INT_025_NOTES.md), so the commits below are the
round's own steps.

## 1. Commits

| Commit | What |
| --- | --- |
| 87e28de0 | trace only: DW4_TRACE_MAP logs every generated floor map and map cursor (sequence, place, whether its action shows it, whether this machine's picture keeps it, the cursor's player) |
| 5cca781a | the ctest `floor_map` (offline and in a member's own map recorder scene), the online scenario MAP1, the trace's "fits" (a cursor at its player's place on its map); the build of this commit is the "before" build of every comparison below |
| 4e24cf5a | the fix (section 3); the ctest's offline part with COUNTER 2 = 101 |
| d1e85d0b | the online scenario MAP2 (one member alone), SEAMLESS.md 5.3 (the floor map's cursors) and idea 12, these notes |
| 6857538e | the review's fixes (section 8): a joiner's cursor, a leaver's own map removed, each picture centred on its member; the ctest's close, rejoin, leave and joiner parts, the online scenario MAP3 |
| 76ae7016 | section 8, the corrections in sections 3 and 7, SEAMLESS.md 5.3 |
| d2f75cfd | the second review's fixes (section 9): the picture's offset taken from the own cursor, the ctest's picture check |

## 2. The reproduction

All runs hidden and muted (`--smoke-test`, `--mute`, `DW4_NO_ERROR_BOX=1`), with their own card folders. Scripts and
logs in the worktree's local `build/map` (gitignored): `repro/repro.sh`, `lan/lan.sh`, `loop/srvbuild.sh`,
`loop/loop.sh`, `st/st2.sh`; the review round's in `build/map/review2`.

**Where the floor map comes from.** The map recorder's hit script generates `j_map101b1` (SQ_OPEN) and, for every
joined player, `j_mapcur` RAM n (GENERATE: SQ_WAIT), and sets flag 291. dng101b1's `start.lua` does the same at every
entry while flag 291 is set; it first clears the dungeon flags 100-299 unless COUNTER 2 already names the dungeon
(101), so a direct test start needs `--flag 291=1` and `DW4_COUNTERS=2:101`.

**Single-process runs** (`repro/repro.sh`): a direct dng101b1 start with the map read, 1500 frames, `DW4_TRACE_MAP=60`,
`DW4_TRACE_FINGERPRINT=60`, `DW4_TRACE_NET=1`; player 2 walks right at frame 1000, player 1 up at 1300. `off` is
offline with two players; `solo` one member with the online rules (`DW4_ONLINE=1`); `duo0` / `duo1` two members, seen
from slot 0's / slot 1's machine (`DW4_ONLINE=3`, `DW4_CAM_LOCAL`). With the online rules but no recorder read the
map is the instance's (start.lua's), the same on every machine. Frame 1440:

| Case | Before (5cca781a) | After (4e24cf5a) |
| --- | --- | --- |
| off | map at (0, 0, 0); cursors #0 and #1 in SQ_WAIT, drawn 0, at their rest places (0, 0) and (15, 0) | map at (297.13, 0, -367.41) = -(players' centre); #0 SQ_OPEN10 at (-2.87, -43.38), #1 SQ_OPEN11 at (2.87, 43.38), drawn 1, fits 1 |
| solo | map at (0, 0, 0); #0 SQ_WAIT, drawn 0 | map at (300, 0, -324.03); #0 SQ_OPEN10 at (0, 0): the own marker in the map's middle |
| duo0 / duo1 | as off, on both machines | as off, on both machines (here 1, view 0 / view 1) |

Before, every one of the 175 cursor lines of the four runs is SQ_WAIT and drawn 0; after, all 175 are SQ_OPEN0n /
SQ_OPEN1n (alternating, the blink), drawn 1 and at their player's place on the map. The pictures (frame 1200, offline,
looked at and deleted): before, the map window in the upper right shows the floor standing still, no marker; after,
the floor scrolls with the players and the red (player 1) and blue (player 2) markers stand in its middle.
Fingerprints (fp) and net fingerprints: duo0 and duo1 equal to each other before and after (the view slot changes no
state).

The ctest before (the before build's `dw4_online_tests` with section 4's test): `dng101b1 floor map offline (flag
291): 0 cursors open j_map101b1 at (0, 0, 0), the players' centre (-300, 407.29) j_mapcur#0 in SQ_WAIT j_mapcur#0 not
shown ...` and `Online test failure: floor map: offline, both players' cursors open at their places, the map centred
on them`.

**Online loopback** (`loop/loop.sh`: tools/online_test/run.py with real hidden `DW4_ONLINE_DEV` clients from the card
checkpoint k10, the worktree's server restored from the global packages folder only and built, an own mysqld on 3801,
test ports 61400-61439, "online protocol 53" in the logs). The scenarios log `DW4_TRACE_MAP=60` on every client:

- **MAP1** (host and guest): a (the instance's host, slot 0) and b (its guest, slot 1) enter dng101b1 together; a
  fights through GENE-03's wave to the map recorder and reads it while b walks about near the entrance; then b goes
  there and reads it while a stays near.
- **MAP2** (solo): a alone in its dng101b1 instance reads the recorder and walks on with the map open.

Before (the build of 5cca781a): both fail as they should. MAP1: on a's machine its own copies `j_map101b1@0` (drawn)
and `j_mapcur@0` #0 / #1 are generated as the trace shows, but `[18540] map 18540 j_mapcur@0#0 seq SQ_WAIT at (0.00,
0.00, 0.00) drawn 0 here 1 view 0 player (-179.99, -116.13) fits 0`, the same on b's machine for b's own copies
(`j_mapcur@1#1 ... SQ_WAIT ... drawn 0 here 1 view 1`); the two machines agree (16920 ticks equal, 0 differing
fingerprints): the bug is the same on host and guest. MAP2: `j_mapcur@0#0 seq SQ_WAIT ... drawn 0` alone as well.

After (4e24cf5a): **MAP1 and MAP2 passed.** MAP1: on a's machine `[19140] map 19140 j_mapcur@0#0 seq SQ_OPEN00 at
(78.30, 0.00, -235.54) drawn 1 here 1 view 0 player (-180.17, -116.59) fits 1` and `j_mapcur@0#1 ... SQ_OPEN01 at
(-78.30, 0.00, 235.54) ... player (-336.77, 354.49) fits 1` (a at the recorder, b near the entrance, about 500 apart:
the map centred between them, both markers on it, blinking SQ_OPEN0n / SQ_OPEN1n); b's machine runs a's copies too
(`here 0`, left out of its picture). When b reads: `j_mapcur@1#0` and `#1` open, `here 1 view 1` on b's machine,
`here 0` on a's. 17460 ticks in shared instances, 293 fingerprint ticks, 0 differ, no desync, statehash mismatch or
checkpoint suspect. MAP2: 20 of 20 cursor lines `j_mapcur@0#0 seq SQ_OPEN?0 at (0.00, 0.00, 0.00) ... fits 1`: alone,
the own marker stays in the map's middle while the map scrolls (a walked from z -114.80 to 16.10).

## 3. The cause and the fix

**Cause.** The game's two map model classes were never ported. A dungeon floor's map `j_map<floor>` (KIND_MAPBASE,
class beNDMWMdlMapBase) and its cursors `j_mapcur` (KIND_MAPCURSOR, beNDMWMdlMapCursor, one RAM per player number)
are generated by the map recorder's hit script (`hit_n_recorderdng.lua`: the map in SQ_OPEN, then a cursor for every
joined player, which starts in SQ_WAIT) and, once the floor's map was read (flag 291 on dng101b1), by the floor's
`start.lua` at every later entry. In the original each class has a per-frame update (vtable +0xC0, called from
8030CB2C at 8030CD18 like the players' and enemies' status update):

- beNDMWMdlMapBase 803B3A18: PLAYER GETMATRIX to every player, the answers' translations summed, the sum taken by
  1/2, 1/3 or 1/4 for two, three or four players, Y 0, X and Z negated, set as the map node's translation: the map
  scrolls under its frame so that the players' centre stands at its origin.
- beNDMWMdlMapCursor 803B3EE8: PLAYER <index> GETMATRIX; a closed cursor whose player is there opens itself
  (MODELCTRL SQ_OPEN0<index>, which then alternates with SQ_OPEN1<index>: the blinking marker), an open one whose
  player is gone closes (SQ_CLOSE: the WINCLOSE action alone, no SQ_ERAS, so the closed cursor stays generated and
  opens again once its player is back; section 8); an open cursor stands at its player's place plus the map's
  translation (MAPBASE GETMATRIX), Y 0.

The port's `ModelCtrlManager::update_slot` (src/engine/model_ctrl.cpp, the 8030CD18 line before the fix) ran the
vtable +0xC0 update only for players and enemies. So the map stood still at its origin and every cursor stayed in
SQ_WAIT, whose action never shows it (its rest scale is about 1e-12): the map showed the floor, but no marker and no
scrolling, so nobody could see where the player was. This holds offline, on LAN and online, host and guest alike, alone and
with others; the own-window copies of round 63 ("j_map101b1@0", "j_mapcur@0") are not the cause (they behave exactly
like the instance's models, in SQ_WAIT as well).

**Fix** (src/engine/model_ctrl.cpp): `update_map_base` and `update_map_cursor`, called from `update_slot` at
8030CD18 for the update ranks 6 (KIND_MAPBASE) and 7 (KIND_MAPCURSOR), as the original does it, by the same messages
(PLAYER GETMATRIX through the messenger, so the answers come in the port's row order; MODELCTRL SQ_OPEN0n / SQ_CLOSE
to the cursor itself). The original's open state (cursor RAM +0x18) is read from the sequence: open while the cursor
runs an SQ_OPEN sequence (scripts only GENERATE cursors, which starts SQ_WAIT; SQ_CLOSE is not an SQ_OPEN), so no new
state enters the tick state, the snapshots or the save states. Online, a member's own copy of a cursor
(`j_mapcur@1`) is placed on that member's own copy of the map (`j_map101b1@1`), the one map the original machine had;
the copies of other members stay out of this machine's picture as before (SEAMLESS.md 5.3), so each member sees its
own map with every member's marker on it, its own included.

The map window shows only a part of the floor around the map's origin (corrected in section 8: an earlier version of
these notes said it showed the whole floor; a picture with two members about 860 apart shows neither marker in the
frame). The original keeps its players together (the leash), so its centre of all players keeps every marker in the
frame; online the leash is off. Section 8 centres each machine's picture of the map on its own member.

## 4. The test

`tests/online_tests.cpp`, `floor_map` (the first of the data scenarios):

- **Offline**: two players, dng101b1 with flag 291 and COUNTER 2 = 101 (start.lua generates the map and both cursors).
  At frame 950 the map must stand at -(players' centre) (the centre taken as the original takes it: the sum, then
  x 1/2, / 3 or x 1/4) and both cursors must be generated, in SQ_OPEN0n / SQ_OPEN1n, shown by their action and exactly
  at their player's place plus the map's translation (the places when the step began: the map classes update before
  the players); at frame 960 player 2 is moved (PLAYER MOVETRANS) and its cursor must follow in that step.
- **Online**, two members (`run_members`, the online rules): slot 0 is placed before the map recorder and presses A
  until its own scene runs; 200 steps into the talk its own copies (`j_map101b1@0`, `j_mapcur@0` #0 and #1) must show
  both members' cursors as above; slot 1 is moved and its cursor must follow on slot 0's map; a second engine with
  slot 1's view must have the same net fingerprints at every step and start the talk at the same frame.

Before: fails at the offline check (section 2). After: `dng101b1 floor map offline (flag 291): 2 cursors open; after a
move 2` and `dng101b1 floor map online (slot 0 reads the recorder from frame 1001): 2 cursors open; slot 1 moved: 2`.

## 5. Checks

- **Builds** (4e24cf5a): `rel` (Release, DEV off, game md5 `677d26ee`) and `dev` (DEV on, tests, game md5 `d5343b1a`),
  no errors; no new warning in a changed file (model_ctrl.cpp's C4996 getenv warnings as before, assets.cpp's C4457
  and session_go.cpp's C4244 as before).
- **ctest** (`dev`): 74 of 74; `online` 40301 checks with the floor map lines of section 4.
- **det.sh** twice (`rel`): every run 20 lines, md5 `4004f056`, audio `396cb219`.
- **The save state suite** (`st/st2.sh`: work/dref/checks/st's 17 cases): 17 of 17 identical after
  loading. Two extra states with the map open (the `off` and `duo0` runs of section 2, `DW4_STATE_TEST=1100`, the
  cursors moving after it): identical after loading (400 frames compared).
- **Bit-identical without a map** (single-process, the before and after `dev` builds, 1500 frames, two players):
  stag0101 offline fp `4a1cf7f5` net `92c39ad3`, stagML11 with the online rules fp `9ddd4cb4` net `db8e96f7`,
  dng101b1 with the online rules and no map read fp `d6c1d37b` net `255ad418`: equal before and after.
- **LAN loopback** (`lan/lan.sh`: two hidden games, `--host --players 2` / `--join 127.0.0.1:61410`, dng101b1 with the
  map read, 1500 frames; the before build on both sides, then the after build on both sides): host and guest 26
  fingerprint lines each, equal (before `56176c70`, after `a889420d`), no desync; before 50 of 50 cursor lines in
  SQ_WAIT on each side, after 50 of 50 open and at their place (LAN plays the original's shared map: view 0 on both).
- **Online loopback** (section 2): MAP1 and MAP2 failed before and passed after; with the after build **OWS1 and PL1
  passed** (OWS1: a+b 3240 ticks equal; PL1: 4020 ticks equal; 0 differing fingerprints).
- A mixed session (a fixed client with an unfixed one) was not run: the fix is not claimed client-only (section 6).

## 6. Since when, compatibility

**Since: never in the port.** No release had the two class updates: v0.2.0, v0.2.1, v0.2.3 and v0.2.4 all run
the 8030CD18 update for players and enemies only (no 803B3A18 / 803B3EE8 anywhere in their sources; KIND_MAPBASE and
KIND_MAPCURSOR appear only in the update rank table, which schedules the two classes with nothing to do), and no commit of the history ever ported them (the translated tables that named the
cursor sequences, removed in b548486d, were never part of the runtime). So the marker was missing offline, on LAN and
online alike, and the map never scrolled; round 63's own copies (the map recorder's map as the reader's own) changed
who sees the map, not the cursors. "No longer" is the original game (on the console or an emulator), where the map
scrolls under its frame and the blinking markers show every player.

**Not client-only, a protocol bump is needed.** The fix changes the simulation whenever a floor map is generated: the
cursors' sequences and the map's and cursors' node translations, which `Engine::fingerprint` (the generated RAMs'
sequence and translation), `net_fingerprint` and the tick state hash all take. The single-process runs show it (the
same inputs, before / after): offline fingerprints 494396b1 / 10db0da3, duo net fingerprints 90ec632b / 82c90bce. A
fixed client and an unfixed one (both protocol 53) in one instance would part at the first map read or the first
entry of a floor whose map was read. So the release needs the online protocol bumped (53 to 54, the server's
minimum and current protocol with it) and the LAN protocol (45 to 46). This branch changes no version or protocol
constant (the round's rule); the integration does.

**Everything else is bit-identical.** Without a floor map nothing changes: det.sh (the new game into dng101b1, no map
read) gives 4004f056 / 396cb219 as before; the field stag0101 offline, the lobby stagML11 with the online rules and
dng101b1 online without the map read give the same fingerprints and net fingerprints before and after (section 5).
No new state: the snapshot version stays 44, the tick layout 3; save states of any build load (the suite 17 of 17,
and two extra states taken with the map open, offline and with two members, identical after loading).

## 7. Left

- **The protocol bump** (section 6): online 54 and LAN 46 with the release that carries the fix, the server's minimum
  protocol with it; until then a fixed client must not meet an unfixed one in a dungeon whose map is open.
- **Far apart online**: done in section 8 (each machine's picture centres the map on its own member, presentation
  only). The other members' markers still leave the frame when they are far away, as any place outside the map's part.
- **The partner's map**: the map recorder's map is the reader's own (SEAMLESS.md 5.3), so a member sees a map (with
  every member's marker) only after reading the recorder itself, or at a later entry of the floor (start.lua's map is
  the instance's and shows on every machine). Unchanged.
- **Other dungeons**: checked on dng101b1 (the ctest, the runs, MAP1 / MAP2). The classes are generic (every
  j_map<floor> is KIND_MAPBASE, j_mapcur KIND_MAPCURSOR), so every floor map takes the same path; no run of another
  floor here.
- **The open state** is read from the cursor's sequence (open while an SQ_OPEN sequence runs), not kept as the
  original's RAM +0x18. They differ only if a script started another sequence on a cursor whose player is present (the
  original would leave it, the port reopens it); the scripts read here only GENERATE cursors.
- **The Android build** carries the same engine code; no APK was built (no device test here).

## 8. The review's findings and their fixes

The review of this round named four findings. Their fixes are commit 6857538e (an interrupted first attempt was
finished and checked here). No version or protocol constant is changed.

**Finding 1: a member who joins mid-floor gets no cursor (confirmed).** Only two scripts generate cursors: start.lua
(once when the floor starts, for every joined player `ISRUN` and then `GENERATE` without arguments, as
DW4_TRACE_SENDS shows) and the map recorder's hit script. `update_map_cursor` opens and closes only cursors that
exist. A member who joins a running instance (snapshot and JOIN, `Engine::online_join_player`) runs neither script,
so the instance's map had no marker for it and the members' own maps lacked its marker too. This also happened in
a slot that had never held a cursor. Fix: `Engine::join_floor_maps` runs at the end of `online_join_player`. For
every generated floor map (KIND_MAPBASE: the instance's map and every member's own copy `j_map<floor>@k`) it
generates the joiner's cursor the way the scripts do (`GENERATE` without arguments). For a copy, `make_window_copy`
first makes the cursor copy `j_mapcur@k` and journals it for the tick state, as a scene's copies are journalled. A
cursor of that slot that is still generated is left alone. That happens when a member who held the slot before left
and its cursor closed (SQ_CLOSE, below), and the class update reopens it. In the next step the class update opens the
new cursor at the joiner's place.

**Finding 2: a leaver's copy keeps blinking (confirmed in part).** The review assumed that SQ_CLOSE ends in SQ_ERAS
and so erases the cursor. It does not. `DW4_DUMP_SEQ=j_mapcur` shows that SQ_CLOSE is `ACTION WINCLOSE` alone. Each
SQ_OPEN0n is `ACTION OPEN0n`, `WCHECK Action`, `JUMP SQ_OPEN1n`, and SQ_OPEN1n jumps back the same way. So a
leaver's cursor fades out and stays generated, as in the original, whose state at +0x18 reads "closed" until the
player is back. What the review found is true for the leaver's own copies, though. `end_own_scenes` only hid them,
and the class updates kept running them:

- A present member's cursor on the leaver's map kept blinking. Each start of SQ_OPEN runs its action, and that
  action shows the hidden copy again.
- A member who later took the slot and read the recorder found that map still live (MDLisLive), so it never opened
  for it.

Fix: `Engine::leave_floor_maps` runs in `end_own_scenes`, which every despawn calls (a leave or a fork). It removes
the leaver's own copies of the map and of its cursors (MODELCTRL REMOVE: ACTION NDSP, no longer generated, the node
copies stay for a later reader). Its cursors on the other maps close through the class update.

**Finding 3: the map is centred on all members (confirmed, and worse than the review said).** The review expected a
marker to leave the frame only with three or four members far apart. In fact the frame shows only a part of the
floor. Section 3 of the first version of these notes said it showed the whole floor; that was wrong. The pictures
(`build/map/review2/v2.sh`; looked at, then deleted) are of two members online in dng101b1 with the map read, slot 1
placed about 860 away, so the cursors stand at (-224, 366) and (224, -366) on the map:

- With the shared camera and the original's centre, the frame shows the floor between them and neither marker.
- With per-slot cameras and this fix, the red marker of the viewing member stands in the middle of the frame.

Offline the leash keeps the players near each other, so the original's centre keeps their markers near the middle
of the frame. Online the leash is off. Fix, as the review proposed, presentation only: `Engine::picture_map_shifts`. With per-slot cameras
this machine's picture moves every floor map it draws, together with the cursors on that map, by one offset. The
maps it draws are the instance's map and its own member's copy. The offset puts the map at -(the position of the
picture slot's player), so the own marker stands in the middle of the frame and the others stand at their places
around it (corrected in section 9: the player's place when the step began, taken from its own cursor; this version
took its place after the step, so a walking member's marker hung one step behind the middle). Only the picture pass
of the per-slot cameras (`TraversalContext::picture_shifts`, a pass that only reads) adds the offset to the node's
translation. The simulation passes never take it, and no fingerprint, tick state, snapshot or save state sees it.
With one member the offset is zero, because the original's centre is that member (exactly so since section 9).
Offline and on LAN (shared camera) there is no offset, so the original is unchanged. DW4_TRACE_MAP ends the lines of
the models this machine draws with `shown (x, z)`, the place in its picture.

**Finding 4: the close path and the instance's map with two members are untested (confirmed).** The ctest
`floor_map` gained these checks:

- (b) Online, two members, after slot 0 read the recorder and closed the talk:
  - slot 0's own cursor is kept in slot 0's picture and left out of slot 1's (`picture_hidden_roots`);
  - slot 1 leaves, and its cursor on slot 0's map is in SQ_CLOSE one step later;
  - slot 0's cursor stays open alone, with the map centred on it;
  - a member takes slot 1 again, and its closed cursor is open at its place 11 steps later;
  - slot 0's picture centres the map and both cursors on slot 0, and slot 1's picture moves nothing of slot 0's map;
  - slot 0 leaves, and its own map and cursors are removed.
  - A second engine with slot 1's view has the same net fingerprints at every step.
- (c) Online, one member on a floor whose map was read before (flag 291, COUNTER 2 = 101: the instance's map from
  start.lua, shown on every machine), who also reads the recorder (its own copy):
  - a second member joins mid-floor and gets its cursor on both maps, open at its place;
  - that cursor on the instance's map is shown on the joiner's machine;
  - each picture centres the maps it draws on its own member;
  - the joiner leaves, its cursors close and the first member's stay open alone.

The online scenario **MAP3** is a mid-floor joiner with real clients and the marker trace. a goes alone into
dng101b1, fights through GENE-03's wave and reads the map recorder. b leaves the lobby 270 s after a, enters
dng101b1 after a has read the recorder and joins a's instance mid-floor. b's cursor on a's own map, `j_mapcur@0#1`, must open at b's place (`fits 1`) and show on a's
machine. b's machine runs the same copy and leaves it out of its picture. a's own cursor must show in the middle of
the frame (`shown (0.00, 0.00)`), and no cursor may stay in SQ_WAIT. MAP1 also checks that each reader's own cursor
shows in the middle of the frame.

### 8.1 Checks

All checks ran on 6857538e, hidden and muted.

- **Builds**: no errors, and no new warning in a changed file.
  - `rel`: Release, DEV off, game md5 `da694b06`.
  - `dev`: DEV on, with tests, game md5 `0c628268`.
- **ctest** (`dev`): 74 of 74. `online` passes 40317 checks, 16 more than before, from the parts above. Its
  lines:
  - "slot 1 left at 1465: its cursor SQ_CLOSE, 1 open; took the slot again at 1765: 2 open, slot 0's picture centred
    on it (slot 1's: 0 offsets); slot 0 left at 1965: its own map removed"
  - "the instance's (flag 291) and slot 0's own (read from 1001): 1 / 1 open; slot 1 joined at 1251: 2 / 2 open, on
    its machine 1, each picture centred on its member (slot 1's: 3 offsets); left at 1451: its cursors SQ_CLOSE /
    SQ_CLOSE, 1 / 1 open"
- **Counter-proof**: the same sources with the calls of `join_floor_maps` and `leave_floor_maps` commented out
  (built aside, never committed).
  - The ctest fails at "floor map: online, the reader's own map and its cursors go when it leaves", because the
    reader's own map is still live.
  - MAP3 fails at its two lines for `j_mapcur@0#1`. b joins a's instance (present 3), and a's map centres on both
    members (`j_map101b1@0` at (57.20, -142.32), with a at (-179.97, 15.91)). Yet no `j_mapcur@0#1` exists on either
    machine: the joiner has no marker.
- **det.sh**, twice (`rel`): every run gives 20 lines, md5 `4004f056`, audio `396cb219`. Unchanged: the new game into
  dng101b1 reads no map.
- **LAN loopback** (`lan/lan.sh`, `rel` on both sides, dng101b1 with the map read): host and guest have 26
  fingerprint lines each, both `a889420d`. That equals the round's after build, so the review changes nothing on LAN.
  50 of 50 cursor lines are open and at their place, with no desync.
- **Online loopback**: MAP1, MAP2, MAP3, OWS1 and PL1 all passed, with 0 differing fingerprints.
  - Setup: `loop/loop.sh` with the `dev` clients, its own mysqld on 3801, ports 61400-61439, and the worktree's
    server, restored from the local package folder and built.
  - Ticks compared: MAP1 19200 shared ticks, MAP3 1620 after b's join, OWS1 3240, PL1 4020.
  - MAP3: b joined at tick 16318. On a's machine: `[35760] map 35760 j_mapcur@0#1 seq SQ_OPEN01 at (-59.99, 0.00,
    210.98) drawn 1 here 1 view 0 player (-300.00, 438.00) fits 1 shown (-119.97, 421.95)`. b's machine runs the
    same copy, `here 0 view 1`. Each machine has 28 of 28 such lines open and fitting, and no cursor line in SQ_WAIT.
    a's own cursor is `shown (0.00, 0.00)`.
  - MAP1: the reader's own cursor is shown at (0, 0) in 69 lines on a's machine.
- **The save state suite** (`st/st2.sh`, `rel`): 17 of 17 identical after loading.

### 8.2 The protocol bump: which state differs

This branch keeps online protocol 53 and LAN 45. The integration raises them: online 54 (with the server's minimum
and current protocol) and LAN 46. A fixed client and an unfixed one, given the same inputs, part at the following
states:

| State | Changed by | Compared in | Online | LAN |
| --- | --- | --- | --- | --- |
| The floor map's node translation (`j_map<floor>`, row 3) | `update_map_base`, every step while a map is generated | `Engine::fingerprint` (translation of every generated RAM), the tick state hash | yes | yes |
| Each cursor's sequence (SQ_WAIT, then SQ_OPEN0n / SQ_OPEN1n, then SQ_CLOSE), its action (OPEN0n / OPEN1n / WINCLOSE: switch child shown, fade) and its node translation | `update_map_cursor` | `fingerprint` (sequence name, translation), `net_fingerprint` (node matrices), the tick state | yes | yes |
| A joiner's cursors: newly generated RAMs `j_mapcur#n` and `j_mapcur@k#n`, plus a window-copy entry in the topology journal for each new copy | `join_floor_maps`, at a JOIN while a floor map is up | `fingerprint`, `net_fingerprint`, the tick state (topology journal, snapshot) | yes | no |
| A leaver's own copies of the map and its cursors, no longer generated (REMOVE) | `leave_floor_maps`, at every despawn (a leave or a fork) while it has a map | `fingerprint`, `net_fingerprint`, the tick state | yes | no |
| The picture's offset of the map and cursors | `picture_map_shifts` | nowhere (presentation only) | - | - |

LAN has no join or despawn of that kind: `online_join_player` and `online_remove_player` return at once without the
online rules. So LAN differs only in the first two rows.

The parting points are therefore:

- the first map read or the first entry of a floor whose map was read (the first two rows, online and LAN);
- online, a join or a leave while a floor map is up.

No new field enters any format: the snapshot version stays 44, the tick layout 3, and save states are unchanged
(17 of 17). This branch does not touch the server's code; only its protocol constants change with the bump.

### 8.3 Left

- **The protocol bump** (8.2), in the integration round.
- **The others' markers when far away**: with the frame centred on the member's own player, another member's marker
  leaves the frame once it is farther away than the part of the floor it shows (the frame's size in map units was
  not measured). The original shows nothing outside the map's part either. An edge arrow for members outside the
  frame would be new content, so it is not done.
- **The open state** (section 7) also covers a slot that is taken again: its closed cursor (SQ_CLOSE) reopens when
  the class update finds the player, as in the original.
- **The Android build** carries the same engine code. No APK was built.

## 9. The second review's findings and their fixes

The second review named two findings in the code and its test; both are confirmed. The fixes are commit d2f75cfd. No
version or protocol constant is changed, and nothing the simulation reads changes.

**Finding 1: the own marker one step behind the frame's middle (confirmed).** The two map classes update at the ranks
6 and 7, the players at 8, so the map and its cursors stand on the places the step began with. `picture_map_shifts`
took the picture slot's player from its node when render() runs, after the step. So the own cursor showed at (its
place when the step began - its place now), one step's movement behind the middle. With one member the offset was
not zero either while it walked, and a respawn or MOVETRANS inside a step put the marker away from the middle for one
frame while the map had already moved. The trace's `shown (0.00, 0.00)` could not show it: the line is written after
the cursors' update (rank 7) and before the players move, where its node still holds the step's start. The size is
small: in the ctest slot 0 walks 0.39 map units in a step, and the unfixed offset showed its cursor at (0, -0.39).

Fix (src/engine/online_cameras.cpp): the offset comes from the picture slot's own open cursor on that map, by =
-(the cursor's translation). That cursor stands exactly at (0, 0) and the map at -(the player's place when the step
began): the original's timing, where a jump of the player reaches the map in the next step. Only while that cursor
is not open does the player's present place stand in, as before; that happens in the step a script generates the
map, before the class update opens its cursors. With one member the offset is now exactly zero (its cursor stands at
p + (-p)). The trace's `shown` is now the picture's value, because the offset reads only the map and cursor nodes,
which nothing moves after rank 7; the comments of DW4_TRACE_MAP, MAP1 and MAP3 say so.

**Finding 2: no test of the drawn picture (confirmed).** `check_map_shift` and the scenarios' `shown` lines read the
offset list, not the picture. The ctest `floor_map` gained `check_map_picture`: render() on the view's machine, then
its draw items. An item of the own cursor's geometry must stand in the frame's middle, the origin of the cursor's
parent space (the window layer's path carries no matrix, so here it is (0, 0)). An item of the map must stand at
-(the player's place when the step began). A case where the own cursor stands at the map's centre anyway is refused,
because there the picture could not tell. The cursors share their geometry nodes, so one item in the middle is asked
for. The check runs in two places:

- Part (b): after slot 1 took its slot again (two members, per-slot cameras), slot 0 walks for 20 steps. After the
  10th (0.39 units in that step) slot 0's offsets and its drawn picture are checked. `check_map_shift` now also asks
  for the own cursor at exactly (0, 0) and the map at the place when the step began. The second engine (slot 1's
  machine) renders nothing and still has the same net fingerprints at every step, so render() changes no state. (The
  walk comes after the rejoin because a test start with two members, `run_members`, has the shared camera until the
  first membership step.)
- Part (c): the joiner's (slot 1's) drawn picture of the instance's map.

### 9.1 Checks

All on d2f75cfd, hidden and muted.

- **Build** `dev` (DEV on, with tests): no errors, no new warning in a changed file (model_ctrl.cpp's C4996 getenv
  warnings, assets.cpp's C4457 and the C4244 in session_go.cpp as before); game md5 `b54ee58c`.
- **ctest** (`dev`): 74 of 74. `online` passes 40320 checks, 3 more than before. New line: "slot 0 walked
  0.391602 in the step at 1804: its own cursor in the middle of its picture (offsets yes, drawn yes)"; part (c) ends
  "(slot 1's: 3 offsets, drawn centred)".
- **Counter-proofs** (the sources changed in the worktree for one build each, tested and restored, never committed):
  - The old offset (the player's present place): the ctest fails at "while slot 0 walks its own cursor stays in the
    middle of its picture": `j_mapcur@0#0 shown at (0.000000, -0.391602), not in the middle`, the map at (180.00,
    111.86) instead of (180.00, 112.25). The drawn check fails the same way.
  - Without the picture pass's offset (both `picture_shift` calls in `visit` commented out): `check_map_shift`
    passes, the drawn check fails with `j_mapcur@0#0 not in the frame's middle` and the map's items at (240.00,
    -162.87), the simulation's place. This is the case the review describes.
- **Online loopback** (`loop/loop.sh` with the `dev` client, the worktree's server restored from the local package
  folder and built, its own mysqld, "online protocol 53"): **MAP1, MAP2 and MAP3 passed**, 0 differing fingerprints,
  no desync. Ticks compared: MAP1 18480 in shared instances (310 fingerprint ticks), MAP3 1620 after b's join (28).
  Every cursor line is open and fits (MAP1 164 / 164 on each machine, MAP2 20, MAP3 264 on a's and 56 on b's), none
  in SQ_WAIT. The reader's own cursor is `shown (0.00, 0.00)` in all its lines (MAP1 69 on a's machine and 13 on b's,
  MAP3 236 on a's); b's cursor on a's map, for example `j_mapcur@0#1 seq SQ_OPEN11 at (-60.02, 0.00, 211.04) ...
  player (-300.00, 438.00) fits 1 shown (-120.03, 422.09)`. In MAP3 run.py warned of two pauses of both clients (up to
  19 s); no check failed.
- **Not rerun**, because the change cannot reach them: LAN (shared camera, no offset), the save state suite and the
  bit-identical runs (presentation only, no state), OWS1 and PL1 (no floor map). det.sh was not rerun on d2f75cfd
  alone; the release candidate's runs cover it (docs/ROUND_INT_025_NOTES.md).

### 9.2 Left

Unchanged from 8.3 but for the protocol bump, which release 0.2.5 brings (other members' markers outside the frame;
the open state read from the sequence; no APK built in this round).
