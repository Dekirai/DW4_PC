# 0.3.0 development notes: the game

The game is 0.55.0 in release 0.3.0. The online protocol is 59 and works with
no other. LAN goes from 49 to 50 because of the X-Data shop's prices (below), so
0.3.0 plays LAN only with 0.3.0. The snapshot is 48, the tick state 48004 (the
marks of `/spawn`'s monsters, the level sync's order and caps). Every player
updates.

## What changed

**An event gives colours on every difficulty.** Until 0.2.10 the blue bonus
of an event only worked on Normal, and only for weapons without a +value.
Now an event carries a chance of its own for each of the five colours on
Normal, Hard and Very Hard, for weapons, armour or both.

- A chance of Mods for weapons and Cores, with a smallest number of Mods.
- X-Data pickups from 100% to 1000%, and more EXP for each further player in
  the same stage.
- Bosses can drop an extra coloured weapon for each player, with a highest
  colour for each difficulty.
- An event can be limited to some of the four areas.
- Item drops are not shuffled online for now, whatever the randomizer's
  setting says. The other settings of the randomizer still count.

What players read about it: [PLAYER_GUIDE.md](PLAYER_GUIDE.md#online-events).

**The X-Data shop asks by what was bought.** The price of a value's next point
follows only the boosts the form already has in it. Up to 100 points can be
bought at once. One rule applies alone, in local co-op, on LAN and online.

**117 achievements.** 46 new ones, twelve of them for the online account alone.
What a player already did counts at once. [SEAMLESS.md](SEAMLESS.md) 11 says how
the game and the server share the work.

**Online every stage loads fast.** No setting any more:
`engine::online_cheats` switches it on for every member
([SEAMLESS.md](SEAMLESS.md) 19.8.7). LAN keeps the host's choice.

**The own name tag shows online again**, with a switch of its own. Tags that
overlap stack by height ([DEVELOPMENT.md](DEVELOPMENT.md#name-tags)).

**Admins can spawn monsters** in fields and dungeons, alone or in a group
(`/spawn`). [SEAMLESS](SEAMLESS.md) 19.14.1 says what the engines do.

- Only ordinary monsters that the stage has loaded, each as strong as the
  strongest ordinary one of its kind there. No bosses, no crowned ones, and
  none in some stages.
- They give EXP and skill points, but no items, Bits or X-Data, and count for
  no achievement, quest or board.
- No new ones while ten are alive. They go when a boss appears.
- The protocol stays 59. An earlier build of 0.3.0 refuses the new tick state,
  and staff op 18 needs a game and a server of the same build.

**A player who gave no input for five minutes is marked.** An animated "zzZ"
floats over the name tag, on the own screen and on everybody else's in the
lobby and in the instance, until the first input. It is online only and
presentation only: nobody is removed for it and no fingerprint changes. The
way there, in [SEAMLESS.md](SEAMLESS.md) 12:

- PRESENCE2 has a new flag, 4 (away), for the lobby and other stage groups;
- INSTANCE_INFO's member rows have a new flag, 32 (away), for the own group;
- the protocol stays 59, which no release has spoken yet.

**A failed join keeps its rules.** When the target of a join moves on, the
joiner's own stage group starts with the event rates, the equipment grant and
the level sync's order of the answer that ended the join, and they stand in the
snapshot it uploads. The next joiner is therefore no longer refused. An end that
comes while the joiner still loads its stage is taken too, and a resync with a
damaged state goes on alone in the own slot ([SEAMLESS.md](SEAMLESS.md) 6.6 and
6.9).

**A joiner no longer drifts out of step now and then.** An engine rebuilt from
a checkpoint lacked the scene traversal of the last step when the state and the
ticks after it came in one pass. An enemy's motion then ran one step late, and
the joiner had to be sent the whole stage again. The gap came with the
checkpoint joins. A checkpoint also waits now while a join or leave is held back
by a scene, because the rebuilt engine would never hear of it. The format and
the protocol stay the same ([SEAMLESS.md](SEAMLESS.md) 6.13.2).

**The randomizer's borrowed enemies can be seen.** With *Enemies* on, 12 of the
21 families were invisible for their whole life in every stage that borrowed
them, offline and online: they walked, hit and could be hit, with nothing but a
shadow. A donor stage has one scene for all its enemies, named after one of
them, and `Engine::route_donor` took it only when that name was the borrowed
family's. Now it takes the scenes by their root (EM01, for the attack effects
EF01 and EF02).

- The shots and spells of borrowed families are drawn as well; none was before.
- Minotarumon no longer enters some waves of Infermon unseen
  (`ModelCtrlManager::enters_with`).
- In a stage whose first wave starts after the load (stag0001, staggf04, some
  quest floors) a guest who joined later over a checkpoint got the original
  enemies in every further wave and drifted out of step. Its engine makes the
  lists of the shuffle itself now (`GeneraterManager::start_work`).
- This changes the simulation of a game with shuffled enemies (their hits start
  at the right bones), so all players of a game need the same build. The
  protocol stays 59 and LAN 50, which no release has spoken yet. With the
  randomizer off nothing changes.

**A reset of the graphics driver is noticed.** The game makes its graphics
again once and goes on, or saves, ends and says why. The logs name the card,
the driver and the graphics settings. This answers a reset and gives the next
report something to work with; it is not known to prevent one. See
[DEVELOPMENT.md](DEVELOPMENT.md#a-graphics-reset).

**Stronger guests play at the host's level** (the level sync). A guest above
the host's level plus 10 percent fights at that level until they go home or the
host catches up. Their own level, items and techniques are not touched. EXP
counts for them as always, and what they find is theirs. The HUD, the name tags,
the second screen and a line under the status window name both levels.

- For every guest the +values, Mods, X-Data boosts and grades of Core and Board
  count only up to about the host's level. Else a strong player on a fresh form
  would still defeat everything with one blow. The arrival text and the line
  under the status window say so when one of theirs counts less.
- How good finds are and how many Bits a pickup gives follows the level player 1
  plays at. Alone on a floor that is the guest's lowered level.
- On Hard the count starts at level 26, on Very Hard at 55. Else a low host's
  guests would fall to every blow there.
- LAN and local co-op stay as they are.

## Rules

The engine rolls in `GeneraterManager::drop`, after the game's own roll and
in this order: the colour (one draw for the whole row), its value, the Mods,
their number. An event only improves a find. The better value and the greater
number of Mods stay, so a cell is the real chance per find at every level.
With neutral rates nothing is drawn and no fingerprint changes.

| Colour | +value | Bound: player 1 plays at |
| --- | --- | --- |
| blue | 1 to 30 | level 1 |
| green | 31 to 100 | level 30 |
| yellow | 101 to 500 | level 100 |
| orange | 501 to 999 | level 500 |
| purple | 1000 | level 999 |

A bound event gives at most +(level + 1), by the level player 1 plays at (a
lowered guest's is the lower one). A colour out of reach gives nothing and
never falls back to a lower one. The switch belongs to the event, not to a
colour.

The extra weapon of a boss comes from `GeneraterManager::boss_reward`, right
after the game's own drop, which keeps its draws and its key item. The table in
`include/dw4/engine/boss_reward.hpp` names the stages, their bosses, what
triggers the payment and the grade of the weapon on each difficulty. It is a
table and not `randomizer::boss_family`, which misses two story bosses and
holds their helpers.

- The trigger is the last enemy of the wave. In the finals it is the first of
  the chests, because the players walk there anyway. Lucemon has no chests on
  Very Hard, so its own defeat pays, beside the nearest living player.
- For each player in the stage, in the order of the slots: a free weapon place,
  one draw for one of the ten lines, the game's own roll (three draws), then
  the value, the chance of Mods and their number. Without a free place the
  payment ends there with a line in the log and no further draw.
- The colour is certain. That is why one out of reach steps down to the next
  lower one here, unlike the chances of the finds. Blue is always in reach. The
  colour table and its switches for weapons and armour do not count. The better
  of the game's own value and the event's stays, so the event's colour is no
  upper limit of the weapon.
- SkullGreymon and TonosamaGekomon stand in their fields only while their quest
  runs. The engine test starts it to reach them.
- A visit pays once. Some stages hold several generators of their boss, and a
  script can start one again, so nothing is paid once any of them has cleared a
  wave (`GeneRam::clears`, already part of the tick state). An event that begins
  after the defeat therefore pays on the next visit.
- It also pays when a script holds the generator while the last enemy falls. In
  the field of TonosamaGekomon the time of the orb can run out during the death
  animation: the quest is lost and the game's own drop is not the one of a
  finished wave, but the boss was beaten. Such a generator clears its wave only
  when it is started again, so the payment itself counts the wave as cleared. A
  boss that a script takes away with HP left pays nothing.
- The weapons are tied to nobody and lie there like every drop. The texts say
  that they drop for each player, never that every player gets one.

A stage group receives one row of 24 bytes (`engine::BonusRates`,
`include/dw4/engine/online.hpp`): the row of its instance's difficulty, never of
a guest's own setting, and neutral rates outside the event's areas. The engine
never looks at the difficulty for an event; it computes with the row it was
given.

An X-Data pickup keeps the rate of the kill, as Bits do. The picture on the
ground still shows the game's own amount, so a notice names the real one.
Party EXP is computed at the kill from the players in the stage. Its rate and
the event's EXP rate together end at 1000%.

The game writes its own notices (`src/game/event_notice.hpp`), one per topic,
whenever the rates of the visit change.

## X-Data prices

`include/dw4/engine/boost_price.hpp` holds the rule, `subwnd_shop.cpp` the
windows. b is `PlayerSlot::upcnt` of the form in play for that value, read
before the purchase.

| Value | The next point costs | 400 from |
| --- | --- | --- |
| Strength, Defense, Wisdom, Spirit, Speed | 1 + b / 5 (whole numbers), at most 400 | 1,995 boosts |
| HP Max, MP Max | 1 + b / 25, at most 400 | 9,975 boosts |

- The counter holds bought points, points from Plugs and staff edits. Existing
  boosts stay and count. Nothing is converted or paid back, and the save
  record does not change.
- The price never reads a shown value or one used in a fight. Whatever changes
  a player's strength for a fight must leave `upcnt` alone.
- The limits stay on the value shown: 9,999, HP Max and MP Max 99,999. Ability
  chips keep their own price table.
- The amount window offers +1, +10 and the most the player can pay for, at most
  100. A purchase costs exactly what its points cost one after another
  (`boost_total`).
- The help bar shows the chosen value's boosts ("Boosts: 24. Price +1 for every
  5.") in place of the game's own line. The new lines have German rows in
  `data/lang/de/game.tsv`; other languages show them in English.
- The shop is one program for the whole group. It works with the pad and the
  player slot of whoever opened it, the world stands still meanwhile, and a
  second opening is ignored. So every machine of a LAN game computes the same
  purchase.

**LAN 50.** The desync check compares HP, MP, Bits, level and EXP, but neither
X-Data nor boosts. A 0.2.10 and a 0.3.0 game would drift apart unnoticed at the
first purchase, so the LAN hello refuses the pair. Both sides read which game
needs the update; those texts exist since LAN version 44. X-Data and boosts are
not added to `Engine::fingerprint()`: state files store that value, and every
older state would report a different replay.

**Older save states.** A state replays the presses since its stage was loaded,
purchases included. `StageSnapshot::classic_xdata` therefore keeps the shop's
old prices and windows for a state of snapshot 47 or older until the next stage
load, also when it is saved again before that. It is one byte of snapshot 48,
right behind `classic_keeper` and before the online rates. No release had 48
yet, so the number stays. It cannot part two machines: alone and in local co-op
there is only one, LAN and online games neither save nor load states, a LAN
start builds a new engine everywhere, and an online snapshot comes from the same
protocol and carries the byte.

**Tests.** `boost_price` has the numbers alone. `xdata_shop` plays the windows
with scripted pads (needs the game data): offline, under the online rules, two
players on one machine, and save states of both kinds. `netplay` has the
refusals of LAN 49, `tools/menu/xdata_lan.sh` a LAN pair in the shop.

## The level sync

One order per stage group: the cap, the level for the grades of Core, Board and
Mods (without the margin), the host's slot and a flag. The server works it out
and sends it as it sends the event rates: with BARRIER_OK, else as the tick
event LEVEL_CAP ([SEAMLESS.md](SEAMLESS.md) 6.3). The engine keeps the order
apart from what a slot plays with (`Stats::level_cap`), since a change waits for
a shared scene, an own window or a defeat to end.

`GameSystem::recalc_player` computes the values twice for a capped slot, with
the own numbers and with the capped ones, and is the only place that lowers
anything. Strength, wisdom, speed, resistances, HP and MP are never above the
own ones. Defence and spirit may be: a Board that takes all spirit would
otherwise let a lowered guest fall to a single spell. HP and MP keep their
share. Critical and stun chance are those of the weapon and of the technique
rank that count: with a few weapons up to 2 points above the own ones (1
percentage point).
A save, an upload and the staff's tools always hold the own values
(`real_player`), also while a stage loads.

Two limits stop what the values alone do not: a hit of a lowered guest takes at
most 60 percent of an enemy's full HP, and their Power Down at most 40 percent
of a value. The forms need no rule of their own. With the same level and the
same items the higher forms hit about 3 percent harder than the rookies.

**Tests.** `level_sync`, `level_sync_save` and `online_level` in the engine,
`gl_reset` for the graphics reset.

## Local validation

The numbers are those of the assembled 0.3.0:

- 104 of 105 CTest targets passed on Windows with the US disc, in the
  development and in the release configuration; the last one needs a second
  checkout beside this one. The fixed input run gave the
  same fingerprints and the same sound twice, and the same as before the
  round.
- The Android arm64 debug build compiled. It was not run on a phone.
- Real clients on loopback (the scenarios lie with the server's project):

| Scenario | What it proves of the game |
| --- | --- |
| EV1 | the rates begin, change and end for a host alone and with a guest |
| EV2 | green at 100% on Hard: the finds of the host and of a guest whose own setting is Normal are +31 to +100 |
| EV3 | an event for Death Valley alone: one notice at each change on the way to Dry Land and back, no join request |
| EV4 | an event begins and ends while two play; a third joins in between with the rates from the state |
| EV5 | X-Data 200% and party EXP +50%: the character's totals are what the kills and pickups give |
| EV6 | yellow at 100%, bound, at level 5: no yellow and no lower colour instead |
| EV7 | a leader alone with the START window open: one change and one notice for the begin and for the end |
| EV8 | armour alone, yellow at 100% on Hard at level 300: Cores are +101 to +301 |

The scripted runs can pick drops up (`loot`, `found`, `xdata` in
`src/game/online_script.hpp`).

## Open

- An event on a phone.
