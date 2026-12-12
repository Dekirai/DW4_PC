# Round "weapon": the start weapons may go, the last weapon stays

The owner's request for release 0.2.5 (11.12): the training weapons a new
game starts with cannot be thrown away; they are forced to stay in the
inventory. The player should be able to sell or discard them, but only while
at least one weapon stays in the inventory that the Digimon can equip (a
weapon it cannot equip, for example for a lack of weapon skill, does not
count), and that check is to apply generally, so that the inventory always
keeps at least one weapon the Digimon can equip. Always on, no option.

Branch `feat-weapon-discard`, built on main `2ec5c46d` (release 0.2.4:
game 0.49.0, online protocol 53, LAN protocol 45, plus the server's restart
warning, DW4Online 0.2.5). No version or protocol is raised by the round;
release 0.2.5 does that (section 5, docs/ROUND_INT_025_NOTES.md).

## 1. Facts

### 1.1 The start weapons

- The ten "start weapons" are the weapon records 266-275 (Blunt Axe, Slash
  Sword, Stab Dagger, Bash Katana, Blunt Edge, Slash Edge, Stab Edge, Bash
  Edge, Crush Arm, Shot Pistol; their TXT calls them practice weapons,
  "Equip. Skill X Skill 1, nontransferable"; models `w_common01`-`07`).
  They are the only weapons with **ISHAKAI 0** (not breakable), and they
  have **ISJYOUDO 0** (not transferable), as round "pause loadout" found
  (docs/ROUND_PAUSE_LOADOUT_NOTES.md 1.2). Record 276 is the unidentified
  weapon's placeholder.
- A new game (create_player 8036EB0C, `GameSystem::create_player`) puts the
  form's INI_WEAPON1-3 (the `shinka` table) into the Device Folder and Power
  Sockets 1-3, all equipped (flag 1).
- Their table rows (`dw4_weapon_discard_tests DATA rule` prints them):
  KAITORI 0 and HANBAI 0 for all ten, SKILLPOINT 0, and SOUBI `0000FFFF`
  (every one of the 16 forms). So **every form can always equip every
  start weapon**, at any skill.
- The forms' INI_WEAPON1-3: the four Rookies get their own start weapon
  (Agumon 266, Veemon 267, Guilmon 268, Dorumon 269) plus 275 (Shot Pistol)
  and 274 (Crush Arm); the twelve other forms get their own form weapon
  (records 254-265) plus 274 and 275. The form weapons 250-265 are the only
  weapons with one form's SOUBI bit, each another form's (250-253 the four
  Rookies', 254-265 the INI_WEAPON1 of forms 4-15; every other weapon has
  all 16); they sell for 0 too, but have ISHAKAI 1: the original always let
  them break.
- A sale price of 0 means the original never offered them in the shop
  (1.2); the port keeps that price: a start weapon sells for 0 bits.

### 1.2 How the original keeps them, way by way

Checked in the original's code (its disassembly, at the addresses named) and
the port's matching code:

| Way out of the Device Folder | Original rule | Start weapon |
|---|---|---|
| START > Folder > Device Folder > *Break* (beNDMWStatusSubMenu 8038E638) | equipped: txt_status 144 *Equipped Item cannot be damaged.*; else a weapon only with ISHAKAI 1: 78 *Break Item?*; else 145 *This Item cannot be damaged.* (boards, accessories and chips always break) | refused (145) |
| Shop *Sell* > Devices (beNDMWShopCtrlDeviceSell 803A01F0, list 803A1338) | a line is sellable when not equipped and its price (803B08F8: KAITORI + 25 x value, plus 250 / 750 / 3000 / 6000 / 12000 by rank for weapons and boards) is at least 1; ISHAKAI is not read | greyed: KAITORI 0, value 0 and rank 0 give price 0 (a start weapon with Mods would have sold for its rank bonus) |
| *Give* (8038E638) | equipped: 146 *Equipped Item cannot be sent.*; ISJYOUDO 0: 147 *This Item cannot be sent.*; no partner: 148; a full folder: 149 | refused (147) |
| Bank *Deposit* (ShopBank 80394FC4) | any unequipped device; the bank's list greys the equipped ones | allowed (the original let them go to the bank) |
| Story scripts (CTRLITEM DEVICE CLR, the GAMERAM handler 803717A4) | the first unequipped device of the record | no script names 266-275 |

