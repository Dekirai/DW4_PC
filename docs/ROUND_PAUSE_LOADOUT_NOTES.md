# Round "pause loadout": weapons from the Device Folder in the START menu

The owner's quality-of-life request: equip weapons straight from the Device
Folder in the normal pause (START) menu instead of walking to the Digi-Lab in
the lobby, throw items away from the pause menu when the inventory is full,
and make everything the lobby Digimon changes, except digivolution,
changeable in the pause menu. The design was approved on 02.12 with all its
recommendations (a local draft, not in the repository). Branch
`feat-pause-loadout`, built on main `c26a1f2c` (game 0.47.0, online protocol
51, LAN protocol 44); it ships with release 0.2.3.

The owner's decisions:

1. **B**: the Digi-Lab's loadout on START > Equipment > Weapon Slot (stage 1),
   and, built last, a quick equip with Y in the pause Device Folder list
   (stage 5).
2. **a**: allowed everywhere the status window opens, online own windows
   included.
3. **b**: disks get "Break / Sort / Give" with a count picker (stage 3).
4. **a**: weapons the original protects (ISHAKAI 0) stay protected.
5. **a**: all modes at once: LAN protocol 45, online protocol 52, server
   WorldProtocol 52, PC and Android alike (stage 2).
6. **a**: a host toast when a pickup is refused because the folder is full
   (stage 4).
7. **a**: the stagML02 help NPC keeps its original lines; the player guide
   explains the feature (stage 4).

What stays in the Digi-Lab: digivolution, the auto-equip and "Set Equipment
for this Digimon?" after it, the next Rookie form from the Digi-Elf, "Select
a Digimon." (another local player's gear), and the lab's leave with its HP
and MP refill and stage reload. The lab (CtrlEquip mode 1) stays as it was.

Data Overflow is removed from the game in a parallel branch; nothing here is
specific to it.

## 1. Stage 1: the facts and the Weapon Slot

### 1.1 Baseline (`c26a1f2c`, untouched)

All on a separate checkout of `c26a1f2c` (Release, Ninja, `-j4`, idle
priority, behind the load gate; hidden and muted):

- det.sh's pair (newgame_dng101b1, 6000 frames, `DW4_TRACE_FINGERPRINT=300`,
  the audio dump) twice: every run 20 lines, md5 `4004f056`, audio
  `396cb219`.
- The save state suite: 17 of 17 identical after loading.
- ctest (Release, testing and the online dev switch on, one test at a time):
  86 of 86.

### 1.2 Facts

**Unbreakable weapons (ISHAKAI 0)** (`dw4_overflow_probe DATA names weapon
ISHAKAI ISJYOUDO SOUBI SKILL SKILLPOINT MODEL`): exactly the ten start
weapons, records 266-275 (Blunt Axe, Slash Sword, Stab Dagger, Bash Katana,
Blunt Edge, Slash Edge, Stab Edge, Bash Edge, Crush Arm, Shot Pistol; the
"Practice" weapons of their descriptions, models `w_common01`-`07`, every
form, SKILLPOINT 0). Every other weapon can be broken. Decision 4 keeps the
original's refusal ("This Item cannot be damaged.", call 145) for them.

**Not transferable (ISJYOUDO 0, no "Give")**:

- weapons 250-265 (the sixteen form-only weapons, Judgment to Plasma Blade,
  SKILLPOINT 2500), 266-275 (the start weapons) and 276 (the unidentified
  weapon);
- armor1 27-31 (Invincible, Mythlandia, Rainbow Veil, Talis of Order, the
  unidentified board), armor2 42-44 (Filter Board, Talis of Chaos, the
  unidentified accessory);
- abChip: 133 of 186 records. Transferable are only 53: every fifth record
  of 0-100 and of 125-180, all of 105-120, and 181-184.

**START in the stages without a decompiled `txt_status.lua`** (a hidden
direct start, the stage's opening talk advanced with A, then START, A
Equipment, A Weapon Slot, A socket 1, A Equip Weapon Unit., with the text,
select and no-recipient traces):

| Stage | Status window | Notes |
|---|---|---|
| stagml11 (Home lobby) | opens | Select00 "Equipment", call 46 "Equip Weapon Unit." / "Remove Equipment", "Device Folder" and its hint: no blank line. |
| stag0203 | **none** | START opens nothing (the stage has no status panel models). Its special weapon `w_sp0203` ("You can't use any other Weapon Unit") cannot be changed from the pause menu. |
| stag0001 | **none** | The stage has no SUBWND (`no recipient: SUBWND ISRUN`): START opens nothing. |
| stag0000 | opens | With the stage's own Japanese pack text on every line: a development stage that normal play does not reach [I]. |
| dng101b1, stagml12 (references) | open | As stagml11. |

### 1.3 The Weapon Slot in the pause menu

`src/engine/subwnd.cpp` (SlotWindow) and `src/engine/subwnd_windows.hpp`
(DeviceList), pause mode only (CtrlEquip mode 0):

