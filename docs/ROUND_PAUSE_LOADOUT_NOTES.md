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