The folder erase (sub_8017E1F4) has exactly these two callers: the CTRLITEM
handler and 8038E638 (Break, Sort, Give); the shop and the bank remove
devices through their own code.

### 1.3 "Equippable"

The slot windows' rule (`can_equip_device`, the Digi-Lab and START >
Equipment): a weapon needs the current form's SOUBI bit and its SKILL
level at SKILLPOINT. Boards and accessories go by LVPOINT and are not
weapons. The unidentified placeholder (276) is never equippable.

The equipped weapon: Power Socket 1 is never empty (Remove only works on
sockets 2 and 3; a swap into socket 1 needs a weapon the form can equip),
and the Digi-Lab only lets a Digimon digivolve into a form with a weapon it
can use (WEAPONEQUIPCHECK 8036E9D4, `weapon_usable`, otherwise txt_shop
2021 *No Item to equip on this Digimon.*), then equips the strongest
(`equip_strongest_weapon`). The equipped weapons are in the Device Folder
(flag 1) and are never sold, broken or given (all ways above refuse them).
So in any state the game reaches, socket 1 holds a weapon the current form
can equip, and it stays.

Each form keeps its own skills (BASE_SKILL; CURRENT2BASE / BASE2CURRENT at
a digivolution), and a form starts with 1 in every skill (8036EB0C; the
story's SETSHINKA only marks a form reached, BASE_ISUSE). WEAPONEQUIPCHECK
reads the chosen form's own skills, so a form reached later can be chosen
only with a weapon it can wield at skill 1 (section 6).

### 1.4 What assumes the start weapons exist

- **Story scripts**: the luac dumps' SYSctlDeviceFolder callers
  (keychain.lua, putitemyes.lua, treasure01/05/06/08.lua, the dngq5b1 NPCs,
  hit_g_d3pedstal.lua) add, check or take other records only (the offering
  pedestal of dngq3b2e takes records 26, 76, 176, 201, 62, 137, 236, 74,
  123; the stagml12 Digi-Elf trades take 12, 37, 62, 87, 212, 187, 220,
  120, 195, 245, 170, 145). None names 266-275. CTRLITEM CLR takes only an
  unequipped device, so a script can never take the last equipped weapon.
- **Forging, the Digi-Lab, digivolution**: no special case for 266-275; a
  form without a usable weapon cannot be chosen (1.3).
- **New game**: creates them (1.1); nothing later checks for them.
- **Server** (DW4Online `RecordValidator`): checks that the devices are
  well formed and the equipment indices point at weapons; nothing asks for
  a start weapon. The round D rules in docs/SEAMLESS.md 9.1.6 (new_template,
  equip_rules "weapon 1 usable", shop_sums) are a design only, not in the
  code; "weapon 1 usable" holds anyway (1.3). No server change.
- **Randomizer**: shuffles enemies and loading zones; the item drops keep
  the master seed; no device rule.
- **Campaign bot** (`CampaignBot::sales`): sells only unequipped devices with
  a price of at least 1 that it does not keep; the start weapons (price 0) are not
  among them, before and after this change.

## 2. The rule and the change

`GameSystem::weapon_equippable(slot, index)`: folder device `index` is an
identified weapon whose SOUBI has the current form's bit and whose SKILL
level is at SKILLPOINT (the slot windows' rule).

`GameSystem::device_may_leave(slot, index)`: a weapon may leave the Device
Folder only while (1) another folder weapon stays that `weapon_equippable`
accepts (an equipped one counts: it stays) and (2) no form loses the last
folder weapon it could use (`weapon_usable`, WEAPONEQUIPCHECK, with each
form's own skills; added after the review, section 6); every other device
always.
The original's own rules stay where they were (equipped devices never go,
the price, ISJYOUDO).

| Way | Port |
|---|---|
| *Break* | a weapon breaks when `device_may_leave` (ISHAKAI no longer read), else the original's 145 *This Item cannot be damaged.*; checked again at the yes |
| Shop *Sell* | a line is sellable when not equipped, `device_may_leave`, and its price is at least 1 or it is a start weapon (ISHAKAI 0) (then for 0 bits: their KAITORI); checked again at the yes |
| *Give* | not while it is the last weapon the form can equip: 147 *This Item cannot be sent.*; the start weapons stay not transferable (ISJYOUDO 0, as in the original); checked again at the transfer |
| Bank *Deposit* | the last weapon the form can equip is greyed in the deposit list (`DeviceList::keep_weapon`) as an equipped one; checked again at the deposit |
| Story scripts | unchanged (1.4) |

Files: `include/dw4/engine/managers.hpp`, `src/engine/combat.cpp` (the
rule), `src/engine/subwnd_folder.cpp` (Break, Give),
`src/engine/subwnd_shop.cpp` (Sell, Deposit), `src/engine/subwnd_windows.hpp`
(DeviceList's greyed line), `docs/PLAYER_GUIDE.md` (START menu, "Throwing
items away").

What a player sees: the start weapons that are not equipped now break and
sell like any other weapon. Because socket 1 always holds an equipped weapon
the form can equip (1.3), part (1) of the guard does not bite in any state
the game reaches through its own menus; it holds for every future way and
for folders from outside (a card edited elsewhere, a save state, a test).
Part (2) does bite: the start weapons were the one weapon every form could
always wield (1.1), and a form reached later starts with 1 in every skill
(1.3). So the last start weapon stays until one of the four weapons that
need skill 1 is in the folder (Battle Hawk, Long Sword, Dyno Tooth,
Kamikiri Maru, section 6), and the last of those stays while no start
weapon is left; every form stays open in the Digi-Lab.

## 3. Determinism and the network

The item menus run inside the simulation (online and LAN: every machine
plays every member's pads). An old build (0.2.4) refuses the Break of a
start weapon (145) and greys it in the sell list, a new one breaks or
sells it: the same pads give different folders, bits and fingerprints, so a
mixed session would diverge. **The protocols must go up with this change**
(online 53 to 54, LAN 45 to 46, the server's WorldProtocol 53 to 54, PC and
Android alike), as round "pause loadout" did for its menu (its section 2).
Nothing on the wire changes. Not raised here (section 5).

Tick state: windows are not part of the snapshot (a snapshot is refused
while a window is open), so `DeviceList::keep_weapon` changes no layout;
the tick layout (3), the snapshot (44) and the save schema (14) stay. A run
that never opens these menus is unchanged: det.sh (section 4) stays
4004f056 / 396cb219.

## 4. Tests and checks

All game runs hidden and muted.

- **Builds**: `rel` (Release, game md5 `dca90f49`) and `dev`
  (`DW4_ONLINE_DEV`, with the tests), no errors and no new warnings (the
  only ones are the old C4996 / C4457 / C4244 of untouched files).
- **ctest** (`dev`): 75 of 75. `weapon_discard` (new, 122 checks):
  - *facts*: the ten ISHAKAI-0 weapons with KAITORI 0, HANBAI 0, SOUBI
    `0000FFFF`, SKILLPOINT 0, ISJYOUDO 0; every form's INI_WEAPON1-3; the 16
    one-form weapons (250-265, KAITORI 0) and their forms; the SKILLPOINT
    spread;
  - *rule* on made-up folders: the only weapon refused (in socket 1 too); a
    second weapon the form can equip lets either go; another form's weapon
    (251), a weapon above the skill (record 1, SKILLPOINT 30) and the
    unidentified record do not count; the equipped weapon counts; boards,
    accessories and chips always go; the skill reaching SKILLPOINT makes
    the weapon count;
  - *folder* (START > Folder > Device Folder > Break, scripted pads in
    dng101b1): a start weapon broken while socket 1 keeps another; the
    equipped one refused with *Equipped Item cannot be damaged.*; with
    every socket empty the only weapon the form can equip refused with
    *This Item cannot be damaged.* while a weapon above the skill and a
    board break; the same 67 presses twice give the same net fingerprints;
  - *give*: a weapon given to player 2 (*Give this Item.*) while socket 1
    keeps its weapon; the only equippable one refused with *This Item
    cannot be sent.*;
  - *shop* (stagml12, WPU > Sell > Devices): the equipped start weapon
    greyed; an unequipped one offered and sold for 0 bits (its price);
    with every socket empty the only equippable weapon greyed while a
    weapon above the skill sells for 74; a form weapon priced 0 (no start
    weapon) stays greyed as in the original;
  - *bank* (BANK > Deposit > Devices): a start weapon deposited; the only
    equippable weapon greyed while another weapon goes in;
  - *save*: a folder without any start weapon written with the port's save
    writer (`make_record`, `save::write_file`, a GCI entry) and loaded back
    by a new engine (`DW4_CARD_RECORD`): the weapon in socket 1 is in hand.
- **det.sh** twice (`rel`): every run 20 lines, md5 `4004f056`, audio
  `396cb219`: unchanged.
- **The save state suite** (`st_all.sh`'s states):
  17 of 17 identical after loading.
- **The game's own menu run** (`tools/menu/weapon_discard.sh`, `dev`):
  the test program's save section writes the run's save (Agumon: T1 Blunt
  Axe in socket 1, T2 Shot Pistol and T3 Crush Arm unequipped, X Long
  Sword, 1000 bits); the game starts a new game with player 1 from it and
  hands off to stagml12; in order: the card record loaded, Break on T1
  *Equipped Item cannot be damaged.*, Break on T2 *Break Item?* > *Yes
  break this Item.*, the weapon shop's Sell > Devices > T3 *Do you want to
  sell this Item?* > *Sell this Item.* > yes; afterwards every list shows
  Blunt Axe and Long Sword only; no *This Item cannot be damaged.* (A
  first try in dng101b1 showed that the shop programs need a lobby stage:
  its `txt_shop.lua` and `shopexit.lua`.)
- **LAN loopback** (two hidden `rel` games on port 61510, 2,600 frames; the
  host starts dng101b1 directly with fast loading; `DW4_DEVICES=0:275:0:0`
  on both: an unequipped Shot Pistol on line 3; the host's player 1 breaks
  it in START > Folder > Device Folder): the guest started as player 2;
  *Break Item?* and *Yes break this Item.* on both; the list afterwards the
  three socket weapons only; 43 fingerprint lines identical on both (md5
  `1caaea8c`), the final fingerprint `ba6d01bf1d34be90` on both, no
  desync.
- **The server** (DW4Online, built offline from the global packages folder):
  0 warnings, 0 errors; no server change.
- **Online loopback** (`tools/online_test/run.py`, the `dev` game, the
  server built from this tree, a test database of its own, ports
  61500-61539; the scenarios are in the tree):
  - *WD1*: a and b (cards with Veemon, 36 devices) take the gate to
    stag0101 together; a opens its own status window there, takes the Crush
    Arm out of socket 3 (Remove Equipment) and breaks it in the Device
    Folder (*Break Item?* > *Yes break this Item.*), while b plays on beside
    it; a+b shared 4,020 ticks with equal fingerprints; a's upload when it
    leaves the room passes the server (nothing refused, no character
    flagged, no plausibility warning), and the stored record holds 35
    devices and an empty socket 3; the API's `devicesHeld` is 35.
  - *WD2*: a alone does the same in its lobby (stagml11), takes the gate
    (the stage change uploads it), its process is killed and started
    again: it enters with the server's revision, and its Device Folder
    lists the Dyno Tooth on line 2, no Crush Arm; the stored record: 35
    devices, socket 3 empty, socket 1 on line 0. (The character goes up
    first as the account's online character, `upload_card`, so that the
    restart loads the server's record and not the test card's; that
    creation's 3,600 s of play on a new account is its only plausibility
    warning, the game's uploads have none.)
  - The online scripts cannot reach a shop's sell list, so the online runs
    break the start weapon; the sale is the same menu step inside the
    simulation (the shop runs in the menu run and the unit test above).

## 5. For the integration

- Raise the protocols together: online 54 (`online_run.hpp`
  `kOnlineProtocol`), LAN 46 (`netplay.cpp` `kProtocol`), the server's
  `WorldProtocol.Version` 54 with its tests and the production example's
  `Play:MinimumProtocol` / `CurrentProtocol`, `run.py`'s fake clients,
  `character_test.py`, the det51 scenarios' expected minimum, RELEASE.md and
  DEPLOY.md's protocol lines, PLAYER_GUIDE's protocol lines; the game's
  version.
- The changelog 0.2.5 (now "server only") becomes a full release; a line
  for it: "The practice weapons a new game starts with (Blunt Axe, Slash
  Sword and the rest) can now be broken in the START menu and sold (for 0
  bits) in the weapon shop once they are not equipped. Your last weapon
  always stays: a weapon only goes while another one your Digimon can
  equip stays in the Device Folder and while every form keeps a weapon it
  can use. A form you reach later starts at weapon skill 1, so one
  practice weapon stays until a Battle Hawk, Long Sword, Dyno Tooth or
  Kamikiri Maru (the weapons that need skill 1) is in the folder."

## 6. Review (11.12): every form keeps a weapon it can use

**The finding.** The first rule (section 2, part 1) guarded only the
current form. The start weapons were what made any form reached later
selectable in the Digi-Lab, and a player who let all of them go could lose
that for good.

**Checked, and right.**

- A form starts with 1 in every skill (create_player 8036EB0C,
  `PlayerSlot::base_skill`); the story's SETSHINKA (802EC590) only marks a
  form reached (BASE_ISUSE); the skills a form keeps change only when it is
  the current form (CURRENT2BASE). WEAPONEQUIPCHECK (`weapon_usable`, the
  Digi-Lab's check before *Digivolve*) reads the chosen form's own skills.
- The weapon table (`dw4_weapon_discard_tests ... rule` prints it): only 14
  weapons need skill 1 or less: the ten start weapons (SKILLPOINT 0) and
  the four records 0 Battle Hawk, 25 Long Sword, 50 Dyno Tooth and
  75 Kamikiri Maru (SKILLPOINT 1, skill rows 0-3, SOUBI `0000FFFF`, a shop
  price HANBAI of 140-196). Every other weapon needs 30 or more, the 16
  one-form weapons 250-265 included. The unidentified record 276 has SOUBI
  0 (it never counts). There is no weapon for the Shot Pistol's and the
  Crush Arm's skill rows (4, 5) below 30 but those two start weapons.
- The start weapons are never sold (HANBAI 0) and never given (ISJYOUDO
  0). Whether a drop or an identification can yield one was not checked;
  the fix does not depend on it. Which shop rows stock the four weapons
  above was not checked either (the test's stage has no shop tables).
- So, with the first rule: Agumon with a bought weapon in socket 1 sells or
  breaks all three start weapons and holds none of the four; a form the
  story opens later (skill 1 everywhere) answers *No Item to equip on this
  Digimon.* in the Digi-Lab until one of the four turns up. The notes'
  "as it did for any form without a usable weapon before" was wrong:
  before, a start weapon could leave the folder only for the bank, so this
  practically never happened, and the bank undid it.

**The fix (way (a) of the review).** `GameSystem::device_may_leave` got a
second part: a weapon may leave only while no form loses the last folder
weapon it could use, by WEAPONEQUIPCHECK's own test (the form's SOUBI bit,
its SKILL level at SKILLPOINT) with each form's own skills (the current
form its current ones, every other form its BASE_SKILL, so a form not
reached yet with 1 in every skill). All 16 forms count, whether this
player can reach them or not: nearly every weapon fits all 16 (SOUBI
`0000FFFF`), so this costs nothing in practice and needs no knowledge of
the story's form rules. `weapon_usable` takes an index to leave out
(`except`, default none) and shares the one-weapon test (`WeaponNeed`) with
the rule; the Digi-Lab's check is unchanged. Break, Give, Sell and the
bank's deposit already ask `device_may_leave`, so all four ways follow.

What a player sees: two of the three start weapons go at any time (once
not equipped); the last one goes once a Battle Hawk, Long Sword, Dyno
Tooth or Kamikiri Maru is in the folder, and then that weapon is the one
that stays. Every other weapon (skill 30 or more) leaves as before while
one of those stays and the current form keeps a weapon it can equip.
Every form stays open in the Digi-Lab. PLAYER_GUIDE ("Throwing items away") and the changelog line
(section 5) say so.

Files: `src/engine/combat.cpp` (the rule, `WeaponNeed`),
`include/dw4/engine/managers.hpp`, the comments in
`src/engine/subwnd_folder.cpp` and `src/engine/subwnd_shop.cpp`,
`tests/weapon_discard_tests.cpp`, `docs/PLAYER_GUIDE.md`, these notes
(1.3, 2, 5, 6).

Protocols and determinism: the same menus as in section 3, so the protocol
raise already listed in section 5 covers it; no layout, snapshot or schema
change; a run that opens no item menu is unchanged.

**Checks** (all game runs hidden and muted; `rel` game md5 `ac515b95`):

- Builds `dev` and `rel`: no errors, no new warnings.
- ctest (`dev`): 75 of 75. `weapon_discard` now 1761 checks; new:
  - *facts*: the forms' names, the unidentified record's SOUBI 0, the 14
    weapons with SKILLPOINT 1 or less (above);
  - *rule*: with S (record 1, SKILLPOINT 30) trained and in socket 1, the
    last start weapon T stays (the forms at skill 1 need it); with every
    other form's kept skill at S's SKILLPOINT it may go, with one form back
    at 1 it stays; beside X (Long Sword, skill 1, every form) either T or X
    may go; U (a one-form weapon) does not stand in for T; `weapon_usable`'s
    `except`;
  - *the rule against its purpose*: 400 made-up folders (1-6 weapons of
    the whole table, sometimes a board, socket 1 filled or empty) with
    made-up current and kept skills (a fixed seed): for every line the
    rule's answer equals "with this device gone, the current form still
    has a weapon it can equip and no form that had a usable weapon lost
    it" (820 lines may go, 758 stay);
  - *folder* (menus, dng101b1): S trained in socket 1, T2 and T3
    unequipped: T2 breaks (*Break Item?*), then T3 answers *This Item
    cannot be damaged.*; afterwards all 16 forms pass WEAPONEQUIPCHECK;
    the two runs' 90 presses give equal fingerprints;
  - *shop* (WPU > Sell): beside a trained S the last start weapon is
    greyed, one of two is offered.
- det.sh twice (`rel`): 20 lines, md5 `4004f056`, audio `396cb219`:
  unchanged.
- The game's menu run (`tools/menu/weapon_discard.sh`, `dev`): passed as
  before (Break T1 refused as equipped, T2 broken, T3 sold; afterwards
  Blunt Axe and Long Sword).
- LAN loopback (`rel`, port 61510, the same break as in section 4): 43
  fingerprint lines equal on both, md5 `1caaea8c`, the final fingerprint
  `ba6d01bf1d34be90`: the same as before the fix (the folder keeps two
  start weapons there, so the answer is the same).
- The save state suite: 17 of 17 identical after loading.
- Online loopback (WD1, WD2) not run again: their break leaves the Slash
  Sword and the Shot Pistol in the folder, so both parts of the rule give
  the same answer as before, and the server did not change.