- **The menu**: START > Equipment > Weapon Slot > a socket > the lab's call
  46, three lines: "Equip Weapon Unit." (always), "Edit Slot" (socket 1 with
  Mods above 0, as before), "Remove Equipment" (sockets 2 and 3 when
  occupied, the lab's rule). The original pause menu's call 124 ("Exchange
  Weapon Unit." / "Edit Slot") and its reorder cursor (the preview at
  803816B0, the original's PLAYERARMS send) are gone.
- **The list**: "Equip Weapon Unit." opens the Device Folder list of the lab
  (weapons, 12 a page, the stats preview, "Select Item to equip."). Greyed as
  in the lab: unidentified weapons, the weapon of the edited socket, every
  non-weapon. New: the weapons of the other sockets keep their equipped mark
  and are selectable (`DeviceList::equipped_enable`, empty for every list of
  the original); choosing one **swaps** the two sockets. The socket-1 weapon
  stays greyed while the edited socket is empty, so socket 1 never becomes
  empty.
- **The rules**: `can_equip` (the SOUBI form bit and the skill level) for
  the chosen weapon, and after a swap the weapon in socket 1 must pass it
  too; otherwise "This Item cannot be equipped." (call 130) and nothing
  changes. A changed socket 1 (an equip or a swap) takes the chips off its
  pockets (they stay in the folder), as in the lab.
- **The preview** of a swap candidate shows the swap (both sockets
  exchanged, the pockets emptied when socket 1 changes), then restores the
  sockets and pockets; a folder weapon previews as in the lab (as the
  weapon in hand).
- **The weapon commit** after every pause-mode change: every socket weapon
  whose package is not loaded loads it now (`Engine::load_common_now`,
  journaled online like every package load), not only a new weapon in hand.
  A stage loads the three socketed weapons' packages (boot.lua) and the lab's
  leave without a change sends PLAYERARMS for the weapon in hand without a
  reload, so after a pause equip into socket 2 or 3 the lab's re-equip
  permutation would otherwise give the old model and moveset with the new
  stats (the design critique's scenario). When the weapon in hand changed,
  a port-only (`Messenger::PortOnly`) PLAYERARMS GENERATE hangs it on the
  model with its sequence labels (the moveset), the recipe of a direct
  start.
- After a change the window returns to the socket cursor (the lab's flow).
- The lab's "equipped" mark (`selection = 100` on the lab window) is set in
  the lab only.

Nothing changes outside the Weapon Slot's action menu: no protocol, no save
format, no new text (every line is an original `txt_status.lua` call with
German rows already in the fan catalog).

### 1.4 Tests

- **ctest `pause_loadout`** (new, `tests/pause_loadout_tests.cpp`, game
  data, offline, scripted pads):
  - `walk` (dng101b1): a folder weapon into socket 3 (its package loads at
    once, no PLAYERARMS, the weapon in hand and its chip unchanged); socket 1
    swapped with socket 3 (both stay equipped, socket 1's chip comes off, the
    new weapon in hand and its "arms" log line); socket 1's Remove refused;
    Remove of socket 3; the socket-1 weapon greyed while socket 3 is empty;
    an unusable weapon refused with call 130; B in the list changes nothing;
    the window closes. The walk twice: the same net fingerprints after every
    press.
  - `lab` (stagml12, LABO): the Digi-Lab's list offers no swaps, equips a
    folder weapon into socket 3, loads no package and sends no PLAYERARMS
    before its leave, as before.
  - `critique` (stagml12): a pause equip into socket 3, then the lab's
    permutation (Remove socket 3, the weapon into socket 1, the old one into
    socket 3) and its leave without a change: the leave's PLAYERARMS finds
    the package (the "arms" line).
  - 69 checks, under a second in ctest (the engine runs headless).
- **Pictures** (a hidden run of the game with the same walk, `DW4_DEVICES`
  for a Battle Hawk alpha and a Light Bringer, nine pictures, looked at and
  deleted): the action menu with the three lines; the list on socket 3 with
  the other sockets' weapons selectable and socket 3's greyed, the preview
  of Battle Hawk alpha (Strength 112 to 148); the list on socket 1 with the
  swap candidate in socket 3 and the swap's preview; the sockets after the
  swap; Remove; the list on the empty socket 3 with the socket-1 weapon
  greyed; "This Item cannot be equipped."; the field afterwards with the new
  axe in Agumon's hand (`player 0 arms w_axe01` at the swap's frame).
- **The Digi-Lab byte for byte**: a hidden run in stagml12 (LABO through an
  input script's SEND, Equipment > Weapon Slot > socket 3 > a folder sword,
  then the lab's leave with a change: its messages and the stage reload)
  with `DW4_TRACE_FINGERPRINT=60` and the text trace, once with the baseline
  and once with the branch: the same 75 fingerprint lines (md5 `b89c75d4`)
  and the same 316 text lines (md5 `c65519db`).
- **After the change** (`ee968ee9`): det.sh's pair twice, every run md5
  `4004f056`, audio `396cb219`; the save state suite 17 of 17; ctest 87 of
  87 (the 86 and `pause_loadout`), among them `online` (own_gifts, scenario
  6's status window walk) and `tick_state` (its menu walk).
- LAN and online need stage 2: an old and a new build react differently to
  the same pads in the Weapon Slot's action menu, so this stage must not ship
  without the protocol bumps.

### 1.5 Left for the next stages

- Stage 2: LAN protocol 45, online protocol 52, server WorldProtocol 52 and
  the online and LAN loopback tests of the equip.
- Stage 3: the disk "Break" with the count picker.
- Stage 4: the full-folder toast, the player guide (and every outdated
  stagML02 help line: mswk202835, 202973, 202974, 203002, 203804, 203805,
  203884, 203886, 204232), SEAMLESS 5.3, DEVELOPMENT, the campaign comment,
  the release notes.
- Stage 5: the quick equip with Y in the Device Folder list (one new hint
  string, the Y button's glyph bytes in the game string).

## 2. Stage 2: the protocols

An old and a new build read the same pads differently on START > Equipment >
Weapon Slot, so the protocols go up together, on the PC and Android alike
(decision 5a); nothing on the wire changes.

### 2.1 The changes (`e027b767`, `a65a6d46`)

- **LAN protocol 45** (`netplay.cpp` `kProtocol`) and **online protocol 52**
  (`online_run.hpp` `kOnlineProtocol`), each with its history comment.
- **The server**: `WorldProtocol.Version` 52 (the version gate's floor in code
  and the relay's handshake, `Wire.WorldProtocol`), the relay's handshake
  comment, the production example's `Play:MinimumProtocol` /
  `CurrentProtocol` 52. The server version and the release numbers are left
  to the integration.
- **Tests**: `online_cpu_gate` and `netplay` at LAN 45 (a guest of LAN 44,
  game 0.47.0, is told to update and the host's waiting line names it; a
  host of LAN 44 names the versions to this build's guest, a raw socket
  playing that host byte for byte); the server's protocol tests at 52 (51 is
  refused by the version gate, the login, `/world/enter` and the relay's
  handshake); the e2e relay spike test, the WinHTTP test client, `run.py`'s
  fake world clients, `character_test.py` and the det51 scenarios D51a /
  D51b at 52.
- **Online scenario 6b** (`tests/online_tests.cpp`, in process, the online
  rules): two members in dng101b1; slot 0 opens its own status window and on
  Equipment > Weapon Slot equips a Device Folder weapon into socket 3 (its
  package loads at once and is journaled as a topology entry) and swaps
  sockets 1 and 3 (the weapon in hand changes) while slot 1 plays on; the
  window closes. A second engine replaying the run and a joiner restored
  after the swap stay equal. `Scenario` got an `edit` hook: the same change
  on every engine before a step (here the member's folder weapon).
- **Docs**: DEPLOY.md section 9.5 (the settings 52, the update order, the
  way back), the server README, RELEASE.md (the next release's protocols 52
  and 45), PLAYER_GUIDE's protocol lines, SEAMLESS's old-clients row,
  ANDROID.md.
- For the integration: RELEASE.md (`-PreviousProtocol 50` "only for 0.2.2")
  and DEPLOY.md 9.4 ("The client release 0.2.2") still describe the skipped
  0.2.2; with 0.2.3 a server goes from 0.2.1's protocol 50 straight to 52,
  so sections 9.4 and 9.5 apply together.

### 2.2 Checks

Behind the load gate, idle priority, hidden and muted; scripts and logs in
the worktree's local `build/pl` (`pl.sh`, `lan.sh`, `srv.sh`).

- **Builds**: `rel` (game md5 `ae535c6b`) and `dev`, no errors.
- **det.sh's pair** twice: every run 20 lines, md5 `4004f056`, audio
  `396cb219`. **The save state suite**: 17 of 17.
- **ctest** (`dev`): 86 of 87 with the first version of scenario 6b, whose
  joiner check failed only on its own threshold (the join at step 2,820 left
  780 steps to compare, the check wanted more than 1,000); the run was
  lengthened to 4,000 steps and `online` passed alone (40,257 checks). Among
  the 86: `online_cpu_gate`, `netplay`, `pause_loadout`, `tick_state`.
- **Scenario 6b's numbers**: the folder weapon record 25 (`w_sword01`), its
  package not loaded before and loaded after the equip, one package entry in
  the journal, the swap puts it in hand, the window closes; the second
  engine agrees on every step, the joiner on the 1,180 steps after the swap.
- **LAN loopback with the equip** (`lan.sh`, two hidden `rel` games on port
  61161, 4,100 frames; the host starts dng101b1 directly with fast loading,
  its player 1 plays stage 1's walk script: a folder weapon into socket 3,
  the swap of sockets 1 and 3, Remove, the refusal "This Item cannot be
  equipped."; both games with the same `DW4_DEVICES`, the fingerprint trace
  every 60 frames and the text and select traces): the guest started as
  player 2; host and guest wrote the same 715 trace lines (no difference),
  "player 0 arms w_axe01" at frame 2,324 and the refusal at 3,324 on both,
  68 fingerprint lines identical (md5 `729379e4`), the final fingerprint
  `f5bff737a46427ad` on both, no desync. Three pictures of the guest (the
  host's Device Folder list with the preview, the swap candidate, the field
  with the axe in hand) looked at and deleted.
- **Mixed protocols** (the baseline `c26a1f2c` game, LAN 44): this host and
  the old guest: the guest stops with "Rejected: Your game is older than the
  host's: update it to play together (LAN version 44, the host's 45).", the
  host's line "Waiting for players: 1 of 2. A player with an older game
  could not join: it needs an update (LAN version 44, yours 45)." until
  "Nobody joined in time."; the old host and this guest: the guest stops
  with "Rejected: The host's game is older than yours: the host needs an
  update to play together (LAN version 45, the host's 44).", the old host's
  line "A player with a newer game could not join: update this game to play
  together (LAN version 45, yours 44).".
- **The server** (`srv.sh`): restore from the global packages folder only
  (offline); unit tests 718 of 718; integration tests with an own mysqld
  (loopback, its own data folder, shut down afterwards): 155 passed, 3
  skipped (the C++ WinHTTP client and certificate store tests, as in
  int-022), 0 failed. A first integration run skipped a fourth test, the
  relay spike test, because its Python path was not set; the second run
  had it.

### 2.3 Not done in this stage

- The online loopback against a local `DW4_ONLINE_DEV` server (run.py) with
  the equip at protocol 52: stage 6, as the design plans.
- Scenarios D51a / D51b (they need a 0.2.1 game or server) and the WinHTTP
  test client (not built) were only edited, not run.
- The Android build: stage 6.

## 3. Stage 3: disks broken with a count

### 3.1 The change (`da2ade16`)

`src/engine/subwnd_folder.cpp` (CtrlDisk), with original pack strings only:

- **The menu**: START > Folder > Disk Folder > a disk opens the device menu's
  "Break / Sort / Give" (call 67 on `i_stmenu02 SQ_3LINEOPEN`, the cursor on
  Break) instead of the original's "Sort / Give" (call 65 on
  `SQ_2LINEOPEN`). Sort and Give work as before, one line lower.
- **Break**:
  - no disk left in the slot: "No disk " (call 141, the give's message);
  - the B. Pack or the Key Chain (records 10 and 11; the list's cursor
    reaches only the first ten slots, where they never are unless an odd save
    put them there): "This Item cannot be damaged." (call 145);
  - one disk: the device menu's "Break Item?" (call 78, acknowledged with A)
    and "Yes break this Item." / "No change Item." (call 79) over the list;
  - two or more: the give's one-line frame (`SQ_1ITEMOPEN`) with call 74's
    "How many?", the disk's name, the count held and the give's count picker
    (`ShopSelect52`, 1 to all, up raises it), then the same question. The
    design critique's fix: call 74 also writes "Give to? " on STWINFONT39
    font000, which is switched off at once; the partner row (STWINFONT14 /
    STWINFONT15 font001) is never set, so it stays empty.
  - Yes lowers the count by the chosen number; No, B at the question or B at
    the count change nothing. Back to the list on the same line, the counts
    refreshed.
- A count of 0 keeps the slot's record (as using the last disk from the quick
  panel), so the folder stays a permutation of the records 0-11 with counts
  0-9 and the save format does not change. No RNG, nothing on the wire; the
  protocol bumps of stage 2 cover the new pads (their history comments name
  the disks' Break already).

### 3.2 Checks

Behind the load gate, idle priority, hidden and muted (`pl.sh pl3a`,
`pl.sh pl3`, the picture walk `walk/disk.sh` with `walk/disk.txt`).

- **Builds**: `rel` (game md5 `9d6ef97b`) and `dev`, no errors, no warnings.
- **ctest `pause_loadout`, new case `disks`** (dng101b1, scripted pads; an
  odd folder order puts the B. Pack into the third slot): the menu's three
  call 67 lines; 3 of 7 HP Disk alpha broken through the count frame (the
  frame's "How many?", name and counts shown, "Give to? " and the partner row
  not shown, read from the scene's switches; up twice gives 3; nothing
  broken before the answer); B at the count, No and B at the question change
  nothing; the single HP Disk beta goes straight to "Break Item?" and to 0
  (its record stays); "No disk " for it then; the B. Pack refused with call
  145; Sort (line 1) swaps two slots; Give (line 2) alone shows "No one to
  give disk to."; the window closes; the records stay a permutation with
  counts 0-9; a save record's encode and decode and `apply_record` keep
  every slot. The whole walk twice: the same net fingerprints after each of
  the 54 presses. 143 checks for the case, `pause_loadout` 1.5 s in ctest.
- **Pictures** (the `rel` game, `DW4_DISKS=0:7,1:1,4:5`, eight pictures,
  looked at and deleted): the menu "Break / Sort / Give" beside the list;
  the count frame with "HP Disk alpha" in the upper box (its title tab
  empty: "Give to? " is off, no partner row, no stray line) and "How many?
  7 > > 1" in the lower one; the picker at 3; "Break Item?" and the yes / no
  in the message window under the frame; the list again with 4; the single
  disk's "Break Item?" and yes / no over the list. The frame looks right, so
  the design's fallback (one disk per confirm) is not needed.
- **ctest** (`dev`, one test at a time): 87 of 87, among them `online`
  (own_gifts and scenario 6's status window walk), `tick_state`,
  `save_data`, `netplay`, `online_cpu_gate`.
- **det.sh's pair** twice: every run 20 lines, md5 `4004f056`, audio
  `396cb219`. **The save state suite**: 17 of 17.

### 3.3 Left

- Stage 4 explains the disks' Break in the player guide with the rest of the
  feature.

## 4. Stage 4: the full-folder notice and the docs

### 4.1 The change (`c76e16b2`, `03c90ac4`)

- **The event**: `pick_item` (`src/engine/items.cpp`) reports a new
  observe-only port event, `PortEvent::Kind::pickup_refused`, on both of
  its full returns: 9 of that disk (value 0, the Disk Folder) and 36
  devices (value 1, the Device Folder); slot the pressing player, extra the
  drop's record, text its table (`conItem`, `weapon`, ...). The refusal
  itself is unchanged (the drop stays, the A press attacks). Like every port
  event it is collected only while the host asks (`Engine::set_port_events`,
  never during a replay) and is neither in the fingerprint nor in a
  snapshot. The new kind sits after `player_defeated`, away from
  `talk_box`, which the Data Overflow removal deletes.
- **The toast** (`src/game/folder_notice.hpp`, header only, and
  `observe_step` in `game_main.cpp`): a refused pickup of a player of this
  machine (offline every player, LAN `net.local_slot()`, online the own
  slot) becomes a toast at the top right, at most once per 30 seconds per
  player (a steady clock), never from a replay: "Device Folder is full" /
  "{START} > Folder > Device Folder > an item > Break", or "Disk Folder: 9
  of this disk" / "{START} > Folder > Disk Folder > the disk > Break"; with
  more than one joined player offline the title starts with "Player N: ".
  Port UI in English, drawn by ImGui in the host font (the toast's
  `prompt_text` draws {START} as the controller's picture), so the game
  font's rules do not apply and no catalog row is needed; the texts have no
  '/' all the same. Test runs print `[frame] toast TITLE: TEXT`.
- **Collecting**: a real game now always collects port events (the toast
  needs them even with achievements off); test runs (`--smoke-test`) only
  as before (achievements test, the event trace, the randomizer, online),
  so det.sh, st and every scripted run see no difference. The achievement
  tracker's switch names the new kind (no rule).
- **Docs**: PLAYER_GUIDE's new section "The START menu: loadout and
  discards" (the Weapon Slot, Break for devices and disks with the count,
  the notice, LAN 45 / online 52, and the stagML02 help: mswk202835,
  202973, 202974, 203002, 203804, 203805, 203884, 203886 and 204232 named
  as outdated, the original lines kept, decision 7a); SEAMLESS 5.3's status
  window actions (the loadout, the journaled package load, the port-only
  PLAYERARMS, the notice); DEVELOPMENT's feature list; the campaign bot's
  equip comment (`campaign.cpp`, the bot still equips at the lab only);
  RELEASE.md section 2 "Waiting for the next release notes" with the
  release notes' bullets (the same section and step 1 sentence the removal
  branch adds; see 4.4). CONSOLE_MENU.md names no part of the status
  window, so it is unchanged.

### 4.2 Checks

Behind the load gate, idle priority, hidden and muted (`pl.sh pl4a`,
`pl4b`, `pl4`).

- **Builds**: `dev` (incremental after a first try that stopped on a const
  error in the new test) and `rel` (game md5 `bc9ad532`), no errors; the
  warning lines are the old ones (`rel` 138 as the baseline's full build;
  `dev` 6, all C4244 in `button_art.cpp`, recompiled through the header).
- **ctest** (`dev`, one test at a time): 87 of 87, among them
  `port_events`, `online`, `tick_state`, `pause_loadout`.
- **`port_events`** (no game data): 68 checks. New: pickups through a
  DROPITEM row (the eighth disk taken, the tenth refused with the event,
  another disk fits, a 37th weapon and an accessory refused, another
  player's press at a foreign label and a key item give no event, the 36th
  device taken, a refusal while not collecting gives none); the same
  presses on a quiet and a collecting engine (six events on one, the same
  fingerprint and folders); the toast rules (another machine's player
  none, 30 seconds per player, the titles, texts and the player's name).
- **`pause_loadout` case `full`** (dng101b1, game data): a g_000item drop
  at the player's feet (FIND_SPACE and GENERATE as a hit script sends
  them, port-only); its label goes to player 1; with 9 HP Disk alpha the A
  press leaves it lying and reports the event (slot 0, value 0, record 0,
  `conItem`), with 8 the same press picks it up; a weapon drop with 36
  devices the same way (value 1, record 25, `weapon`), then picked up as
  the 36th. 17 checks; the whole `pause_loadout` 229.
- **det.sh's pair** twice: every run 20 lines, md5 `4004f056`, audio
  `396cb219`. **The save state suite**: 17 of 17.
- **Hidden game runs with full folders** (`walk/full.sh`: every disk at 9,
  36 devices, the event trace): det.sh's new-game script and det_walk3
  (22,100 frames into dng102b1) press A near no drop of their own, so they
  showed no refusal and no toast (only story flags and the new character).
  The engine path is covered by `full` above.

### 4.3 Not done in this stage

- No picture of the toast: no scripted game run reaches a refused pickup
  (input scripts cannot place a drop), and the toast draws through the
  existing toast window and `prompt_text` like "Press {START} to play your
  online character.". The game's glue (local slot, quiet time, the test
  run's print) is compiled and reviewed, not run.
- No LAN or online loopback for the notice: it is host-only and reads the
  same events on every machine.
- No Android build (stage 6).

### 4.4 For the integration

- `game_main.cpp`'s collect expression (`|| !options.smoke_frames`) and the
  removal branch's (drops `overflow_lobby.wants_port_events()`) touch the
  same line: keep `!options.smoke_frames`, drop the overflow part.
- RELEASE.md section 2: the removal branch adds the same step 1 sentence
  (identical, merges cleanly) and the same *Waiting for the next release
  notes* heading at the same place with its Data Overflow item: keep the
  heading once and both items.
- The release notes need a bullet for stage 5's quick equip when it ships.

## 5. Stage 5: the quick equip with Y

### 5.1 The change (`7d8ba38d`, `3075fd4b`)

- **Where**: START > Folder > Device Folder only (`CtrlFolder::devices`);
  the bank, the shops, the give lists, the Equipment page's lists and the
  Digi-Lab are unchanged (`DeviceList::quick_equip` is off for them).
- **Y on the hovered line** (read like the page turns, the window owner's
  pad, only while the cursor is idle):
  - an identified weapon, board or accessory that is not equipped: the
    cursor takes the line as A does (a port-only SELECTCTRL command
    `DECIDE`: A's `SQ_LINEON`, then the cursor closes with that line), and
    the folder page reads the list's `quick` index;
  - a chip, an equipped device or an unidentified device: CURSOR_NG, the
    cursor stays (chips keep their place in Equipment > Edit Slot);
  - a device the player cannot use (a weapon by form and skill, a board or an
    accessory by the level: the slot windows' rule, now `can_equip_device`):
    the Equipment page's "This Item cannot be equipped." (call 130) until A,
    then the list's cursor returns on the same line.
- **The slot window of the device's kind** (`add_quick_equip`, a
  `SlotWindow` with `quick` set) replaces the list (it closes, as the
  Equipment page closes its frame for its list): a weapon the Power Socket's
  three sockets ("Select the socket.", call 136), a board the Armor Slot, an
  accessory the Sub Slot ("Select the slot.", call 137). Its cursor shows the
  stats with the device as the first device (the lists' preview of a folder
  device: a weapon in hand); A puts it into the chosen socket or slot with
  the Equipment page's rules (`equip`: the old device back to the folder, the
  chips of a new first device off; for a weapon `commit_weapons`: its package
  loaded at once, a new weapon in hand hung on the model by the port-only
  PLAYERARMS), B leaves it unchanged. Then the Device Folder opens again on
  the page and line Y was pressed on (`DeviceList` opens on `page` /
  `last_line`, 0 / 0 for every list of the original).
- **A** still opens "Break / Sort / Give".
- **The hint** (STWINFONT29 font100, after call 43): "Select an Item.   " +
  the Y button's glyph bytes (SJIS 81DC, U+2312) + " Equip", a game font
  line without ASCII braces, '/' or ';' (the design critique's fix). Its
  width in the line's MINIMUM font: 1.80 English, 2.15 German (the box's
  widest English line 3.59, its field 5.80).
- **The German row** (data/lang/de/game.tsv, the shipped form): made as the
  docs say, by `dw4_l10n ship` (with the 0.2.2 glossary) from a copy of the
  translators' full catalog plus one row (`Select an Item.   {Y} Equip`,
  `Wähle ein Item.   {Y} Ausrüsten`, same tokens in the same order). The copy
  without the row shipped byte for byte to the committed file; with it the
  only difference is the new last row (`3d746c6d9dab9278`, 4,516 rows). The
  owner's local full catalog (git-ignored, not touched) needs the same row
  before its next `ship`, and the PAL import's `--fan` catalog too (it
  carries fan rows outside the export).
- **The lint** (`tools/l10n`): `dw4_l10n lint` on the shipped file gave an
  ERROR for the new row ("the button / icon tokens differ"): a hash the
  export lacks kept the bare hash as its English text, which has no tokens.
  Such a row now gets the stand-in "(not in the corpus HASH)" with the
  translation's own tokens and START words, so it is a WARNING, as in the
  full form (docs/L10N.md 2, the `l10n_lint` test).
- **Protocols**: unchanged. LAN 45 and online 52 already name the quick
  equip in their history comments (stage 2); nothing on the wire.
- **Docs**: PLAYER_GUIDE (*Quick equip with Y*), RELEASE.md section 2's
  waiting release notes (a bullet; 4.4's last point), SEAMLESS 5.3,
  DEVELOPMENT's feature list, L10N.md 2 (the lint's stand-in, how a port
  game-font text gets its row).

### 5.2 Checks

Behind the load gate, idle priority, hidden and muted (`pl.sh pl5a`, `pl5`,
`pl5b`, `pl5c`, the picture walk `walk/quick.sh` with `walk/quick.txt`).

- **Builds**: `dev` and `rel` (game md5 `89b1c6e8` at `7d8ba38d`,
  `f8cfc3cc` at `3075fd4b`), no errors; the warnings are the old `getenv`
  ones of the recompiled files.
- **ctest** (`dev`, one test at a time): 87 of 87 at `7d8ba38d` and again at
  `3075fd4b`, among them `pause_loadout`, `online` (own_gifts, scenarios 6
  and 6b), `tick_state`, `i18n` (161 checks: the committed catalog reads,
  every row accepted), `l10n_lint` (81 checks).
- **`pause_loadout` case `quick`** (dng101b1, game data; 116 checks, the
  whole suite 345): the hint with `<2312>`; Y on the equipped socket-1
  weapon, a chip and the unidentified weapon opens nothing; the unusable
  weapon gets call 130 and the list again; a weapon into socket 2 (W2 back
  in the folder, its package loaded, no "arms" line, the weapon in hand and
  its chip unchanged), the list again on the same line; a board (the worn
  board and its blue chip off); an accessory (B first: nothing); a weapon
  from page 2 into socket 1 (socket 1's chip off, the "arms" line, the list
  again on page 2); Y on it then opens nothing; the window closes. Run in
  English (the hint's glyphs, U+2312 among them, in both game fonts of
  bectext.igb) and with the committed German catalog (the "text shown" line
  "Wähle ein Item.   <2312> Ausrüsten"; `DW4_L10N_MISSES` no line): the same
  net fingerprints after each of the 44 presses.
- **The catalog lint** (`dw4_l10n lint` with a copy of the English export):
  the full catalog with the row passed (4 warnings, the new row "not in the
  corpus" among them, as the design expected); the shipped file passed with
  the tool fix (4 warnings, 0 errors; before it 1 error).
- **det.sh's pair** twice: every run 20 lines, md5 `4004f056`, audio
  `396cb219`. **The save state suite**: 17 of 17.
- **Pictures** (`rel`, `DW4_DEVICES=0:0:0:0,0:251:0:0,1:0:0:0,2:0:0:0`:
  Battle Hawk alpha, Light Bringer, Brave Core alpha, Achilles Board alpha;
  eight English and two German pictures, looked at and deleted): the list
  with "Select an Item. [Y picture] Equip"; "This Item cannot be equipped."
  with the list's cursor gone; the Weapon Slot on socket 1 with the preview
  (Strength 112 to 148) and "Select the socket."; socket 2 hovered; the
  list again on Battle Hawk alpha's line, now marked, the Shot Pistol not;
  the Armor Slot with the board's preview and "Select the slot."; the Sub
  Slot; the list with both marks. German: "Wähle ein Item. [Y] Ausrüsten"
  and the socket page ("Waffen-Slot", "Wähle den Sockel."); the game's log
  "game.tsv 4516 texts, 0 rejected (shipped form)", `DW4_L10N_MISSES` empty.
  The first English run showed line 0's description for one frame after the
  list opened again: fixed in `3075fd4b`; the second run had the right line
  at once.

### 5.3 Not done in this stage

- No LAN or online loopback with the quick equip: it runs the same windows
  and commit as the Weapon Slot (stage 2's loopbacks) and needs no protocol
  change; stage 6's online loopback can include it.
- No real controller's picture checked: the hidden runs draw the prompt's
  Y picture without a pad; the Android build and its glyph are stage 6.
- The stats preview on sockets 2 and 3 shows the weapon in hand, as the
  Equipment page's list and the Digi-Lab do; equipping there does not change
  the stats.

### 5.4 For the integration

- The owner's local full catalog and the PAL import's fan catalog need the
  hint's row (5.1).

## 6. Stage 6: the full checks

On `c9b96adb` (the checks) and `4ead8408` (the scenario PL1, the package and
the APK). Behind the load gate, idle priority, hidden and muted, one game at a
time (two for the LAN and online loopbacks); det.sh's two runs one after the
other. Scripts and logs in the worktree's local `build/pl` (`pl.sh pl6`,
`pl6p`, `walk/walks6.sh`, `lan.sh`, `online.sh`, `on6.sh`, `pkg.ps1`,
`apk.sh`).

### 6.1 The change (`4ead8408`)

- **Online scenario PL1** (`tools/online_test/scenarios/PL1`, run.py with
  real hidden `DW4_ONLINE_DEV` clients): a and b (the r25c card k5, Veemon:
  sockets Slash Sword, Shot Pistol, Crush Arm; Device Folder line 3 Dyno
  Tooth alpha) take the gate to stag0101 together; a opens its own status
  window, equips Dyno Tooth alpha into socket 3 on Equipment > Weapon Slot
  and swaps sockets 1 and 3 while b follows it; b takes a picture after the
  window closed. Checked: the socket texts, `player N arms w_dagger01` on
  both machines, a's leaving upload saved, nothing refused or in conflict,
  and in the scenario's database one instance, both online characters
  unflagged and no `character_flagged` audit row (the server's
  `RecordValidator`). The online script tests parse it.

### 6.2 Checks

- **Builds** (`c9b96adb`): `rel` (game md5 `f8cfc3cc`, stage 5's: the notes
  commit changed no source) and `dev`, no errors, no warnings.
- **ctest** (`dev`, one test at a time): 87 of 87.
- **Python tests**: `unittest discover tests` 43 tests, `cli_tests.py` 8,
  `catalog_cli_tests.py` 5, `test_run_verdicts.py` 15, `unittest discover
  tools/online_test` 30: all OK.
- **det.sh's pair** twice: every run 20 lines, md5 `4004f056`, audio
  `396cb219`. **The save state suite**: 17 of 17.
- **The console menu's scripts** d1-d8 and e1 (`tools/menu/run.sh`, Android's
  rules on the PC, each on a copy of `rel` beside the committed `lang/de`):
  every script done, 0 failed expects; their 36 pictures looked at (contact
  sheets) and deleted: the menu as before. No file of `android/` or of the
  console menu changed on the branch.
- **The stage walks** (`walk/walks6.sh`, `rel`, no pictures), their text,
  select and arms traces against the earlier stages' runs of the same input:
  stage 1's Weapon Slot walk 839 lines, stage 3's disk Break 346, stage 5's
  quick equip 565 (English) and 669 (the committed German catalog, misses
  file empty, "4516 texts, 0 rejected"): 0 differing lines each. The
  Digi-Lab walk: fingerprints 75 lines md5 `b89c75d4` and texts 316 lines md5
  `c65519db`, the baseline's (`c26a1f2c`) values, 0 differing text lines.
- **LAN loopback** (`lan.sh`, two hidden `rel` games, the host's player 1
  plays the script, the guest as player 2):
  - the Weapon Slot walk (equip into socket 3, the swap 1 <-> 3 mid-stage,
    Remove, the refusal): fingerprints 68 lines md5 `729379e4` on both (stage
    2's), traces 839 lines equal, `player 0 arms w_axe01` at frame 2,324 on
    both, final fingerprint `f5bff737a46427ad` on both; two pictures of the
    guest looked at and deleted (the host's list with the swap's preview,
    Strength 148; the field with the axe in Agumon's hand);
  - the quick equip with Y: 58 fingerprint lines equal, 565 trace lines
    equal, final `3fee16794bbc5158` on both;
  - the disks' Break: 50 fingerprint lines equal, 346 trace lines equal,
    final `2a674adf2fe7a805` on both. No desync in any of them.
- **Online loopback** (`online.sh PL1`: the server of this worktree built
  with `--no-restore`, run.py `--no-build`, its own mysqld and test ports on
  loopback): PL1 passed at protocol 52 ("online protocol 52" in both logs).
  b saw a's window open at tick 1,384 and closed at 3,142; Dyno Tooth alpha
  went into socket 3 (the socket texts), then the swap: the line
  `[9136] player 0 arms w_dagger01` in a's log and in b's; a and b shared
  4,020 ticks with equal fingerprints (68 compared ticks, 0 differ), no
  desync, no resync; a's `saved (leaving the room) revision 2` after the
  swap (b: unchanged since revision 1); database: `2 0` flagged, no audit
  row; the server log has no warning. b's picture (looked at and deleted):
  a's Veemon with the short blade beside b's Veemon with the Slash Sword.
- **The package dry run** (`package_windows.ps1 -Version 0.2.3 -NoPins`,
  `4ead8408`): the zip with its 16 files and the content rules passed;
  `lang/de/game.tsv` is the committed file byte for byte (with stage 5's row),
  `docs/PLAYER_GUIDE.md` the committed guide, `DW4_PC.exe` holds the hint's
  bytes and the notice's title.
- **The debug APK** (arm64-v8a, Gradle offline in DW4_PC's own Gradle user
  home, 4 native jobs, one worker, the online override off; `4ead8408`):
  built (26,529,328 bytes); its `assets/lang/de/game.tsv` is the committed
  file byte for byte, `libmain.so` holds the hint's bytes and the notice's
  title; the compiler's warnings are the old ones (none in a line of this
  branch). The console F1 menu on Android is untouched: no file of `android/`
  or of the console menu changed, and d1-d8 / e1 above run its Android rules.

### 6.3 Not done in this stage

- No Thor run (the owner tests on the device, 6.4) and so no commit-frame
  time of the package load on Android (design risk 2), no LAN between the PC
  and the Thor and no look at the Thor's Y picture in the hint.
- No emulator run: nothing here needed the AVD.
- No r25c campaign segment (the design's stage 6 named one; the campaign bot
  still equips at the Digi-Lab only, which the lab walk above shows
  unchanged).
- No toast picture in a real game (stage 4's reason: no scripted run reaches
  a refused pickup).
- The other online scenarios were not run again at protocol 52 (stage 2 ran
  the server's unit and integration tests at 52; PL1 covers the gate, a
  co-arrival, a field instance and the uploads).

### 6.4 For the owner's Thor test

With a debug APK of this branch or the release candidate:

1. START > Equipment > Weapon Slot > socket 3 > "Equip Weapon Unit." > a
   Device Folder weapon: it goes into socket 3; no stutter when its package
   loads (logcat: no package error).
2. Socket 1 > "Equip Weapon Unit." > the socket-3 weapon (selectable, marked
   as equipped): the sockets swap, the model in hand changes at once
   (logcat: `player 0 arms ...`), socket 1's chips come off.
3. "Remove Equipment" on socket 3; then socket 1's weapon is greyed in socket
   3's list (socket 1 never empty); an unusable weapon gives "This Item
   cannot be equipped.".
4. START > Folder > Device Folder: the hint "Select an Item. [Y] Equip" with
   the Thor's Y picture; Y on a weapon opens "Select the socket." with the
   preview, A equips; Y on a board (Armor Slot) and an accessory (Sub Slot);
   Y on a chip or an equipped device does nothing; A still opens "Break /
   Sort / Give".
5. START > Folder > Disk Folder > a disk held twice or more > Break: "How
   many?" with the count (up raises it), then "Break Item?" yes; the frame's
   title tab stays empty (no "Give to?"). (The B. Pack and the Key Chain
   are never among the ten slots the list shows on a normal save, 3.1, so
   their refusal cannot be tried here; ctest `pause_loadout` case `disks`
   covers it with a rearranged folder.)
6. With 36 devices, A at a dropped weapon: the drop stays and the toast
   "Device Folder is full" with the START picture shows (at most once per 30
   seconds).
7. German (F1 > General > Language): "Wähle ein Item. [Y] Ausrüsten".
8. LAN with the PC on this build: the Thor swaps weapons mid-stage, no desync
   message. An older build exists only on the PC (0.2.1 had no APK and 0.2.2
   is skipped), so the refusal is tried with the 0.2.1 zip (LAN 43) on the
   PC: as its guest the Thor ends with "Rejected: The host's game is older
   than yours: the host needs an update to play together." (0.2.1 says only
   "Another program version.", which this build translates, without the
   numbers); as the Thor's guest the PC ends with "Rejected: Your game is
   older than the host's: update it to play together (LAN version 43, the
   host's 45)." and the Thor's lobby shows "A player with an older game could
   not join: it needs an update (LAN version 43, yours 45).". A PC build of
   main (0.47.0, LAN 44) gives the numbered texts both ways, with 44.
9. The console F1 menu and the lower screen's Status tab as before (the tab
   stays read-only).
10. Online only against a server at protocol 52: the live server (protocol
    50) does not take this build until it is updated.

## 7. The review's findings

The review of `1c20e268` named four findings, all minor and all in the
documents; each was checked against the code first and all four were right.
The fix is `f0563e0a`; no game or server code changed, only two tests.

### 7.1 The findings and their fixes

1. **PLAYER_GUIDE, *Equip Weapon Unit.***: the guide spoke of "the Device
   Folder's weapons", but the socket's list (SlotWindow `open_list`, kind 0)
   is the whole Device Folder as in the Digi-Lab: `DeviceList::page_lines`
   lists every item of the page and only enables the kind, so boards,
   accessories and chips stand greyed (CANCELCOLOR, decide 0) between the
   weapons. The guide now says so. Test: ctest `pause_loadout`'s walk checks
   that the socket's list sets the red chip's name on its line (font005) and
   that A on that line changes nothing (no message, sockets, pockets and the
   chip's flag unchanged, the window open).
2. **Notes 6.4, points 5 and 8**: 0.2.1 plays LAN 43, not 44, and has no
   APK (0.2.2 is skipped), so the refusal can only be tried with an older
   PC build; point 8 now names the texts each side shows (a 0.2.1 host says
   "Another program version.", which this build turns into "The host's game
   is older than yours ..."; as the Thor's guest the PC gets the numbered
   text and the Thor's lobby the refused-player note) and the numbers 43 or
   44. The B. Pack and the Key Chain are never among the ten shown slots on a
   normal save (3.1), so point 5 no longer asks the owner to try their
   refusal; ctest `disks` covers it.
3. **RELEASE.md, the quick-equip bullet**: it read as if Y put boards and
   accessories on at once; Y opens the socket cursor, the Armor Slot or the
   Sub Slot, A there equips and B goes back without a change (`add_quick_equip`,
   SlotWindow sub 0 with `quick`), as the player guide already said. The
   bullet now says that. ctest `quick` already checks both (Y on a board opens
   the Armor Slot, B at the Sub Slot changes nothing).
4. **Server README, `/world/enter`**: "426 below 51" after the bump to 52;
   `VersionGate` refuses below `max(MinimumProtocol, WorldProtocol.Version)`
   = 52. The row says 52 now. Test: `WorldDomainTests
   .The_readme_names_the_protocol_floor_in_code` reads the README (copied
   into the test output like the other data files) and ties the row's
   `protocol (N)` and its 426 floor to `WorldProtocol.Version`, and checks
   the gate at that number and one below. With the old "below 51" put back
   for a moment the test failed ("Sub-string not found"), with 52 it passes.

### 7.2 Checks

Behind the load gate, idle priority (`build/pl/fix.sh`, `bldf.cmd`).

- **Server**: the offline restore from the local packages folder and the
  unit tests: 719 of 719 (718 before, plus the README test).
- **ctest `pause_loadout`** (a fresh `dev` tree, the test's target only):
  349 checks passed (345 before: two new checks in each of the walk's two
  runs), the walk's two runs give the same net fingerprints. The build had
  no error and no warning in a line of this branch (the fresh tree lists
  the engine's old `getenv` C4996 warnings and one C4457 in `assets.cpp`).
  The first run of the new chip check failed on the test itself: the text
  trace writes the name's Shift-JIS marks as `<hex>`, so the check now looks
  for the name's longest ASCII run ("PWR Medal").
- **Not run again**, since no source of the game, the engine or the server
  changed (only the two test files and documents): the `rel` build, the full
  ctest, det.sh, st, the scripted walks, LAN and online loopbacks and
  pictures. The game binary is stage 6's (`f8cfc3cc`).
