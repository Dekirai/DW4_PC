# Seamless online co-op

<!-- dw4-public-edition -->
*This is the public edition: what the game sends, expects, shows and computes
online. The full design is kept with the server project. The section numbers
are the same in both, because comments in the code cite them; a section that
concerns the server alone keeps its heading and one line here.*

This text describes protocol 63 (release 0.4.0). Releases 0.3.2 and 0.3.3
speak 61, without gestures, result rows or multiple characters. Release 0.3.1 speaks 60, with the same
messages, without the simulation's repairs of 0.3.2. Release 0.3.0 speaks
59: it has no extra form (6.12). Release 0.2.10 speaks 58: its event rates have
8 bytes, its snapshot is version 47, an instance's host may shuffle the item
drops and chooses fast loading, and there is neither `/spawn` nor an AFK mark
(6.12).

The design grew in rounds, and the numbers are stable, not the wording: where
a section describes rooms, section 19 (the world without rooms) is what the
released game does. In sections 2 to 13 an *instance* is a lockstep group of
one to four players in one stage. Section 19 calls that group a *stage group*
and uses *instance* for what a player sees: a host, a visibility and up to
four players on the host's story (19.3).

## 0. Summary

- **A lobby of one's own.** After *Play* a member stands in their own lobby,
  on their own story, with their online character. Other players in the same
  lobby stage appear as ghost figures: a picture, never part of the
  simulation (3.3, 12.1, 19.13).
- **Instances.** A field, dungeon or boss stage belongs to an instance: a
  host, a visibility (Public, Friends, Private) and up to four players who
  share the host's story and settings. A member who walks into an area gets
  the arrival prompt when an instance they may join runs there (19.7).
- **Lockstep.** The members in one stage run the same simulation from the
  same pads, bit for bit. Alone, a member runs on their own clock without
  input delay; from two members on every machine executes the ticks the relay
  sends, on a steady 59.94 Hz grid (6.4).
- **The relay.** All game traffic goes over one TCP connection to the
  project's server; nobody opens a port. The server orders the ticks and the
  events between them. It does not simulate the game.
- **Cameras.** Every member has their own box camera, the original logic
  centred on that member's player. The simulation culls against the union of
  all cameras, so it stays equal on every machine; each machine draws its own
  picture. There is no leash (4).
- **Free travel.** Exits are per player: who says yes leaves, the others stay,
  and the group forks at that frame. Defeated members stay with living ones
  (5.2, 6.7).
- **Own windows.** A member's status window, NPC talks and map recorders open
  on that member's screen only and pause nothing for the others (5.3).
- **Joining a running stage.** The newcomer restores a state and replays what
  is missing, then a stamped event lets their Digimon appear (6.6, 6.13).
- **Story.** A guest plays the host's story while in the host's instance and
  has their own story back at home. EXP, items and Bits a player earns are
  their own (8, 19.8).
- **Online off changes nothing.** Every path of this document hangs off
  `Engine::online()`, which is off by default; offline the simulation is the
  original's, and the fingerprint checks prove it (15).

### 0.1 Changes in revision 2

History of the design; nothing in it is needed to read the code.

## 1. Decisions

What was decided and shows in the client; section 19.1 continues the list.

### 1.1 Fixed by the user (not reopened)

The decisions that still explain the client:

- Seamless co-op: every player travels freely and makes progress in their own
  area; players in the same stage play real co-op with shared enemies and
  drops, at most four in one stage.
- No shared camera and no leash, also in the same stage.
- Everybody's field progress counts for the host's story, and a guest plays
  on that story while they are there: the story flags, the key items and
  everything story progress depends on. That story never lands on the guest's
  own character (8.8, 19.8).
- All game traffic goes through the project's relay; nobody forwards a port.
- The address of the server is a constant of the build, not a setting. The
  client checks the server's certificate against pins that are built in
  (`src/game/online/server_config.hpp`). Only a development build
  (`DW4_ONLINE_DEV`) takes another server, and only a loopback address:
  `DW4_ONLINE_SERVER` and `DW4_ONLINE_PIN`.
- The online character is separate from the local save, starts from zero and
  is kept on the server; the local save has one cloud backup per account.
- Name, level, HP and MP show above the other players' Digimon.
- Online there are no cheats, no rebalancing and no save states; the
  randomizer is a setting of the host (19.8.7).
- With online off the original game stays exactly as it is.

### 1.2 Defaults this design chooses

| Default | Section |
| --- | --- |
| The hub and the menu stages are solo stages: other players show as figures or name tags only | 3.3, 12 |
| One player per machine online | 3.1 |
| Slots stay stable within a stage; a member keeps the preferred slot when it is free | 3.6 |
| A member alone runs without input delay; from two members on every machine executes the relay's ticks | 6.4 |
| A pad that comes late is filled in at once: nobody waits for anybody | 6.4 |
| An exit asks every member on the mat; defeated members stay with living ones | 5.2, 6.7 |
| A member's own windows pause nothing for the others and protect from nothing; a player alone in the stage pauses it with START | 5.3 |
| EXP is shared as in the original, over the members present in the stage | 5, 7.2 |
| The online character goes up when the save room writes, at every stage change and when the member goes offline | 9 |
| The LAN sessions (`--host`, `--join`) stay beside the online play, with a protocol number of their own | 10 |
| The server never simulates the game | 6 |

## 2. Terms

| Term | Meaning |
| --- | --- |
| member | an account that plays online; one machine, one player. The text says *it* where the machine or the engine's slot acts, *they* where the person does |
| room | the first form of online play (until protocol 48): a named group of 2 to 10 members around an owner's story. Rooms are gone; section 19 replaced them by one world and by instances with a host. Where this document or a comment in the code says *room story* or *room owner*, read *host's story* and *host* |
| instance (stage group) | a lockstep group of 1 to 4 members that simulate one stage; an id plus a *visit* number that counts its stage loads. Section 19 calls it a *stage group* and uses *instance* for the players' instance: a host, a visibility, up to four players, the host's story (19.3). On the wire `inst` is the stage group and `wid` the players' instance |
| instance slot | the engine player slot 0-3 (`GameSystem::players`) a member plays in a stage group |
| present | a slot whose member is in the stage group (joined and spawned); the others are empty or despawned |
| leader | the lowest present slot |
| tick | one entry of the input stream of a visit; tick 0 drives the first step after the visit's load step, tick k the k-th step after it (6.7) |
| barrier tick | the tick whose step executed NEXTSTAGE; the last tick of a visit |
| transition steps | the steps from the barrier tick to the load step (module reload, its held fields, the load step); they consume no ticks (6.7) |
| solo-led | a stage group with one member: the member produces the ticks on its own clock and streams them (LOG) |
| sealed | a stage group with two or more members: the server fixes each tick (all pads and events), and every machine executes sealed ticks only |
| barrier | the park after the barrier tick until the answer (NEW, JOIN, DISSOLVE, co-arrival) and the story arrive |
| co-arrival | members who enter a new stage group together with its first members: they are spawned in the load step, before any stage script runs (6.7) |
| session context | the board quest in play and its own step (3.7); members play together only with an equal context, and without a quest it is the same for everybody |
| fork (split) | one stage group becomes two at a frame that the simulation decides; each side despawns the other side's players |
| join | a member enters a running stage group by a state and a replay, then a JOIN event spawns its player |
| own window, own scene | a member's status window or local scene (an NPC talk, a map recorder): it runs in the simulation for that member alone, pauses nothing for the others and shows only on its machine; the status window of a member alone in its group is the original's and pauses (5.3) |
| hub stage, UI stage | stagML02, stagML11-14 and every stagIS* (title, character select, save room, call shop, staff roll and the other menu stages) |
| online rules | `Engine::online()`: the switches that turn the online-only behaviour on; all off = the original game |

## 3. Instance model

### 3.1 Room and members

Superseded by section 19: no rooms, one world, u32 member ids, and the
settings belong to the host's instance (19.4, 19.8.7). What the code still
means by a *room's settings* (`src/game/online/room_settings.hpp`):

- difficulty, camera mode and light mode (the title options `camera_mode` and
  `light_mode`). Online they come from the instance, not from the own title
  menu, so all its members load the same camera data (aaaCamera or
  aaaCameraL);
- the randomizer's seed and modes. The host's values count for everyone; item
  drops are never shuffled online (protocol 59). Fast loading is no setting
  since 0.3.0: online every stage loads fast (19.8.7);
- cheats and rebalancing are off online.

One player per machine: each member is one account with one online character
and plays the machine's first pad and keyboard.

### 3.2 Instances

An instance is the unit of real co-op: up to four members simulate one stage
in lockstep. The engine's limit of four (`players[4]`, four RAMs per species
package, four points per point group, 4-bit mat masks) is why it is capped at
four. A member is in exactly one stage group at any time; solo play is a group
of one.

What a client knows about its group: id, visit, stage, its own slot, the mode
(hub, solo-led or sealed) and the slot map. It reports what only the
simulation knows: joinable or not and why, membership-safe, the context hash
(STATE, 6.3). A group ends when its last member leaves. Two groups of one
stage never merge; their members can meet when they enter the next stage
together.

### 3.3 Hub and UI stages are solo

Hub and UI stages (2) are always solo groups and are never joined:

- Nearly everything in them is a menu program that freezes the whole engine
  (SUBWND GENERATE freezes MODELCTRL, GENERATER and SOUND and pauses the
  messenger) or pulls the group along (the event console to stagML02, the call
  shop, the Digi-Lab scene). Solo, every shop, talk, quest board and console
  behaves exactly as in single player.
- There are no enemies and no drops to share.
- The save room and the character select touch the memory card, which is part
  of the simulation; solo, each machine has its own card.

Players in the same hub stage still see each other, as *ghost figures* (12.1):
their Digimon in the current form with the weapon they hold, moving as they
really move, with a name tag. Look only: no collision, no hits, no talks, no
effect on anything. The PC host draws them from presence packets and they
never enter the simulation. A player in a window or a talk keeps standing
there (its tag hides); one that loads, watches a scene or is in a menu stage
has no figure.

### 3.4 Entering a stage

Every stage entry passes a barrier (6.7). The arriving group is every member
that executed the same NEXTSTAGE. Each client sends BARRIER and parks behind
the loading screen; BARRIER_OK brings one of four answers (the players' side
of who meets whom is in 19.6.3, 19.7 and 19.9):

1. **DISSOLVE**: the target is a hub or UI stage. Every member continues
   alone: each machine despawns the others, moves its own player to slot 0 in
   the load step and writes back its personal session values (3.7). A game
   over (everyone to stagML11 point 0) ends this way.
2. **Co-arrival** (CO_ARRIVE): the member starts the stage together with
   another group. The base group's engines spawn it in their load step, before
   any stage script runs (its carry comes in their BARRIER_OK, 6.7); the
   arriving client keeps its own load snapshot as a fallback (6.6), drops its
   engine and restores the base's load snapshot with an empty log. Everybody
   starts together, the entry scene included, exactly like a local co-op
   group. HEADING, sent when a member confirms an exit (5.2), one to two
   seconds before its barrier, is what makes this possible for members who
   take the same gate a moment apart.
3. **JOIN**: the member enters a running group. Its client runs its own
   transition steps, keeps that load snapshot as a fallback, drops its engine
   (its player slot data kept aside), catches up (6.6, 6.13.5) and is spawned
   by one JOIN event.
4. **NEW**: the group's own engine continues into the stage (slot 0 refilled,
   3.6). Its snapshot at the load step is the base of the visit. A NEW next to
   a group of the same stage carries a notice, and the loading screen says why
   ("... is on a quest", "... group is full", "... has been there too
   long to catch up").

**While the answer waits**, BARRIER_WAIT comes about once a second with a
reason, the names and the seconds left, and the loading screen shows it:
"Waiting for \<name>...", "Joining \<name>...", "\<name> has the START menu
open. You join when it closes." (flag 2). A target that is not joinable only
for a while (its loading, its entry scene, a talk; STATE says which) holds the
arriving member until it is. Entry scenes last 70 to about 190 frames, up to
630 with an enemy intro (`stag0201_m1__first.lua`). A hold that runs out ends
in NEW with a notice. BARRIER_WAIT with flag 1 asks the player: *Wait* or *Go
alone* (BARRIER_CHOICE); the engine is parked, so the choice is no simulation
input.

**No answer.** A solo group that hears nothing for five seconds goes on as NEW
on its own, without a story update; a larger group keeps waiting, because its
members cannot run unsealed ticks. The five seconds count from the server's
last word (a BARRIER_WAIT included) and only while the client listens: of a
pass of its own longer than half a second only half a second counts
(`SessionConfig::barrier_timeout`, `barrier_pass_limit`).

### 3.5 Leaving an instance

- **Through an exit, the gate disc or *give up***: a fork inside the
  simulation (5, 6.7). The leaving side plays on in a group of its own until
  its own barrier.
- **Leaving the instance, closing the game, being removed, a timeout**: a
  LEAVE event for the slot (6.5), or the home departure of 19.6.5. Every
  machine despawns that player at the first membership-safe step.
- **A lost connection**: the slot's pads are filled for a while so that the
  client can reconnect, then LEAVE (6.10).
- **A desync that cannot be repaired in time**: the member continues alone
  (6.9).

A despawned slot is gone for good in that group: its record is kept aside
first, then PLAYER REMOVE as the original pit scripts do it, then its HUD
panels, quick panel, item label line, capsule and weapon entries,
`joined = false`, `bit_chips[slot]` cleared (7.3). Nothing of the original's
"released slot that stands around" remains online: NINZU, EXP shares,
MATisAllPlayer, the cameras and the game over count only the remaining
members, automatically.

### 3.6 Slots

- A member keeps its slot as far as possible, so its HUD panel position
  (`funcPlayerStatusGenerate`: x = -260 / -110 / 40 / 190 by slot), prompt
  colour and capsule look stay the same across stages. Slots are stable while
  the group stays in its stage, gaps allowed (as in local co-op with pads 1
  and 3).
- At a stage load slot 0 must be occupied: `boot.lua` with slot 0 unjoined
  would load all 16 species packages. The slot map in BARRIER_OK says for
  every old slot the new one, and every member applies it, so no machine has
  to guess.
- Within a stage slot 0 can be absent after a fork. Everything that reads pad
  0 or player 1 then follows the rules of 7.4: SelectCtrl windows read the pad
  of the member who triggered them, else the leader's (the game over
  `i_messky 0`, the Trailmon `i_messcr 0`, info windows); the film skip reads
  the leader's pad; the soft reset and the console reset are off online.
- `make_record` writes the shared flags only into slot 0's record. Online that
  does not matter: an upload carries the account's own story (8.8, 9).

### 3.7 Session context

The engine-wide temporary values fall into three classes.
`data/online/session_values.txt` lists them, generated by
`tools/online/session_census.py` from the 7,168 decompiled scripts; a ctest
compares the file with the engine's tables (`session_value_tables()`,
`src/engine/online.cpp`).

| Class | Values | Online rule |
| --- | --- | --- |
| context (12) | flags 376-381 (the board quest in play) and 384-389 (that quest's own step: its boss, gate or trade) | one number (`Engine::session_context_hash`): 0 without a quest, else twice the quest's number (1-6) plus 1 once its step is done; sent with HEADING, BARRIER, STATE and PLAN; members play together only with equal numbers |
| personal (67) | GATESTAGE and its point (read only by `stagML11_m1__start.lua` and `mate02.lua`, set by the gate disc and the quest boards); the 63 flags only hub stages write and no joinable stage reads (lobby talks, shops, the quest boards' 572-575, the lobby's derived 900-937 and others); 63, 64 and 508, which a joinable stage reads too | kept aside in the member's carry at a join, written back into its engine at DISSOLVE and when it goes on alone: a gate disc return never leads to a stranger's stage, a lobby talk never comes back from another member's lobby |
| instance (296) | every other temporary flag (the dungeon flags 100-299, lever and gate flags, 409, 424 and 571, which follow the quest), COUNTER 0 and 2-6 and flag folder 11 (the quest's item) | belong to the engine line: a fork keeps them on both sides, a joiner adopts them. The 27 Dread Bridge latches are the exception below. COUNTER 2 and the dungeon flags also belong to a world: see *The dungeon of a world* |

**The census.** It takes the temporary values (the flags `gameStart.lua`
clears minus the story set it restores, the never-merged 0, 508, 611 and
900-937, COUNTER 0 and 2-6, folder 11, GATESTAGE) and finds where they are
written and read. A value only hub stages use is *personal*, a value no hub
program writes is *instance*. What a hub program writes and a joinable stage
reads (or both write and a hub reads back) can differ between two members who
arrive at the same stage: the census has a list that says for each of these 22
values which class it belongs to and why, and stops at one the list does not
name.

**Why only the quest is a context (0.3.2).** Up to 0.3.1 all 22 were hashed, and
friends of whom neither was on a quest read "is on another quest" and got a
stage group each. Three kinds of values did that, and none of them belongs to a
quest:

- **COUNTER 2** is the number of the dungeon the group is in. Every dungeon's
  first floor writes it at its load and compares it there, to decide whether the
  dungeon flags 100-299 start anew; the game over scripts read it. No way out of
  a dungeon clears it, only loading the save does (and taking a quest). So after
  any dungeon two members had different contexts until both had loaded again. It
  goes with the dungeon flags: instance.
- **508, 63 and 64** belong to one character: 508 says that the first game over
  still has to be explained (set at the first visit of the lobby, cleared by the
  first game over or the first dungeon boss, never by loading), 63 and 64 are an
  errand taken from a Digi-Elf, done in stag0202 or stag0302. They are personal.
  Because fields use them, FLGset in a shared stage writes them for every present
  slot (`Engine::online_personal_flag_set`), and a stage two or more members
  enter together has them set when one of the members has: the errand's enemy is
  there for everybody. A member who joins a running stage changes nothing in it.
- **71 and 72**, stag0401's levers, are values like flag 56: instance.

409, 424 and 571 follow the quest; 424 and 571 also differ after a report with a
full inventory, which kept two members of one quest apart. The own step stays in
the context: with it stag0401 has other gates open, and a member without it
would take over a boss somebody else defeated, or lose its own.

**Why a context.** stag0401 is both the area-4 story field and the start of
every board quest. The quest boards set 409 plus 376-379, 571 and 424 and
COUNTER 2; `stag0401_m1__start.lua` builds gates, blocks and the quest
teleporter from 376-381 and 385-387. A quest player and a story player in one
stage group would each get the wrong stage. So they play apart; two players on
the same quest share one. A quest's lobby gate leads only to stag0401 point 3, so
elsewhere in the story nobody meets a quest.

**Personal values in the engine.** The engine keeps every present slot's
personal values (`PersonalSession`, in the snapshot's online block): a
joiner's and a co-arrival's come from its carry; SYSsetGateStage writes the
engine-wide GATESTAGE and the personal one of every present slot, FLGset does
the same for 63, 64 and 508; DISSOLVE writes the own slot's values back into the
engine-wide ones, and so does a NEW that leaves one member alone.

**Arrival context.** A stage's own load scripts may change a context value: the
first floor of quest 2's dungeon sets that quest's step at its load
(`dngq2b1e_m1__first.lua`). So a running group may report another context than
its members arrived with. For this the client marks the end of the load:
STATE's flag *load ended* (8, since protocol 47) goes out with the first STATE
after the visit's load end K, joinable or not. An arrival is then compared
with what a co-arrival would have shared, not only with the running value.

The values of the instance class travel with the engine line. That is an
inherent result of seamless play: a member who pulled the lever in stag0301
(flag 56) and then joins a friend's group in stag0302 adopts that group's
state.

**The dungeon of a world (0.3.2).** COUNTER 2 and the flags 100-299 are more
than levers: with flag 119 on, the Humid Cave has no boss, and with it no key
item, until a first floor clears the flags, which it only does when COUNTER 2
names another dungeon. Taken home from a host who has beaten the cave they
would close the guest's own story, and a guest's own would do the same to the
host. So they stay with their world, like the story:

- A guest's arrival in somebody else's instance (the NEW with a *replace*,
  19.30.4, also the own load a JOIN keeps as its fallback) sets the own state
  aside in the client (`GameEngineLink`, `DungeonState`) and starts without
  one. A JOIN or co-arrival then takes the group's, as before.
- The DISSOLVE home gives the own state back, exactly as it was left
  (`BarrierResult::own_dungeon`). A step from one host straight to the next
  keeps the first one set aside.
- A gate disc used in a host's dungeon leads the lobby's return mat to a later
  floor, and no later floor clears flags. If the own last dungeon is another
  one, that dungeon starts anew: COUNTER 2 names it, without flags. The same
  holds for a guest whose first stage in an instance is a later floor.
- A board quest comes home with its member, and so does its dungeon (COUNTER 2
  is 900 plus the number of the quest in play): the game over of quests 2 and 6
  asks COUNTER 2 whether it ends the quest.

## 4. Cameras and simulation

### 4.1 One box camera per member

The original's `CameraManager` has one box state for the whole stage and
centres it on the average of all players (802F2BC0). Online with two or more
members every present slot gets a `PlayerBox` with the same state (centre,
moved flag, box, previous box, blend, CAMHOKAN timer, saved eye and target,
live pivot, eye and target, shake offsets). Each runs the original logic with
its own player as the centre, which is exactly the original's one-player case.
Only the shared camera writes the shared scene nodes.

Shared by the whole group: the demo viewer (SETDEMOCAMERA), the SHAKE pattern
(applied per slot), SETBOXCAMERA (resets every slot). Stages without box data
fall back to the authored scene camera path; without a viewer it follows the
slot's own player. The original has no camera collision and no zoom, so there
is nothing else to carry. The C-stick drives the quick panel's cursor as in
the original; a free mouse camera is not part of online play (it would have to
travel as input).

**When the mask changes** (a JOIN, LEAVE or fork, at the same step on every
machine): slots that leave it lose their box. When a group goes from the
shared camera to per-slot cameras, the member that was there takes over the
shared state (centre, box, blend, saved matrices, timer), so its picture does
not cut; the newcomer starts with the first-run rule of SETBOXCAMERA (a direct
cut). Test switch: `DW4_TEST_RULES=frame:cameras:present`. One player walking
through a camera box change gives the same view and projection, bit for bit,
with and without the switch from mask 0 to its own bit in the middle of the
blend.

**A defeated member.** While a slot has no generated player, its `PlayerBox`
stands still at the capsule and keeps the capsule's surroundings simulated.
The defeated member's *picture* follows the nearest living member
(`Engine::set_view_slot`, presentation only) and shows "Defeated - wait for a
raise, or hold START to give up" (5). The partners see a marker with the name
over the capsule: a raise needs a partner within 30 units, and without a leash
the marker is how they find it.

### 4.2 Simulation pass and render pass

The scene traversal is part of the simulation (`docs/ARCHITECTURE.md`): node
animation clocks, actor combiners, LOD choices, transform recorders and
ParticleTimers advance in it, and the frustum cull of the game camera skips
subtrees with their updates. With several cameras the engine splits the work:

- **Simulation pass, once per step**: one traversal, culled against the union
  of all members' frusta (a camera mask per node). Values that depend on one
  view take the first member's camera (transform recorders, billboards,
  beResetNode) or the nearest one (igLod's hysteresis). Every machine computes
  every member's camera from the lockstep inputs, so the union and its results
  are the same everywhere. Shadow casters are traversed under each member's
  light (8031C1FC with that member alone: position + 200 up); water surfaces
  run while any member's frustum holds their box.
- **Render pass, every present**: only the local member's camera (or the
  viewed member's, 4.1), with `simulate = false`: every node on its peek path,
  no clock, combiner, LOD cache or recorder changes; the widescreen margin
  through `peek_pose`, the local shadow light. Smooth motion captures and
  blends with the local camera, and the overhead labels project with it.

So an actor animates as soon as any member sees it, a recorder carries the
rounding of the first member's camera, and LOD follows the nearest camera. All
of it is deterministic. It has no console reference (the original never had
two cameras); the solo case is the reference.

Rejected: simulating with the shared centre camera and drawing per player
(enemies freeze visibly outside the centre camera, steering uses the wrong
camera); culling with the local camera (every machine would simulate something
else); one full traversal per camera (order-dependent LOD and recorder
results, 15-25 % slower).

### 4.3 Per-slot consumers

| Consumer | Shared camera (original) | Two or more members |
| --- | --- | --- |
| steering direction (camera yaw + stick) | frame camera | the slot's own camera |
| item name label (the ITNAMEFONT line of its owner) | frame camera | the owner's camera; other owners' lines are left out of the local picture (draw filter) |
| water surfaces | frustum of the frame camera | union |
| shadow light | player average + 200 | union in the simulation, local in the picture |
| test bots | frame camera | `frame_camera(.., slot)` |
| overhead labels, smooth motion, widescreen widening | picture camera | local (or viewed) camera |

The draw filter also leaves out other members' exit prompts (5.2) and own
windows (5.3). The HUD at the bottom (four status panels) stays shared, as in
local co-op.

### 4.4 Solo and offline

A solo group and every offline or direct (`--host` / `--join`) game run with
camera mask 0: the original code path. The generalised path with one camera
gives the original too (det 4004f056 / audio 396cb219, `DW4_CAM_CHECK`: 0 of
1,902 frames differ). A group that drops back to one member keeps the mask
`{its slot}` until its next stage load; a new solo group starts with 0.

**Idempotent pictures.** A machine presents as often as its monitor asks
(about 2.4 picture passes per step at 144 Hz), a joiner replays the same ticks
headless with none; both must end in the same state. The permanent check for
that: `DW4_EXTRA_RENDERS=n` renders the same world time n more times after
every step (also in headless runs), `DW4_EXTRA_WIDEN=1` alternates the
widening between them, `DW4_EXTRA_PREVIOUS=1` gives them the previous step's
view. The fingerprints with n = 2 and both options must equal the run without
them:

| Run | Fingerprint, with and without the hook, headless and in a widescreen window |
| --- | --- |
| newgame_dng101b1, 6000 frames | 4004f056 |
| four players, stag0102, shared camera | 4fa35801 |
| four players, stag0102, `DW4_CAMERAS=15 DW4_ONLINE=15` | bd855f57, boxes 3342acf5 |
| four players, dng101b1, `DW4_CAMERAS=15 DW4_ONLINE=15` | 91da4c29, boxes 22c995df |

The two rows with `DW4_ONLINE=15` are from before 0.3.0, which loads fast under
the online rules (19.8.7). For them only the comparison still holds, not the
values.

### 4.5 Cost

CPU traversal time per step in microseconds, simulation + picture, on a Ryzen
7 7800X3D, 1920x1009 widescreen; the better of two runs
(`DW4_TRACE_TRAVERSAL_TIME=1`):

| Stage | one combined pass | 1 camera, split | 4 cameras |
| --- | --- | --- | --- |
| stag0102 (field) | 200 | 116 + 152 | 282 + 152 |
| dng101b1 (dungeon) | 166 | 90 + 118 | 217 + 110 |
| stag0201 | 186 | 95 + 134 | 232 + 126 |
| dng205b1 | 176 | 98 + 128 | 220 + 129 |
| stagBS02 (boss) | 108 | 51 + 71 | 74 + 71 |

Each extra camera adds about 45-65 microseconds per step, almost all of it
frustum tests. The worst case with four cameras is about 0.44 ms per step,
2.6% of a core. With smooth motion the picture pass runs at every present, the
simulation pass once per step.

### 4.6 No leash

The original's leash is `beChangePosTransform` (`src/engine/change_pos.cpp`),
which follows the player centre only while every player is within 40 units,
and the HitLand ring `limit_Circle` under it, which never stops a single
player. A standing partner holds the other player at about 92 units. 83 of 89
stage packages have the ring.

Online, from the step where a group first has two members, the ring's child
hit is off (`HitLandManager::set_child_hit("limit_Circle", false)`) until the
next stage load. ChangePos itself is unchanged, and nothing besides the ring
acts on a solo player (`DW4_LEASH_OFF=1`: the same fingerprints). The engine
applies the rule itself: while `OnlineRules::leash_off` is set, every step
switches the child hit off once the stage's HitLand infos are there
(`Engine::apply_leash_rule`).

### 4.7 Demo cameras

A demo viewer belongs to the whole group, as does PADINPUT, except in a
member's own scene (5.3), where PADINPUT reaches that member's pad alone. A
member's talks and map recorders set no demo camera, so a shared scene only
shows a shared camera. Every camera comes from lockstep data, so a later
per-slot viewer would stay deterministic.

## 5. Stage flow in an instance

What the original's stage scripts do with a group, and what they do online
with two or more members. The scan covers the 7,168 decompiled scripts of 96
stages; `funcStageChange`, `funcStageIn`, `funcPlayerSet` and
`funcPlayerStatusGenerate` are byte-identical in all 96 `func.lua`. "As the
original" means that the rule is unchanged for all present members.

| Case | Original | Online, two or more members |
| --- | --- | --- |
| Exit mat with `funcStageChange` (195 calls, all guarded by MATisAllPlayer and `DMgetCount()==0`) | all living players on the mat; one prompt; everyone goes | the member who stepped on gets the prompt; the living members on the mat are asked; those who say yes leave together (5.2) |
| Exit with a direct NEXTSTAGE (20 mats: quest dungeons, stag0203) | MATisAllPlayer | as the original |
| Destination of an exit | arguments of the mat script | unchanged; the randomizer's zone remap still applies in STAGECTL NEXTSTAGE and the exit text remap on TEXTCTL |
| Gate disc (quick panel, `gatedisc.lua`) | SYSsetGateStage, SQ_EXIT for all, everyone to stagML11 point 3 | its user forks off first (with every defeated member who would otherwise be left without a living one, 6.7), then the original script runs in that copy; the others play on |
| A member is defeated | a capsule at the spot, RAISE after 10 updates | the capsule is unchanged; the defeated member's picture follows the nearest living member, the partners see a marker (4.1) |
| *Give up* (new, for a defeated member: hold START for two seconds) | - | the member forks off alone; in that copy nobody lives, so the original `end_g_000bcaps.lua` runs (game over, lobby point 0); the only fork that makes a side of defeated members on purpose |
| Every member defeated | game over, everyone to stagML11 point 0 | as the original; the barrier dissolves the group |
| Quest abort when one player falls (dngq3*, dngq4*, stag0103, stag0203), the end of a quest timer | the whole group | as the original; only members on the same quest play together (3.7) |
| Story triggers, in-stage warps, boss mats, story mats | everyone is taken along, or everyone gathers | as the original |
| Boss stages stagBS01-06 and boss fights | the whole arena | entered through exits; joinable during the fight like any stage (19.9.3); the exit prompt into a boss stage names who stays (5.2) |
| Boss end (ded_e_*: MOVETRANS 0-3, doors, flags) | everyone | every present member, also one who joined during the fight |
| Stage entry scene (`first.lua`) | at the stage start | runs when the group starts, with every co-arrival; a later joiner waits for its end (3.4), never runs it again and appears with its own SQ_ENTR |
| NPC talks and map recorders in fields and dungeons (`hit_n_*`) | the group freezes, HUD off, PADINPUT off | the talking member's own scene (5.3) |
| Status window (START) | the engine freezes, one window at a time, drawn for all | the member's own window (5.3); a member alone in its group gets the original one |
| Camera tours, tutorials, shaking mats | the group freezes | as the original |
| Shops, bank, Digi-Lab, card keeper, quest boards, event console, lobby talks, save room | lobby programs | solo hub stages: single player behaviour (3.3) |
| Call shop stagIS13 | adds or replaces players | closed online (8.8) |
| Pits (ADDHP -99999, PLAYER REMOVE, respawn once every joined player fell) | the group | as the original |
| NINZU branches (53 scripts) | the player count when the script runs | the count of present members when the script runs; a member who just arrived counts at once |
| Puzzle mats (about 120 MATisAllPlayer scripts without an exit) | everyone on the mat | as the original: co-op puzzles |
| EXP | every joined living player gets a share scaled by the joined count | as the original, over the present members, times the event rates while an event runs (BONUS, 6.3) |
| Drops, item pickup | the label goes to the nearest player, first come | as the original |
| Session values (quest flags, counters, folder 11, GATESTAGE) | engine-wide | by class (3.7) |
| Slot 0's duties (pad 0 windows, the film skip) | pad 0 | the triggering member's pad, else the leader's (7.4) |
| Soft reset, console reset (B + X + START), pause menu, save states, cheats, rebalancing | - | off online; the reset combo on the own pad opens *Leave?* (7.4) |

The step of a fork, its side rule and the barrier are in 6.7; the names of the
engine calls in 7.3.

### 5.1 Script classes

How the engine recognises the scripts that behave differently online. There is
no table of script classes; each case is found where it occurs:

- *Exit mats*: a mat script whose chunk names `funcStageChange`
  (`Engine::script_mentions`). On them `MATisAllPlayer` is true online when a
  living member stepped on in this update, and the exit port decides who goes
  (5.2). Every other mat keeps the original rule.
- *Own scenes*: the `hit_n_*` scripts by their name, and what they start
  (5.3).
- *Gate disc and call shop*: `gatedisc.lua` and `callshop.lua` are wrapped
  where scripts are run (`lua_host.cpp`; 5, 8.8).
- *Boss fights* take no lock: nothing calls `Engine::set_boss_lock` in a game
  (unit tests do), so a fight stays joinable (19.9.3). The flag stays in
  `OnlineRules` and in STATE.
- Every script run records its *trigger slot*: the member that stepped on (for
  mats, the rule of 5.2), the shooter (BLTgetShootRamNo) for hits, the talker
  (g_messPlayerNo) for talks; none otherwise. Pad redirects (7.4) and own
  scenes use it.
- `NETsplit(mask)` returns whether this copy continues (7.3). A fork is the
  only place where the local slot influences the simulation.

*Go without them* at boss and story mats (INTENT kind 1) has a number on the
wire and in the engine and does nothing today.

### 5.2 Exits (the `funcStageChange` port)

The port (`src/engine/online_exits.cpp`) keeps the original's structure (its
demo records and their per-update checks, the prompt colour per slot, the wait
for the models of defeated players) and changes who is asked, who is frozen
and who leaves:

- **Prompt owner.** The mat script runs on every change of the 4-bit mask:
  stepping on, stepping off, a defeat, a despawn. The owner is the lowest
  living member whose bit is in `current & ~previous` in this update (it
  stepped on, `exit_prompt_owner`). A run without such a member does nothing;
  the slot-0 fallback of MATgetPlayerNo is never used. A member who stays on
  the mat after *No* is not asked again until it steps off and on. A player
  that *appears* on the mat has not stepped on: its bit counts only when it
  was live in the previous update too (`MatCtrlManager::running_mat`), so a
  stage start, a JOIN's spawn or a raise on a mat asks nobody.
- **Freeze and drawing.** Only the owner's player is off control; enemies run
  on. The prompt's half fade (`i_fadewn01 SQ_BHLFOUT30`) and window
  (`i_zzstchgwb`) are drawn only on the machine of the member that is asked
  (draw filter, 4.3). While it asks, the owner's screen names the members who
  would stay, with a warning when the way leads to a boss (presentation,
  `ExitPromptView`).
- **Others on the mat.** On *Yes*, every other living member on the mat at
  that moment is asked in turn with the same prompt in its own colour, on its
  own machine; each has 600 frames (10 s), no answer counts as *No*. The owner
  waits frozen. Then the members who said yes leave together: one fork, one
  barrier, one arrival. A member who steps on while the departure is pending
  is not part of it.
- **Departure.** Leavers = the owner plus the members who said yes, plus
  defeated members by the side rule (`exit_leavers`, 6.7). If they are every
  present living member, it is the original group move (no fork). HEADING goes
  out at the departure (`Engine::take_heading`), with the slots that were
  asked and stay (19.30.5).
- The port sends the original's TEXTCTL messages, so the randomizer's exit
  text remap keeps working.

How it is built: the port replaces the Lua global `funcStageChange` after
every `func.lua` while two or more members are present; the original stays
under a hidden global and comes back when the group drops to one member, so a
solo group runs the original script. The owner's prompt is a demo work with
the original's records; after its answer one port record (demo record type 8,
port only) steps a state machine: the other members' prompts one after
another, then the departure, which is either the group move or
`Engine::online_split` and, on the leavers' copy, the original departure
records as a new demo work.

Limits, as in the original: the owner's own prompt has no time limit (for an
owner that leaves: 6.5); a member who steps on while another member's exit
runs gets no prompt until it steps off and on again.

### 5.3 Own windows and scenes (round 63)

Everybody plays for themselves: a member's START menu does not open on the
other members' screens and does not pause their game. Online, a member's
status window, its NPC talks and its map recorders

1. open only on that member's own screen,
2. never pause the group: enemies, generators, the other members, timers,
   sounds and music run on,
3. give no protection: the member's Digimon stands without its input and can
   be hit,
4. whether the others are near or far.

**Alone in the group** (protocol 56): a lone player's START opens the original
window and pauses the stage, as in single player. Such a pause holds a JOIN
back (the group is not membership-safe, 6.5) until the window closes; when
somebody waits, the client may close it through its own pad (19.36). A window
that was opened as the member's own while others were there stays that when the
last of them leaves: it pauses nothing until it is closed and opened again.
Talks and map recorders are the member's own also when it is alone.

Shared story scenes (gathers, boss intros and ends) keep the original.
Offline, in local co-op and in the hub and UI stages (3.3) nothing changes:
with online off no scope is ever entered.

**What the original's pause protects inside a window.** A scripted run
compared the window's own course (every SELECTCTRL state change and every text
with its frame, 147 lines) while `DW4_TEST_SUBWND_SKIP` left out the MODELCTRL
freeze, the GENERATER freeze, the messenger pause and the SOUND freeze, one at
a time and all together: unchanged in all variants. Only the missing MODELCTRL
freeze shows, in the member's own Digimon, which takes the window's buttons (A
attacks, B guards, the stick walks). That is the one thing an own window
keeps: the member's player alone stands without its input while the window is
open. Not by OFCTRL (a model whose `_isOnCtrl` is clear takes no hit, which is
how the original's talks protect everyone): the player keeps its control and
reads the neutral pad instead (`Engine::hold_own_input`,
`Engine::player_pad`), so enemies hit it, and the window's cursors still read
the member's pad.

**How it is built** (`src/engine/online_scenes.cpp`, `subwnd.cpp`, `ui.cpp`,
`model_ctrl.cpp`; the picture filter in `online_cameras.cpp`):

- *Scope.* Online outside the hub and UI stages (`Engine::scenes_scoped`) a
  member's status window runs its program in that member's scope
  (`Engine::SceneScope`) once the group has two members: `SubWindowManager`
  has one program per slot besides the original one, each fed by its member's
  sealed pads. A talk or map recorder (a `hit_n_*` script; the talker is the
  player that struck it) runs in the talker's scope, and so do the demo works
  it starts (`DemoWork::scope`) and the messages they post
  (`DeferredMessage::scope`).
- *Talks wait for each other.* A talk keeps its state in stage globals
  (g_npcRamNo, g_messPlayerNo, g_talk, g_SItem* / g_TItem*) and often changes
  values of the whole group (FLAGFOLDER, quests, story flags). The original
  never runs two at once. So a talk's hit script sees DMgetCount 1 while
  another member's talk runs, which is its busy path: the NPC only takes the
  hit (`Engine::run_own_talk`), and the member talks once the other talk
  ended. Status windows neither wait nor make a talk wait. Each scope also
  keeps its own copy of the talk globals (`Engine::talk_globals_`), so a
  script of the whole group (a game over, a quest message) leaves a running
  talk alone.
- *Exchanges.* The field NPCs' exchanges (`n_*.lua`, `itemchange*.lua`) name
  player 0's folders whoever talks; inside a scope player 0 is the talking
  member, so it trades with its own folders.
- *Narrowed commands.* Inside a scope the messenger rewrites or drops what
  would reach the others. PLAYER -1 and MODELCTRL -1 OFCTRL / ONCTRL become
  the member's input hold (a scene that ends without its ONCTRL releases it; a
  member frozen in its exit prompt stays frozen); any other PLAYER -1 command
  reaches the member's own player. ENEMY -1 OFCTRL / ONCTRL, every category
  freeze, GENERATER, SOUND BGMSTOP / ENVSTOP / SESTOP, a BGM or ambience start
  and the quest timer's SQ_STOP / SQ_RESTART (`i_timenm*`) stay out. STAGECTL
  PADINPUT switches the member's own pad (`Engine::pads`), LAYERCTL SWITCH the
  layers of its own picture. There is no messenger pause.
- *Own copies.* The window models, cursors and NPC portraits a scope addresses
  (`i_*`, `j_*`, `n_*ic`) are the member's own copies, `name@slot` with the
  original's RAM index: the model's subtree cloned under the same switch,
  hidden until its action shows it, with fresh MODELCTRL, ACTION and
  SELECTCTRL RAMs (`add_copy` of the three managers); text lines are copied
  the same way (`TextCtlManager::make_copies`). Not copied: the HUD and the
  shared overlays (status panels and icons, damage and item numbers, get-item
  panels, boss HP, quest timer and name, exit prompts, evolution overlays).
  Copies are made on first use, at the same step on every machine (they are
  simulation state), and go with the stage. So four members can have windows
  open at once while a shared scene keeps the originals.
- *Picture and sound.* Every machine's picture leaves out the other members'
  copies and applies only its own member's layer filter
  (`Engine::picture_hidden_roots`). The five world-layer switches count
  together only while the window covers the world, so the stage shows through
  a death animation (a defeat can close START without the window's normal
  DISPON). The sound effects of a scope and of a member's copies play only on
  its machine (`SoundManager::set_listener_slot`, `SoundManager::OwnSounds`;
  the simulation state is the same everywhere). A member's own sound has a 50
  ms repeat lock of its own ("name@slot"): it never swallows the group's or
  another member's sound of the same name. The audio output decides per voice
  by the sound the voice started for (`sndf::Mirror::Tag`), so a ringing tail
  keeps its member.
- *Membership and exits.* An own window or scene holds up neither LEAVE nor
  JOIN (`membership_safe` counts only unscoped demo works and the original
  program); a joiner's catch-up replays the open window. A member who leaves
  or forks to the other side loses its window and scenes at once
  (`Engine::end_own_scenes`). DMgetCount counts the unscoped works and the
  asking member's own, so another member's talk blocks no exit. The exit port
  neither makes a member in its own window or scene the prompt's owner nor
  asks it. The quick panel and START refuse only for the member's own panel
  and window.
- *Status window actions.* The pages are Equipment (the Weapon Slot with the
  Digi-Lab's loadout: a Device Folder weapon into a socket, two sockets
  swapped, sockets 2 and 3 emptied, socket 1's chip pockets; the armor and sub
  slots with their chips), Folder (devices: break, sort, give, and Y's quick
  equip; key items to look at; disks: break with a count, sort, give; bits:
  send) and Techniques (to look at). A weapon that reaches a socket loads its
  package at once if the stage has not (`Engine::load_common_now`, journaled
  as a topology entry, so joiners load it too), and a new weapon in hand gets
  a port-only PLAYERARMS GENERATE, on every machine at the same tick.
  Digivolution and the lab's HP / MP refill stay in the Digi-Lab (9.1.6). An
  action touches the member's own slot only, a gift also the partner's.
  Equipment changes recalculate the member's own player; the preview's HP / MP
  restore keeps what the running world did meanwhile, and the window's HP / MP
  lines follow the world. A member defeated in its window leaves it.
- *Gifts.* Devices, disks and bits go to a partner who is still in the group,
  and the partner's room is looked at again when they are given, not only when
  the partner list opened: another window or a pickup may have filled it
  meanwhile. A device for a full folder stays ("Receiver's device folder is
  full.", text 149), disks give what still fits below 9 (none: text 143), bits
  what fits below 9,999,999. A pickup that the member's full folder refuses
  (the drop stays, as in the original) is an observe-only port event
  (`pickup_refused`), and only the member's own machine shows its notice
  (`src/game/folder_notice.hpp`).
- *Presentation.* The others see "\<name> is in the menu" or "\<name> is
  talking" over the member's tag; its own screen hides the tags as the
  original's window does. A map recorder's floor map (`j_map*`) is the
  reader's own and stays on its screen for the floor. Its cursors (`j_mapcur`,
  one per member) blink at their members' places; a member who joins mid-floor
  gets its cursor on every map that is up, a member who leaves takes its map
  and its cursors along. With per-slot cameras each machine's picture centres
  the map on its own member; the simulation keeps the original's centre of all
  members. (Protocol 54 / LAN 46.)

Not own yet: camera tours, demos on mats, tutorials and the shaking mats. They
still pause the group, as in the original; the per-slot demo viewer they need
does not exist.

**Far sounds.** The original keeps the players on one screen and plays every
sound at full volume. Without the leash that would carry every member's
strikes, switches and talks across the whole stage. So a machine plays a sound
effect with a source in the stage only while one of these holds:

- the source is in its own picture (the member's camera of the same step,
  widescreen included; `SoundManager::in_picture`: the source's sphere, 5 % of
  half a picture past the edge to come in, 15 % to go out);
- its member causes the sound, or it happens to that member;
- the source is within 100 units of the Digimon its picture shows (behind the
  camera, past an edge);
- nobody caused it (an enemy's own sequence, a torch, a lift's loop) and it is
  not nearer to another member's Digimon than to that one.

A sound that plays already gets 15 % more of both distances. It follows its
source in and out with a fade (60 ms in, 150 ms out) and runs on silently
outside, so it comes back where it is by then. A member alone in its group
therefore hears what the original plays.

*Whose and where* comes with every start: `Engine::OriginScope` carries a
`SoundOrigin` (the model or member it comes from, the members that cause it)
through script runs, strikes, demo works, posts and model updates;
`ModelRam::sound_members` keeps who started a model's sequence (a door keeps
the member that pulled its lever). Another member's quick panel and exit
prompt are not heard at all. Always heard: sounds that name no source (shared
windows and scenes, the HUD), shared countdowns and earthquakes, music and
ambience, and everything while a scene all members watch holds the camera
(`CameraManager::demo_picture`). Two members' sounds of one name within the 50
ms repeat lock are one sound with two sources.

All of it is presentation (`src/engine/sound_origins.cpp`, a level per play id
in the mixer): the tick state, the fingerprints and the wire never see it.
Offline, LAN sessions and the hub stages keep every sound.

**Tests.** ctest `online`: "dng101b1 own menus" (two members' windows at once,
a third joins while both are open, a second engine and a joiner stay
net-fingerprint-equal), "stag0101 two recorders", "dngq5b1v slot 1 trades
alone", "dngq5b1v Agumon and Guilmon at once", "stag0101 two gifts", and the
unit check of the narrowed commands; "dng101b1 solo status and weapon cycle"
(the lone player's START and the JOIN that waits for it).

## 6. Transport and lockstep groups

### 6.1 Topology

Every client keeps one TCP connection to the server's relay, across all its
stage groups. The server orders the inputs, seals the ticks on its clock and
passes data on; all members simulate as equals. The server never runs the
game. There is no connection between players: no player learns another
player's address.

How the server is built and run is kept with the server project; the client
needs only the messages of 6.3 and the rules of 6.5-6.13.

### 6.2 Connection

- The client asks the server's HTTPS API for a one-time ticket
  (`POST /world/enter`, 19.17.3) and connects to the relay port that
  `GET /status` names, at the server address built into the client. It never
  takes a host name from the server.
- First line `DW4R2 <ticket> <protocol> <dataHash> <settingsHash>\n` (protocol
  and data hash in decimal, the settings hash as 16 hex digits; since protocol
  49 it is sent as 0 and ignored, because every stage group has its own in
  BARRIER_OK). Answer `OK <member> <serverTimeMs>\n` or `ERR <code>\n` with
  one of the codes *protocol*, *ticket*, *data*, *full*, *busy*, *banned*.
- Then frames follow in both directions: type u8, length u32 little endian,
  payload. A frame is at most 1 MiB; states travel in chunks of at most 60
  KiB. The server's first frame is WELCOME.
- One world session per account: a newer connection of the same account closes
  the older one (CLOSE *replaced*).
- `POST /world/ticket` gives a new ticket for a reconnect, `POST /world/leave`
  ends the session (`src/game/online/api.cpp`).

How tickets are made and checked, and every limit of the server, are kept with
the server project.

### 6.3 Messages

The layouts live in `src/game/online/wire.hpp` (with `prompt_wire.hpp`); the
byte layout of every field is in the appendix "DW4R2 wire layout". Golden byte
vectors in `tests/online_wire_tests.cpp` pin them; the server project has the
same vectors, so a change on one side fails until the other follows. All
integers are little endian; a pad is 6 bytes (6.4); `inst` is the stage
group's id, `visit` its stage load count, both u32.

Client to server (0x01-0x3F):

| Type | Message | Content | When |
| --- | --- | --- | --- |
| 0x01 | INPUT | inst, visit, first tick, 1-32 pads | sealed: every step, `d` ticks ahead (6.4); the first `d` together with SNAPHASH |
| 0x02 | LOG | inst, visit, first tick, 1-1200 pads | solo-led: the pads the client applied, every 100 ms, contiguous from tick 0 (hub stages send none) |
| 0x03 | HEADING | inst, stage, point, context hash, asked mask (protocol 50) | an exit or the gate disc this copy takes, one to two seconds before its barrier (5.2) |
| 0x04 | BARRIER | inst, visit, barrier tick, stage, point, alive and present masks, context hash, own carry, travel token, plan id, own settings | after the barrier tick |
| 0x05 | BARRIER_CHOICE | inst, wait or alone | the player's answer to a BARRIER_WAIT with flag 1 |
| 0x06 | SPLIT | inst, visit, fork tick, mask of the side that moves to the child, kind | after the step of a fork |
| 0x07 | SNAPSHOT | inst, visit, total, offset, chunk | the load snapshot, after the load step of a NEW, by the member in the lowest slot; again on SNAPSHOT_ASK |
| 0x08 | SNAPHASH | inst, visit, canonical hash | after the load step (NEW) or the restore (co-arrival): every member |
| 0x09 | READY | inst, visit, tick, net fingerprint, replay rate, carry, flags (1 from a checkpoint) | a joiner within ten ticks of the newest tick (6.6, 6.13.5) |
| 0x0A | JOIN_AT | inst, visit, tick J | the solo leader's answer to JOIN_REQ |
| 0x0B | NETFP | inst, visit, tick, net fingerprint after that tick | every 60 ticks in a field, and at a checkpoint's check tick (6.9, 6.13.5) |
| 0x0C | STATE | inst, visit, tick, flags (1 joinable, 2 membership-safe, 4 boss lock, 8 load ended, 16 nobody alive), context hash, reason | on change (boss lock and context at once, the rest at most once a second) |
| 0x0D | INTENT | inst, visit, kind (1 go without, 2 give up, 3 leave, 4 go along), argument | the player's choice; it comes back as a tick event |
| 0x0E | STORY | inst, visit, revision, the pending set (8.3), story owner | before every BARRIER; once a second when the set changed, else every ten seconds while it is not empty; never from a stagIS* stage |
| 0x0F | PRESENCE | stage, inst, position, yaw, species, level, HP, max HP, MP, max MP | five times per second in a stage (an empty stage hides, HP 0 is defeated) |
| 0x10 | RESUME | inst, visit, slot, last executed tick, stage | after a WELCOME that says *resumable* (6.10) |
| 0x11 | RATE | replay steps per second | after WELCOME (the calibration) and after every replay (6.6) |
| 0x12, 0x13 | PONG, BYE | nonce and client time; reason | |
| 0x14 | PRESENCE2 | version, the PRESENCE fields, motion clip, flags (1 loops, 2 busy, 4 away), warp counter, sender clock, weapon | instead of PRESENCE when WELCOME announced it: ten times per second while the figure moves, five while it stands (12.1) |
| 0x15 | STATEHASH | inst, visit, checkpoint tick, tick state hash, load end, flags | 6.13.4, 6.13.7 |
| 0x16 | CHECKPOINT | the same header, total, offset, chunk | a tick state the server asked for |
| 0x17 | CHECKPOINT_BAD | inst, visit, tick, reason, section | a checkpoint this client could not rebuild from |
| 0x18, 0x19 | PLAN, CHOICE | the gate form's plan; the prompt's answer | 19.7, 19.18 |
| 0x1B | INSTANCE_OP | op (1 visibility, 2 remove, 3 end), argument | the host's changes from the *Instance* page (19.6) |
| 0x1D | PARTY_OP | below | party |
| 0x1E | REPORT | member, reason (1 griefing, 2 cheating, 3 name, 4 other, 5 chat), wid | *Report* on the player card (19.16) |
| 0x1F | CHAT_SEND | below | chat |
| 0x20 | STAFF_DONE | below | a staff operation ended here |
| 0x21 | GESTURE | "Round 040" | the own Digimon starts or stops a gesture (protocol 63) |
| 0x22 | RUN_TOTALS | "Round 040" | the own row of a finished dungeon (protocol 63) |
| 0x25 | STAFF_LOADED | 19.14.1 | reply to a guest monster read request |

Server to client (0x80-0xBF):

| Type | Message | Content | When |
| --- | --- | --- | --- |
| 0x80 | WELCOME | member, inst, visit, slot, mode (0 hub, 1 solo-led, 2 sealed), stage, last tick, delay, longest catch-up, flags (1 resumable, 2 PRESENCE2, 4 checkpoints, 8 world, 16 seat held, 32 staff, 64 any equipment), wid, box | the first frame: the title's hub group, or the group the member still holds |
| 0x81, 0x82 | SEALED, LIVE | inst, visit, first tick, tick records | SEALED to the members at each tick's due time, LIVE to observers |
| 0x83 | JOIN_REQ | inst, visit, slot or mask, delay, kind (1 join, 2 home, 3 go, 4 staff), for *go* the stage and point | to a solo leader: choose tick J |
| 0x84 | BARRIER_OK | old inst and visit, decision (1 NEW, 2 JOIN, 3 DISSOLVE, 4 CO_ARRIVE), new inst and visit, stage, point, own slot, slot map, mode, delay, co-arrivals (slot, member, carry), story revision and story, notice, names, wid, host, visibility, arrival, settings and their hash, story owner, story mode (0 merge, 1 replace), redirect, the level sync's order and the event rates (both protocol 59) | the answer to BARRIER |
| 0x85 | BARRIER_WAIT | inst, reason (1 co-arrival, 2 not joinable, 3 boss lock, 4 snapshot, 5 choice), seconds left, names, flags (1 choice needed, 2 target in a menu) | while a barrier is held: the loading screen's line |
| 0x86 | STATE_DATA | inst, visit, total, offset, chunk of the state (purpose, slot, snapshot, forks, ticks, 6.13.7) | join, co-arrival, resync, resume |
| 0x87, 0x90 | PRESENCE, PRESENCE2 | member, relation flags, the fields above | members in the same stage |
| 0x88 | RESYNC | inst, visit | rebuild from the state that follows (6.9) |
| 0x89 | STORY_ACK | revision, the story (1,100 bytes), flags (1 answer), refused keys with reasons, story owner | after WELCOME, on each new revision, as the answer to a STORY (8.3) |
| 0x8B | PING | nonce, server time, arrival margin, suggested delay | once a second; answer PONG |
| 0x8C | CLOSE | reason (1 left, 4 replaced, 5 protocol, 6 abuse, 7 timeout, 8 stopping, 9 account; 2 and 3 retired), text | before the server closes |
| 0x8E | REASSIGN | old inst, visit, new inst, from tick, mode, flags (departing) | after a fork: this copy is the child |
| 0x8F | NETSTAT | round trip median and spread, delay, margin, sealed / filled / late pads, flags | once a second: the network indicator and online.log |
| 0x91, 0x9B | OPTIONS, OFFER | the arrival prompt's rows; a go-along offer | 19.7, 19.30 |
| 0x92 | CHECKPOINT_ASK | inst, visit, tick, flags | upload the tick state (6.13.4) |
| 0x95-0x97 | INSTANCE_INFO, WORLD_NOTICE, MEMBER_INFO | the own instance and its players; notices; a member's name and account | 19.18 |
| 0x9A | PARTY_STATE | below | party |
| 0x9C | SNAPSHOT_ASK | inst, visit | upload the visit's load snapshot now: its uploader left before it was complete |
| 0x9D, 0x9E | CHAT, CHAT_RESULT | below | chat |
| 0x9F | STAFF_OP | below | a staff operation outside a sealed group |
| 0xA0 | FOLLOW | below | party follow (protocol 58) |
| 0xA1 | GESTURE_OF | "Round 040" | a member's gesture (protocol 63) |
| 0xA5 | RUN_TOTALS_OF | "Round 040" | a member's row of a dungeon's result (protocol 63) |
| 0xA7 | STAFF_LOAD | 19.14.1 | read a monster family before its STAFF event |

**Tick records and events.** A tick record is a mask, an event count, the pads
of the mask's slots and the events. The events:

| No. | Event | Content |
| --- | --- | --- |
| 1 | JOIN | slot, entrance point, spawn (0xFF the entrance point, 0-3 next to that slot's player, 0x80-0x83 the same for a staff travel), carry |
| 2 | LEAVE | slot |
| 3 | INTENT | slot, kind, argument |
| 4 | LEAD_FROM | tick: the remaining member leads alone from it (stamped on the tick before) |
| 5 | DELAY | slot, delay |
| 6 | HOME | mask, reason (1 leave, 2 ended, 3 removed, 4 staff): these slots take the home departure (19.6.5) |
| 7 | GO | slot, point, stage: a go along (19.30.7); it expires 300 ticks after its tick |
| 8 | STAFF | 22 bytes: op id u32, slot u8, op u8, four arguments i32 |
| 9 | BONUS | 24 bytes: the event rates (protocol 59) |
| 10 | LEVEL_CAP | 6 bytes: the level sync's order for the whole stage group (protocol 59) |
| 0xF0 | TEST | scenario hooks; only development builds apply it |

An unknown event type is skipped. A client takes LEAD_FROM and DELAY only live
and for itself (never from a replayed history or while it observes before its
own JOIN) and ignores events for slots that are not on its side of a fork. The
wire's numbers of decisions (1-4) and intents (1-4) map onto the engine's own
enums in `src/game/online/engine_adapter.cpp`.

**Message types (the registry).** A number belongs to one message on both
sides and is never given twice: a client that cannot decode a frame of a type
it knows drops the connection, so two builds that give one number to two
messages at the same protocol would reconnect each other for ever. A new
message takes the next free number of its direction (client to server from
0x25, server to client from 0xA7) and is entered in the registry check of
`tests/online_wire_tests.cpp` ("type registry"), which fails until it is.
Retired and never used again: 0x8A ROOM and 0x8D ROSTER (the rooms, until
protocol 48). Reserved: 0x1A, 0x1C, 0x93, 0x94, 0x98, 0x99. The client skips
(and logs once) an informational frame that does not decode
(`Session::informational`: NETSTAT, PRESENCE, PRESENCE2, INSTANCE_INFO,
WORLD_NOTICE, MEMBER_INFO, OFFER, CHAT, CHAT_RESULT, PARTY_STATE, FOLLOW and
the retired ROOM), because those only feed the display.

**Round 026 (protocol 55 and later): staff operations, chat, party, follow.**
None of the chat, party and follow messages ever enters the sealed record
(SEALED, LIVE, LOG, snapshots, the tick state, NETFP); a STAFF event does. A
text is u16 length + UTF-8 (strict, at most 800 bytes), a name is u8 length +
ASCII.

*Staff operations.* A staff member can change a player's character for support
(`engine::StaffOpKind`).

- In a sealed group it is the STAFF event: every engine applies it at the same
  step (`Engine::online_staff`), waiting for a membership-safe step if the
  operation needs one. A solo leader gets JOIN_REQ kind 4 (`slot` is the
  leader's mask), answers JOIN_AT(J), and SEALED(J) brings the events and
  LEAD_FROM J + 1. In a hub stage it is STAFF_OP: inst, visit, then the
  event's 22 bytes, applied at the next step. A client no longer in that group
  and visit applies nothing and answers *moved*; in a stagIS* stage it holds
  the operation until its stage group changes and answers *moved*, because no
  character is in play there.
- STAFF_DONE: op id u32, result u8 (applied, full, invalid, expired, moved, no
  space, not alone, gone), where u8, value i32.
- *A replaced engine.* When a JOIN or a co-arrival replaces the member's
  engine, the client first hands its waiting operations back as *moved*
  (`Engine::staff_hand_back`), before its solo fallback load and before READY.
  A carry (BARRIER, READY, JOIN, BARRIER_OK) holds player bytes only; bytes
  after the record make `decode_carry` fail, and every engine drops that JOIN
  or co-arrival alike. A JOIN clears whatever staff state its slot still had.

*Chat.*

- CHAT_SEND: request id u32 (random per line, kept on a resend after a
  reconnect), channel u8 (0 say, 1 instance, 2 party, 3 whisper, 4 notice, 5
  command: a raw `/...` line, 6 global), target name (a whisper's), text. A
  line has at most 120 characters after trimming, a command 200, a notice 100,
  and only the characters of `data/online/chat_charset.txt` (what the game's
  NORMAL font draws; made by `tools/online/make_chat_charset.py`; never
  `{ } [ ]`).
- CHAT: channel u8 (0 lobby, 1 room = the members on the same stage, 2
  instance, 3 party, 4 whisper from, 5 whisper to = the own echo, 6 system, 7
  notice, 8 warning, 9 global), flags u8 (1 staff, 2 friend, 4 party, 8 own
  line, 16 masked), sender member u32 (0 for system lines), sender name, other
  name, text. A sender's MEMBER_INFO comes before its first line.
- CHAT_RESULT: request id, result u8 (0 done, 1 muted, 2 too fast, 3 repeated,
  4 length, 5 not available, 6 not here, 7 not allowed, 8 refused word, 9
  busy, 10 characters), seconds u32, name. Every CHAT_SEND gets exactly one,
  after the own line's echo or the command's answer lines.

*Party.*

- PARTY_OP: op u8 (1 invite, 2 accept, 3 decline, 4 leave, 5 promote, 6
  remove; since protocol 58: 7 follow yes, 9 follow no, 10 join, 11 cancel, 12
  moved; 8 is reserved), argument u32 (a member id, an invite id or 0), name
  (an invite by name only).
- PARTY_STATE: party id u32 (0 none), up to four rows in the order they joined
  (member, name, stage, wid, level, HP, max HP, flags 1 leader, 2 connected, 4
  you), then the oldest open invite (id, from member, from name, size of the
  party, seconds left). The client replaces its whole party state with every
  PARTY_STATE; one comes at every connect. `/p <text>` is CHAT_SEND channel 2;
  party members get the green name tag from MEMBER_INFO's relation.

*Party follow (protocol 58, 19.36).* FOLLOW: op u8 (1 offer, 2 offer closed, 3
status, 4 end, 5 depart, 6 knock), id, member, inst, visit, state u8, reason
u8, seconds u16, name, stage. An unknown op, state or reason is no wire error.

**The level sync (protocol 59, release 0.3.0).** A guest above the host's level
plays at about the host's level. The server works out one *order* per stage
group and sends it; no engine derives it from a player's level
(`engine::GuestLevel`, `include/dw4/engine/online.hpp`).

- The order is 6 bytes: cap u16 (0 none, else 1-999: level, skills, weapon,
  +values and X-Data boosts), grade u16 (1 to cap: the grades of Core, Board
  and Mods), exempt slot u8 (0-3 the host's; 0xFF: the host is not in this
  stage group), flags u8 (1: the item limits count for every guest, not only
  for one above the cap). "None" is `0000 0000 ff 00` and has no second form;
  anything else out of range is refused.
- BARRIER_OK always has it behind the redirect. NEW and CO_ARRIVE bring the
  order of the visit that starts. JOIN and DISSOLVE bring none, and another one
  is refused: a joiner has it from the group's state and log. A change during a
  visit is the tick event LEVEL_CAP; it waits for a shared scene, an own window
  or a defeat to end.
- The order and what each slot plays with (`Stats::level_cap`) are simulation
  state: part of the snapshot, the tick state and the net fingerprint. A save
  and an upload always hold the own values. PRESENCE carries the own level.
- `GameSystem::recalc_player` computes a capped slot's values twice, with the
  own numbers and with the capped ones, and is the only place that lowers them.
  HP and MP keep their share. A lowered guest's Power Down takes at most
  40 percent of a value. The hit ceiling starts at 60 percent of maximum HP.
  For an ordinary enemy, an exempt host present in this stage can raise that
  ceiling to their base weapon damage against its current defence, up to full
  HP. No second random draw, element, critical hit or charge enters the ceiling.
  The guest's own damage still determines the hit. Bosses and groups without
  the host keep the original limit.
- A Resist spell's values end with the stage, with a cap and without one, as in
  the original (`status.cpp`, 803B02F4).
- What the player sees hangs on `Stats::lowered()` (a level above the cap),
  never on the cap alone. The HUD shows the level played at, with "Own LV: 300"
  under it. Name tags and the second screen say "Lv 33 (300)". A line under the
  status window says "You play at level 33 here (own level 300)", or, for a
  guest who is not lowered while something of theirs counts less, "Strong items
  and X-Data boosts count only up to about level 30 here." The toasts (19.5.6)
  come when the player has control and stand in the chat log too.
- Whoever plays on alone keeps the last order. There the host's own slot is the
  exempt one; a guest's never is.

LAN and local co-op have no level sync.

Who may write where, all limits, the filter, blocks, staff commands and what
is kept of a chat are decided by the server; the client shows the answers.

**Round 040 (release 0.4.0, protocol 63): gestures and result rows.** Both
are drawing only: never sealed, in no snapshot, tick state or hash. Both ends require protocol 63. The bytes are in `data/online/wire.json`, the types in
`wire.hpp`.

- GESTURE (client 0x21, 14 bytes): op u8 (0 stop, 1 ends by itself, 2 stays)
  | gesture u8 (0 with stop) | inst u32 | visit u32 | tick u32 (the step it
  starts or stops at).
- GESTURE_OF (server 0xA1, 20 bytes): member u32 | slot u8 | op u8 (as
  GESTURE; 3 refused, to the sender alone) | gesture u8 | inst u32 | visit
  u32 | tick u32 | reason u8 (0; with op 3: 1 too fast, 2 not available).
- Numbers 1 to 127 are everybody's (0: none, with a stop), 128 and above are a
  player's own extras, which no other member hears of. Which of them only a
  lobby has (9 to 12 so far) is the game's table to say
  (`GestureRow::lobby`): a member shows no such one in a field. A tick lies at
  most 120 steps after the newest sealed one (`gestureMaxAhead`). Four starts
  or stops may come at once (`gestureBurst`); the game's own limit is lower.
  What the game does with them: 12.2.
- A gesture is no chat: a muted player may use them.
- A member who joins a stage group later is told of the gestures that stay.
  The simulation ends a gesture; a message is only needed for a stop the
  simulation does not see.
- RUN_TOTALS (client 0x22): inst u32 | visit u32 | dungeon str (1 to 16) |
  ticks u32 | flags u8 (1: counted from the start of the run) | players u8 (1
  to 4) | damage u32 | defeated u32 | best hit u32: the sender's own row of a
  finished dungeon, at most one in 10 s. RUN_TOTALS_OF (server 0xA5): member
  u32 | slot u8 | the same row, to the others of the stage group. The game
  (`run_totals_link.hpp`) sends its row in the step the run ends in and lets
  each row that comes take the place of what it counted for that member itself
  (`take_totals`): every table of the group is the same then, with the longest
  clock and *joined later* behind who came later. A row waits up to 30 s for
  the own result. A member whose game tells none keeps what this
  machine saw of the whole run, or a dash. Shown only: nothing of it reaches the
  simulation, the server's counters or another member's best times.
- Free after this: client 0x25-0x3F, server 0xA2 and 0xA7-0xBF. Kept for
  release 0.5.0: client 0x23 and 0x24 and server 0xA6 (timed runs), server
  0xA3 and 0xA4 (looks).

**Up to four online characters** come with protocol 63, too, and change
nothing in the messages: which one a login plays is fixed at `POST
/world/enter` (`box`, `character`), and only a client from protocol 63 on may
play a box above 1. The addresses are in `characters_api.hpp`, every body in
`data/online/characters.json` (9.3).

### 6.4 Ticks, sealing, delay

**Alone** (*solo-led*). The member's engine runs on its own 59.94 Hz clock
(one step per NTSC field, `kFieldSeconds` = 1001/60000 s) with an input delay
of 0. The client streams the pads it applied to the relay (LOG), so that
somebody can join. The hub stages are not logged.

**Two members and more** (*sealed*). The relay fixes every tick, its pads and
its events, at a steady 59.94 Hz: tick t is due at S(t) = S0 + t x
`kFieldSeconds`. A machine executes sealed ticks only, also for its own
player: the own pad counts as it came back in the tick. A pad that is not
there in time is filled in at once and nobody waits; the client must expect
that its buttons act a few ticks later than pressed, and a press is not lost
with a late pad.

**Input delay.** Each member has their own delay d in ticks: the pad a machine
reads now belongs to the tick d later. It covers that member's own round trip
and leaves room for the playout buffer and the pass of the game; another
member's connection does not change it. Typical values, as the player sees
them:

| Round trip | Delay |
| --- | --- |
| 20 ms | 3 ticks (50 ms) |
| 25-30 ms, 60 Hz display | 4 ticks (67 ms) |
| 40 ms | 5 ticks (83 ms) |
| 80 ms | 7 ticks (117 ms) |
| 150 ms | 11 to 12 ticks |

The relay names the value before a sealed start (in PING, then NEW or
JOIN_AT). Later it changes only by the tick event DELAY, at the same tick on
every machine: when the delay grows, the member's machine sends one sample for
several ticks; when it shrinks, samples find their tick taken. `PadStream`
(`pad_stream.hpp`) decides what each tick gets, so that every press counts
exactly once: a button that went down and up in samples without a tick goes
through its changes one a tick from the next free tick on, and a push of the
stick made there goes with that tick. A held button or direction has no gap.
After a stall of the game, the run through the backlog leaves out of its late
pads what is left of a press the group has seen already: a button in a late pad
counts as a new press. (A button still down when the game goes on is pressed
again if the relay had let go of it meanwhile.) Test: `online_input`.
`dw4_online_session_tests --delay-table` prints how the client behaves over a
row of round trips.

**Pacing** (`pacing.hpp`). A client keeps a playout buffer of one tick and
follows the relay's pace by at most 0.1 % either way; the same factor goes to
the audio device (`SDL_SetAudioStreamFrequencyRatio`), so the sound stays with
the picture. A backlog of more than three ticks (a stall of the own downlink)
runs at once, without pictures. A smaller excess that lasts (0.75 ticks over
the target for half a second) runs one extra step, because at 0.1 % it would
take many seconds to drain and every tick of it delays the member's own pads.
Smooth motion draws the picture between two steps
(`PaceController::phase`); that is presentation only.

**The first guest and the last one.** When a second member joins a solo-led
stage, its member gets JOIN_REQ with the input delay d to use, and answers
JOIN_AT with the join tick J, the current tick plus d. From then on a pad
belongs to the tick d later; the ticks before J that no longer get a sample of
their own play the first one taken after the request. When the last other
member leaves, LEAD_FROM names the tick from which the remaining member leads
again, with delay 0; presses in its pads for that tick and later, which nobody
seals any more, are played from there on.

**Pads on the wire** (`pad_wire.hpp`), 6 bytes, little endian:

| Field | Meaning |
| --- | --- |
| u16 buttons | the mask of `dw4::pad_button` |
| i8 left.x, left.y, right.x, right.y | round(v x 74), clamped to -74..74 |

Every machine executes k / 74.0f, the sending one included, so a stick value
is the same number everywhere. These are the steps a GameCube stick gives.
`connected` is not sent: it comes from the mask of present slots in the tick.

**What the player sees and what is logged.** `net_stats.hpp` measures the time
from reading a pad to its tick, pad by pad. The small box in the corner shows
the ping and the input delay, F1 > Online the details. `saves/online.log`
(`net_log.hpp`) holds the versions, the connection, mode changes, the delay
and why it changed, the link every ten seconds, losses and resyncs; never a
password, ticket or token. It is rotated at about 1 MB, with three older
files kept.

**Keeping the game running in the background** (`host_priority.hpp`). A game
whose window is behind another one, or minimized, still has to send a pad per
tick: the process opts out of the system's background throttling while it
plays online, and a minimized window's loop sleeps between passes instead of
spinning.

**For development builds.** `DW4_ONLINE_TEST_STALL` stalls the game's passes
now and then, as a busy machine does; `DW4_ONLINE_TEST_PASS_HZ` runs the loop
at a fixed pass rate, as a display of that rate would. Both exist to see the
pacing above at work.

**What it does not hide.** The link is TCP: a lost packet costs the member's
own picture about a round trip plus 50 ms. A display at exactly 60 Hz drifts
against 59.94 Hz, which is why one tick of the buffer cannot be saved. The own
player reacts after the input delay; prediction and rollback are a design
(6.13.6), not built.

### 6.5 Events and when they apply

JOIN, LEAVE, INTENT, HOME and GO are stamped at a tick J. They apply before
the first step at or after J in which the group allows them, a deterministic
test that every machine evaluates the same way:

- **membership-safe**: pad input enabled, no demo record running, no SUBWND,
  not loading, not presenting, no fork pending. LEAVE and INTENT wait for it.
  A member's own window or scene (5.3) counts for none of it; a lone player's
  START window does.
- **joinable**: membership-safe, no hub or UI stage, `boss_lock` clear. JOIN
  waits for it. (`boss_lock` is simulation state in `OnlineRules`; no game
  sets it since bosses are joinable, 19.9.3.)

STATE tells the server whether the group is joinable and why not; a JOIN into
a group that turns unjoinable simply waits ("Waiting for \<name>...").

**Absent and leaving slots.** Inside the engine the input of slot s is the
neutral pad with `connected = false` unless s is present, and the neutral pad
with `connected = true` while s is leaving. It is an engine rule of every step
and every replay, whatever the tick contains (ticks sealed before a fork still
carry the leavers' pads). A slot is *leaving* from the tick of its LEAVE until
the LEAVE applies: when that tick comes in a step that is not membership-safe,
every machine marks the slot first (`Engine::online_mark_leaving`), and its
readers take the leader's pad (`pad_reader_slot`), so no window waits for a
player who is gone and the step the LEAVE waits for comes.

An *exit prompt* of a leaving member does not wait for the leader's pad: it
closes as *No* in the step after the LEAVE's tick, on every machine alike
(`Engine::close_leaving_prompt`). The other members do not see that prompt, so
the leader could only answer it by chance.

**Floor switches that count the players.** In front of five gates (stag0101,
stag0104, stag0202, stag0204, stag0304) the stage's script gives power to as
many of four floor switches as there are players and turns the others on
(`floor_switches.hpp`). It counts once, because the original's players cannot
leave a running stage. When a membership step takes members out (a LEAVE, or
either side of a fork) and more switches wait than members are present,
`detail::release_floor_switches` turns on the highest ones, as the script does
for that smaller number: SQ_ONLOOP and the script's global. If everybody who is
left stands on theirs already, the first one goes off and on again, because the
script looks at the four only at that moment. It keeps no state of its own:
the globals and the models' labels are part of every snapshot and tick state.
A defeated member or a capsule still counts, since they can be raised; giving
up is a leave. A member who joins adds no switch, as before.

Five dungeon floors do the same with `g_dbutton2` at their start: dngq1b1e,
dngq8b1e, dng204b1, dng205b1 and dng205b2 (which switches, and the flag or
global of each: the table in `floor_switches.cpp`). In dng205b2 the last switch
of a single member becomes one to press (`g_dbutton1`), as the floor's start
makes it for one player: `hit_g_dbutton2.lua` keeps the switches on behind the
open door only for two and more, and stepping off would shut it at the next
visit.

A LAN game has no membership step: the slot of a guest who left stays joined,
its Digimon stands there without input, and every later script still counts it.
So from the first step that slot never sent, every machine tells its engine
before each step who still plays (`NetSession::playing_after_leave`,
`Engine::lan_players_left`), and at a membership-safe step the same release
applies. Couch co-op is unchanged: its players cannot leave.

**Record limits.** A tick record holds at most 255 events (u8 count), an event
at most 65,535 bytes (u16 length); a carry is at most 65,532 bytes, because it
becomes a JOIN event (slot, point, spawn, carry).

### 6.6 Mid-stage join

Two ways lead into a running group. The normal one rebuilds the engine from a
*checkpoint* and replays only the last ticks (6.13.5). The steps below are the
classic one, which replays the visit from its load; it stays as the fallback,
and its steps 4-6 are common to both.

1. BARRIER_OK answers JOIN with a slot, and STATE_DATA brings the load
   snapshot of the visit, every tick since, the events, and the forks in its
   history with the side that leads to this group.
2. Before the client drops its engine, it runs its own transition steps (6.7)
   and keeps its own load snapshot's bytes as the *fallback*. It keeps its
   player data aside (player slot, bit capsule, record, personal session
   values), restores the snapshot into a fresh engine and replays as an
   observer (`Engine::set_replay(true)`: no pictures, no port events), taking
   the listed side at every fork. LIVE keeps the newest ticks coming; a
   loading line shows the expected duration ("Joining... (catching up, about 6
   s)").
3. Within ten ticks of the newest tick it sends READY: its net fingerprint at
   the last tick that is a multiple of 60, its carry and its replay rate.
4. The server stamps JOIN(J). Every machine, the joiner included, applies
   `online_join_player(slot, carry, point, spawn)` at the first joinable step
   at or after J: species and weapon packages loaded as for a direct start,
   PLAYER GENERATE + PLAYER2 GENESTAGE at the slot's point of the entrance
   group (`point_matrix(point, slot)`), SQ_ENTR, the HUD panels, the camera
   mask and the leash rule. `first.lua` does not run again.
5. From J the joiner sends pads; the server fills them until they arrive.
6. The joiner's music runs at the right place, because the replay renders each
   step's sound and drops it.

**When the target moves on.** If the group forks meanwhile, the joiner stays
with the side that keeps the id (6.7). If it passes a barrier into the same
stage, the joiner becomes a co-arrival of that visit. If it leaves for another
stage, dissolves or ends, the joiner restores its fallback and enters as NEW. So
does a joiner whose JOIN the members still hold back at the barrier, because it
came while they walked through an exit (0.3.0): no engine has its player, and
its own BARRIER's present mask lacks its slot. The BARRIER_OK of such a NEW
names the rules of the new stage group: the event rates, the level sync's order,
the equipment grant (a JOIN names neither rates nor an order). They go into the
fallback's bytes before the restore (`VisitRules`, `EngineLink::restore`),
because the restored load is uploaded as the group's snapshot and the next
joiner has no other source for them. Either answer can come while the joiner's
engine still runs its own load. The client then takes a co-arrival at once and
keeps a NEW until the load step has made the fallback. A READY that does not
match restarts the catch-up once; a second one falls back the same way.

**One engine at a time.** A client never constructs a second engine while one
runs: `Engine::Engine` reseeds the process-wide system RNG
(`fight::generator().seed(kBootSeed)`), which would change the running
engine's stream. A debug assertion guards it. That is why the fallback is
bytes, never a parked engine.

**Catch-up time.** A replay runs the whole simulation step without pictures.
Steps per second, four players (`DW4_PLAYERS=4 DW4_LEVEL=200`), Ryzen 7
7800X3D, headless (`DW4_STATE_TEST=5400`):

| Stage | shared camera | 4 cameras | 4 cameras, sound rendered and dropped (a real catch-up) |
| --- | --- | --- | --- |
| stag0102 (field) | 5,710-5,760 | 2,370-2,390 | 1,790-1,810 |
| dng101b1 (dungeon) | 7,320-7,480 | 2,870-3,330 | 1,980-2,320 |
| stagBS02 (boss) | 10,230-10,650 | 6,640-8,290 | 3,280-4,040 |

**The replay rate (RATE).** Every client reports the steps per second it
reaches, and the server uses it to plan a join.

- *Calibration.* Before the online engine starts, the client direct-starts a
  field with four joined players, lets every pad walk a slow circle and attack
  now and then, and times the steps for 0.5 s, each as a catch-up step runs
  it. `dw4_game --online-calibrate STEPS` prints the rate;
  `DW4_ONLINE_CALIBRATION=nomusic` leaves the sound out. There is no bundled
  input log, because that would be game data.
- *The wall clock.* A catch-up runs in the host loop: each pass replays for
  `SessionConfig::replay_budget` and then draws the loading screen. With 12 ms
  a pass a 60 Hz window reached only about 70 % of the reported rate. Now a
  pass replays for 50 ms (about 15 pictures a second remain), and the client
  reports steps per second of the wall clock since the catch-up began, the
  host's passes included and only the waits for ticks left out. Before the
  first catch-up the calibration's rate is multiplied by the share of a pass,
  `budget / (budget + 1/59.94 s)`.

**Before J.** From JOIN_AT on, a solo-led group is sealed from J, while the
ticks before J still come from the leader's LOG. A client therefore keeps the
LOG pads a broken connection did not send and sends them again after its
RESUME. A JOIN_AT whose joiner is gone is answered all the same: J is sealed
with the leader alone and LEAD_FROM J + 1 follows, so the leader leads alone
again.

**State size.** The tick records of a visit compress to about 10 KB per member
and minute; a join state of the longest visits stays below 3 MB raw.

### 6.7 Barrier and fork

**Barrier tick.** The tick B whose step executed NEXTSTAGE (`pending_stage()`
not empty afterwards) is the last tick of the visit. Every member parks after
B and sends BARRIER. NEXTSTAGE is simulation, so all members of a sealed group
park at the same B; ticks sealed after B are discarded by every member. A save
at a stage change is taken from the state at this tick (9). An answer names
the group and visit its BARRIER named, and the parked client matches them.

**Transition steps.** The steps from B to the load step (the module reload,
its held fields, the load step) take for every present slot the pad that slot
had at B, and the neutral pad for absent slots. They consume no ticks and are
the same on every machine without any message, in solo groups too. The load
step's pads go into the snapshot, so the rule makes all members' snapshots
equal.

**Application point.** BARRIER_OK's contents are handed to the parked engine
(`Engine::set_barrier`), which applies them in the load step right before
`begin_stage_load`, after the module reload and the held fields, in this
order:

1. the story: merged into the engine's, or put in its place (8.5);
2. the membership: DISSOLVE despawns the others, moves the own player to slot
   0 and writes back its personal session values; NEW applies the slot map and
   adds the co-arrivals' carries as joined players;
3. the online rules of the new stage.

Since 0.3.0 every engine loads fast online, so no held fields lie between B
and the load: the step after B *is* the load step, with a decision or without
one. No step runs over a stage change that the server has not decided
(`Session::stage_undecided`), in any mode: `poll` parks such a member (again),
and only `set_barrier` lets the engine go on. The fade before NEXTSTAGE has
already darkened the screen, so the park shows as the loading screen.

**Tick 0.** The new visit's snapshot is the one `begin_stage_load` takes in
the load step; tick 0 drives the first step after it. For NEW the member in
the lowest slot uploads the snapshot, and every member sends its canonical
hash (6.8). A co-arrival restores the uploaded snapshot and sends the hash of
what it restored. A sealed group's members submit their pads for ticks 0 to
`d - 1` together with the hash; the server starts once every hash is in, so a
slow load on one machine does not cost the others their first inputs.

**Fork.** Decided inside the simulation (an exit, the gate disc, give up,
HOME, GO; `ForkKind`) at step F, so every machine knows the two sides without
a message. Each copy despawns the other side's players at the end of step F
and from F + 1 needs only its own side's pads. Every member sends SPLIT(F,
mask). Until REASSIGN tells the child its own id, both sides still execute the
old group's sealed ticks, and the fingerprints from F on are not compared.

- **Side rule.** A side without a living member does not stand alone: the dead
  travel with the living, as `funcStageChange` and the gate disc take defeated
  players along. When both sides have living members, the dead stay with the
  stayers. Only *give up* makes a side of defeated members on purpose. Without
  the rule a defeated member left alone would get the game over at once
  (`end_g_000bcaps.lua` runs while no player is generated). HOME is the
  exception: exactly the named slots leave, defeated or not (19.6.5).
  `exit_leavers` and `Engine::online_split` hold the rule.
- **Which side keeps the id.** The stayers keep it; the leavers become a
  *departing* child (same stage and visit) until their barrier. For an
  in-stage fork the participants would keep it; no game makes one today (5.1).
  `SplitResult::child` names the side that leaves the id.
- **Replays.** STATE_DATA lists the forks in the history since the snapshot
  (F, leaver mask, the side that leads to this group), and the engine takes
  that side at each F (`Engine::set_fork_sides`), for joiners, resyncs and
  resumes alike.
- **Pending events.** A JOIN goes with the side that keeps the id, a LEAVE and
  an INTENT with the side of their slot; every copy ignores events for slots
  that are not on its side.

How the server confirms a fork, answers a barrier that some members do not
reach, and orders its limits is kept with the server project.

### 6.8 Snapshot and log on the server

The server keeps what a newcomer needs: the stage's start snapshot and the
ticks since. The client's part:

- After the load step the leader of a stage group (6.11) uploads the stage
  snapshot; every other member sends its hash (SNAPHASH) of the same step.
- The hash is taken over the *canonical* form,
  `Engine::snapshot_bytes(SnapshotForm::canonical)`: the few fields that only
  matter for presentation are zero there. Today that is the streams'
  `frames_read`, the position the audio thread has reached, which differs
  between machines that simulate the same. The raw form keeps the real value,
  so a restored stage goes on with its music in the right place.
- The hash is `online_hash`, FNV-1a over 64 bit.
- A hash that differs means that the machines loaded different stages: it is
  handled as a desync (6.9).
- A solo group that played on while it had no connection uploads its snapshot
  and its log after the reconnect.

`tools/online/canonical_check.py` compares the snapshots of the same session
run in different ways, for example headless, with the sound mixed and in a
hidden window. `DW4_SNAPSHOT_DUMP` writes both forms at every stage load,
`DW4_AUDIO_MIX=1` mixes the sound in a hidden run (without it the streams
would not move), and `DW4_PAD_LOG` and `DW4_PAD_REPLAY` write and replay the
pads of a run. Over 193 stage loads the canonical forms were equal; 158 of the
raw ones differed by two to four bytes, all of them in `frames_read`.

How long the server keeps a stage and its limits are kept with the server
project.

### 6.9 Fingerprints and desync

Every member sends a *net fingerprint* every 60 ticks
(`Engine::net_fingerprint`): `Engine::fingerprint` plus the RNG state,
rotations, the sound manager's random value, `OnlineRules` (present, leaving,
camera mask, boss lock, the staff state, the event rates, the level sync's
order), every slot's `PlayerBox` state and the session context hash. It is a
function of its own, so `Engine::fingerprint`, and with it the offline
reference, stays unchanged. Equal coarse fingerprints prove little on their own;
the tick state's hash (6.13.4) sees much more.

The server compares the members' values. What a client does with the result:

- **RESYNC**: the notice "Lost sync with the group - catching up again...",
  then the engine is rebuilt from the state that follows (a checkpoint,
  6.13.5, or the load snapshot and the log, 6.6, with the fork sides). The
  member keeps its slot, its pads are filled meanwhile. READY ends the resync;
  no JOIN follows, because the member never left the group. The client sends
  pads again from the tick it reached (`Session::finish_resync`). A replay
  that reaches the group's stage change parks with the group; a LEAD_FROM on
  the way makes the member lead alone; its own DELAY events of the replay
  count.
- **Its own LEAVE, live**: when a resync would take too long or did not help,
  the server takes the member out. The client that sees its own LEAVE plays on
  alone from its own state: the others' players are marked leaving and removed
  at the first membership-safe step, nothing is logged or compared any more,
  and its next barrier arrives alone. The player reads that the group is met
  again at the next stage.
- A client takes RESYNC only while it plays the group's sealed ticks, and
  drops a state that reaches it while it is parked at a barrier.
- A READY that does not match restarts the catch-up once, then the fallback of
  6.6 follows.
- A resync whose state the client cannot read makes it play on alone from its
  own engine, which still runs. The fallback of 6.6 is not used here: it is the
  shared visit's load, not the member's own.

How the server decides which member is off is kept with the server project.

### 6.10 Lag, disconnects, reconnect

- A lagging member gets a connection icon on its name tag on the other
  machines. The server fills its pads (6.4) and takes a member out that lags
  for long; the client then continues alone as in 6.9.
- **A lost connection.** The slot is filled for a few seconds. The
  disconnected client shows "Connection lost, reconnecting...". A sealed
  member's picture freezes, because it cannot run unsealed ticks; a solo-led
  member plays on until its next barrier. The client fetches a new ticket,
  connects and, after a *resumable* WELCOME, sends RESUME once with its last
  executed tick. Its engine is still the one it had, so it gets only the
  missing ticks. A leader sends the LOG pads again that the broken connection
  did not deliver.
- If the member was removed meanwhile, it continues alone from its engine as a
  new solo group. Its progress after the disconnect is its own: it never
  reached the shared engine.
- A client that lost its engine (a crash) enters the stage again through the
  title. The online character keeps its last upload; a save that had not gone
  up is in the crash-recovery copy (9.2).
- A solo leader answers a JOIN_REQ with JOIN_AT; it is asked again when it
  does not.
- *Giving up* counts the local START held for two seconds, not the sealed
  ticks: under lag a filled tick would reset the count.
- Inside a players' instance these rules hold for its stage groups; the host's
  grace, held seats and the rejoin after a crash are 19.6.7 and 19.15.

### 6.11 Instance host and room owner

There is no lockstep host: no member's machine is ahead of the others or
decides for them.

- The **leader** of a stage group is its lowest present slot. It is a
  technical role: it uploads the snapshot (6.8), and the engine's few places
  that ask for *the* pad of a group fall back to it. When the leader leaves,
  the next slot takes over without anything to see.
- The **host** of an instance (section 19) is a role of the game: the member
  whose story and settings the instance plays with, and who may change its
  visibility or remove a guest. The instance ends when the host goes home
  (19.6.5).

### 6.12 Versions and determinism across machines

**Development build 0.8.0** uses online protocol 68 and LAN 58. Chaos and
custom runs can change enemies and transitions. Weekly modifiers change
simulation rules for a whole team. The weekly start message carries a public
pace target for the selected category. This time is display-only.
For a stream of single input ticks the optional direct link repeats the
previous two contiguous pads. Endpoint and visit changes clear the history.
The relay remains authoritative even if every direct packet is lost.

Dread Bridge shares only the 27 monotonic switch and encounter flags in
`engine/bridge_flags.hpp`. A BARRIER can append a little-endian u32 with
tag `0xb8000000` and a nonzero 27-bit mask. The relay intersects reports
for the departing floor and accumulates the result in that world and quest
context. A NEW for this dungeon receives the union after any bonus rates.
For JOIN, event 11 carries the same word immediately after the player joins.
Replay applies it at the same tick. Only newly opened paths on the loaded
floor need model updates. Starting again from outside an empty bridge clears
the relay copy. No inventory, chest, platform or other dungeon state travels
in this message.

**Release 0.7.1** uses online protocol 67 and LAN 57 for ride shortcuts.
After the same input an older game could load the ride while the rest of the
group loads the destination. The relay therefore requires 67 for entry and
reconnect. Experimental direct input adds DIRECT_OPT, DIRECT_COOKIE and
DIRECT_PEERS. Both players opt in. Their UDP inputs can inform prediction
only. TCP still carries every input and the relay still confirms the ticks.
See [Direct connection tests](DIRECT_CHECK.md).

**Signed release 0.7.0**

Protocol 66, LAN 56 and snapshot 52 agree on the score for an Undead Yard
wave with replacement enemies. An enemy from a different stage uses its
own hit script. When that script omits the quest score, the game credits
the killer once on death and updates the party total. Protocol 65 (0.6.0)
leaves this score unchanged, so the two builds cannot share a session.
Use the matching relay with minimum protocol 66. The reward and quest
acceptance rules are unchanged.

**Versions.** The online protocol (`kOnlineProtocol`,
`src/game/online_run.hpp`), the LAN protocol (`netplay.cpp`) and the snapshot
version change with every simulation change. The server names the newest and
the oldest protocol it takes in `GET /status`; an older client shows "Update
required" before it enters. Protocol 63 requires release 0.4.0 on every machine.
Releases 0.3.2 and 0.3.3 speak 61. Release 0.3.1 speaks 60, whose engine computes a few things otherwise
(below); release 0.3.0 speaks 59, without the extra form; release 0.2.10
speaks 58, with event rates of 8 bytes (EXP, bits, drops,
blue) in BARRIER_OK and BONUS, snapshot 47, and the randomizer's item drops
online too. What each number brought:

| Protocol | Change |
| --- | --- |
| 44 | the first DW4R2 release |
| 45 | the shared story: BARRIER_OK's story, STORY, STORY_ACK (8); PRESENCE2, behind WELCOME's flag 2 (12.1) |
| 46 | own windows and scenes (5.3) |
| 47 | story flag 503 and the reason *queued* (8), checkpoints (6.13), STATE's load ended |
| 48 | the READY check at a checkpoint's check tick (6.13.5) |
| 49 | one world instead of rooms (19) |
| 50 | the arrival prompt, *Go along*, REPORT; snapshot 44 |
| 51 | the original's math routines on every platform |
| 52 | the Digi-Lab's loadout in the status window; tick state layout 3 |
| 53 | the sounds of own windows |
| 54 | floor maps and their cursors; which devices may leave the Device Folder, start weapons included |
| 55 | chat, party, staff operations, the join's spawn, weapon fusion and loot boxes; snapshot 45 |
| 56 | START pauses for a lone player, Power Socket cycling, the equipment grant; snapshot 46 |
| 57 | event bonuses (BONUS), staff travel to a player; snapshot 47 |
| 58 | party follow and BARRIER_WAIT's flag 2; nothing in the ticks changed, so 57 and 58 play together |
| 59 | event rates of 24 bytes that belong to the stage group's difficulty and area, a boss's extra weapon, no shuffled item drops online, always fast loading, spawned monsters (19.14.1), the AFK mark (12), the level sync (6.3); snapshot 48, tick state layout 4 |
| 60 | the extra form beside the original sixteen: the right to it for each slot in WELCOME, BARRIER_OK, JOIN and STATE_DATA, and its row in the character's record; snapshot 48 and layout 4 as before |
| 61 | no message changed its layout; the session context is the quest and its step alone, and a dungeon stays with its world (3.7); the simulation's repairs (`Engine::repairs`): a model's status effects end with it, the last boss's mechas walk to where they merge, a drop lies in front of a barrier that only stops players; the floor switch of a player who left turns on; snapshot 48 and layout 4 as before |
| 63 | Four online characters, gestures and dungeon result rows. Online play fixes the new fight rules, fast menus, Security Hole services, bank overflow and lobby digivolution (`Cheats::play_rules` in `dw4/engine/play_rule.hpp`). Only offline and LAN characters can use equipment sets. Each player chooses aim help through `pad_button::aim` (0x0100), which `Engine::step` removes before game code reads the buttons. The film setting stays local to the private lobby. Snapshot 49, tick state 49004 |

Every change of what the simulation does with the same ticks raises the
number, also when no message changed: machines that would compute differently
must never meet. A repair that has to go out sooner stays out of every step
another machine computes (`Engine::steps_shared`, 0.3.3).

The LAN version is a number of its own (`netplay.cpp`). Version 53 adds
gestures, result rows and the host's play rules to the session. Version 51
brought the repairs of protocol 61 in 0.3.2. 50 came with 0.3.0: the X-Data shop asks other
prices there (`include/dw4/engine/boost_price.hpp`), and the LAN's desync check
sees neither X-Data nor boosts. The hello refuses an older game.

**Data hash.** It covers the archives' counts, logical paths and mod file
names and sizes, not the contents of mods. Members with different data do not
meet.

**One math for all.** The simulation computes every transcendental function
with the original's MSL routines (`dw4::sim`, `include/dw4/msl_math.hpp`) and
the Gekko arithmetic, offline and online, on every platform (since protocol
51). `std::fma` is correctly rounded everywhere and stays. So a PC and an
Android device play the same game bit for bit (`docs/ANDROID.md`, "Determinism
across platforms"). NaN is hashed canonically, out-of-range conversions follow
`fctiwz`.

- *The gate.* A start-up self-test (`dw4::engine::sim_self_test_failure`:
  golden vectors of the routines, the arithmetic, no contraction) decides
  whether a machine may play online or LAN; a machine that fails is refused
  with the name of the failed check. Its CPU does not matter otherwise. Online
  play also needs an HTTPS transport in the build.
- *The FMA3 condition.* Before protocol 51 the host's math library had to take
  the same path everywhere. The static CRT stores 0 unless CPUID.1:ECX has FMA
  (bit 12), OSXSAVE (27) and AVX (28) and XGETBV(0) has the XMM and YMM bits;
  then 1; and 3 with AVX2 (CPUID.(7,0):EBX bit 5). Its assembler routines take
  their FMA3 path for any value but 0, its C routines only for 3, so a CPU
  with FMA3 but without AVX2 matched neither path.
  `src/game/online/cpu_gate.cpp` keeps the replication for the diagnostics and
  their tests; it refuses nobody any more.

**Floating point environment.** The simulation runs on the main thread between
GL calls and the hooks of overlays, which may change MXCSR. Every simulation
entry (`Engine::step`, the simulation traversal, the replay loop, the
membership calls) saves MXCSR, sets 0x1F80 (round to nearest, no FTZ / DAZ,
exceptions masked) and restores it afterwards (`detail::MxcsrGuard`), offline
too. A counter of entries that found another value goes into the diagnostics.

**Environment variables.** Every `DW4_*` variable the program reads is
classified (`src/game/online/env_check.hpp`). A simulation variable
(`online_forbidden_env`: cheats, test starts, clocks, injected records, the
randomizer, mods) would desync silently or ride along in a snapshot, so the
session start refuses and names it. A presentation variable
(`online_allowed_env`: traces, dumps, windows, pictures, languages, the test
bots, which only make pads) is allowed. The ctest `online_env` greps every
literal in `src` and `include` and fails for a name on neither list. After
every online engine construction and restore the cheats are set from the
instance's settings.

**Presentation per machine.** The display language ([L10N.md](L10N.md): the
English text stays in the tick state, the snapshot and on the wire), texture
packs, their streaming thread and the Graphics options
([TEXTURES.md](TEXTURES.md)) are no part of the simulation, the snapshot or
the data hash. The members of one group may differ in all of them. The online
UI stays English whatever the game text shows.

**One deterministic engine per process.** The system RNG is a static, reseeded
by every engine construction (6.6).

### 6.13 Instant joins and rollback (round 65 design)

Two goals: a member who joins mid-stage plays within a second at any visit
length, and the own character reacts in the frame of the input, while every
engine stays bit-identical. The first is **built** (round J: the *tick state*,
checkpoints, the join from one; 6.13.2-6.13.5). The second, prediction with
rollback, is **not built**; 6.13.6 keeps the design in short.

#### 6.13.1 Measured for this design

Two members, stag0101, one plays alone for a while, then the other joins;
reference machine (Ryzen 7 7800X3D), loopback:

| | after 1 minute | 5 | 15 | 30 |
| --- | --- | --- | --- | --- |
| ticks to replay from the load | 3,576 | 17,834 | 53,800 | 107,779 |
| barrier to member, classic path (6.6) | 1.31 s | 6.34 s | 15.68 s | 31.04 s |
| barrier to member, from a checkpoint (design value) | about 0.3-0.45 s at any length | | | |

*What a running stage holds* (stag0102, four players): 4,912 scene graph
nodes, 1,079 MODELCTRL and 1,079 ACTION2 RAMs, 72 generators, 3,775 messenger
rows, 10 files with 51,564 IGB objects. The documents are immutable after the
load; RAM pools, messenger rows, info tables, the update order and the
collision world are fixed by the load and change mid-stage only through six
kinds of topology operations (6.13.2). Per tick 22-40 nodes change.

*Sizes.* The full tick state of the measured blocks is 1.1-1.35 MB raw and
37-61 KB with zlib 6; encoding takes 1.2-1.5 ms.

*The JOIN step.* `online_join_player` for a species the stage has not loaded
costs 2.6-4.5 ms (one package load 1.0-1.25 ms: read, parse, register); the
steps after it cost what steps cost before.

*Rollback in memory* (a probe, headless): saving the pages a tick wrote
0.07-0.18 ms; a rollback of three ticks 1.7-1.9 ms in a four-player field,
about 0.8-1.3 ms elsewhere.

#### 6.13.2 The tick state

**Definition.** The tick state of tick T is the engine's whole simulation
state when T is the next tick to run, taken only at a *state-safe* tick. It is
taken right after the step before T (`Session::after_step`), before that step's
simulation traversal (4.2), which every host makes later, in its picture or
before the next step of the same pass; the STATEHASH is of the same moment on
every member. Restored on any machine with the same build and data, and with
that traversal made up (step 6), the engine continues bit-identically. It never
contains read-only resources or the load topology; the joiner rebuilds those by
loading the stage. Code:
`include/dw4/engine/tick_state.hpp`, `src/engine/tick_state.cpp`.

**How a joiner rebuilds the engine at T.**

1. A fresh engine restores the visit's load snapshot.
2. It replays the visit's ticks `[0, K)`; K is the visit's *load end*, the
   first tick with the stage active and the loader idle (16-17 steps with fast
   loading). That makes the topology the members built: the same files in the
   same order, `start.lua` and `first.lua`, the entry's LAYER ORDER, the
   randomizer's donor loads. Its own engine must reach its load end exactly at
   K, else CHECKPOINT_BAD (topology).
3. It re-runs the *topology journal* in its order. The engine appends one
   entry, with its tick, for each operation that changes the topology
   mid-stage: a package load (`load_common_now` and those of
   `online_join_player`), a weapon attached or detached, LAYER ORDER and
   REMOVE, `Engine::attach_scene_root`, and the own copies of 5.3 (`add_copy`,
   `make_copies`). A *topology hash* in the header (files in order, RAM
   counts, messenger rows, `schedule_` order, journal-made nodes) is checked
   afterwards.
4. It applies the values: every section overwrites the mutable fields of the
   objects it names; nodes the giver created lazily are created by id; every
   cache is emptied.
5. It hashes its own canonical tick state. Equal to the giver's hash, the
   engine is at T; otherwise the join falls back (6.13.5).
6. It makes up the traversal of the step before T, once, after the hash and
   before the first tick it replays. Up to release 0.2.10 that was left to the
   next picture. When the state and the ticks from T came in one pass, the
   catch-up ran before any picture and the traversal was lost: a motion that
   began in that step was still marked as not evaluated, began one step late,
   and the engines parted when it ended, long after READY's check. A second
   traversal of the same moment changes nothing.

Membership events that wait for a step that allows them (6.5) are the
session's, not the engine's: a scene can hold a JOIN back at a state-safe tick.
A rebuild gets only the events from T on, so the giver uploads no state while an
event of an earlier tick still waits (`Session::checkpoint_tick`).

**State-safe** (`Engine::state_safe()`): the stage is active and loaded; no
pending stage, teardown, reboot, held field or parked barrier; no fork
pending; no SUBWND program of the original's; the transient fields are empty
between steps (script depth 0, no trigger slot, no demo under construction).
Hub and UI stages are never state-safe.

**Contents.**

| Section | What it holds | Ids |
| --- | --- | --- |
| header | magic `DW4T`, version, form, stage, frame, load end K, topology hash, section table | |
| engine | world clock and frames, held flags, pads and console reset, flags and counters, the loader's timing fields, the online fields (`OnlineRules`, personal values, barrier pads, fork sides, split identity, heading, exit port) | |
| generator | `fight::generator` (MT19937) | |
| game system | as in the snapshot | |
| journal | the topology operations with their ticks and arguments | file paths, RAM and node ids |
| scene graph | per node: matrix, mask, clocks, colour, blend, texture and lighting overrides, hidden, runtime matrix, LOD cache, particle timer, recorder, animation | (file, object ref); journal-made nodes (entry, ordinal) |
| attributes, animation databases | edited colours; `AnimationDatabase::looping_` | object ref; info id |
| MODELCTRL, ACTION2 | every RAM's mutable fields, item labels; motions, combiner cache, bone matrices, `random_wait_min_` | (manager, RAM index) |
| GENERATER, CAMERA, HitLand and collision | RAMs and shuffle pools (the randomizer's lists of own and fixed families and generators follow from the stage's data: a rebuilt engine makes them at its next wave); viewer, centre, boxes, per-slot boxes; deliveries, hit groups, rings | RAM index |
| messenger and demo | the deferred queue, the pause, demo works with their records and the exit port | |
| Lua | globals, table and closure arenas with slot layout and free lists, collector counters | (program, prototype path); host objects by name |
| sound simulation | `sfp_`, the SNDF driver, the streams' game parts, repeat locks, the random value, BGM, volumes | bank, sequence |
| small managers, SUBWND | MATCTRL, PARTICLE, SELECTCTRL, panels, numbers, meters, texts (raw form only); every window program as a tree | RAM index; class tag |

*Left out, with the reason:* caches (emptied or rebuilt on apply);
presentation (peek poses, glyph and particle geometry, view slot, picture
fields, port events); the audio side of the sound manager (a joiner's music is
seeked to the position its counters imply); the load topology; the managers of
hub and UI stages; the loader.

**Encoding.** The `StateArchive` style: one `io()` per struct for both
directions, little endian, never in pointer order (maps sorted by id, floats
as their bits). Sections are (tag u32, length u32, bytes) in a fixed order, so
a mismatch can be located. The *raw* form carries the presentation fields a
joiner needs for an identical picture; the *canonical* form zeroes them and is
only hashed (XXH64, seed 0) and compared. On the wire the raw form is
compressed with zstd. The program list names every chunk the visit compiled
with its label: two script names may share one chunk, and the name that ran it
first labels it.

**Versioning.** `tick_state_version()` is the snapshot version times 1000 plus
the tick layout's own number (`kTickLayout`, `tick_state.cpp`), so it follows
every simulation change (6.12), and a decoder refuses another version. Layout
2 labels every compiled chunk; layout 3 (protocol 52) dropped 26 constant
bytes per MODELCTRL hitbox and an empty second box list per model RAM; layout 4
(protocol 59) adds the mark of a spawned monster (19.14.1), two bytes per model
RAM, and the level sync's order with the slots' caps (6.3). So 0.3.0 writes
48004; only its development builds wrote 48003. 0.4.0 writes 49004: the play
rules, latched and wished for (`Cheats::play_rules`). Every serialized struct has a
size guard next to its `io()` (`static_assert(sizeof(ModelRam) == ...)`), so a
new field fails the build until the serializer and the version follow.

#### 6.13.3 Completeness proof

A tick state is complete when an engine rebuilt from it continues exactly as
the engine it was taken from. The ctest `tick_state` proves it over a set of
scenarios (fields, a dungeon, a boss, windows and talks open, an exit prompt,
members who joined and left): each rebuild runs its first 20 steps in replay
mode, as a joiner's catch-up does, and its canonical hash is compared with the
straight run's every 20 frames for 1,200 steps, besides the fingerprints.
`DW4_TICKSTATE_REBUILDS=all` rebuilds from every state. `DW4_TICKSTATE_DUMP`
writes states, and `tools/online/tickstate_diff.py` names the first differing
section and object of two of them.

The states for the rebuilds are taken where the session takes them, between a
step and its traversal, two per scenario in a step that started a motion; a
counter-proof leaves the traversal of 6.13.2, step 6 out and must differ. Up to
0.2.10 the test traversed the scene first, so every rebuild was equal while a
joiner's was not always.

**What a hash cannot see.** The hash covers exactly what the serializer
writes. A field it misses is in no member's hash, the members agree, and a
joiner rebuilt from their state carries a wrong value while every comparison
of tick states passes. Such a field shows only in what the engine does
afterwards, in this test or in the net fingerprint.

*Divergence trials* narrow that gap: save the tick state at T, execute some
ticks with random wrong pads, apply the saved state in place, execute the same
ticks with the true pads. A missed field keeps the wrong pads' value and
shows.

The places where a field is easily missed have cases of their own: the Lua
slot layout and collector counters, `AnimationDatabase::looping_`, edited
attributes, `MotionChannels` sharing, lazily created nodes, the `schedule_`
order after package loads. Size guards catch a field added to a serialized
struct later; they do not catch a struct or a manager the serializer never
covered.

#### 6.13.4 Checkpoints on the relay

A *checkpoint* is a tick state that the server keeps for joins and resyncs.
The client's part (`src/game/online/session.cpp`):

- **Checkpoint ticks.** `C_k` is the first state-safe tick at or after 600 k
  of the visit (`SessionConfig::checkpoint_period`), a rule every engine
  evaluates alike. Every member of a field group sends STATEHASH(C_k): the
  hash of its canonical tick state and the visit's load end K. A solo leader
  has nobody to compare with; it computes nothing and tells only K (flag 2,
  *load end only*). The cost is about 2-3 ms every ten seconds.
- **CHECKPOINT_ASK** asks a member for its state: *periodic* (upload with the
  next STATEHASH), or now (tick 0: its next state-safe tick), or for
  diagnosis. The client encodes, hashes, compresses and uploads CHECKPOINT in
  chunks of at most 60 KiB.
- **After an upload of T** it also sends its NETFP of the check tick T + 14
  when it executes that tick (6.13.5).
- **A rebuild that fails** is answered with CHECKPOINT_BAD (1 version, 2
  decode, 3 load end, 4 topology, 5 hash) and the section it happened in.
- **A resync** (6.9) normally brings a checkpoint too, so it takes under half
  a second at any visit length. The classic state stays the fallback for both.
- WELCOME's flag 4 says that the server takes these messages; without it the
  client sends none.

Which state is trusted, for how long it is kept and when the classic path is
taken instead is kept with the server project.

#### 6.13.5 The instant join

1. **Barrier.** BARRIER_OK(JOIN) brings the slot. The joiner runs its own
   transition and load step and keeps its load snapshot as the fallback (0.16
   s). Meanwhile a member of the target group uploads its state, unless a
   fresh one is there.
2. **STATE_DATA, codec 2** (6.13.7): the visit's snapshot, its ticks `[0, K)`,
   the checkpoint (T, hash, bytes), the forks after T, the tick records after
   T; about 70-110 KB.
3. **Rebuild** (6.13.2, steps 1-6), then the replay of the ticks after T, tens
   of ticks, at least to the *check tick*. The loading screen shows
   "Joining..." without a countdown.
4. **READY** names the check tick, or a later multiple of 60 the replay
   reached, with the net fingerprint at it and the flag *from checkpoint*.
5. **JOIN** as in 6.6, step 4.

**The READY check (protocol 48).** A rebuild that missed a field must show
before the member joins. The giver of a checkpoint of tick T sends its NETFP
of the check tick T + 14 (`wire::kReadyCheckTicks` = 15, `wire::check_tick`) a
quarter second after the upload; the joiner replays 15 steps from the rebuilt
state and names that tick. So the comparison covers at least 15 replayed
steps, and nobody waits for the next multiple of 60 (up to a second before
protocol 48). A member keeps the check tick of every upload until it has
executed it. A READY with any other tick is not taken.

Not taken: checkpoints on the 60-tick raster (a wait of up to 59 ticks before
the upload, and a check that replays nothing); READY at once and a check after
the join (the player would see the resync).

**Fallbacks.**

- No checkpoint in time, or a second failed rebuild: the classic path (6.6),
  and if that would take too long, NEW with a notice (3.4).
- CHECKPOINT_BAD: one retry with another checkpoint, then the classic path.
- A READY that does not match, a target that moves on, a leader that goes
  before J: as in 6.6.

#### 6.13.6 Rollback for the own player

**Not built.** No code of this section exists: online, the own input takes the
delay of 6.4. The design in short:

- A member would execute its tick at once with its own pad and the others'
  last known pads, and put the engine back when the sealed tick differs. The
  *frontier* would run on the member's own clock (the estimated server tick
  plus the delay) and stop at a cap of 15 ticks. Relay, INPUT, sealing and the
  delay rule would stay.
- Saves per tick would come from a write-watched memory region that holds the
  online engine's heap (dirty pages), not from the serializer of 6.13.2, which
  is too slow for every tick. No memory of the host may lie in it, and no
  `shared_ptr` or growing static may cross its border.
- Whatever leaves the simulation (port events, NETFP, STATEHASH, STATE, forks,
  barriers, story, notices, music) would come from confirmed ticks only; sound
  effects would play from predicted ticks and be reconciled.
- The proof would be a torture test: random wrong pads, rollback, the true
  pads, and every fingerprint, tick state hash and port event equal to a run
  without rollbacks.

#### 6.13.7 Protocol changes

| Direction | Type | Message | Fields |
| --- | --- | --- | --- |
| client to server | 0x15 | STATEHASH | inst, visit, tick, hash u64 (XXH64 of the canonical tick state), load end K u32, flags (1 bytes kept, 2 load end only) |
| client to server | 0x16 | CHECKPOINT | inst, visit, tick, hash, load end, total, offset, chunk (at most 60 KiB of zstd) |
| client to server | 0x17 | CHECKPOINT_BAD | inst, visit, tick, reason, section |
| client to server | 0x09 | READY | flags byte, written only when nonzero: 1 *from checkpoint*; its tick the check tick or a later multiple of 60 |
| client to server | 0x0B | NETFP | also for the check tick of the sender's own upload |
| server to client | 0x92 | CHECKPOINT_ASK | inst, visit, tick (0: the next state-safe tick), flags (1 periodic, 2 diagnosis) |
| server to client | 0x93 | (reserved) | EVENT_AHEAD of 6.13.6: never sent |

**The state of STATE_DATA.** Purpose u8, slot u8, codec u8, then:

- codec 0: the snapshot blob, the forks, the first tick, the raw tick records
  (the classic path);
- codec 2: the snapshot blob; the load tick count u32 and the records
  `[0, K)`; the checkpoint tick u32, hash u64, flags u8 (1 agreed), length u32
  and the zstd bytes; the fork count u8 and the forks after the checkpoint;
  the first tick u32 and the tick records after it.

The 600-tick period is a constant of the protocol.
`SessionConfig::state_limit` (64 MiB) bounds what a client accepts.

#### 6.13.8 What stays

The sealing, the delay rule (6.4), NETFP every 60 ticks, the barrier and fork
rules, RESUME after a reconnect, the classic catch-up from the load as the
fallback, and the solo-led group with its own clock and delay 0. With online
off, tick states and checkpoints do not exist.

#### 6.13.9 Pad recordings

The prediction repeats each member's last sealed pad (6.13.6). How often that is
wrong decides how often a game has to go back, and the scripted players of the
test runs do not play like people. So a game can record its pads:

- `DW4_PAD_LOG=FILE` works in every run, a normal online game included. It only
  writes the file (a new start with the same name begins it anew); the game's
  log says `pad log: recording the pads of every step to FILE`, or that it
  cannot open it. `DW4_PAD_REPLAY` stays a switch of the test runs and locks the
  online start.
- The format is the test tools' pad log below ("The test tools' pad log"): 88
  bytes a step, about 19 MB an hour. Online it is written after
  `Session::before_step`, so one member's file holds the sealed pads of every
  member of the instance. It holds no chat, account or save data.
- `python tools/pads/analyze_pads.py FILE...` prints for every slot how often
  "the last pad again" is wrong (buttons, each stick, the whole pad), how long
  pads stay the same and how long they keep changing, what a stick that holds
  its value for 1 to 3 of the 74 wire units would save, and how many ticks a
  second would make the game go back (`--own-slot` names the recording
  machine's slot, `--batch K` counts sealed pads that arrive K ticks at a time).
  Its test is `tools/pads/test_analyze_pads.py`.

The recording is always the sealed pads, never a guessed one: with the rollback
it belongs to the confirmed tick.

## 7. Engine interface

Everything below exists only with `Engine::online().enabled` (or a nonzero
camera mask). The headers hold the signatures:
`include/dw4/engine/online.hpp`, `online_membership.hpp`, `online_story.hpp`,
`online_departure.hpp`, `engine.hpp`, `managers.hpp`; the implementation is in
`src/engine/online*.cpp`. The session drives the engine through
`dw4::game::online::EngineLink` (`src/game/online/engine_link.hpp`; the game's
`GameEngineLink` in `engine_adapter.cpp`, the tests' fake engine in
`tests/online_fake_hub.hpp`).

### 7.1 Snapshot completeness (also an offline fix)

A StageSnapshot restored from bytes (a file, the network) must continue
exactly as one restored in the same process. `serialize_system`
(`src/engine/save_state.cpp`) therefore holds every field that survives a
step, `GameSystem::direct_start` and `text_call` included, and
`kSnapshotVersion` rises with every change; fields that came later are read by
version, so older save state files still load. A guest of a direct session
with `--stage` sets `direct_start` like the host.

Proven by the ctest `online` (the bytes) and by a second process that loaded
the state files of a story run after 21 and 22 stage loads and replayed the
recorded pads: equal fingerprints and generator hashes at each of 37,787 and
23,778 frames, equal canonical and raw bytes at all later stage loads
(`DW4_STAGE_STATES`, `DW4_PAD_LOG`, `DW4_PAD_REPLAY`).

The load snapshot is complete for a stage *load*, because the load rebuilds
everything else. A state in the middle of a stage needs every mutable field of
every manager: the tick state (6.13.2, 6.13.3). The process-wide generator is
the only simulation state outside the engine.

### 7.2 Online rules

`OnlineRules` (`include/dw4/engine/online.hpp`) holds the switches; the
defaults are all off.

| Field | Meaning |
| --- | --- |
| `enabled` | overrides, despawns, pad redirect, input masking |
| `player_cameras` | a bit per slot with its own box camera; 0 = the shared camera (4) |
| `leash_off` | `limit_Circle`'s child hit is off (4.6) |
| `present`, `leaving` | the members, and those with a pending LEAVE |
| `boss_lock` | never set in a game (5.1) |
| `staff`, `equip_any`, `bonus` | the staff operations' state, the equipment grant, the event rates |
| `scoped_scenes`, `near_share` | without effect: own windows follow 5.3 without a switch; a nearness rule for EXP was planned and is not built |

`set_online` and every membership step (join, remove, fork, barrier) end in
`online_rules_changed(before)`: `apply_online_cameras` hands the camera mask
over (members that played with the shared camera keep its box state, 4.1),
`apply_leash_rule` switches the ring off (it also runs in every step, for the
ring a stage load brings back), and the online Lua globals are installed again
(the `funcStageChange` port only while `online_shared()`).

The rules and the present slots' `PersonalSession` values are part of the
snapshot and of the net fingerprint, not of `Engine::fingerprint`. The
membership calls keep `present`, `player_cameras` (every present slot from two
members on; back to one keeps `{its slot}` until the next load) and
`leash_off` (from two members on until the next load), so every machine
changes them at the same step. The MXCSR guard compares only the control bits
(6-15); bits 0-5 are sticky exception flags that any arithmetic sets.

### 7.3 Membership, barriers, forks

The calls and how they behave (ctest `online`, `tests/online_tests.cpp`):

- **Queries.** `pending_stage()`, `membership_safe()`, `joinable()`,
  `hub_stage()`, `session_context_hash()` (3.7: 0 without a board quest), `personal_session(slot)`, `leader()` (the lowest present slot
  that is not leaving), `trigger_slot()`, `pad_reader_slot()`,
  `snapshot_bytes(raw or canonical)`, `net_fingerprint()`.
- **Input.** An online step masks the pads (absent slots neutral and
  disconnected, leaving slots neutral and connected) and, from the barrier
  tick to the load step, gives every present slot the pad it had at the
  barrier tick.
- **Join.** `online_join_player(slot, carry, point, spawn)` writes the carry
  into the slot, its capsule and personal values, loads
  `_common/<species>.igb` (the `q_` variant when the stage loaded `q_`
  packages) and the weapon packages unless the stage has them, then PLAYER
  GENERATE, PLAYER2 GENESTAGE, SQ_ENTR and the HUD panels i_stpnl01-05. The
  carry (`PlayerCarry`, `encode_carry` / `decode_carry`) holds the player
  slot, the bit capsule, the personal values and the record, and nothing else.
- **Remove.** `online_remove_player(slot)`: PLAYER REMOVE, PLAYERARMS REMOVE,
  NDMWPANEL REMOVE, the HUD panels' and the capsule's REMOVE, joined off,
  `bit_chips[slot]` cleared, NINZU recounted. Calls for slots that are not
  present are ignored.
- **Fork.** `online_split(mask, kind)` applies the side rule (6.7), returns
  false when nobody goes on and true without a fork when everyone does; else
  it decides this copy's side (the fork side list for that frame, else the
  split identity, else the side that keeps the id), narrows `present` at once
  and despawns the other side at the end of the step. `take_split()` returns
  the result after the step, `take_heading()` an exit this copy takes. Tick t
  of a visit runs in the step of frame `load frame + t + 1`, which is how the
  client converts a fork list (`GameEngineLink::set_fork_sides`).
- **Barrier.** `set_barrier(BarrierResult)` while parked; the load step
  applies it right before `begin_stage_load` (6.7). NEW remaps the slots,
  writes the co-arrivals' carries as joined players (so `boot.lua`,
  `funcPlayerSet` and the entry scene see them), moves the lowest joined slot
  to 0 if 0 is free and sets the split identity. DISSOLVE keeps only the own
  slot, moves it to 0 and writes its personal values back. JOIN and CO_ARRIVE
  leave the load step alone; the client drops that engine afterwards.
- **Personal values.** From two members on every present slot has its own
  `PersonalSession`, so a gate disc return and lobby flags never come from
  another member (3.7).
- **Intent.** `online_intent(slot, kind, argument)`: *give up* forks at once;
  *go without* does nothing today.
- **Lua.** Two host functions exist only online: `NETsplit(mask [, kind])` (0
  exit, 1 in-stage, 2 give up; returns 1 when this copy goes on with the
  script run) and `NETisOnline()`.

An engine constructed while an online one lives throws `std::logic_error`
(6.6).

### 7.4 Pads: redirect, resets

- **Redirect.** SelectCtrl reads the pad of its RAM index. With two or more
  members, a window with index 0 that a script run with a trigger slot opened
  (5.1) reads the trigger's pad; a window whose index is absent or leaving, or
  that has no trigger, reads the leader's; other indexes read their own slot,
  as in the original. The film skip reads the leader's pad.
- **Soft reset.** The STAGECTL soft reset is off online.
- **Console reset.** The original reboots the console when B + X + START are
  held for 180 fields on any connected pad. In a sealed group one member would
  reboot every machine, so every online engine runs with
  `ConsoleReset::set_enabled(false)`, set again after every restore. The
  client watches only its own pad for the combo
  (`src/game/online/leave_combo.hpp`): held for the same 180 fields it asks
  whether to leave. Nothing of that reaches the simulation, and the combo must
  be released before it fires again.

### 7.5 Observe-only additions

- A port event `card_written {slot, card, box}` when WRITE_MEDIA or FILEMAKE
  completes: it starts the upload of the online character (9).
  `pickup_refused` (5.3) is another.
- Port events are collected only on request and are in neither the fingerprint
  nor the snapshot. In replay mode (catch-up, resync) none are collected, so
  achievements and "was there" credits never come twice.
- `picture_hidden_roots`, `set_view_slot`, `picture_slot` and `exit_prompt`
  serve the picture and the client's texts; the simulation never reads them.

## 8. Room story

The *room story* is today the story of an instance's host. Every member's
engine holds its own story at home and the host's while it plays in the host's
instance; the return home puts the own story back (19.8). This section holds
what an engine merges, sends and shows. The server keeps the stories.

### 8.1 What the story is

In local co-op the story is the shared FLAG / FLAGFOLDER / COUNTER of player 1
(`link_common`; `make_record` writes them only into slot 0's record). The room
story is exactly that, without the values that belong to a stage group (3.7).
In the 3,316-byte record it is 1,100 bytes at offset 792
(`save::kStoryOffset`, `save::StoryBytes`):

| Part | Where | Size |
| --- | --- | --- |
| BASE_FLAG | 792 | 1,024 bytes |
| BASE_FLAGFOLDER | 1,816 | 12 bytes |
| BASE_COUNTER | 1,828 | 16 x i32, big endian |

Everything personal (level, EXP, forms, skills, items, bank, bits, disks,
cards, XDATA, equipment) belongs to the character. BARRIER_OK and STORY_ACK
carry the story as the same 1,100 bytes (`story::encode_story`).

### 8.2 Which flags merge, and how

`tools/online/story_census.py` writes the exact sets into
`data/online/story_sets.json` from the 7,168 decompiled scripts; they are
compiled in as `src/engine/online_story_sets.inc`.
`tools/online/story_golden.py` makes the golden vectors
(`data/online/story_golden.json`) that hold every implementation of the merge
to the same results. The rules (`include/dw4/engine/online_story.hpp`):

| Set | Contents | Merge |
| --- | --- | --- |
| phase | flags 1-6 and 86 (game cleared), with their save room copies 700-705 / 713 (Normal), 7-12 / 87 (Hard), 13-18 / 88 (Very Hard) | the furthest phase wins; one-hot, because OR would set several phases |
| persistent (110) | every other flag a script sets for good: bosses 67-70, Numemon 89-99, world events, intros, quest clears, the quest line's rewards, the training 503; and the story working set with its copies | OR |
| key items | flag folder 0-10 (K0-K10) | OR |
| counters | COUNTER 1 (junk shop donations), COUNTER 7 (training attempts) | additive (8.3) |
| never merged | the temporaries `gameStart.lua` clears, 0, 508, 611, 900-937 (derived at each lobby load), folder 11, COUNTER 0 and 2-6 | - |

After every merge the copies of the difficulty in play are set again from the
story working set and the keys, as the save room does
(`stagIS12_m1__start.lua`); otherwise the next `gameStart.lua` would turn the
story back.

### 8.3 Pending sets

Each client keeps the *confirmed story*: the last one the server sent
(BARRIER_OK, STORY_ACK). Its *pending set* (`StoryDelta`) is what its engine
has beyond that: a higher phase, persistent flags and key items the confirmed
story lacks, and the growth of the two counters. It is read without creating
keys.

- STORY goes out with the pending set before every BARRIER, once a second when
  the set changed (`SessionConfig::story_check_interval`), else every ten
  seconds while it is not empty (`story_interval`), and never from a stagIS*
  stage. It names the story's owner and the revision it was computed against.
- Phase, flags and keys are sets: the same value sent twice, or by several
  members, changes nothing. Progress that a member's engine adopted through a
  join is pending until the server confirms or refuses it.
- The counters travel as the *cumulative growth of an engine line*, per (inst,
  visit), counted from the visit's start; a fork's child counts from its fork.
- STORY_ACK answers with the confirmed story and the refused keys, each with a
  reason (`StoryRefusal`): 1 owner away, 2 held, 3 stage, 4 phase jump, 5
  rate, 6 not a member, 7 not story, 8 limit, 9 wait, 10 not started, 11
  queued, 12 owner. What the client does: a value refused with *rate*, *wait*
  or *not a member* is sent again (the last two after three seconds,
  `story_retry_interval`); *held* and *queued* are kept by the server, and the
  confirmed story brings them later; every other refusal ends the claim, and
  the client does not send that value again before its next barrier. A refused
  value stays in the running engine until the story is replaced.
- The flag folder and counters have no port event, so the pending set, not
  `story_flag`, is what reports progress.

What the server checks before it takes a value, and how it orders values, is
kept with the server project.

### 8.4 Ownership on the server

*Kept with the server project; the client needs only:* the server holds the
confirmed story of each account. The client sends the story bytes of its own
character with its uploads (8.8), never the host's, and what the game loads at
*Play* holds the player's own story. Story progress in an instance goes up as
STORY (8.3) and comes back confirmed in BARRIER_OK.

### 8.5 When the story reaches an engine

- **At the online title's start**: at every TITLE2 GAMESTART
  (`Engine::title_game_start`, a host field outside snapshots and the
  fingerprint) the client replaces flags, folder and counters with the
  confirmed story and sets the difficulty, camera mode and light mode.
  `gameStart.lua` then clears the temporaries, as in the original. There is no
  Game Start without a confirmed story (8.8).
- **At every barrier** (6.7): the load step takes the barrier's story before
  the stage's load scripts and the snapshot. *Merge*: only keys whose value
  changes are touched, because the fingerprint hashes every key. *Replace*
  (`StoryMode::replace`): the return home, with the own story, and a guest's
  NEW, with the host's (19.8.3, 19.30.4). Every member of the group applies
  the same bytes in the same step, so a damaged blob fails alike on every
  member (no story this time).
- **Joins and co-arrivals** take the group's engine state, which holds the
  story of its visit start.
- **Never mid-stage**: a stage is built from the flags by its load scripts, so
  a change in the middle would contradict gates and scenes. New progress of
  the host reaches a member's engine at its next stage change; any stage
  change will do.

### 8.6 Owner away

Written for rooms, whose owner could be absent. Since section 19 the host is
always in their instance or in the short grace after a lost connection
(19.6.7, 19.8.5), so what is left in the client is small:

- **`owner_away` (reason 1) and `not_started` (reason 10)** of a STORY_ACK end
  the claim like any other refusal (8.3).
- **The dropped set.** `story::apply` can also take keys back out of the
  running story (`BarrierResult::dropped`): a dropped phase falls back to the
  confirmed one, a dropped flag or key item is cleared, a dropped counter takes
  the confirmed value. Rooms used it for refused progress. No message carries
  such a set since protocol 49, so in a game it is always empty.
- **`story_policy`** (`lobby_api.hpp`) is a field of the old room list with
  the values `drop`, `hold` and `apply`. The parser still reads it; the
  released game asks for no room list any more (19.19).

### 8.7 Built in round S2 (story lane)

What round S2 built is described in 8.1 to 8.5. Where to find it:

- **The rules** are `include/dw4/engine/online_story.hpp` and
  `src/engine/online_story.cpp`: the sets, the pending set, the merge
  (`story::apply`) and the replacement (`story::replace`). The session sends
  and receives (`session.cpp`); `Engine::apply_barrier` applies.
- **After a reconnect** the STORY messages that were on the way are forgotten
  and the pending set is sent again; sending a key twice changes nothing.
- **Tests.** ctest `online_story` compares the compiled sets with
  `data/online/story_sets.json` and checks the engine against the merges of
  `data/online/story_golden.json`; `online_wire` holds the bytes of STORY and
  STORY_ACK.

### 8.8 Guests play on the host's story (round 61 design)

A member in someone else's instance has the host's story while it plays there:
phase, flags, areas, gates, key items. So it gets where the host gets and
skips what the host already did. Its own online character never stores that
story, and at home it is back on its own. Its personal progress is its own.
(19.8.10 lists what the instances of section 19 changed.)

**Which fields are whose.**

| Part | In the host's instance | At home |
| --- | --- | --- |
| phase, the 110 persistent flags, key items K0-K10, COUNTER 1 and 7 | the host's | own |
| the difficulty copies in BASE_FLAG | the host's (derived for the difficulty in play) | own |
| session values (3.7) | the stage group's; personal ones the member's | own |
| UNIQUE, Digimon, name, level, HP, MP, XDATA, bits, devices, disks, cards, bank, equipment, forms with their levels and skills | own | own |
| difficulty, camera mode, light mode, randomizer | the host's settings | own |

The story needs nothing personal: no story, field, dungeon or boss script
tests a level, device, disk, form or card count for progress. Key items are
flags in the shared flag folder, not inventory: the guest holds every key the
host holds while it is there, cannot use one up, and has its own again at
home. Consumables are its own.

**Flag 503, the training.** `stag0001_m1__first.lua` sets it on the first
entry, and the lobby gate reads it. It is persistent story (since protocol
47), so a guest does not have to repeat the host's training.
`stag0001_m1__restart.lua` clears it on purpose right before it loads stag0001
again, so that *Retry* plays the intro; therefore a barrier into stag0001
leaves 503 as the engine has it, both ways (`story::apply` gets the target
stage). A stored story from before that change counts as trained when it shows
progress beyond the training (the rule beside `story::rebase` in
`online_story.hpp`).

**No Game Start without a confirmed story.** When the GAMESTART step finds
none, the client holds before the next live step, as at a barrier, and shows
"Loading your story..." until STORY_ACK brings it; after 15 seconds it goes
offline with "Your own story did not arrive. Press Play again."
(`Session::hold_for_story`). So the engine never starts online on a story the
server did not confirm.

**Another way to the common story.** `reset_common` and `link_common` of slot
0 replace the engine's story at boot, at the title's load and when player 1
makes or calls a character. All of them are followed by a Game Start, except
outside the title. There the engine raises `Engine::common_rebuilt`, and the
client treats it as a Game Start: the confirmed story and the settings again,
in the same step.

**The call shop is closed online.** Calling a character there would load
another story and other modes into a running online engine, and local players
2-4 with it. Under the online rules `callshop.lua` runs only its refusal
branch (the one for NINZU = 4), and the client shows "The call shop is not
available online: everyone plays their own character."

**The card and the uploads keep the own story.** In someone else's instance
the engine's records hold the host's story. So

- the card store has a story override (`save::with_story`): every write puts
  the account's own story bytes into every used box of every valid data copy
  and fixes the checksums. The card, its crash-recovery copy, its backups and
  an import of them never hold the host's story;
- every record that `CharacterSync` caches or uploads gets the own story bytes
  too, which it keeps from the server's record of the entry.

For the host and offline the override is empty.

**Achievements.** A borrowed story gives none: it is written directly into the
maps, without `story_flag` events. Event achievements come from live steps
("was there"); the story's challenges stay the host's. The Numemon achievement
counts only those the account freed in its own live steps (a mask in the
online profile).

**What the guest sees.** Notices when it joins or arrives ("You're a guest in
\<host>'s story"), when the host's story moved on while it is inside a stage
(once per visit), and "Back on your own story." at home. The character select
offers no difficulty dialog online: the settings decide.

**Quests.** The lobby derives the quest boards' gates from its slot 0 at every
load (`stagML11_m1__start.lua`): level 16 / 46 / 76, forms, cards. These are
personal values, so a guest takes quests by its own. A quest stage is shared
only by members on the same quest (3.7). Quest rewards belong to the
character's box (19.8.9).

**Determinism.** The story in an engine is that engine's one shared story, so
every engine of a stage group holds the same bytes. The title's replacement
runs in a solo stage, the barrier's in one step on every member. Nothing per
member is written into the shared flags, folder or counters.

Offline and local saves are untouched: no path writes a host's story into
`savedata.dat`, and the story sets are read only online.

## 9. Online character and cloud backup

An account's online character lives on the server. The title plays it from a
*virtual memory card* (9.2), so the original character select, save room and
load code run unchanged. The local save (`savedata.dat`) is not touched while
a session runs. How the server keeps characters is its own matter; the
client's design of the four boxes is 9.1. Code:
`src/game/online/character.hpp`, `character.cpp`.

**Requests.**

| Request | Meaning |
| --- | --- |
| `GET /online-character` | revision, record (base64, 3,316 bytes), play seconds, summary; 404: no character yet. `?load=1` when the game loads it at entry |
| `PUT /online-character` | record, play seconds, play context, the ids of applied staff operations; `If-Match: "<revision>"`, or `If-None-Match: *` to create |
| `POST /online-character/reset` | the password; ends the character |

**When a save goes up.** When the save room writes the own box
(`card_written`), automatically at every stage change (the barrier tick, from
the state the member carries into the next stage) and when the member leaves
(up to 8 seconds; the rest stays pending). `character_record` is `make_record`
on a copy of GameSystem; there is none before a game started or for a defeated
member. A crash loses at most the current stage. The story does not depend on
it (8.3).

**How an upload runs**, and what each answer means, is 9.1.6
(`CharacterSync`).

**Which character is saved.** Only the online character. A character made new
in the title while the account has one is another character, even with an
equal UNIQUE (the frame count of its creation): it is neither uploaded nor
kept, and the player is told. The engine reports the title's choices
(`new_character`, taken back by B; `character_called` with the box), and
`CharacterSync::game_started` decides from the last one. A box that the save
room filled with another character is not the online character either.

**Story bytes.** Every record the client caches or uploads carries the
account's own story, never a host's (8.8).

**Play time** is the server's value plus the live steps in a started game
outside loads.

**Cloud backup** of the local save (F1 > Saves, outside online play;
`src/game/online/cloud_save.hpp`, `src/game/cloud_backup_panel.hpp`): one
backup per account and its five earlier revisions.

| Request | Meaning |
| --- | --- |
| `GET /cloud-save/meta` | the newest revision (size, SHA-256, device, time), its boxes, the history |
| `GET /cloud-save[?revision=N]` | the bytes |
| `PUT /cloud-save` | the bytes with `X-Sha256` and `If-Match` / `If-None-Match` |
| `POST /cloud-save/restore/{N}` | revision N becomes the newest |

An upload carries the revision the player looked at, so a backup made
elsewhere is never overwritten unseen. A download is checked against the
listed SHA-256, and the current local save is copied into the backups folder
first. Every step is confirmed in the panel.

Tests: ctest `online_character`.

### 9.1 The server's character (round 64 design)

What the client does with the online character: it loads it, plays it and
sends it back. How the server stores, checks and repairs it is kept with the
server project.

#### 9.1.1 Four boxes

An account has one online character today. The client puts it into box 0 of a
virtual memory card in slot A; slot B is absent online. The design gives an
account the four boxes of the game's own data select, each with a story of its
own. That is not built: the client sends box 1 (`box` in the world's entry,
counted from 1; the engine counts from 0).

The local memory card and its cloud backup have nothing to do with it: no
online value goes into the local save, and no local value into the online
character.

#### 9.1.2 Tables

*Kept with the server project; the client needs only:* the names of the
values the player sees are the game's own. One of them the client computes
too: the colour of a device's name follows its +N (`device_color`, from the
original's table at 803B07E0).

#### 9.1.3 Stored form

*Kept with the server project; the client needs only:* the record of 9.1.4.

#### 9.1.4 The record and the tables (byte-exact, versioned)

The character travels as the original save record, 3,316 bytes, base64 in
JSON. [SAVES.md](SAVES.md) describes its layout. What matters online:

- The client uploads the record its own save code writes. Loading a record and
  writing it again gives the same bytes: `make_record(apply_record(r)) == r`;
  a value the game could not have written does not survive that round trip.
- Bytes 1 to 3 hold the number of loot boxes opened, 24 bit, big endian,
  since release 0.2.6. The original neither reads nor writes them (LAN and
  offline saves keep them too).
- Bytes 792 to 1891 are the story part (8.1). In an upload they are always the
  player's own story, also while the player is a guest (8.8).

#### 9.1.5 Load path

1. *Play* asks for the character: `GET /online-character?load=1`. The answer
   has the record, its revision and the play time. 404 means there is none
   yet: the card stays empty and the title goes to Create Digimon.
2. The client builds slot A in memory from that answer (9.2). The title's own
   load reads it, so the character reaches the engine through the game's own
   path and only there.
3. A save left pending by an earlier session goes up first
   (`CharacterSync::settle`), before the title may load the card: when the
   server still has the revision it was based on, or when the server's newer
   revision is this PC's own save whose answer got lost. The card shows it only
   once the server took it. When it is refused, the card holds the server's
   character and the old save goes to `backups/`.
   Since 0.3.2 a change of the account's forms in the meantime does not refuse
   it: without the grant an extra form the save does not play is left out, and
   with a new grant the server's own row of the form goes with it, not in use.
   Only a save that plays the extra form, without the grant, goes to `backups/`.

A second load during a session (the character changed on the server) needs a
new *Play*: a running engine never takes another character.

#### 9.1.6 Upload path and the rules

**When** a save goes up is in 9. Each one goes into the card first (*pending*,
9.2), then up. One upload at a time; a newer save replaces one that is still
waiting; a record equal to the last confirmed one is skipped. When a newer
connection of the account replaced this one, its last save stays pending
instead of going up.

**What.** `PUT /online-character` with `record`, `playSeconds`, `context` and
`staffOps` (the ids of staff changes this save already contains, 19.14), and
`If-Match` with the revision the save is based on (`If-None-Match: *` for a
new character). `context` describes the run, as the achievements report it:
players, difficulty, randomizer, the engine's real cheat and rebalancing flags
(9.1.10), protocol and version.

**What an upload is answered with.** The server checks an upload and may
refuse it. The client (`character.cpp`) does this:

| Answer | What the client does |
| --- | --- |
| 200, 201 | the new revision is the base of the next save; a waiting save goes next |
| 409 | the character changed on the server (another PC, a trade, a reset): nothing is overwritten. The uploads stop for this session, the local copy goes to `backups/` and with it the session's later saves, the card holds the server's character again, and the player is told to go offline and press *Play* (19.36.6) |
| 409 with the revision the save was based on | not a change: the same save goes again after 2 s, at most three times |
| 422 `staff_op_unknown` with `ids` | exactly these ids are dropped, and the same save goes again once |
| 422 | this save is refused and the player is told; the next one may pass |
| 401, 403, 426 | logged out, or the game is too old: the uploads stop, the newest save is kept and goes up at the next *Play* if nothing newer is there |
| 429, 5xx, no answer | tried again after 20 seconds (429) or 10; when the answer may have got lost, the same save goes first, on the same revision |

**What a device the game makes looks like** (the *device rules* that ctest
`loot_box` names): one of the game's four kinds and a record inside that
kind's table; Mods 0 to 5, on weapons and armor only; no +N on a chip.

**The Appraisal Keeper's extras** (0.2.6, `weapon_fusion.cpp`,
`loot_box.cpp`; the menu *Appraise / Fuse Weapons / Buy a Loot Box*):

- *Fuse Weapons* takes five weapons of one record and gives the next one.
- A loot box's content follows from the character and the number of the box
  (`loot_content`), so every machine computes the same content; the number in
  bytes 1 to 3 of the record counts on. n boxes cost n times 10,000 Bits.

Both run in the simulation like any other shop, so LAN has them as well (since
LAN protocol 47, `src/game/netplay.cpp`).

#### 9.1.7 Staff edits

*Kept with the server project; the client needs only:* a value changed on the
server reaches the game at the next *Play*. A change that is made while the
player is in the world comes as a tick event (19.14); the client names it in
its next upload.

#### 9.1.8 Characters from before

*Kept with the server project; the client needs only:* nothing, the record
stayed the same.

#### 9.1.9 Guests, rewards and the room story (round 61)

A guest's uploads hold the guest's own story bytes, whatever the instance's
story says (8.8). Quest rewards, the lobby and the shops always belong to the
player's own story, because every lobby runs on it. What a player earned in
somebody else's instance (EXP, items, Bits) stays theirs.

#### 9.1.10 Cheats are off online

- The F1 menu's Cheats tab tests `net.active() || online`: its controls are
  disabled, its player buttons are hidden, and it says "Cheats are off
  online." (`game_main.cpp`).
- `Engine::step` applies `online_cheats` on every online step. Whatever sets a
  cheat or a rebalancing value after `set_online` (a settings preset, a key)
  is off again before the step runs, on every machine alike. The host's
  randomizer stays: it is a setting of the instance.
- The contexts of the character upload and of the achievements read the
  engine's real flags, not a constant (`OnlineRun::character_context`).

ctests `online` and `online_character` check all three.

#### 9.1.11 Pictures and names from the user's game data

`--export-web FOLDER` (`web_export.cpp`) writes what a website needs to show a
profile with the game's own pictures. Everything comes from the game data of
the person who runs it; none of it is in the repository or in a release.

| Output | Content |
| --- | --- |
| `art/forms` | the 16 faces of `charaicon.png`, a 4x4 grid, left to right, top to bottom: `p_agumon`, `p_vmon`, `p_girumon`, `p_dorumon`, `p_angelr`, `p_alpha`, `p_beelzeb`, `p_hekabut`, `p_weregaru`, `p_wargrey`, `p_impdrafm`, `p_impdrapm`, `p_dukecrim`, `p_susanoo`, `p_metalgaru`, `p_bwargrey` |
| `art/forms_full` | the forms' renders of the staff roll |
| `art/icons` | the ten item glyphs of the game's font |
| `art/cards` | the album's 50 cards and the blank one |
| `data/game_data.json` | the game's database tables |
| `data/stat_check.bin`, `.json` | reference records with the status values the engine computes for them |
| `preview.html` | a contact sheet to look at |
| `manifest.json` | written last: every file's size, SHA-256 and picture size |

The exporter checks what it writes and writes no manifest when a check fails;
a folder without a manifest is incomplete. ctest `web_export` runs it.

#### 9.1.12 Player profiles on the website

*Kept with the server project; the client needs only:* F1 > Online opens the
own profile and the leaderboards in the browser (`website.hpp`).

#### 9.1.13 Performance

*Kept with the server project; the client needs only:* an upload never holds
up the game: it runs beside it, one at a time.

#### 9.1.14 Tests

*Kept with the server project; the client needs only:* its own tests,
`online_character` (load, upload, every answer of the table in 9.1.6, crash
recovery), `record_golden` (the record's layout) and `web_export`.

### 9.2 The virtual card

At entry the client builds memory card A in memory (`save::CardStore::memory`,
one `save::MemoryCard` shared by every engine of the session) from the
server's answer alone: the server's record in its box; without a character an
empty card, which is the original new game flow. Slot B never holds a save.

- Reads come from memory only. Every write of the card (the save room, the
  automatic saves) goes to memory and to a mirror file,
  `saves/online/<account>/online_card.dat`. That file is a *crash-recovery
  copy*: nothing reads it for play, so editing it changes nothing the title
  loads. Only the next entry looks at it, for a save that had not gone up.
- `online_card.state` beside it is text: `revision=`, `play_seconds=`,
  `pending=0|1`, `box=`, `unique=`, `sent=` (the SHA-256 outside the story
  bytes of a save that went up without an answer that settled it).
- `backups/online_card-YYYYMMDD-HHMMSS.dat` keeps a copy that a conflict or a
  reset replaced.
- A write whose mirror cannot be written changes nothing, like a failed file
  write. Files are written as `.tmp` first and renamed.
- `card_with_record` writes a record into both data copies of the save, with
  checksum and version; the directory entry and header of a valid base stay.
- When the session ends, the local card store is put back.

`docs/SAVES.md` describes the file formats and the other two kinds of card
store.

### 9.3 Up to four characters (release 0.4.0)

An account has up to four characters, one per box, and plays one of them at a
time. Everything above goes for the box and the character's number a visit has
(`character_api::Which`). A number is permanent, so nothing meant for an erased
character reaches the one that took its box; without a number the old address
`/online-character` means the character of box 1.

- **Requests** (`characters_api.{hpp,cpp}`; the bodies are in
  `data/online/characters.json`): the list, take a box and give it back, erase
  and bring back, a box's history; load, look and upload of a box as in the
  table above, at `/online-characters/{box}` and with the number.
- **Files.** The record lies in place `box - 1` of the card, the files of boxes
  2 to 4 in `box<N>/` of the account's folder, the number in
  `online_card.state` (`character=`).
- **Screens.** `character_texts.{hpp,cpp}` has the page's words, `OnlineLobby`
  its state (`Screen::characters`, `erase_character`, `bring_back`) for both
  looks. With one box (`characters_api::shows_boxes`) screens and requests are
  the ones of 0.3.2.
- **Play** loads the list, takes an empty box, sends the unsent saves of the
  other boxes (`unsent_saves.{hpp,cpp}`) and enters with box and number; the
  answer has to name the same ones (`api::opened`). Only 404
  `character_not_started` with that number starts the new game.
- **The visit keeps its box.** A WELCOME of another one, a ticket refused with
  `character_replaced`, `box_locked` or 426, or a list that says another
  character is played ends it, and nothing goes up into another character. A
  start with another character than before is a new session, also after a
  reconnect: what the old one hosted has ended.
- **Two devices with two characters.** The login that entered last plays. The
  other one's reconnect gets no ticket, and its game says why.
- **Kuzuhamon Maid Mode** belongs to the account, her progress to the
  character: every load, look and upload of a box carries that character's own
  100 bytes, and the list says who plays her now (`activeForm`). An unsent save
  with her goes up only when its box's answer names her; else it waits for that
  box's own load.
- Achievements and counters carry the number they were earned with.
- **No randomizer online.** The game sends seed 0 for an instance it hosts and
  has no setting for it any more (19.8.7).

Tests: ctest `online_characters`, `online_character_boxes`, `online_unsent`,
`online_session_box`, `online_lobby_boxes`, `online_achievements_boxes`.

## 10. Client: account and room UI

(The rooms of the first design are gone. Their screens became the home screen
with *Play*, *Settings*, *Friends*, *Quests* and *Account*, the arrival prompt
and the Online menu, 19.5. The heading keeps its number and its name because the
source cites them.)

All program UI is English, ImGui, ASCII (account names are ASCII lower case).

- **Where.** The title menu's third entry *Online*, below Game Start and Option,
  opens the screens over the title. The same screens are in the F1 menu's
  *Online* tab. The direct `--host` / `--join` sessions stay for LAN play and
  tests and show their own state there.
- **Nothing before the player asks.** No request leaves the machine before the
  player chooses *Online* or opens the F1 *Online* tab.
- **The model** is `src/game/online/lobby.hpp` (`OnlineLobby`): no ImGui, tested
  over a scripted HTTP queue (ctest `online_lobby`). The REST calls of the
  screens are `src/game/online/lobby_api.hpp` and `src/game/online/api.hpp`; the
  ImGui screens are `src/game/online_ui.cpp`, the console-style pages
  `src/game/console_pages.cpp`.
- **Screens** (`online::Screen`): welcome, log in, register, the recovery code
  shown once, recover, the new code shown once, account, change password, reset
  the online character, home, settings, friends, quests, the question that ends
  an offline game, starting, playing.

**The title menu's entry.**

- TITLE2 (`src/engine/title.cpp`, case 2) takes the cursor down from Option to a
  third entry (cursor 2) while the host sets `Engine::title_online_entry`. Up
  goes back to Option. A there sets `Engine::title_online_request` and leaves
  the menu waiting as it is; B cancels as on the other entries. The moves and
  the choice play the menu's own sounds (SETSOUND `CURSOR_MOVE2`,
  `CURSOR_START`).
- The host program sets the flag together with the online screens, also when a
  player saves and answers No to Continue: the session stays connected and
  *Online* opens the current page again. LAN sessions and Play's own title drive
  (19.5.1) leave the entry out. Neither field is in a snapshot or in the
  fingerprint. `DW4_TITLE_ONLINE=1` shows the row in an offline picture test.
- **The picture** (`src/game/title_entry.cpp`, presentation only: it edits the
  frame's draw list after `Engine::render`). The model `j_startmenu02` has only
  two rows, so the third is made of its own pieces: a copy of the Option item
  (its render state and matrix, so the open animation, colours and fades apply)
  whose quads are glyphs cut from the same texture row of `mojips` / `mojigc`
  (O, n, i of "Option", e of "Game Start"; the l is the i's stem drawn up to the
  top of its dot), one row (the distance from Game Start to Option, 50 units)
  below Option; the band's lower half one row lower; the arrows a row lower
  while the cursor is on Online, sliding at the model's 2.4 units a frame. While
  the menu is open the logo moves up 30 units, the menu block 33 and the
  copyright down 16 (eased over 15 frames; the press start screen keeps the
  original layout). The pieces are found by their texture and texture rectangle;
  if they are not found, nothing changes.

**The screens.**

- They open centred on the 4:3 picture in the menu's colours, over a dimmed
  title, at sizes that follow the window. The controller's cursor always shows
  and starts on each screen's main button. B, Esc or Back go back a screen and
  from the first one back to the title menu, its cursor still on Online; the
  game's pad then waits until every button is up, so the B that closed the
  screens does not cancel the menu. The recovery code screen needs "I saved it".
- Over the menu the title runs on (it waits for the player anyway); over
  anything else (a session that could not start returns to the offline title's
  start) it waits, so no attract movie starts.
- **On-screen keyboard.** A text field the controller activates (A) opens a
  keyboard: digits, letters, `'` `-` `_` `.` and a symbols page. The D-pad
  moves, A types, X deletes, Y switches the capitals, B, START or Done close it;
  a password shows as stars. The keyboard's typing works in every field and the
  mouse clicks the keys.
- **Log in** (remember me: below), **Register** (name, password twice, optional
  e-mail; the recovery code shown once with Copy), **Recover** (name, code, new
  password; a new code is shown), **Account** (the online character's summary,
  change the password, reset the online character with the password and a
  warning, log out everywhere), **Log out**.
- **The F1 menu.** View / Back opens and closes it (unless a binding gives that
  button to the game); keyboard and controller navigate it while it is open.

**The version gate.** `GET /status` comes first (`online::Gate`). A closed gate
shows only its banner:

| Gate | When | The player sees |
| --- | --- | --- |
| unreachable | no answer | "The server does not answer. Check the connection and try again." and *Try again* |
| maintenance | the server says so | its message and *Try again* |
| outdated | the server's minimum protocol or version is above this build's, or any call answers 426 | "Update required" |
| not set up | a release build without the certificate pins | "Online play is not available in this build yet": no request at all |

A newer current version shows a hint only. The self-test of the math (6.12) and
the environment check (6.12) run at the start of the program and block *Play*
with their own text.

**The session's start.** *Play* is `POST /world/enter` (19.5.1). It asks first
when an offline game would end ("The game you are playing now ends: progress
since your last save is lost."). Then the engine restarts at the title in online
mode: the online card (the session never touches the player's own saves), the
player's own settings (19.8.7), cheats and rebalancing off, the online rules on,
the console reset off, the replay rate calibration in the background, the relay
connection. A failed start returns to the offline title; so does every end of
the session, with the player's own cards and with the reason on the home screen.

**Transport** (`src/game/online/http.hpp`).

- One worker thread with a queue of synchronous requests; the game loop never
  blocks. WinHTTP on Windows, the platform's TLS on Android, the same interface
  (`src/game/online/server_config.hpp` says where to: a build constant, base
  path `/api/v1`).
- **Certificate pins.** The server's certificate is accepted by the SHA-256 of
  its public key (SPKI), checked before any byte of a request's body leaves the
  machine; on a mismatch the request is closed. A build carries up to two pins,
  the one in use and a spare.
- **Where the pins come from.** They are not in the repository. CMake takes them
  from `DW4_ONLINE_PINS` or from the ignored file `local/online_pins.txt`,
  checks their form (at most two base64 SHA-256 values) and passes them to the
  library `dw4_online` only. `DW4_ONLINE_REQUIRE_PINS=ON` fails a release
  configure without them. A build without pins makes no request.
- **Development builds** (`-DDW4_ONLINE_DEV=ON`, never a release build) take
  `DW4_ONLINE_SERVER` and `DW4_ONLINE_PIN` for a loopback server only, so tests
  use the same pinned path.

**The remembered login** (`src/game/online/token_store.hpp`). The program keeps
the server's session token, never the password: on Windows protected with DPAPI
for the Windows user, on Android with a key of the Android Keystore
(AES-256-GCM), bound to the server and the account. The file is "DW4TOKEN", a
format number, a length and the protected bytes, in `saves/online/`, beside
`account.txt` with the account's name. *Log out* deletes it.

**Test runs.** `--online-ui FILE` (development builds against a loopback server
only) drives the screens through the model's own calls
(`src/game/online_ui_script.hpp`) and presses the game's pad for the title menu;
`--online-folder DIR` keeps a test run's login apart;
`--online-login NAME --online-play [BOX]` logs in from the test profile and
presses *Play* (19.21).

## 11. Achievements

Online play counts for the online account as well as for the profile of this PC.
The client reports events and counters; states it only shows.

- **One catalogue.** Every achievement of `src/game/achievements.cpp` has its
  online form (`AchievementOnline`: kind, goal, the counter behind a counted
  one, `owner_only`). `dw4_achievements_tests --export` writes the catalogue as
  `data/online/achievements.json` (`format` `dw4-achievements/1`; per
  achievement `id`, `title`, `description`, `category`, `kind`, `goal`, `stat`,
  `ownerOnly`); the ctest `achievements` compares the file with the table. The
  ids and goals of this file are the contract with the server: an id is never
  reused.
- **Kinds.** *Event*: a moment the game sees (story, bosses, challenges,
  techniques, quests, together), reported at once. *Stat*: reached by a counter
  the client reports. *State*: levels, forms, cards, Bits, devices; they are
  read from the online character, the client never claims one.
- **Online only** (`AchievementOnline::online_only`, `onlineOnly` in the file):
  twelve entries since 0.3.0, about daily and weekly quests, friends, trades,
  follows, bosses as a guest or in a full group and time during an event. The
  server counts them itself. The game lists them last in their group, has no
  counter for them, never reports them and leaves them out of its totals.
- **Whose.** Only this machine's player counts (its own slot, never player 1 by
  position), and only steps that the session runs as the member's own live
  ticks: never a replayed one (a catch-up, a resync) nor a tick before the
  member's own JOIN.
- **Story achievements** count for everybody in the stage instance in which the
  story flag rose ("was there"): each machine sees the same port event in its
  own engine and awards its own player. Members elsewhere in the instance do not
  get them. A borrowed story gives none: a story that arrives by a restore, a
  merge or a replace (19.8.3) raises no event.
- **Story challenges** (the clear under 8 or 4 hours, only rookie forms, never
  defeated, Very Hard alone) are `owner_only`: only the machine of the player
  whose story it is reports them, at home or as the instance's host. A guest who
  happens to stand in slot 0 when the last boss falls gets the plain "was there"
  credit.
- **Never** with cheats, rebalancing, a loaded save state or a test run. A run
  with the randomizer counts in its own category; the four `sig_*` never unlock
  in one.
- **How many.** 0.3.0 has 117: 46 more than before, twelve of them online only.
  `lv_500` asks for level 300 now, and `lv_999` is retired: a profile file that
  names it keeps the line, and nothing shows it.
- **Display** (`src/game/achievement_view.hpp`): the F1 tab, the controller menu
  and the notices take hidden entries, the order and the totals from there. More
  than three unlocked in one step give one notice. A hidden entry comes from the
  server without its code until the account holds it.

**The client's sync** (`src/game/online_achievements.hpp`,
`src/game/online/achievement_api.hpp`):

- A second `AchievementTracker` with a profile per account
  (`saves/online/<account>/achievements.dat`; test runs `DW4_ONLINE_PROFILE`)
  counts this machine's player with the local rules. The step it reads marks
  only the own slot as local (`AchievementStep::own_slot`) and says that the
  story is shared (`shared_story`), so the story challenges need `story_owner`,
  and a freed Numemon counts only when its flag rises in a live step here.
- **Unlocks** go out with `POST /achievements/unlock` at once, at most four in
  flight, with the context (the players of the own stage instance, the
  randomizer, the difficulty, the protocol, the client's version) and evidence
  where the goal needs some (the in-game time, the level, the stage).
- **Counters** (`achievement_online_counters`: kills, criticals, Numemon,
  bosses, defeats, fused weapons, play time in seconds) go out as growth since
  the last accepted report, with `POST /stats` every 60 seconds. Since 0.3.0 a
  batch also goes out in the pass after a boss fell, or right after the answer
  when one is still open: the exits behind the bosses lead to the lobby, where
  the group ends, and a boss beaten together counts with the group of that
  moment. Such a batch without an answer is tried again after 10, 20 and 40
  seconds, then every minute.
- **Answers.** Done: the unlock is marked. Refused: dropped and logged. No
  answer, 401, 408, 429 or 5xx: tried again after 10 seconds, doubling, at most
  5 minutes apart. Leaving the session sends what is open (two seconds at most);
  what is left waits in `<profile>.pending` for the next session.
- **What the server unlocks** comes with the answers of `POST /stats` and of the
  character's upload: `unlocked`, the codes that became true just now, and
  `caughtUp`, the number of those the account had fulfilled before they
  existed. The game shows a notice for an online-only code, because for every
  other one its own tracker already did, and one line for `caughtUp`. `/stats`
  also names the `ruleset`; a notice from an instance with the randomizer ends
  in "(randomizer)". A server that leaves these fields out changes nothing.
- Since the world replaced the rooms the session itself tells the tracker whose
  story it plays and who is there (`set_world_facts`); no room is asked for.

*Tests:* ctest `achievements` and `online_achievements` (a fake request queue:
bodies, context, events only, the own slot, the owner, batches, retries,
refusals, the pending file).

## 12. Name tags and presence

Two kinds of other players are on the picture: members of the own stage
instance, which are players of this engine, and everybody else, who comes from
presence packets only.

**Members of the own stage instance** are engine players: the overhead labels
draw them from GameSystem (level, HP and MP bars), projected with the local
camera. A defeated member's capsule gets a name marker (4.1).

- Their tags show the account name and the relation's colour (party green,
  friend blue, staff gold, everyone else white). The netcode hands the labels
  each slot's member (`Session::slot_member`), its name as heard
  (`Session::heard_name`, from MEMBER_INFO) and its relation flags
  (`Session::member_flags`). A member whose name has not come in yet keeps the
  save's name (converted from the full-width PLAYERNAME), white.
- **Which member sits in which slot.** Each row of INSTANCE_INFO ends in a u8
  slot: the member's slot in the receiver's own stage group, or 0xFF when it is
  in another one or when the receiver has not been sent every JOIN, LEAVE, HOME
  and GO of that slot yet. Since the information can still run ahead of the
  engine's ticks, the client checks every claim:
  - `Session::take_info_slots` keeps the newest INSTANCE_INFO's claims only when
    its own row names this engine's own slot and every row fits (the own group's
    flag 16, slots 0-3, no slot or member twice);
  - `Session::name_slots` takes a claim only while the slot is present in the
    engine, no JOIN, LEAVE, HOME or GO of it waits or came in after that
    INSTANCE_INFO, and the session plays the group the claim is about (solo,
    sealed, observing, catching up);
  - a barrier (a new slot map), a state load and every reset void the claims; a
    claim that names another member than the slot already holds forgets both
    until the next INSTANCE_INFO.
- **Slot cases.** A JOIN takes the slot the server gives; co-arrivals take
  BARRIER_OK's slot map; a fork keeps the slots; a freed slot is taken again
  only after the engine applied the LEAVE and the new JOIN; after a reconnect
  slots are named only once the member resumed. In doubt the tag shows the
  save's name, white, never a wrong account name.
- **The own tag** shows since 0.3.0, also while the member is alone, unless
  `[hud] own_label` is off (0.2.6 to 0.2.10 hid it online). Its name is the
  session's own account name (`Session::own_name`), not a claim about a slot.
- Local co-op and LAN hand in no members and keep the saves' names without a
  relation. All of this is presentation only; the labels' trace
  (`DW4_TRACE_LABELS`) prints the relation after the name.

**Players of other instances** come from PRESENCE and PRESENCE2 packets through
`OverheadLabels::set_remote_players`: drawn between the packets, hidden by the
same rules (loads, demos, menus, a defeated player). They never touch the scene
graph. In a hub stage the tag stands above the player's ghost figure (12.1); in
a field only the members of the own instance who play the same stage in another
stage group are shown.

- A lagging member's tag shows a connection icon.
- Notices (presentation, a few seconds): 19.5.6. A member in its own status
  window or talk (5.3) shows "\<name> is in the menu" or "\<name> is talking"
  over its tag.

**The AFK mark** (release 0.3.0). A player whose machine had no input for five
minutes is *away*: an animated "zzZ" floats over their tag, on their own screen
and on everybody else's, until the first input. Their own machine judges it from
the real devices (`IdleTracker`, `src/game/idle_tracker.hpp`; not from the
figure or the sealed pads) and hands it to the session every pass
(`Session::set_away`).

- *Out:* flag 4 of PRESENCE2, at once when it changes, also with a window open
  (the tag hides, the mark stays) and with the empty stage of an own talk or
  scene. A member without a figure in a stage (a defeated player's capsule, a
  load, a barrier) is hidden and silent, but a change of the flag still sends
  the hidden packet once more, also after a reconnect. Otherwise a player who
  came back meanwhile would stay marked.
- *In, for the lobby and for members of the instance in another stage group:*
  PRESENCE2 itself (`RemoteSample::away`, the newest packet's). The mark goes
  with the member's track.
- *In, for the own stage group:* no PRESENCE of its members arrives, because
  their figures are in the engine. Flag 32 of their row in INSTANCE_INFO says it
  (`Session::member_away`), beside the slot that says whose tag gets the mark.
  The own row counts for nothing: `Session::away` knows it first.

A member that speaks PRESENCE only is never away. It is presentation only: no
tick, snapshot, fingerprint, reward or lag rule asks for it, and nobody is
removed for it. The session trace prints `member away member=N` and `member back
member=N`. *Tests:* `online_wire_tests`, `online_session_tests` (`away_mark`).

### 12.1 Ghost figures (round 60)

In a hub stage every member runs its own solo instance (3.3). There the other
players in the same stage appear as their Digimon (`src/game/ghost_figures.hpp`,
`GhostFigures`): the form they play now, with the weapon they hold, at their
place and facing, playing the motion clip they play, with their name tag above.
They fade in over 0.35 s when they arrive and out where they were when they
leave (another stage, a load, a scene). Look only: no collision, no hits, no
talks, no effect on anything.

**Never in the simulation.** The host program makes and draws the figures:

- Each form's package (`_common/p_<form>.igb`, the one the engine loads for a
  player) and each weapon package (`_common/<weapon>.igb`) is read and parsed on
  a worker thread from a *copy* of the resources, never from the engine's
  object, which a catch-up replaces. Their nodes, animation database and
  geometry live in the figures' own `SceneCache`.
- A name from the network loads only as a weapon package: `w_` and up to 22 more
  characters of A-Z a-z 0-9 _. At most 32 weapon packages are kept
  (`kMaxWeapons`): the one asked for longest ago goes for a new one, never one
  that a figure holds.
- A form's model is the record 0 instance of its beAction2Info (the
  beModelCtrlNode2 with its igLod: Kage, High, Low); its wait and run clips come
  from the control info's SQ_WAIT / SQ_WALK (the first ACTION of the first
  weapon label, that action's last MOTIONSET: `waitD`, `runD`). The weapon's
  parts hang under the form's igActor nodes on their bones for the figure's
  traversal only, so one form's nodes serve all its figures.
- Per presented frame the pose comes from the engine's own combiner code
  (`MotionState`, `evaluate_pose`) on the figure's own clock (a new clip fades
  in over MOTIONSET's 8 frames), and the engine's traversal turns the private
  nodes into draw items. They go into a *copy* of the picture's draw list after
  the simulation's picture was taken and blended: opaque figures after the last
  opaque item of the 3D scene, fading ones after its last blended item
  (`ghost_insert_points`), so the 2D layers stay on top. Lights and fog are
  those of the scene's first lit 3D item. The Kage level joins a copy of the
  shadow frame's casters, so a figure casts its shadow as the players' proxies
  do.
- Nothing of this is in a snapshot, a fingerprint, a replay or the lockstep
  path, and smooth motion never sees the figures: they are drawn at the
  present's own time. `DW4_GHOSTS=0` turns them off (test runs).
- The figures go where the name tags go: none while the own game loads, plays a
  scene or a demo, or shows a menu stage. A status, shop or talk window of the
  own player leaves them standing behind it (only the tags hide).

**At most 30 figures** (`kMaxFigures`), the nearest to the own player when more
are named. A form whose package is still loading shows once it is ready. 19.13
has the measurement.

**Camera.** A figure turns semi-transparent (to 35 %, eased over 0.2 s) when it
stands in the own player (every member enters its own lobby at the same entry
point), between the camera and the own player, or near the camera
(`ghost_camera_alpha`). A fading figure draws its nearest surface's depth first
and then its colour where that depth is, so it never shows its inside.

**What the client sends.** PRESENCE stays as it was; PRESENCE2 (client 0x14,
server 0x90; layout in the wire appendix) adds a version byte, the motion clip,
flags, a warp counter, the sender's clock and the weapon package.

- *Clip:* 0-16 characters of A-Z a-z 0-9 _, empty when unknown. *Flags:* 1 the
  clip loops, 2 busy (a status or shop window is open: the figure stands, the
  tag hides; in a field the member's own status window sets it too, so members
  of other instances see no tag for it), 4 away (the AFK mark above, since
  0.3.0). An own talk sends the presence with an empty stage.
- *Warp counter:* the sender counts its stage loads and every step that moved
  its figure more than 24 units; receivers never glide across a change.
- *Clock:* milliseconds, wrapping; the time of the step whose place the packet
  carries, on a steady field grid (`Session::track_figure`), not the time of the
  poll that sends it. A sender at 144 Hz polls between its 60 Hz steps, and its
  poll times would put the places up to 13 % off their spacing.
- *HP and MP* above their maximum (a script can raise them) go as the maximum.
- *Rate:* ten times a second while the figure moves, turns or changes its clip
  or flags, five times a second while nothing changes.
- *Empty stage:* only while the figure is really gone (a load, a scene, a menu
  stage, the action switch hiding the model); a window keeps the stage and sets
  busy.
- *Only valid values:* a form 0-15, finite coordinates, characters of the
  alphabets above. A malformed frame ends the connection like any malformed
  frame.

**Leaving.** A member that leaves its stage shows nowhere from that moment until
its next stage load: a departure (the stage announces its NEXTSTAGE) or a
barrier sends an empty stage at once and keeps it empty until the load serial
moves on (at most 10 s); a load or title screen that begins without either sends
one empty stage (`Session::depart`, `hide_presence`). Otherwise the figure would
stand on the mat for the two seconds a silent track stays.

**Versions fail safe.** A client sends PRESENCE2 only after a WELCOME with flag
2 (presence v2); without it, it sends PRESENCE and shows the others from
PRESENCE alone (a figure then runs or stands by the speed of its packets). A
later version keeps the layout and appends, within 256 bytes in all; a client
takes what it knows. `DW4_ONLINE_TEST_PRESENCE1` makes a development client
speak PRESENCE only.

**Drawing between the packets** (`PresenceTracks`,
`src/game/online/presence.hpp`):

- PRESENCE2 packets keep the sender's clock and are drawn 0.16 s behind the
  newest (one 100 ms interval and room for jitter), between the two packets
  around that time, the yaw the short way round. Past the newest packet a figure
  goes on along its last movement for at most 60 ms, then holds.
- The offset to this machine's clock aims at the smallest arrival minus sent of
  the last 20 packets, so a late packet does not shift the others, and the drawn
  offset moves there by at most 2 % of the time that passes: the drawn time
  never jumps, it runs at most 2 % faster or slower. Measured
  (`presence2_smooth`): at most 3 % off the even step and a standard deviation
  of at most 0.9 % for senders and pictures at 60 or 144 Hz, on loopback and
  with 30 + 40 ms of jitter.
- A change of the warp counter, a step faster than 900 units a second or longer
  than 120 units, a new stage or instance and a restarted sender clock start a
  new segment: the old figure fades out where it was and a new one fades in at
  the new place. The remote name tags take the same sample, so a tag never
  trails its figure.
- PRESENCE packets have no clock: they are placed at their arrival and drawn 0.2
  s behind. A track without a packet for 2 s has no sample.

**Gestures.** A gesture (`src/game/gesture_table.hpp`) is a picture only, and
in the lobby it needs no message of its own: PRESENCE2 names it in the clip's
place (`src/game/online/gesture_name.hpp`), 15 of the 16 characters
a clip name may have:

    gst002_0012D687   gesture 2, started at 0x0012D687
    gsx008_0012E9A1   gesture 8, getting up since 0x0012E9A1

- The time is `sent_ms`'s clock (milliseconds, wrapping) at the step the
  gesture began, or began to get up. The sender takes it once
  (`Session::note_gesture`) and keeps it, so the name is the same in every
  packet of the gesture: a member in a gesture sends no more than one that
  stands, and a lost packet or a latecomer changes nothing. The same gesture
  begun again has another time, so another name.
- Only in a hub stage and only in PRESENCE2. In a field the clip stays the
  motion's own, and a hub without PRESENCE2 gets PRESENCE as before.
- The sender sets the loop flag with the name, whatever the clip below it
  does. An older game does not know the name and draws the form's idle in its
  place with that flag; without it the idle would stop at its last picture,
  for every figure of that form.
- The receiver (`PresenceTracks`) reads a name only in exactly this form. The
  gesture's age is the drawn time on the sender's clock minus the name's time,
  so it runs on between two packets at any display rate and everybody sees the
  same moment of it. A get-up fades in from the picture the gesture had when
  it was stopped: its age then comes from the newest kept packet that names
  its start (0 for a member that saw none). A name never reaches the figure as
  a clip; a number this game does not know (a later version's) is the idle.
- The figure (`GhostFigures`) shows the gesture over its idle, which runs on
  below it: the one of the stance the member had last, also when he is pushed
  meanwhile. One that is seen from its middle, or that follows another one,
  blends in over 8 frames; the way back takes 12, into a run 6. A figure whose
  gesture ends by itself goes back at once, not with the member's next packet.
  While the gesture hides the weapon it is not hung, for the shadow neither.
- The clips are the form's own ones in the `p_` package its figure has loaded
  anyway: the document is read and parsed once, on the worker, and
  `GhostFigures::gesture_form` makes one `GestureForm` of it on the main
  thread, which the players' own gestures take too. Two gestures need the
  height of the body's lowest point at each key (the floor curves). They are
  worked out ahead, at most four poses a picture for one form, and one more
  for a figure that shows a gesture before its form's are there.

**The towns' idle.** In the four towns (`Engine::main_lobby`: stagML02, 11, 12
and 13) the engine loads the players' other package (`_common/m_<form>.igb`),
whose wait and run clips have the same names but a relaxed stand. A figure used
to play the name it heard in its `p_` package, so the others stood in their
battle stance there. Now (`GhostFigures::set_relaxed`) the wait and run clips
come from the `m_` package, evaluated on its own skeleton and laid over the
figure's bones by name; its model, its weapon's bones, every other clip and
the gestures stay the `p_` package's. The change between the two packages is
the same 8 frame blend. The `m_` package is asked for in a town only and only
once the figure itself is there, so a figure never waits for it; until it is
in, or if it cannot be read, the battle stance shows as before.

*Tests:* `dw4_ghosts_tests` (placement, list order, camera fade; with the game
data a form loaded in the background, its shadow proxy, a jump and a form change
faded over, the cap; weapons: no package that is not a weapon, a flood of names
kept to the cap without dropping the held one), `online_wire_tests` (PRESENCE2's
round trip, golden bytes, versions, malformed frames), `online_session_tests`
(the sender's clock and jitter, warps, extrapolation, busy, yaw, PRESENCE2 only
after the WELCOME flag; `presence2_smooth`, `presence2_walk`,
`presence2_departure`).

### 12.2 Gestures in a stage group (round 040)

In a lobby a member's gesture is a clip name of its PRESENCE2 (12.1). In a
field or a dungeon the members are players of the own engine, which stand
there whatever they show, so a gesture is a message of its own: GESTURE and
GESTURE_OF (6.3 "Round 040"). It names the step of the visit it starts or
stops at. Every engine of the group runs the same steps, so the machines need
no clock, and whatever ends a gesture in the simulation (a step, a hit, a
talk) ends it everywhere at the same step without a message.

- **Order.** The game takes what came (`Session::take_gestures`) before it
  looks at the step's figures (`Gestures::after_step`) and sends what its own
  player started right after, before `Session::after_step` counts the step or
  splits the group: a message always names the visit and the instance its step
  belongs to (`gesture_link.hpp`).
- **Lead.** While others are in the group a start lies six steps ahead
  (`kGestureLead`, a tenth of a second), on the own machine too. A message that
  still comes late starts its gesture in the middle, when the figure stood
  there all the time since. A member who leads alone starts at once and
  sends as well: who joins later is told what stays.
- **Kept.** The session keeps each slot's newest message for the visit and
  hands it to the game once: with the JOIN of its slot (a joiner's first one
  may come before that), and again after another engine took the place of this
  one (a resync), whose first steps know of nothing. The news of a slot go with
  its player (LEAVE, a fork, a state without them), all of them with the visit.
  A message of the next visit may come while this machine still loads: they are
  forgotten when BARRIER_OK names it, not when it begins.
- **The own one.** A stop, a defeat or a step of the simulation sends op 0 for
  one that stays, so that nobody who joins later is told of it. When the own
  engine is replaced, what the own player showed is over and the session itself
  sends that op 0. After a RESUME it says what stays now, with the step it began
  at, or that nothing does; a message equal to the one that shows already
  changes nothing.
- **Refused.** Too many at once: the own picture goes on and nothing is said
  (the game's own limit is lower, so only a line that stood still can cause
  it). Not available: *The others can't see this gesture.*
- **Older games.** A member of protocol 61 is sent nothing, sends nothing and
  plays on as before; the others see each other's.

None of it is in a pad, a sealed tick, a snapshot, a tick state, a hash or a
save. **Tests:** `online_gestures_tests` (sessions and gestures of up to three
machines against the fake hub: the same steps, the same run with and without
gestures, joiners, leavers, forks, the next stage, lost connections, a resync,
what nobody hears, a game of protocol 61), `gestures_tests`, `netplay_tests`
(the LAN message).

## 13. Discord

The local Discord client (`src/game/discord_ipc.hpp`) shows an online instance's
party:

- **In an instance:** party id `discord::party_id("wid-<instance>-<host>")`,
  that is `"dw4-"` and 16 hex digits of an FNV-1a 64: an id that names nobody
  and nothing. The size is the instance's players, 1 to 4 of 4
  (`Session::instance_players`). Discord itself writes "(n of 4)" after the
  state, so the state stays the area.
- **At home:** no party. In the menus the state reads "Online".
- Details stay `<Form> Lv <level>` and the area.
- **No join secret and no invites:** joining goes through the arrival prompt and
  the party.

## 14. Server changes

*Kept with the server project; the client needs only:* the calls of 19.19 and
the messages of 6.3 and 19.18.

## 15. Online off stays bit-identical

An offline game, a save state, a story run, the campaign tools and a direct
`--host` / `--join` session never turn the online rules on. What that means for
the code:

- `OnlineRules` (`include/dw4/engine/online.hpp`) is off by default.
- Camera mask 0 is the original camera and traversal code, unchanged.
- The Lua overrides and wrappers are registered only online.
- Draw filters (item label lines, exit prompts, the members' own windows and
  scenes) act only online. A member's own window or scene (5.3) exists only
  online outside the hub stages: offline no scope is ever entered, so the
  messenger, the window programs, the text lines, the demo counts and the sound
  output run the original code.
- New port events are observe-only: in no fingerprint and in no snapshot.
- The title menu's third entry exists only while the host sets
  `Engine::title_online_entry`. The campaign bot and replay inputs never reach
  it (none presses down at Option).
- The net fingerprint is a function of its own; `Engine::fingerprint` stays.
- Input quantization, the console reset switch and the environment check act
  only online. The MXCSR guard runs offline too and is a no-op with the default
  MXCSR.
- The tick state and the checkpoints (6.13) exist only in online sessions. The
  topology journal takes no entry offline (`Engine::journal`), and
  `Engine::state_safe` and the tick state hash are functions of their own, like
  the net fingerprint.
- The snapshot version rises when a block joins it; older save states load as
  far back as `src/engine/save_state.cpp` says.

**The proof, in every round that changes the engine:**

- `det.sh` twice: fingerprint 4004f056, audio 396cb219; every ctest suite; the
  save state suite; in the rounds that change engine code the story runs
  frame-equal with main.
- `det.sh` with `DW4_CAMERAS=1 DW4_CAM_CHECK=1` (4004f056 and "0 of 1902
  frames"), with `DW4_LEASH_OFF=1` and with
  `DW4_EXTRA_RENDERS=2 DW4_EXTRA_WIDEN=1 DW4_EXTRA_PREVIOUS=1` (4004f056 each).
- The four-player runs of 4.4 (stag0102 and dng101b1 with
  `DW4_CAMERAS=15 DW4_ONLINE=15`): the same fingerprint and the same
  `DW4_TRACE_CAMERAS` lines headless and with local cameras 0, 2 and 3.

## 16. Testing

The client's own checks run without a server:

| ctest | Checks |
| --- | --- |
| `online` | the engine's online rules: forks, joins, own windows, barriers, the cheat lock |
| `online_session` | the session state machine against a relay played by the test (`tests/online_fake_hub.hpp`) |
| `online_input` | every press of a button is played once: all changes of the input delay, joins, the last guest's leaving, stalls |
| `online_wire` | the bytes of every message, against fixed vectors |
| `online_story`, `online_character` | sections 8 and 9.1 |
| `online_cameras` | section 4 |
| `online_api`, `online_lobby`, `online_transport`, `online_website` | the calls of 19.19, the account screens, the connection, the website's addresses |
| `online_title` | *Play* through the title of a game started online |
| `online_staff`, `online_event`, `chat`, `presence`, `ghosts`, `labels` | tick events, the chat, name tags and figures |
| `online_achievements`, `achievements` | section 11 |
| `tick_state` | the state a join restores (6.13) |
| `online_cpu_gate`, `msl_math_vectors` | the same math on every machine (6.12) |

Four checks belong to every change of the simulation: extra pictures change
nothing (4.4), the canonical snapshot is equal between machines (6.8), a join
in another process ends with the same fingerprint (7.1), and the console reset
stays off (7.4).

**Scripted runs.** `--online-script FILE` (development builds only) plays this
machine's pad from a list of steps,
`ACTION [ARGS] [until COND[,COND...] [or COND...]] [fail COND...]`.
`src/game/online_script.hpp` describes every action and condition; ctest
`online_script` checks the reader. The shared online tests, which start a
server and several games with such scripts, are part of the server project; the
scenario names in comments (S.., M.., G.., J.., W..) are theirs.

**Switches of a development build** (`DW4_ONLINE_DEV`): `DW4_ONLINE_TRACE`
prints decisions, membership and fingerprints; `DW4_ONLINE_RATE` limits the
replay; `DW4_ONLINE_AUTOCHOICE` answers the arrival prompt (19.24); the
`DW4_ONLINE_TEST_*` switches make one thing go wrong on purpose:

| Switch | What it does |
| --- | --- |
| `_STALL`, `_PASS_HZ` | the pacing of 6.4 |
| `_DESYNC` | this machine draws one random number more than the others, to see the repair of 6.9 |
| `_FORM`, `_PRESENCE1` | ghost figures: the form others see changes every few seconds; the older presence message only |
| `_NO_REPLACE` | a guest keeps their own story (the counter-proof of 19.24) |
| `_GATE_FORM` | the arrival prompt on the loading screen only (19.7.4) |
| `_CUT_AT_ANSWER`, `_CUT_AT_PARK` | the connection is lost at that moment |
| `_BARRIER_STALL`, `_BARRIER_LIMIT` | a pass stalls while a barrier is held; how much of such a pass counts |
| `_BAD_CHECKPOINT`, `_TICKSTATE_SKIP` | an uploaded state that is damaged or incomplete (6.13.5) |
| `_IGNORE_HOME`, `_NO_YIELD` | a HOME request goes unanswered; the START menu stays open when somebody waits |
| `_STORY_DELAY`, `_STAFF_UNKNOWN` | the own story comes late; an upload names an id the server does not know |

A released game has none of them.

## 17. Round plan

*History; the server's rounds are kept with the server project.* What came of
the rounds on the client's side:

| Round | Client result | Section |
| --- | --- | --- |
| S1 | lockstep over the relay, own cameras, forks, arrivals together, joins | 2 to 7 |
| S2 | accounts, the online character, the story exchange | 8 to 10 |
| S3, S4, S5 | exits per member, the scene classes, resync, reconnect, one math on every machine | 5, 6.9 to 6.12 |
| 60 | ghost figures in the hub stages | 12.1 |
| 63 | own status windows, talks and recorders | 5.3 |
| G | guests on the host's story | 8.8 |
| the Cheats tab | cheats are off online | 9.1.10 |
| D, D2 | the server's character; nothing new in the client but the answers of 9.1.6 | 9.1 |
| J | joins from a member's state, checkpoints | 6.13 |
| R | rollback for the own player: a design, not built | 6.13.6 |
| I1 to I6 | the world without rooms | 19, 19.25 |

## 18. Questions for the user

The answers that explain the client (numbers as the code cites them):

| # | Answer |
| --- | --- |
| 1 | The lobby stays solo; the others appear in it as ghost figures |
| 3 | The character is also saved automatically: at every stage change and when leaving, not only in the save room |
| 4 | Getting to a friend was by walking only; replaced later by *Go along*, *Go to* and *Follow* (19.9, 19.30, 19.36) |
| 5 | One player per machine |
| 6 | A member's own windows pause nothing for the others and protect from nothing (5.3) |
| 7 | EXP for the members near the defeated enemy (`near_share`); not built, EXP is shared as in the original (7.2) |
| 8 | No *play alone* switch; a Private instance is that switch now |
| 9 | Quest rewards are per player |
| 11 | One story per box |
| 15 to 17 | Joins without a long replay come before rollback; effects of a joined stage play at once |
| 18 to 31 | the world without rooms, 19.1 |
| 26 (Q9) | A new instance is Public unless the player chose otherwise; the last default they set is remembered (`OnlinePrefs::default_visibility`) |
| 32 | Guests travel freely in the instance, and everybody's progress counts for the host's story |
| 33 | *Same story point* compares the difficulty, the phase, the main story flags and the key items |
| 34 | The host may remove a guest, who cannot come back for a while |
| 35 | A guest may help in a quest; its reward goes to the players who took it |
| 36 | An account that had only been a guest starts at zero |
| 37 | A defeated host may come back to the group; until that is built the instance ends |
| 38 to 41 | one instance per area, 19.1 and 19.30 |

The questions about the server and its operation are kept with the server
project.

## 19. Instances without rooms, friends and the instance browser (round 67 design)

Rooms are gone. A player presses *Play* and is in their own lobby, on their own
story; fields, dungeons and boss stages run as *instances* that belong to a
host. This section describes that world as the game shows and plays it: the
model (19.4 to 19.6), the arrival (19.7), the story (19.8), joining next to
somebody (19.9), going along (19.30) and the messages (19.18).

`src/game/online/session.hpp` is the client's side of it: one session per
*Play*, from the ticket to *Go offline*.

### 19.0 Summary

- **Home and out.** At home (the lobby, the briefing room, the Digi-Lab, the
  shops) every member is alone on their own story. Leaving it for a stage puts
  them into an instance of that stage's area, a new one or a running one.
- **An instance** has one host, who never changes, a visibility, up to four
  players, and the host's story and settings. It covers a whole area with all
  its fields, dungeons and boss stages; its members travel in it freely. It
  ends when the host goes home, or does not come back in time after losing the
  connection; then everybody goes home with what they earned.
- **The arrival prompt** lists the area's instances the player may join, and
  *New instance* with the visibility to choose. At the lobby gate it opens
  before the departure and B leaves the player standing there; elsewhere it
  opens on the loading screen, and B takes them back.
- **Together without a question.** Players who take the gate within a few
  seconds land in one instance, as far as the visibility each of them plays
  with lets the other in.
- **Go along.** When a member walks from a field into a dungeon, the members in
  the fields are asked whether they come too.
- **Story.** The host's, while a member is in the instance; the own one again
  at home.
- **A lost connection** resumes where it was (19.15).
- **Online off** changes nothing.

### 19.1 Decisions

The decisions the client carries out; the code cites their numbers.

| # | Decision | Section |
| --- | --- | --- |
| P1 | No rooms: after the login a player lands in their own lobby with their character and story | 19.5.1 |
| P2 | The lobby is a meeting place: the players in it are ghost figures, limited in number, friends first | 19.13 |
| P3 | A list of the running instances with *Join* next to the host | 19.10 |
| P4 | Parties of up to four | 19.12 |
| P5 | A friend list with where each friend is, as far as the friend shows it | 19.11 |
| P6 | Story only in the field: the host's story applies there; EXP, items and Bits are everybody's own | 19.8 |
| P7 | After a lost connection a player returns to the instance by themselves | 19.15 |
| P8 | Later: emotes, quick chat, *looking for group* (quick phrases came with the chat) | 19.25 |
| 18 | One world: every player on the server can see and join a public instance | 19.7 |
| 19, 20 | Friends by request and accept; removed or blocked at any time; managed in the game and on the website | 19.11 |
| 21 | Every arriving player is asked individually, and only when there is something to choose | 19.7 |
| 22 | An instance may be joined even where the own story has not been yet | 19.7 |
| 23 | A guest whose own story stands at exactly the host's story point keeps the story progress made together; not built, the prompt shows the badge *Same story point* | 19.8.6 |
| 24 | The instance ends when its host leaves on purpose; nobody takes it over | 19.6.5 |
| 25 | A host who loses the connection has 60 seconds to come back; the instance plays on meanwhile | 19.6.7 |
| 26 | A new instance is Public by default; the host can change it at any time | 19.6.2 |
| 27 | At most 30 figures in the lobby: party, friends, then the nearest | 19.13 |
| 28 | Party invites from anybody, or from friends only, as the invited player sets it | 19.12 |
| 29 | Staff may watch a full instance without a place in it; not built | 19.14 |
| 30 | The prompt preselects a sensible row and has no time limit of its own; B closes it | 19.7.3 to 19.7.5 |
| 31 | The own story became the account's; the rooms disappeared | 19.22 |
| 38 | One instance per area; whoever is in a field is asked when somebody goes into a dungeon | 19.30 |
| 39 | The Fortress (`staggf01` to `staggf04`) counts as fields and as part of Death Valley: walking into it asks nobody and ends nothing | 19.30.2 |
| 40 | Players at the arrival stage come first in the prompt, after party and friends. A row with nobody at that stage is never preselected unless it is the party's or a friend's; *New instance* is then. A on a row enters where the player walked in | 19.7.3 |
| 41 | A host alone in the instance is never asked about another instance | 19.7.1 |
| 43 | Two players who leave together and both choose *New instance* land together, where their visibilities allow it | 19.7.6 |
| 44 | *Go along* takes 3.3 to 3.4 seconds from the stamped event to control; accepted | 19.30.7 |
| 45 | A *Go along* whose target changed its quest meanwhile lands in a stage group of its own there | 19.30.7 |
| 46 | *Arriving now*: players on their way to the arrival stage are a row of the prompt. It can be chosen, is never preselected and never joined automatically | 19.7.2 |
| 47 | An arrival without an answer can already be joined by others before its own prompt opens; accepted | 19.7.6 |
| 48 | Private stays private: who chose *New instance* with Private lands with nobody else; with Friends only where the host is a friend. The members who leave through one exit together stay together | 19.7.6 |
| 49 | Without a choice the remembered default visibility decides in the same way | 19.7.6 |

Where the prompt's cursor starts is the relay's suggestion; the client shows
it, and keeps a cursor the player has moved (`session_prompt.cpp`).

### 19.2 The three drafts, and what was taken

History of the design, kept with the server project. What was taken is what
the other sections describe.

### 19.3 Terms

| Term | Meaning |
| --- | --- |
| world | everybody who is connected to the server's relay; one per server |
| member | a player in the world: one account, one machine, one member id (u32) that the server gives for its run |
| home | where a member is when they are in no instance: their solo hub and menu stages, on their own story |
| instance | a host, a visibility, settings, up to four players, the host's story and an area; `wid` on the wire |
| area | Death Valley, Dry Land, Venom Jungle or Machine Pit: every stage one reaches on foot from the area's lobby gate without passing a hub stage. An instance's area is the one its host entered from home |
| dungeon stage | a stage of the kind `dungeon` or `boss` in `data/online/areas.json`; every other stage outside the hub is a *field* |
| gate stage | where the lobby gate leads: `stag0101`, `stag0201`, `stag0301`, `stag0401` |
| visited | the stages where the instance has had a stage group |
| stage group | the lockstep group in one stage, slots 0 to 3; sections 2 to 13 call it an instance, its wire id is `inst` |
| host | the member whose story and settings the instance runs on; not the *leader* of a stage group (6.11) |
| guest | any other player of an instance |
| seat | one of the four places of an instance: taken, or kept for a member who lost the connection |
| starting instance | a new instance until its first stage can be joined |
| visibility | who may choose the instance in the prompt: Public (everybody), Friends (the host's friends), Private (nobody). A party member can follow into any of them (19.36) |
| fresh arrival | a member who comes from home; never a group that is already in an instance |
| travel | entering an instance next to its host, or to another member, instead of at the entrance one walked into (19.9) |
| go-along offer | the question to the members in the fields when somebody goes into a dungeon |
| GO | the tick event of *Go along*: one slot leaves for another stage of its own instance (19.30.7) |
| HOME | the tick event that sends exactly the named slots home, defeated or not (19.6.5) |
| story point | difficulty, phase, the main story flags and the key items K0 to K10 |
| in step | a guest whose own story point equals the host's |
| party | up to four players with a leader (19.12) |

### 19.4 The model

The terms are in 19.3.

**Home and instances.** A member is home or in exactly one instance. Leaving
home for a joinable stage makes them a guest of an instance that runs in that
stage's area, or the host of a new one. Inside the instance its members travel
freely, anywhere in its area: exits per member, forks, co-arrivals, joins and
new stage groups (3.4, 5.2, 6.7). A barrier into a hub stage takes a member
home; it is the only way out of an area.

**What a client can rely on, and must keep:**

1. An instance has exactly one host, and the host never changes.
2. A stage group has at most four slots; an instance at most four players.
3. Hub and UI stages are always home: solo, on the member's own story and
   settings.
4. Every engine in an instance holds the host's story: what BARRIER_OK or a
   restore gave it, plus what the stage group made since.
5. No engine takes a borrowed story home: the return home *replaces* the story
   subset with the member's own (19.8.3).
6. No engine loads a stage on its own story that it did not walk to. A travel
   that fails falls back to the stage the member walked into, or home, never to
   a solo copy of the travel's target.
7. A member is in at most one instance and has one world session.
8. Nothing of this runs offline: every engine path hangs off the online rules
   (15, 19.23).
9. An instance stays in its area: every stage reachable without passing a hub
   stage belongs to it (19.30.2).

**What replaced the rooms** (for a reader of older code comments):

| Then | Now |
| --- | --- |
| room list, create, join, password | *Play* on the home screen: `POST /world/enter`, straight into the own lobby (19.5.1) |
| room slot, u8 | member id, u32 |
| room settings and their hash in the handshake | the host's own settings; the hash goes as 0 (19.8.7) |
| the room's story | the host's in an instance, the own at home (19.8) |
| automatic join of everybody in a stage | the arrival prompt (19.7), *Go to* (19.9), the party |
| ROOM and ROSTER messages | WORLD_NOTICE, INSTANCE_INFO, MEMBER_INFO (19.18) |
| ghost figures of room members | the players in the same lobby stage (19.13) |
| Discord party of the room | the instance's players, x of 4 (13) |

### 19.5 What the player sees

The way from the title to a field and back, screen by screen, with the exact
texts (19.5.7). All of it is English and drawn by the port.

#### 19.5.1 Log in and play

- Title, *Online*, the version gate and the remembered login (10).
- **The home screen.** The main button is "Play: \<form> Lv \<n> (Box \<b>)",
  for a new account "Play: new character (Box 1)". Beside it: *Settings*,
  *Friends*, *Daily and weekly quests*, *Account*, *Log out*, the links to the
  website and "Online now: \<n> players, \<m> instances" (`GET /world`).
- ***Play*** asks to end an offline game, restarts the engine online (the online
  card, the online rules, the replay rate calibration) and goes straight into
  the own lobby behind one loading screen, "Entering the server...".
- **The title driver** (`src/game/online/title_driver.hpp`). The session starts
  at the title as every online session does; the driver then plays the title's
  own Game Start and the box's *Call Digimon*. The original code runs unchanged:
  the driver only presses a button when the screen that takes it waits for
  input, read from the engine's managers before each step, never from a frame
  count; one press down, at least one step up, and the same press again only
  when the screen did not move for half a second. It hands over (the loading
  screen lifts) at the original difficulty dialog, which a character with clears
  gets here too (19.8.7), at the character select's *Create Digimon* for a new
  account, at a memory card message, and after 90 seconds without a lobby.
- The own story comes before the Game Start: the session waits for the server's
  answer to the handshake (`Session::await_hello`) and the Game Start holds
  until the confirmed story is there, "Loading your story..." (8.5, 8.8).
- In the lobby: "Welcome back, \<name>. \<n> players online, \<m> friends."

#### 19.5.2 The lobby

- The own story: NPCs, shops, quest boards and the Digi-Lab behave as in single
  player (3.3).
- Ghost figures of the players in the same lobby stage (12.1, 19.13), with name
  tags coloured by relation: party green, friend blue, staff gold, everyone else
  white.
- No pad button works on a figure: every pad button is the game's (19.5.7). A
  player's card opens from a list (the *Instance* page, the chat log, the
  friends list).

#### 19.5.3 At the lobby gate

The player chooses an area in the gate's own list as always. When the server
names instances of that area they can choose, the prompt opens over the frozen
game where the list was (`src/game/online_prompt_ui.cpp`):

```
 Dry Land: Mummy Desert                                        Your ping: 38 ms
 > <host 1>'s instance (friend)  2/4  Ancient Ruins          Chapter 4   41 ms
   <host 2>'s instance           3/4  Mummy Desert, Here (2) Chapter 2   55 ms
   <host 3>'s instance           4/4  Station X              Full
   New instance   < Public >
 {A} Choose   Left/Right visibility   {X} Details   {B} Back
```

- Every row shows the host, the relation "(party)" or "(friend)", the players,
  the host's stage and, when players of the instance are at the arrival stage,
  *Here (n)*; then the story point's label, the ping and the badges of 19.5.6.
- Rows come in the server's order with one row preselected, or *New instance*
  (19.7.3). Greyed rows cannot be chosen.
- *A* on an instance opens its second step, *Go to \<host>* or *Enter at
  \<stage>* (19.35). *A* on *New instance* starts one with the visibility shown;
  Left and Right change it, for this instance only.
- *X*: the members with form and level. *B*: the gate's own cancel: the player
  stands at the gate with control, nothing was loaded.
- No time limit. With nothing to choose there is no prompt: a new instance with
  the player's default visibility and the toast "New instance (Public). {MENU}
  Online menu".
- The ping column is the highest round trip among the instance's members: all
  traffic goes through the server, so the player's own ping is the same for
  every row and stands in the header.

After the choice the gate's own departure runs (fade, loading). With players of
the instance at that stage: "Joining \<host>...". Else the member starts the
stage as a guest in a new stage group of the instance, on the host's story
(19.30.4), and the toast says where the host is. Since 0.3.0 the guest's toast
comes once the player has control, and it names the level they play at when that
is a lower one (6.3).

#### 19.5.4 In an instance

- Free travel anywhere in the area, the own camera, own menus, shared enemies
  and drops in a stage, exits per member (5.2), name tags.
- **Go along** (19.30.5-19.30.7): when another member goes from a field into a
  dungeon, a member in a field gets a notice and may follow.
- **The Online menu** is the F1 menu's *Online* tab. View / Back on the pad and
  F1 on the keyboard open the F1 menu, which opens on that tab while a world
  session runs. Online it pauses nothing: the game gets neutral pads while it is
  open. From top to bottom: a party invite, the *Go along* box (19.30.6), the
  *Instance* page, the own character, the world's counts, *Friends*, *Play* and
  *Go offline*.
- **The *Instance* page:** the host, the visibility (the host changes it with A;
  the members are told), the members with stage, level and connection ("online",
  "lagging", "reconnecting"), the player card (A on another member's row:
  *Whisper*, *Invite to party*, *Block*, *Report* and for the host *Remove*) and
  *Leave instance*.
- **The own status window** shows a line at its foot while it is open:
  "Instance: Public {MENU} change" for the host, "Instance: \<host>'s (Public)"
  for a guest. The window is the game's own window program inside the
  simulation, so the PC layer draws the line (presentation only, like the name
  tags) and it takes no game button: View / Back opens the *Instance* page with
  the visibility focused.
- **The host's way home** gets one more line, "Your guests will return to their
  lobbies.", at the exit prompt into a hub stage and at the gate disc while
  guests play in the instance. In a stage group of one the original prompt runs,
  so the client reads whether the mat's script names only hub stages
  (`chunk_leads_home`).

#### 19.5.5 The end

- "\<host> left. The instance ends." Three seconds later every member takes the
  home departure (19.6.5): loading, the own lobby, the own story. EXP, items and
  Bits stay.
- "\<host> lost the connection. Waiting for \<host>... 52 s", counting down from
  the seconds the server gives, while the host's Digimon stands still; then
  "\<host> is back." or "\<host> did not come back. The instance ends."
- "\<host> was defeated. The instance ends."
- "The server restarted. Back on your own story." (19.6.10)
- "You were removed from \<host>'s instance." / "A moderator ended this
  instance."

#### 19.5.6 Wording (English UI)

A button in a hint is the controller's picture: the port UI's placeholders
(`src/game/button_prompts.hpp`) `{A}`, `{B}`, `{X}` for the game's buttons that
a screen reads, `{OK}` and `{BACK}` for the F1 menu's, `{MENU}` for the F1
menu's own button (View, Back, Share, Minus, or F1 on the keyboard). The
pictures follow player 1's controller. The prompt's keyboard line names its keys
instead (Enter, Backspace), which are not the game's bindings; it shows while
the keyboard is the device in use.

These texts stay English when the game text shows another display language
([L10N.md](L10N.md)). Area, stage and form names in them come from the port's
own tables (`src/game/presence_data.cpp`); story labels and names come from the
server.

| Where | Text |
| --- | --- |
| Home screen | "Play: \<form> Lv \<n> (Box \<b>)", "Settings", "Account", "Log out", "Online now: \<n> players, \<m> instances" |
| Prompt | "\<area>: \<stage>", "Your ping: \<n> ms", "\<host>'s instance", "(party)", "(friend)", "\<stage of the host>", "Here (\<n>)", "New instance", "Public", "Friends", "Private", "Same story point", "Boss fight", "Host reconnecting", "Full", "Arriving now", "Plays apart (quest)", "Story not here yet", "Too long to catch up", "{A} Choose   Left/Right visibility   {X} Details   {B} Back" (on the loading screen "{B} Back to the lobby"; with the keyboard "Enter: Choose", "Backspace: Back" and "Backspace: Back to the lobby") |
| Prompt, its line about a row | "\<host>'s instance is full now.", "Couldn't join \<host>: the instance has ended.", "Couldn't join \<host>: it is not open to you any more." |
| Prompt, second step (19.35) | "\<host>'s instance - \<host> is in \<stage>", "Go to \<host>", "Enter at \<stage>", "(boss fight: waits)", "(reconnecting: waits)", "(busy: waits)", "(other quest)", "(on a later floor)", "(too far to catch up)", "(saving)" |
| Loading | "Joining \<host>...", "Joining...", "Waiting for \<name>...", "Waiting for \<name>'s floor...", "{B} Back to the lobby", "End the instance for everyone?   {A} Yes   {B} No", "Loading your story...", "Connection lost, reconnecting..." |
| Arrival | "New instance (\<visibility>).  {MENU} Online menu", "You joined \<host>'s instance. \<host> is in \<stage>.  Leave: {MENU} Online menu" (an arrival nobody chose), "\<host> is in \<stage>." (after a chosen row), "You arrived together with \<host>: you're a guest in \<host>'s story.", "You're a guest in \<host>'s story (\<story point>). Your level, items and Digimon stay yours." (lowered by the level sync: "You play at level \<n> here. Your own level \<m> and your items stay yours."; with items above the limit alone: "Your level and items stay yours, but strong items and X-Data boosts count only up to about level \<n> here."), "You joined \<name> and \<name>." |
| Go along | 19.30.6 |
| In the instance | "You are above \<host>'s range now. You play at level \<n> here.", "You play at your own level again.", "\<name> joined.", "\<name> left.", "\<name> went to \<stage>." (with the floor in a dungeon), "\<name> plays apart for now.", "\<host> made the instance \<visibility>.", "Shared story progress saved to your story.", "Reconnected. You're playing apart from \<host> until the next stage.", "You leave the instance as soon as this stage allows it." |
| Player card | "Report", "Remove", "Report \<name> for:", "Griefing", "Cheating", "Name", "Offensive chat", "Other", "Remove \<name> from your instance? They can't rejoin it for a while.", "Report sent. Thank you.", "You can't send more reports today.", "Couldn't send the report. Try again later.", "\<name> is not available." |
| End | 19.5.5, "The instance has ended.", "Back on your own story, at your own level \<m>." (lowered until then), "Server restart in \<s> s." |
| Leaving | "Leave \<host>'s instance? You return to your lobby.", "End the instance for everyone?", "Your guests will return to their lobbies." |
| The gate | "Connection lost. Try the gate again in a moment." |

Each event has one toast, the world's (WORLD_NOTICE): a JOIN or LEAVE of the
stage group shows none of its own. The host's leave says "\<host> left. The
instance ends."; the "\<host> left." right after it is not shown. A decision's
notice without names says "the group".

#### 19.5.7 Controls

| Where | Pad | Keyboard |
| --- | --- | --- |
| Online screens of the title | D-pad, A, B; the on-screen keyboard for text | arrows, Enter, Esc, typing |
| Online menu (the F1 menu's *Online* tab) | View / Back opens and closes it; LB / RB switch pages; D-pad; A selects; B back or close | F1, arrows, Enter, Esc, Tab |
| Prompt | D-pad or stick up / down chooses a row, left / right the visibility on *New instance*; A chooses; X details; B back | arrows, Enter, Backspace (no key for X) |
| Loading screen's question | A, B | Enter, Backspace |
| Go-along notice (19.30.6) | nothing while it only shows; View / Back opens the *Instance* page with the offer focused once the notice has been on screen for half a second | F1, arrows, Enter, Esc |
| Player card | A on a row that names a player | Enter |

While the F1 menu or the prompt is open the game gets neutral pads, so LB, RB, X
and Y reach no game button there; in a field nothing pauses, the player's
Digimon stands where it is and can be hit. The go-along notice is no overlay: it
takes no input. Outside these overlays every pad button stays the game's.

### 19.6 Instance lifecycle

How an instance begins, who belongs to it and how it ends, as far as a client
sees it. 19.6.9 has the events in one table; the engine's work is the way home
(19.6.5) and the engine left behind (19.6.10).

#### 19.6.1 Creation

*Kept with the server project; the client needs only:*

- BARRIER_OK with the decision NEW tells every member of the arriving group the
  instance (`wid`), the host's member id, the visibility, the settings (19.8.7)
  and how they came in (`arrival`: a new instance, an automatic join, a
  co-arrival, a guest's new stage group), which chooses the toast (19.5.6).
  INSTANCE_INFO follows with the members.
- The engines of one arriving group always restore the load snapshot of the
  group's base (3.4), so the story and settings in every engine are those of
  that snapshot.
- The instance's area is the area of the stage its host entered (19.30.2) and
  stays for the instance's life.

#### 19.6.2 Visibility

*Public*, *Friends* or *Private*. The rules of who may enter are the server's;
the client needs only:

- The host changes it at any time with INSTANCE_OP *visibility*
  (`Session::set_visibility`), from the *Instance* page. Every member is told by
  WORLD_NOTICE and sees the new value in INSTANCE_INFO. Members already inside
  stay.
- A change binds this instance only, and so does the choice at *New instance* in
  the prompt. The default is the player's own setting (*Default visibility* in
  the Online settings or on the website); it is *Public* until they change it.

#### 19.6.3 Travel inside the instance (question 32)

- Members of an instance are never prompted at a barrier inside it, and a
  barrier inside it never leads into another instance.
- The exit port (5.2), the gate disc, *Give up*, story and boss mats and every
  other rule of 5 stay. A stage group without the host plays on the host's
  story.
- When a stage group goes home (an exit into a hub stage, the gate disc, a game
  over, *Give up*), its guests are home; if the host is among them, the instance
  ends (19.6.5).
- The side rule (6.7, `exit_leavers`): the defeated travel with the living. When
  the last living member of a stage group takes an exit, the defeated go along.
- *Go along* and *Go to \<member>* inside the own instance depart straight to
  their target by GO (19.9.6, 19.30.7).

#### 19.6.4 A guest leaves

Through an exit into a hub stage, the gate disc, *Give up* while defeated,
*Leave instance*, quitting, a removal or a connection lost for too long.

*Leave instance* is INTENT kind 3: the server answers with a stamped HOME for
the own slot. While the INTENT cannot go (a barrier, a load, a catch-up, an
engine that plays on apart from its instance after a reconnect) the session
keeps the wish and sends it as soon as it can: "You leave the instance as soon
as this stage allows it." (`Session::leave_instance`, `leave_pending`). At home
the own story comes back (19.8.3).

#### 19.6.5 The end and HOME

An instance ends when its host goes home, quits, is defeated or does not come
back, when a moderator ends it, when its last member leaves or when the server
stops. An exit into another field, dungeon or boss stage is travel inside the
instance. A dungeon's last exit after its boss and a boss stage's exit lead into
the lobby, so a host who takes one ends the instance; the exit prompt says so
(19.5.4).

**What a client sees at the end:** WORLD_NOTICE *ended* with a reason (19.18),
then HOME for every present slot of its stage group about three seconds later.

**HOME** is a tick event: a slot mask and a reason (1 leave, 2 ended, 3 removed,
4 staff). In a stage group that a lone member leads it takes JOIN's path (6.6):
JOIN_REQ of the kind *home* (its slot byte holds the mask), the leader answers
with JOIN_AT(J), and the record of tick J carries the event.

On every engine of the stage group, at the first membership-safe step at or
after its tick, exactly the slots of the mask take the **home departure**
(`Engine::online_home`): the gate disc's records without SYSsetGateStage (the
windows closed, SQ_EXIT, the fade, NEXTSTAGE stagML11 point 3).

- Every present slot in the mask: the original group move.
- Part of them: a fork of its own kind, `ForkKind::home`, in which **exactly the
  mask leaves, defeated or not**. The gate disc's own fork cannot serve:
  `Engine::online_split`'s side rule would turn HOME for a defeated guest into
  no departure at all, and HOME for the last living member into a move of every
  defeated one. HOME is a decision about accounts, so the side rule does not
  apply to it.
- It is applied before a step, like a give-up, so its recorded side is one frame
  later than an exit's (6.7).
- A member's own window or talk closes as the gate disc closes it.

**Only defeated players left after a HOME.** Such a stage group runs the
original game over. Measured with `dw4_world_probe DATA homeover`
(`tools/world_probe.cpp`, headless, a dungeon floor, one to three players): the
game over's script (`end_g_000bcaps.lua`, which the bit capsules run while no
player model is generated) starts one update after the HOME that removes the
last living model, or 91 frames after the last defeat's SQ_ERAS when HOME came
during the death sequence, as it does without a HOME; its NEXTSTAGE stagML11
follows 374-402 frames later, as offline (383).

- **Every one of these barriers has the alive mask 0.** BARRIER carries the
  alive and the present mask (`Session::park`, `EngineLink::alive_mask`), and a
  barrier with no living present slot is a game over whatever stage it names.
- One case names another stage: a defeated player who lies on an exit mat when
  HOME removes the living ones gets that mat's stage change prompt (a solo copy
  runs the original prompt, not the exit port), so the barrier names the field.
  Its alive mask is 0 all the same.
- A *Give up* gives the same barrier, but in a copy of its own that the fork
  lists name.

HOME also carries out a removal, a guest's *Leave instance* and a moderator's
end. EXP, items and Bits stay with every member; the save at the stage change
uploads them.

#### 19.6.6 Removal (question 34)

The host can remove a member (INSTANCE_OP *remove*, `Session::remove_member`),
from the player card. The removed player reads "You were removed from \<host>'s
instance." and goes home by HOME like anyone, wherever they are: playing,
loading or waiting at a barrier (then the barrier is answered with a DISSOLVE
and a redirect home, 19.8.3). They cannot rejoin that instance for a while.

What a client must not assume: that it keeps a place in the instance until its
engine is home. From the removal on its story owner is its own again (19.8.4),
and story values the field still makes are refused.

#### 19.6.7 The host's connection loss (Q8)

What the members' clients see and do:

- WORLD_NOTICE *host away* with the seconds left, repeated every few seconds:
  the running line "\<host> lost the connection. Waiting for \<host>... 52 s"
  (`Overlay::status`), counted down on the own clock. The host's slot plays
  neutral pads: the Digimon stands still and can be hit.
- Barriers inside the instance go on without the host.
- Story values that guests make meanwhile are answered as *held*: the client
  keeps them, the confirmed story brings them once they count (19.8.5).
- *Host back*: "\<host> is back." Otherwise the instance ends, "\<host> did not
  come back. The instance ends."

What the host's own client does: reconnect with a new ticket and RESUME. Back in
time it runs the missed ticks at once without pictures and plays on. When the
stage group went on without it, it plays on apart (19.15); when the instance is
gone, it goes home by itself (19.6.10).

#### 19.6.8 Desync

6.9 holds inside the instance: a member that cannot be repaired in time
continues alone as a stage group of its own of the same instance, on the host's
story. The others read "\<name> plays apart for now."; both meet again when a
stage change brings them to the same stage.

#### 19.6.9 Events at a glance

| Event | Engines | Players see |
| --- | --- | --- |
| A member takes an exit to another field | an exit per member (5.2), a barrier inside the instance | "\<name> went to Station X." |
| A member goes from a field into a dungeon | the same | the go-along notice (19.30.6) |
| A member goes along | GO: the exit port's departure for the GO slots of one step (`ForkKind::go`) | "Going along when \<host>'s floor is ready...", "Joining \<host>...", "\<name> joined." |
| A guest goes home (an exit into a hub stage, the gate disc, a game over) | the original departure | "\<name> left." |
| *Leave instance* | HOME for the slot (`ForkKind::home`) | "\<name> left." |
| The host goes home | HOME for all | "\<host> left. The instance ends." |
| The host's connection is lost | neutral pads for the host's slot | the countdown |
| The host does not come back | HOME for all | "\<host> did not come back. The instance ends." |
| The host is defeated | HOME for all | "\<host> was defeated. The instance ends." |
| Removal | HOME for the slot | "You were removed from \<host>'s instance." |
| A moderator ends it | HOME for all | "A moderator ended this instance." |
| A planned server stop | CLOSE *stopping*: the session reconnects; an engine in a field takes the home departure itself (19.6.10) | "Server restart in \<s> s." before it; after it "The server restarted. Back on your own story.", or "The instance has ended." when the new server gave the member the same id |
| The server is gone without a word | the same | the same |

#### 19.6.10 Lost instances: the local way home

An engine can end up in a field whose instance the server no longer knows: the
server restarted (it knows no instances then and numbers its members anew), the
instance ended while the client was away, a host came back too late.

- **How the client knows:** WELCOME names another `wid` than the engine's
  instance, or WORLD_NOTICE *ended* comes while the engine plays on apart from
  it (`Session::on_welcome`, `Session::going_home`).
- **What it does:** at the next membership-safe step it takes the home departure
  itself, `Engine::online_depart_home()`. That is allowed only for a solo engine
  whose instance the server does not know: nobody else replays such an engine,
  so the local departure is as safe as at home. The other players of the former
  stage group are removed first.
- **Whose story:** the old owner key is worthless (a restarted server may give
  the same number to somebody else), so an engine on another's story sends no
  STORY until a BARRIER_OK names the next visit's owner. An engine on its own
  story keeps it under its new key.
- The barrier into stagML11 is answered with a DISSOLVE and the own story
  (19.8.3). EXP, items and Bits stay.

### 19.7 Arrivals: matching and the prompt

A player who comes from home is asked where to go when there is a choice. The
server finds the choices; the client asks (19.7.3-19.7.5) and copes with an
answer that comes too late (19.7.7). The messages are PLAN, OPTIONS and CHOICE
(19.18).

#### 19.7.1 When

A fresh arrival (from home) into a field or a dungeon is asked, when the server
names at least one instance the arriving players may choose. It names those of
the arrival stage's area (19.30.3). With nothing to choose there is no prompt:
the press goes out, and the answer is a new instance with the player's default
visibility.

Two forms:

- **the gate form** (19.7.4): the engine pauses at the lobby's gate prompt after
  A and before the departure, so *Back* costs nothing;
- **the loading-screen form** (19.7.5): for every other fresh arrival (a story
  mat, a build without the gate form, a late census, a group). The answer comes
  before BARRIER_OK, *Back* leads home.

#### 19.7.2 Who sees what: Visible() and the candidates

Which instances a player is shown is decided by the server: the function
`Visible()` that older comments name lives there. *Kept with the server project;
the client needs only:*

- It shows the rows of OPTIONS exactly as they come: at most 8, in the order
  given, plus its own *New instance* row. It hides, adds, sorts and computes
  nothing.
- *Public* means that everybody may see and join the instance, *Friends* that
  the host's friends may, *Private* that nobody sees it (party members and the
  exceptions are in [PLAYER_GUIDE.md](PLAYER_GUIDE.md)).
- Each row has a state. Selectable: *joinable*, *boss fight* (a question
  follows), *loading*, *arriving* ("Arriving now"). Greyed with their word:
  *host away* ("Host reconnecting"), *full*, *plays apart (quest)*, *story not here
  yet*, *too long to catch up*. A greyed row may be marked but not chosen.
- A row can be gone, full or closed by the time the player presses A: 19.7.7.

#### 19.7.3 Order and preselection (Q13, decision 40)

- The order is the server's: party members first, then friends' instances, then
  the other public ones, each group with instances that have players at the
  arrival stage first.
- OPTIONS names the preselected row (`preselected`; 0xFF: *New instance*). The
  cursor starts there.
- **A refresh** (OPTIONS with flag 1, at most once a second while the prompt is
  open, on changes only) never moves a cursor the player has moved away from its
  instance: it follows that instance to its new row, or stays on *New instance*;
  a cursor the player has not moved takes the new preselection
  (`Session::open_prompt`).
- A refresh with a notice names what happened to the row the player chose; the
  line stays until a row can be chosen again or the prompt closes.

#### 19.7.4 The gate form (Q13: standing at the gate)

**Which places of a lobby lead out.** Only two scripts lead from a lobby into a
field, both in stagML11 (a census of the disc's scripts, kept in
`include/dw4/engine/online_departure.hpp`):

- the gate `mate00` (its selection script `i_zzstchgcur`, SELECTCTRL): the
  chosen row's stage. After a quest was started at a quest board (flag 409) the
  same gate offers one row, stag0401 point 3;
- the return mat `mate02` (`i_zzstchgwn`): the last Security Gate stage,
  SYSgetGateStage.

Every other mat of the hub stages (the shops, the Digi-Lab, the colosseum, the
story mats inside the lobby) leads into another hub stage and gets no prompt.

**The engine's part** (`src/engine/online_departure.cpp`):
`Engine::pending_departure_choice(own_slot)` names, before a step, the stage and
the generate point that an A in the coming step would leave for, with the
purpose (gate, return mat), the menu, its row and the *back point* (19.7.5). It
reads the open menus of `SelectCtrlManager` that take this slot's input, and in
the demo work that waits on the menu the case of the marked row (SETGENERATEPOS,
NEXTSTAGE). It is a pure read and returns nothing outside a hub stage, while a
stage loads or is pending, on a row the menu refuses, and for a target that is
itself a hub stage.

**The hold** (`Session::gate_filter`, `src/game/online/session_prompt.cpp`). The
PC layer asks the session on the own player's A edge:

1. A departure is pending and the stage is not a hub stage: the press is kept,
   the game's pads are neutral for as long as the overlay lives, and PLAN goes
   out (stage, point, context value, purpose gate or return mat, a plan id;
   plans at least one second apart). The world stands still behind the frozen
   menu: the lobby is a solo instance and nothing else waits for it.
2. OPTIONS with nothing to choose, OPTIONS with flag 2 *starting* (players who
   arrive together, 19.7.6), or no answer within one second of the PLAN
   (`SessionConfig::plan_wait`): the held press goes out at once. Without a
   prompt a gate use costs one round trip.
3. OPTIONS with rows: the overlay opens over the frozen game.
4. The answer, one for each plan: *A* sends CHOICE and lets the held press
   through in the next step; the engine goes on with SYSsetGateStage, the fade
   and the NEXTSTAGE of the original, and its BARRIER names the plan. *B*
   closes the overlay; the held press becomes a B, which is the menu's own
   cancel. X shows details, Left and Right the visibility on the *New
   instance* row.

The hold ends without a choice when the menu closed for another reason (the
CHOICE that withdraws the plan is sent), and when the connection is lost: the
menu closes, the held press is dropped, and the toast "Connection lost. Try the
gate again in a moment." says why. A held departure is dropped rather than
delayed: the reconnect may land in a field and the arrow may have moved
meanwhile.

A client build without the hook sends the press as always and gets the
loading-screen form; `DW4_ONLINE_TEST_GATE_FORM=0` does the same in a test.

Why it is safe: the hold lives in the PC layer and the session and only decides
when the own pad reaches a solo engine. No game code is changed and nothing in
the simulation waits; only the online session asks the engine for a departure.

**Measured** (`dw4_world_probe DATA census`): the hook's stage and point are
those of the NEXTSTAGE that follows for 12 of 12 destinations; between the A and
the NEXTSTAGE pass 224 frames at the gate and 211 at the return mat (3.7 and 3.5
seconds). That stretch covers the answer's way to the server, so choosing here
never delays the load behind it.

#### 19.7.5 The loading-screen form

- BARRIER_WAIT with reason 5 (a choice is needed) and then OPTIONS (`plan` 0,
  the group's barrier by inst and visit) go to the members of the arriving
  group. The five-second fallback of a solo leader (3.4) is off while the prompt
  is open.
- The overlay stands on the loading picture; *Back* reads "Back to the lobby".
- **A** sends CHOICE with the choice (join, new or travel) and the visibility:
  the barrier is decided. In a group every member may choose; the first valid
  choice counts, and the others read who chose.
- **B** sends CHOICE back with a **back point**: the point of the place the
  departure came from (gate 1, return mat 3), when the engine named that
  departure within the last 60 seconds (`DepartureChoice::back_point`);
  otherwise 0xFF, the default (stagML11, point 3, where every return from a
  field lands). The answer is a DISSOLVE with a redirect (19.8.3): the lobby
  loads instead of the field, and the player stands at the gate or at the mat
  instead of at the entry of a return from a field.
- There is no timeout. The connection's end closes the prompt and the arrival is
  gone (`Session::prompt_lost`); after the reconnect the client sends its
  BARRIER again and a new OPTIONS opens the prompt again. Any choice while the
  connection is down does nothing.
- An OPTIONS the client cannot use (a field it does not know, no rows at all) is
  answered with *New instance* and the player's default visibility, so an
  arrival never waits behind a prompt nobody can see.

`DW4_ONLINE_AUTOCHOICE` answers both forms in a scripted run (19.24).

#### 19.7.6 Co-arrival (answer 21)

Players who leave their lobbies for the same stage within a few seconds of each
other can arrive together. When, and whether their settings of visibility let
them, is the server's decision; the client needs only:

- The answer is a BARRIER_OK with the decision CO_ARRIVE, the slot map and the
  co-arrivals' carry blobs (3.4), `arrival` 3 and the names; the settings and
  the story are the host's, one of the arriving players.
- The toasts: "You joined \<name>." for the others' names, and for a guest "You
  arrived together with \<host>: you're a guest in \<host>'s story."
- Members of one stage group who leave through the same barrier always arrive
  together: they share the way.
- While an arrival is grouped or decided no prompt opens, and an open prompt
  closes.

#### 19.7.7 The choice and the races

A choice can come too late. What the client gets, and shows:

| Outcome | What the client gets |
| --- | --- |
| The instance can take the player at the entrance | BARRIER_OK JOIN: the group's running stage (6.5, 6.6) |
| Its players are elsewhere in the area | BARRIER_OK NEW as a guest: an own stage group of that instance, on the host's story (19.30.4) |
| A boss fight holds the join | the question "wait" or "alone" of 19.35; *alone* starts the player's own instance |
| The group is loading or full at that moment | a wait of a few seconds, then the JOIN, or NEW inside the instance |
| Full, over, no longer open to the player | a refreshed prompt with the notice (19.5.6) |
| *New instance* | NEW with the chosen visibility |
| No answer within the short wait | NEW with the player's default visibility |
| The client disconnects while the prompt is open | nothing was decided: the reconnect sends the BARRIER again |

### 19.8 Story only in the field

At home every member plays on their own story; in an instance everybody plays on
the host's. This section says which story and which settings an engine holds at
which moment, and how it changes from one to the other.

#### 19.8.1 Keepers

*Kept with the server project; the client needs only:* the server holds the
confirmed story of every member and hands it out by *owner key*. The session
keeps two of them apart: the member's own (`own_confirmed_`) and the current
visit's (`confirmed_`, `Session::story_owner`), which in an instance is the
host's.

#### 19.8.2 Which story an engine holds

| Moment | Story in the engine |
| --- | --- |
| Home | the own one: the character's story and what the player made since |
| A fresh arrival with *New instance* | stays the own one: the member is the host |
| A fresh arrival into another's instance (JOIN) | replaced by the load snapshot: the host's |
| A guest who starts the instance's first stage group in that stage (NEW) | the host's by a *replace* at BARRIER_OK (19.30.4) |
| A travel to the host (19.9) | replaced by the restore: the host's |
| Co-arrival | the base's snapshot, or the host's by the same replace when somebody else is the base |
| A step inside the instance | the values every engine of the stage group made (8.3) plus what BARRIER_OK's merge brings |
| The return home (DISSOLVE) | the own one by a *replace* (19.8.3) |

A stage group's engines agree on the story at every tick, because everything
above happens at tick 0 of a stage group from the same bytes.

#### 19.8.3 The return home (a new engine path)

The merge of 8.2 only adds: phase = max, flags OR, folders max. After a visit to
an instance that stands further, the member's engine would keep the host's
flags. So BARRIER_OK's DISSOLVE carries the member's own confirmed story with
the mode **replace** (`StoryMode::replace`).

The load step then does, in this order:

1. what every DISSOLVE does: the others despawned, the own player to slot 0
   alone, all personal values, the view slot, the fallback (7.3); boxes opened
   in the field stay personal;
2. a guest's own last dungeon back in place of the host's (3.7);
3. the **story subset replaced**, not merged: every story flag of
   `include/dw4/engine/online_story.hpp` (phase one-hot, the persistent flags
   with 503, the difficulty copies), the folder's K0-K10 and COUNTER 1 and 7
   take the own confirmed story's values;
4. the modes and cheats of the global state become the member's own again
   (19.8.7), as far as the stage load at the parked barrier has not already
   needed them: those are set back at the park, before the module reload.

The maps are written directly, not through the original setters, so no port
event is emitted and no achievement comes from it; the story clock was the
member's anyway (`PersonalSession`). Item boxes already stay personal at a
DISSOLVE.

**A redirect** (`Engine::redirect_pending_stage(stage, point)`): BARRIER_OK's
stage may differ from the one the barrier announced when the decision is a
DISSOLVE. The engine then loads the stage and point of BARRIER_OK. It is allowed
only while a barrier is parked between BARRIER_OK and the load step, and only
from the online load path. It is used

- when a player presses *Back* on the loading-screen form, or is removed or
  their instance ends while they are parked at a barrier: home instead of the
  field;
- for a guest whose barrier leads into the briefing room stagML02: their own
  story may never have reached it, so they land in stagML11 point 3.

BARRIER_OK of a NEW or a CO_ARRIVE never redirects. The fallback snapshot of a
moderator's JOIN may: such a transfer first leaves by HOME, and its fallback
loads the JOIN's own field and point, never the lobby with another world's story
and settings (protocol 57).

**Where it applies, and the point.** The redirect is applied before the module
reload: from `EngineLink::on_barrier_ok` while the engine is still on its own
stage, else at the top of `apply_barrier`. It replaces the pending stage *and*
the pending generate point (`PlayerPointManager`), which the NEXTSTAGE stored
and the generate records after the load read. No zone remap runs: the server
names a real stage. Measured (`dw4_world_probe DATA redirect`): a natural
arrival at stagML11 point 3 and a redirected one from an announced stag0101 have
a canonical snapshot equal byte for byte (16,667-16,668 bytes in all cases,
solo, a guest's return and part of a home fork) and equal net fingerprints for
the whole generation and 3,977-3,978 further frames. Setting the stage alone,
without the point, differs from byte 7,185 on: the player stands at the wrong
point.

#### 19.8.4 Pending sets and the owner key

- Story values have an **owner key**: the member whose story it is, and the box
  they come from (WELCOME names the own one). In an instance that is the host,
  at home the member.
- The client's confirmed story and its pending lines follow the owner key of the
  visit: every BARRIER_OK names it, a barrier with another owner starts the
  confirmed story anew from that BARRIER_OK's blob.
- STORY names inst and visit as before and in addition the owner key. A set for
  an owner the visit does not run on is refused with reason 12 *owner*; the
  client does not send that value again before the next barrier.
- The client sends what is pending before every BARRIER, so the last values of a
  field go out under their owner before the return home.

#### 19.8.5 Guests' progress and the host away

- What guests make in the host's world goes up with the host's owner key and
  counts for the host's story. Whether and when it counts is the server's
  answer: it can be accepted, held or refused (STORY_ACK).
- *Held*: the client keeps the value and marks nothing as refused; the confirmed
  story brings it once it counts. This happens above all while the host is away.
- After the instance ended nothing more counts for the host.
- *Queued*: earned and due later; not sent again before the next barrier.
- No guest finishes a chapter in the host's place: the phase steps happen in the
  hub stages only (stagML02, stagML11, the title and the Q15 load), which are
  every member's own.
- When the host comes home, the story kept for the host's account holds
  everything that counted. That covers values made in stages the host never saw.

#### 19.8.6 Same story point (Q6)

- The badge "Same story point" in the prompt, on the friends page and on a
  player's card is the server's word (`OptionRow::same_story_point`). The client
  compares no stories.
- When the own story takes over field progress made in somebody else's world,
  the member gets the notice "Shared story progress saved to your story." and,
  on the own story, a STORY_ACK whose blob the next merge brings into the lobby.

#### 19.8.7 The host's settings

Every one of these settings is a setting of the stage group, so in an instance
the host's count. When the engine reads them:

| Setting | Read |
| --- | --- |
| difficulty | at the start of each stage load, and by scripts |
| `camera_mode`, `light_mode` | at each stage load |
| `fast_loading` (no setting online since 0.3.0, below) | latched into the load's timeline at `begin_stage_load`; changing it later in a load does nothing |
| the randomizer's seed and enemies | at every load and generation |
| zones | at NEXTSTAGE, before the barrier |
| drops | at every drop and every special chest |

- They are in the snapshot (difficulty flags, modes, `Cheats::fast_loading`, the
  randomizer), so a guest's engine takes them with the restore. The restore path
  keeps the snapshot's cheat values; it never applies the member's own again.
  They count only when the host starts an instance, and they come from the
  account's Online settings page.
- **For a guest who starts a stage group (NEW)** the host's modes and cheats are
  set in `EngineLink::on_barrier_ok`, before the module reload of the parked
  stage; after it the settings would come one stage late (19.30.4).
- **At home every setting is the member's own again.** They are set back at the
  parked barrier of the way home, before the module reload of the lobby; the
  session holds the member's own values.
- Which difficulties a player may choose follows the box, as in the original:
  the title's own dialog shows when a character with clears logs in (after one
  clear *Hard*, after two *Very Hard*); that is the difficulty of the own lobby
  and of instances one hosts. A guest gets the host's difficulty for the visit.
- Drops are never shuffled online since protocol 59: the randomizer's *item
  drops* applies to offline and LAN games.
- **No randomizer online since 0.4.0.** An instance's host sends seed 0 and the
  menus have no switch for it. With several characters per account it belongs
  to a character: a later release offers it when a new Digimon is made. A
  guest still takes the seed and modes of the settings block as they are, so
  it never plays anything else than its host.
- **Fast loading is always on online since 0.3.0.** Its length counts in ticks,
  so every member of an instance must load alike. Until 0.2.10 it was a setting
  of the host, and the F1 menu wrote the player's offline choice into the
  running online engine: that machine's next common load differed from the
  others' at its first tick, and a resync had to put it right. Now
  `engine::online_cheats` switches it on: in `Engine::set_online`, at the start
  of every online step and in a restore, always before a load latches it. So no
  saved preference, no settings block and no menu decides it.
  - The menus' choices reach a running engine only offline
    (`apply_own_gameplay`, `game_main.cpp`). LAN play has no online rules and
    keeps the host's choice.
  - The layouts stay: the byte in the settings block is written as 1 and not
    read, the text of the settings hash ends in `fast=1`, and the calls of 19.19
    name `fastLoading` as true.

#### 19.8.8 Quests (question 35)

- The quest in play and its own step are the session context (3.7). Only equal
  contexts meet, so everybody in a stage group is on the same quest, or nobody
  is on one.
- **Said before the trip (0.3.2).** The gate form lists an instance with a
  friend or a party member in it that a quest keeps apart, greyed: "Plays apart
  (quest)", with "Quest: \<name>" in place of the story label (", further on" or
  ", not as far" when both are on the same quest). A stranger's is not listed.
  With nobody at the arrival's stage the host's own stage group counts as well as
  the context the instance began with: two at the same step meet although the
  host's instance began before it.
  Where no gate form opens the loading screen says it: "\<name> is on a quest;
  you play this stage on your own.", or for a member on a quest "You are on a
  quest, and \<name> is not at the same point of it; you play this stage on your
  own."
- At home the member's own story returns, its own quest state included.
- Undead Yard (0.5.0): the instance records kills by slot in COUNTER 3 to
  6. At DISSOLVE into stagML11 the engine folds those into slot 0 for each
  eligible character. The original treasure02.lua sees only joined slots
  and decides the reward at the Digi-Elf. The member must have taken the
  quest on the same difficulty. Following into a visit without taking it
  does not grant the host's quest. The link keeps the own board alongside
  the own dungeon until the return, across the host's snapshot. A pending
  hand-in and an unrelated quest stay with their owner. A wipe still ends
  the participating member's quest. Other board quests keep their rules.

#### 19.8.9 Rewards, quest boards, achievements, uploads

- **Rewards.** The quest line's first rewards and the keychain are set only in
  the hub stages stagML11-13, which always run the member's own story, so they
  are per box by construction.
- **Quest boards** use the member's own tiers, in a party too: every board is in
  a hub stage, and a hub stage is always home. Nobody stands at a foreign board.
- **Achievements.** A borrowed story gives none; "was there" events come from
  live steps; story challenges count only on the member's own story, at home or
  as the host (11). An engine that still plays on another's story without a seat
  there (a removed member until their HOME, a late reconnect until the way home)
  is that instance's guest, not at home.
- **Uploads** carry the character. The story travels by STORY and STORY_ACK
  only; the card's own story bytes (`CharacterSync`) are always the member's
  own, since the save room is a hub stage.

#### 19.8.10 What carries over from rounds 59, G and D

| Item | Now |
| --- | --- |
| `await_hello` before the character load, the character select's new-character rule | kept: WELCOME and the own story come first (8.5) |
| 503 as story with its stag0001 exception, the reason *queued* | kept (8.3, 8.8) |
| The Call Digimon shop closed online, the Game Start's hold | kept, for the own story |
| The own story bytes in `CharacterSync` | kept as a net |
| "Playing on \<owner>'s story" | became "You're a guest in \<host>'s story (...)" at the join |
| The room decides the difficulty | gone: the box's own difficulty and the original's dialog (19.8.7) |
| The owner's absence and the dropped sets of the rooms | gone: a new account's home starts at zero, and the host is in its instance or in its grace |

### 19.9 Travel: joins next to the host (release 0.2.6, as built)

*Go to \<host>* in the prompt (19.35) puts the player next to the host, wherever
the host is in the instance, instead of at the entrance they walked into.

#### 19.9.1 How a travel starts

- From the prompt's second step, *Go to \<host>* (19.35; CHOICE 4), at the lobby
  gate, on the loading screen or at the start of the session's first field.
- From the party: *Follow party members* and *Join \<member>* (19.36), and the
  exact arrival of *Go along* inside the own instance (19.9.6, 19.30.7).
- A travel is an ordinary barrier with an ordinary fallback: the client leaves
  its stage, loads the stage it walked to and restores the host's group over it.

**What the second step's word means** (OPTIONS, `travel`): 0 Go to is possible,
1 a boss fight (waits), 2 the host is reconnecting (waits), 3 busy (waits), 4
another quest or a dungeon's later floor, 5 too long to catch up, 6 in a hub or save room. The game shows
the words of 19.35; the picture may be a moment old, so the real answer is the
barrier's.

#### 19.9.2 The relay's decision, its holds and the walk-in fallback

*Kept with the server project; the client needs only:*

- While a travel waits (the host at a barrier, a load, a boss, a window or a
  scene, a catch-up's snapshot) BARRIER_WAIT names a reason, the names and the
  seconds, and the client shows them. The wait has an end. B on the loading
  screen goes back to the lobby.
- **The walk-in is always the fallback.** A travel that cannot end next to the
  host ends in the stage the player walked into, as a guest of the same
  instance, or home, and never on a story that is not the instance's.
- BARRIER_OK carries a notice and names: "You entered at \<stage>." when the
  host could not be reached (*went alone*), "\<host> was busy; you entered at
  \<stage>." when a hold ran out (*hold expired*).
- An explicit *Go to* can come back as a refreshed prompt with a line when the
  instance is over, full or no longer open.
- The joiner's own load stays the stage it walked into. A restore always builds
  a fresh engine from the snapshot, so the load of another stage before it
  leaves no trace.

#### 19.9.3 Spawning next to a slot (the engine, JT1)

JOIN carries `spawn`: 0-3 for a slot (the host), 0xFF for the entrance;
0x80-0x83 since protocol 57 for a moderator's transfer, where the same slot rule
applies and no walk-in comes instead. All of it is engine code in every member's
engine, computed from its own state, so every machine does the same:
`Engine::online_join_player(slot, carry, entrance_point, spawn)`,
`src/engine/online_travel.cpp`, `Engine::join_spawn_ready`.

**Ready** (`join_spawn_ready`): a slot that is present and not leaving, with its
model there, HP above 0, on the ground and neither rising nor falling in a jump,
under its own control (no warp, no scripted move) and in no own scene (a talk, a
recorder). An own status window is fine: the figure stands.

**The anchor** (`join_anchor`): the slot `spawn` names when it is ready, else
the lowest ready slot, else none: the entrance point. A defeated host is no
anchor.

**The hold.** While no slot is ready the JOIN waits (`join_spawn_waits`), at
most `kJoinSpawnWaitTicks` 180 ticks (three seconds) after its stamped tick;
then it applies with whatever anchor there is, else at the entrance point. The
membership events behind it wait in order. Nothing new enters the snapshot or
the tick state: the hold is a function of the logged events and the state.

**The spot** (`place_next_to`), at the distance d = `join_spacing()`: the
stage's own spacing of its four players, from entrance group 0 the distance
between its first point and the nearest other one (fields 10.6-17.5, dungeon
floors 7, boss arenas 20), clamped to 4-20, and 10 without points. The
candidates are behind the anchor, on either side and in front of it, from its
facing axes. The first good one counts:

- the way there from the anchor is free of walls (the anchor's own collision
  cylinder, `check_wall` in steps);
- the ground there is within d/2 of the anchor's height (`check_land`);
- no other player stands within d/2;
- it is not inside a mat box the anchor is not on (exits, pits, event triggers;
  grown by the joiner's half-width).

With none the joiner stands on the anchor's exact spot (a narrow ledge, a moving
platform). The joiner faces the way the anchor faces; then GENERATE with that
matrix, SQ_ENTR, the panels and the floor maps' cursors as for any join (6.6).
The camera is the joiner's own box camera at the spawn (4.1).

**Determinism.** Every machine of the stage group, and the joiner replaying to
the JOIN, takes the same decisions from the event, the tick and the shared
state: plain float adds, multiplies and divides, one correctly rounded
`sim::hypot`, no trigonometry, the stage collision's own queries, under the
step's `MxcsrGuard`.

**No boss lock.** A boss fight is joinable like any stage: a travel lands next
to the host in the fight. A player who walks onto a boss's floor while the fight
runs starts at the floor's entrance point and waits outside the closed arena
door until the fight ends, as in the original; the boss's end scene moves every
present player into the arena. Nothing sets the lock in a game
(`Engine::set_boss_lock` has no caller): `OnlineRules::boss_lock`, STATE's flag
4, the *boss fight* words and the boss question stay in the code and in the
layouts, tested with a set flag only.

**A host on a dungeon's later floor reads "on a later floor".** *Go to* reaches
a field or a dungeon's first floor; for a host on a later floor the relay
answers state 4, and the game's word says why (the row itself can be entered and
the host's stage is a later floor). *Enter at* and the go-along (19.30) lead
there. Up to 0.3.1 this came from COUNTER 2 in the context and read "(other
quest)".

#### 19.9.4 Races

| Situation | What happens |
| --- | --- |
| The host jumps, falls, talks, reads a recorder, has no control | the JOIN waits up to three seconds for a ready member: next to the host, else next to the lowest ready member of that stage, else at its entrance point |
| The host's stage group loads, plays a shared scene, takes a door | *busy*: the travel waits, then walks in ("\<host> was busy; you entered at ...") |
| The host is at a barrier or at home meanwhile | the travel waits for the host's next stage group, or walks in |
| The host fights a boss | joinable as any stage (19.9.3); *busy* during the boss's intro, a shared scene |
| The host's connection is lost | the travel waits, then walks in |
| Full, or not open any more | the refreshed prompt with the reason (19.7.3), the other rows stay |
| The instance ended | "Couldn't join \<host>: the instance has ended." in the refreshed prompt |
| The host moves on while the joiner loads | the JOIN follows the stage group as any join does and arrives with it at the new stage's entrance |
| Every member there defeated | *busy* while nobody lives, then the walk-in: there are no rescue joins |

#### 19.9.5 Timing and tests

A travel costs the walk-in's load plus the restore of the target's stage and the
catch-up; the player sees "Joining \<host>...".

With the checkpoint join of 6.13 the catch-up behind it takes under a second at
any visit length.

*Tests:* `dw4_online_tests` `travel_joins` (two engines from one snapshot apply
the same JOIN and have equal hashes; a wall behind the host, no candidate, the
host in the air held until they stand, 180 ticks to the entrance, a defeated
host) and `cross_stage_restore` (a restore of stage B after a load of stage A
has the hash of an engine that loaded B); `online_wire_tests` (JOIN's spawn
byte, OPTIONS' `travel`); `online_session_tests` (the second step, CHOICE 4).
The development trace names the hold and the result: `join waits ... waited=N`
once a second, `join applied ... anchor=K`.

#### 19.9.6 Travel inside the own instance (round 72)

Inside the instance nobody needs a seat, a prompt or a fallback: the member is a
guest already and holds the host's story.

- *Go along* and the party's way to a member of the same instance use GO
  (19.30.7): the departure starts where the member stands and leads straight to
  the target's stage; there the ordinary barrier inside the instance (19.6.3)
  joins the group.
- The joiner spawns at the entrance, or next to the member they followed
  (19.36).
- Members on their own way (an exit, a mat, the gate disc) are never moved.

### 19.10 The instance browser NPC (round I3)

A design, not built: a figure beside the lobby gate that opens a list of the
instances one may join, with *Join* next to the host. Until then the arrival
prompt lists the instances of the area a player walks into, and a party member
can be joined from the Party page (19.36).

### 19.11 Friends and blocks (round I2)

What the game does (`Online > Friends` at the title, `F1 > Online > Friends`
in play; the calls are in 19.19):

- A request goes to an exact account name; the other side accepts or declines.
  An own request can be withdrawn, a friend removed.
- The list shows who is online and where, as far as each friend shows it: the
  server filters it, and the client never fills a gap from anything else it
  knows. It is read again every ten seconds while the page is open.
- A friend's name tag is blue, and the arrival prompt marks a friend's
  instance.
- A block works both ways and is never told: an invite, whisper or request
  that cannot arrive always has the same answer, "\<name> is not available."
  The chat has `/block` and `/unblock`, the player card a button.

How the server keeps friends and blocks is kept with the server project.

### 19.12 Parties (release 0.2.6)

Up to four players with a leader (`session_party.cpp`). A party is not an
instance: it lives on when its members are in different places, and it is
presentation only; nothing of it reaches the simulation.

- **PARTY_OP** (client): invite (from the player card or with a typed name),
  accept, decline, leave, and for the leader promote and remove. The answers
  come as chat lines from the server.
- **PARTY_STATE** (server) replaces the client's whole state each time: the
  rows (name, stage, level, HP, who leads, who is connected) and the oldest
  open invite. One comes at every connect, an empty one too.
- An invite is open for 60 seconds: a notice names it, and the Party page has
  *Accept* (A) and *Decline* (B). An invite that cannot arrive answers
  "\<name> is not available."
- The own invites that are still open are listed on the Party page; the
  answers come in order, so the client knows which one an answer belongs to.
- The Party page (F1 > Online) shows the rows with *Join* (19.36), *Promote*
  and *Remove*; a small strip shows the party in play. Party members' name
  tags are green (MEMBER_INFO's relation, not this state).
- A player's own preference decides who may invite them (19.17.1).

Following the leader and joining a member is 19.36.

### 19.13 The lobby as a meeting place

In a hub stage the players in the same stage see each other as ghost figures
(12.1). Which of them the client hears about is the server's choice; the client
shows whoever it is sent presence for.

- **At most 30 figures**, the nearest ones; 32 weapon packages (12.1).
- Name tags carry the relation's colour (12). The friends' and the party's
  presence comes at the full rate, others may come at a lower one: the figures'
  interpolation (12.1) takes either.
- Nobody is shown in the shops' own UI stages, in the staff roll or at the
  title.
- In a field or a dungeon no ghost figure is drawn: members of the same stage
  group are players of the engine, members of the same instance in another stage
  group of the same stage show as name tags only.

**Known limit.** The lobby's own layout follows the player's story phase (doors,
NPCs, the Digi-Lab's way). A ghost comes from another player's lobby, so it may
walk through a door that is closed here.

**The cost, measured** in the game with a probe build (CMake option
`DW4_GHOST_PROBE`, never in a release: `DW4_PROBE_GHOSTS=N` places N figures of
all forms with weapons around the own player and prints the times;
`DW4_PROBE_GHOSTS_FULL=K` evaluates only the nearest K fully;
`DW4_PROBE_GHOSTS_MAX` lifts the cap):

- 30 figures cost about 0.40-0.45 ms per presented frame in all, 0.25-0.30 ms of
  it CPU time (poses 0.09-0.11 ms, traversal 0.13-0.16 ms), against a budget of
  1.5 ms at 144 Hz. Measured on one fast PC.
- Evaluating the farther figures at half the rate would save 0.03-0.04 ms: not
  built.

### 19.14 Staff (Q12)

What the client does; who may do what is kept with the server project.

- Staff names are gold in the chat and in the name tag. The client shows what
  the server tells it and never claims a role itself.
- **A change by staff in a running game** comes as the tick event STAFF, so
  that every machine of the stage group applies it in the same step
  (`Engine::run_staff_op`), at a moment when the slot can take it. The
  player's client answers STAFF_DONE with the result. In a hub stage, which
  has no sealed ticks, it comes as STAFF_OP instead. The applied ids are part
  of the simulation's state, so an id counts once, also after a join.
- **The next upload names the applied data operation ids** (`staffOps`, 9.1.6).
  Live commands such as `/spawn` and `/bestequip` have no merge id.
- Enemy stats in the Lexicon require the member's own MEMBER_INFO bit 16.
  The relay sends it privately after WELCOME for admins and testers and updates
  it on a live role change. The public staff tag grants no access.
- Auto-revive (staff op 20) is a live switch for an admin or tester playing alone.
  A selects off (0) or on (1). B, C and D are zero. Bits 4 to 7 of the God mask
  in snapshots hold auto-revive by slot. Both masks clear at home and on a second seat.
  Only unranked boss practice can use it in the timed engine. The reserved server
  courses 101 through 115 each select one story arena, without a cap or score.
- One-hit and God, as staff tools, work only while the staff member is alone
  in the stage group; anybody who joins turns them off, in the same step on
  every machine. An upload says so in its context.
- A change that does not reach the running game is there at the next *Play*:
  "Staff changed your character. Press Play to load it."

The layouts are in 19.18.

#### 19.14.1 `/spawn` (updated for release 0.5.0)

An admin brings monsters into the running stage: `/spawn`, `/spawn
list` and `/spawn clear`. Who may do it and how the command is read is kept with
the server project. Here is what the engines do.

**The operation.** Staff operation 18 (`StaffOpKind::spawn`,
`include/dw4/engine/online.hpp`). It changes nothing that is saved, and no
upload names it.

| Command | a | b | c | d | Value when applied |
| --- | --- | --- | --- | --- | --- |
| spawn | monster 0-29 | count 1-5 (guest bosses 1) | 0 | 0 | how many were placed: fewer than asked for by room, by the limit of ten or by the models left |
| clear | -1 | 0 | 1 | 0 | how many were removed |
| list | -1 | 0 | 2 | 0 | the stage's monsters, bit i for monster i |

Any other numbers are *invalid* (`spawn_op_valid`). A spawn is refused with

| Result | Value | Meaning |
| --- | --- | --- |
| *not_here* (9) | the list's bits | the stage does not have this monster |
| *not_here* (9) | bit 30 alone | a stage boss stands |
| *full* (2) | how many are alive | ten or more spawned monsters are alive |
| *no_space* (6) | 1 | every model of this monster is in use |
| *no_space* (6) | 0 | no room near the player |
| *no_space* (6) | 2 | four borrowed families are already installed for this visit |
| *no_space* (6) | 3 | a guest boss is alive |
| *no_space* (6) | 4 | the family could not be installed |

The roster in `data/online/spawn_monsters.txt` preserves IDs 0–20. IDs 21–28
are guest bosses. Imperialdramon (29) is an ordinary enemy. Bosses allow
one per command and one alive at a time. The list mask includes families
that can be fetched.

**Read round.** The server sends STAFF_LOAD (0xA7) to the current members
of this stage group. A client answers STAFF_LOADED (0x25). Both carry
`inst u32 | visit u32 | op_id u32 | value u8`. The request names a roster
ID. The reply is 0 for ready, 1 for already present or 2 for a read failure.
A failure cancels the command. The server waits at most five seconds
before using the existing STAFF event, including the solo JOIN_AT path.
A late arrival loads the same family at the tick or from its checkpoint.
List and clear skip the read round.

**In the engine** (`src/engine/online_spawn.cpp`). Every engine of the stage
group applies the operation in the same step and takes each decision from shared
state only. Only the sealed event can add resources to the simulation. In a hub or menu stage, which runs on one
machine alone, there is no `/spawn`.

- *When.* A spawn waits until its player stands (`join_spawn_ready`). List and
  clear do not wait for that. An operation that waits too long expires.
- *Which monsters.* No hub, menu or story fight (`stagbs01` through
  `stagbs06` and `staggf03`). Guest bosses are barred in their own stages.
  `dng205b2` excludes Pharaohmon because its own scene waits for one.
  Score quests use neutral scripts for marked enemies only.
- *How strong.* The strongest ordinary generator row in the stage, with a
  fixed regional fallback when none exists. Bosses use the area's boss row.
  Both follow the current difficulty.
- *Replay.* The background read changes no simulation state. At the sealed
  tick, install the family under the current stage's lighting. The topology
  journal records kind 4 for each load. The fingerprint includes the loaded
  families. Ordinary generators and the enemy shuffle ignore borrowed models.
- *Which model.* A free one, the highest number first, and none that a generator
  still lists: the stage's own waves take the lowest.
- *Where.* `spawn_spots` (`src/engine/online_travel.cpp`): 30 units ahead of the
  player and up to 60 degrees to either side, then at 45 units, then at the
  sides. A spot needs a way over the ground without a wall, room for the
  monster, no mat, and no player, enemy or other spot near. Without enough spots
  fewer monsters appear.
- *How they enter.* With `SQ_ENTR`; Mecha Rogue 04 and 05 and Pharaohmon with
  `SQ_NENTR`, because their `SQ_ENTR` is a boss's entrance.

**The mark.** `ModelRam::staff_spawned` is 0 for every other model, 1 for a
living spawn on the ground and 1 + n after n consecutive steps airborne or at zero HP. A copy that a
marked monster makes of itself (Infermon) is marked too, so more than ten can
stand. The model's next GENERATE clears the mark. It is simulation state: part
of the tick state (6.13.2), so a player who joins in the middle of a
fight has it, and part of the net fingerprint only where it is not 0.

**What a kill gives.** EXP and skill points in the game's own way. Items, Bits
and X-Data come from generators only, and none made these monsters. A marked
monster raises neither `enemy_defeated` nor `critical_hit`, the port events from
which achievements, quests and the board of defeated enemies count.

**When they go** (`Engine::staff_monster_rule`, before the step's operations):
all of them once a boss stands, and any that stay airborne or at zero HP for
360 steps (6 s). This frees the model for the stage's own waves even when a
guest's attack stalls during death. Removal itself pays nothing.
A monster that goes this way or by a clear takes its
status icons with it (`ModelCtrlManager::end_status`). The monsters belong to
the stage and not to the admin: they stay when the admin leaves as a guest.

*Tests:* `online_spawn_tests`.

#### 19.14.2 `/bestequip` (release 0.7.0)

Protocol 66 carries the kit as staff operation 19 (`StaffOpKind::best_equip`).
Field a selects all weapon families (-1) or one weapon skill (0 through 5).
Fields b, c and d must be zero. Every peer uses the same active form, level
and folder at a safe standing or walking step. A timed run rejects the
request. Failure leaves skills, items and equipment unchanged.

On success STAFF_DONE reports Applied, Where None and the new skill cap in
Value. The owner schedules a normal save after two seconds, subject to the
usual confirmation, safety and rate checks. A stage or departure save can
cover the change sooner. The upload contains the equipped items and skills
in the character record. The server has no separate grant to merge or retry.

### 19.15 Reconnect (P7)

- The session reconnects by itself with a new ticket (`POST /world/enter`) and
  names its last place with RESUME: inst, visit, slot, the last tick it executed
  and its stage.
- **In time**, when WELCOME has the flag *resumable* and inst, visit and slot
  are the engine's: the missed ticks come as catch-up frames, the engine runs
  them at once without pictures, and the member plays on (6.10). Its next step
  sends STATE again (since 0.3.2): one goes only when something in it changes,
  so one that went down with the old connection, or was due while there was
  none, never came again.
- **Too late, but the instance lives** (`wid` is still the engine's): the engine
  goes on alone as a solo stage group of the same instance, on the host's story,
  and tells the server its stage with a RESUME of its own; while a stage loads,
  after the load (since 0.3.2 for every load, before only for a join's: the
  engine names the stage it leaves until then). The player reads
  "Reconnected. You're playing apart from \<host> until the next stage." The host
  itself reads "Reconnected. You play this stage on your own; others can join
  you at the next one." (since 0.3.2; before, it read its own name). The
  host's owner key stays, so progress still counts. Going back into the old
  stage group without a stage change is not built.
  The others' figures stay in its engine until the next stage. A member that
  falls there gives up in its own engine (since 0.3.2): the server has it in no
  stage group, stamps no INTENT for it, and nobody can come to help; before,
  holding START did nothing and the player could not go on. A fork of such an
  engine is told to nobody.
  Since 0.3.0: the server has such a member in slot 0 of a group of its own,
  while its engine goes on in the slot it had. So the slot map of the next
  BARRIER_OK is read for the engine's own slot (before, a guest played its
  host's character from that load on), and the BARRIER's present and alive
  masks are those of the server's slot, the own player's bit moved there
  (before, a host in slot 1 to 3 counted as defeated, 19.6.5). A join or a
  co-arrival that was still running ends in the member's own load of the stage,
  in slot 0; a resync ends in the member's own slot, after the ticks its state
  brought. Since 0.3.2 that own load plays by the rules of the group: the
  event's rates and the level sync's order, which the answer to a join does not
  name, as the engine had them from the group's state (before, it had neither).
  Between two stages of the instance the order is there from the start. A join
  from the lobby that ends before the group's state came still plays without
  both until the next stage: nothing told the client what they are.
- **The instance is gone** (another `wid`, or none): 19.6.10.
- **A host** who comes back in time is the host again; the members see "\<host>
  is back." A late one finds the instance gone and goes home on its own story.
- **At home** nothing is lost: the lobby is a solo engine, it plays on during
  the break; the session registers its stage again after the reconnect.
- **At a barrier** (since 0.3.0): the connection goes while the member stands
  at a stage change, with its BARRIER on the way, failing in the very send or
  its answer lost, or the member walks to the gate without a connection. It
  stays there and no step runs (6.7): to play apart would be to load the next
  stage behind the server's back. (A member alone whose BARRIER never went,
  because it had no connection when it parked or, since 0.3.2, because the
  connection broke in that very step, goes on after five seconds, 3.4. One
  whose BARRIER went out waits for the new connection: the server may have
  decided it.)
  - After the WELCOME, *resumable* or not, the client sends its BARRIER again:
    under the WELCOME's instance and visit, with the tick it stands at and the
    plan chosen at the gate, because a CHOICE counts for the BARRIER that names
    it. It sends none before the WELCOME. An open prompt is gone and opens anew
    (19.7.5). The server decides this BARRIER like any arrival at that stage,
    so the member joins its group there.
  - If the instance is gone (ended, or the server was started again), the
    pending stage and point become the lobby's before the BARRIER
    (`pending_home`), and the DISSOLVE brings the own story and "The instance
    has ended." or "The server restarted. Back on your own story."
  - A story of another owner than the visit's so far never merges into the
    engine's but takes its place, also when the answer says merge: a guest
    whose arrival was decided but not heard gets a second answer from inside
    the instance.
  - A joiner whose target leaves the stage has the target's engine and no
    player of its own in it. It stands still at the target's barrier and runs
    none of the ticks sealed after it until the join is answered. An end of the
    join takes it to its own load, a co-arrival (the target loads the joined
    stage again) into the new visit. The own load is of the stage the member
    arrived for, and the end names that one: for a traveller (*Go to \<host>*,
    19.35) it is the stage behind the gate it left by, not the joined one.
  - Since 0.3.2: when the joiner's replay itself ends at that barrier, its READY
    may reach the server before the group's BARRIERs. The server then counts
    the joiner as a member and waits for its BARRIER too. The joiner sends it
    after one second without an answer; it does not name its own slot as
    present, so the server ends the join as above. (Before, it sent none: it
    stood there for good, and its group for the seconds the server waits for a
    late BARRIER.)
- **No reconnect** after CLOSE with the reasons *replaced* (the account plays on
  another device) and *account*: the session ends and the home screen shows the
  text.
- A lost connection pauses a sealed stage (6.10); a solo stage in a field plays
  on, its LOG goes out after the RESUME as far as the server takes it.

### 19.16 Privacy, the player card and reports

- **What others see** of a player is the player's choice: the visibility of
  their instances (a Private one is not listed for other players), and their
  preferences for whereabouts, invites and whispers (19.17.1).
- **The player card** (`online_ui.cpp`, `console_pages.cpp`) of a member of
  the own instance, or of somebody in the chat: *Whisper*, *Invite to party*,
  *Block*, *Report* and, for the host, *Remove*.
- **Report** sends REPORT with a reason of a fixed list and no text of its
  own: 1 griefing, 2 cheating, 3 name, 4 other, 5 offensive chat. The answer
  is a notice ("Report sent. Thank you.").
- **Remove** asks first ("Remove \<name> from your instance? They can't rejoin
  it for a while."), then sends INSTANCE_OP; the removed member goes home by
  the tick event HOME.
- **Old clients.** Machines that would compute differently must never meet, so
  each such change raises the protocol number; an older game reads "Update
  required". What each number brought is the table of 6.12.

### 19.17 Server

*Kept with the server project; the client needs only what 19.17.1 and 19.17.3
say.*

#### 19.17.1 The online preferences

An account's preferences come with the world's entry and are read and written
with `/me/online-prefs`. The game uses (`OnlinePrefs`) the default visibility
of a new instance, the settings of the instances the player hosts (camera,
light, the randomizer) and the last box. Until they are changed that is Public
and no randomizer. `fastLoading` is always true since 0.3.0 (19.8.7). The
difficulty is not among them: it belongs to the character and is chosen at the
game start. The
same object also holds who may invite the player, who sees where they are and
the notices about friends; those are set on the website.

#### 19.17.2 Runtime

*Kept with the server project; the client needs only:* member ids and instance
ids are valid for one run of the server; the client stores neither.

#### 19.17.3 Admission, member ids, roles

1. `POST /world/enter` gives a ticket for one connection to the relay.
2. The first line on the relay's connection is the handshake of 6.2. Its last
   field was the hash of the room's settings; without rooms it is 0, because
   every stage group carries the settings of its host (19.8.7).
3. The answer names the member id, or the reason why not (6.2). After OK the
   messages of 6.3 and 19.18 begin.
4. After a lost connection the client asks `POST /world/ticket` for a new
   ticket and comes back as the same member (6.10).
   Since 0.3.2 an answer that stays the same ends the session, with its text
   for the player: 401 (the login ended), and 403, 409 or 426 with the server's
   problem code (the account may not enter, the game does not fit). Without an
   answer, and after 408, 429 or 5xx, the game asks again. Before, it asked
   every two seconds without end. The save stays on the PC and goes up at the
   next *Play*.
5. `ERR ticket` for a game that comes back means that it may not go on: it
   ends the session and asks to press *Play* again (19.36.6).
6. *Play* on a second PC replaces the first: that game gets CLOSE with
   *replaced* ("Signed in on another PC") and does not reconnect by itself.

The relay takes only protocol numbers it knows; the game asks `GET /status`
for the oldest accepted one before it connects and shows "Update required"
when its own is older. Players with different game data (`dataHash`) are not
put into the same stage group.

A member id is a u32. The slots 0 to 3 belong to a stage group, not to a
member.

#### 19.17.4 Stage groups on the server

*Kept with the server project; the client needs only:* the order of the
messages on its one connection is the order in which they count.

#### 19.17.5 Configuration

*Kept with the server project; the client needs only:* what it has to know of
the server's settings comes in the messages (the seconds of a countdown, the
number of figures); it assumes none of them.

### 19.18 Protocol

The session speaks protocol **61** since release 0.3.2 (`kOnlineProtocol`,
`src/game/online_run.hpp`; 0.3.1 speaks 60, 0.3.0 speaks 59, 6.12). The
handshake names it; a
server that needs a newer one answers `ERR protocol`, and the version gate
shows "Update required" before anything else (10). The byte layouts are in the
appendix "DW4R2 wire layout"; the code is `src/game/online/wire.hpp`,
`prompt_wire.hpp` and their `.cpp` files, the golden vectors
`tests/online_wire_tests.cpp`.

**What the world and its additions brought, client to server:**

| Type | Message | When the client sends it |
| --- | --- | --- |
| 0x18 | PLAN | the gate form, while the confirming press is held (19.7.4): plan id, purpose, stage, point, context hash, number of arriving players; at least one second apart |
| 0x19 | CHOICE | the prompt's answer: join, new, back or travel, with the instance, the visibility and the back point (19.7, 19.35) |
| 0x1B | INSTANCE_OP | visibility, remove a member, end the instance (19.6) |
| 0x1D | PARTY_OP | the party's operations and the follow answers (19.36) |
| 0x1E | REPORT | the player card's *Report*, a reason from a fixed list |
| 0x1F | CHAT_SEND | a chat line (19.34) |
| 0x20 | STAFF_DONE | the answer to a STAFF_OP |
| 0x21, 0x22 | GESTURE, RUN_TOTALS | 6.3 "Round 040" (release 0.4.0) |
| 0x25 | STAFF_LOADED | result of a guest monster read (19.14.1) |

**Server to client:**

| Type | Message | What the client does with it |
| --- | --- | --- |
| 0x91 | OPTIONS | opens or refreshes the prompt: at most 8 rows with their state and their travel state, the preselected row, the notice (19.7.2, 19.7.3, 19.35) |
| 0x95 | INSTANCE_INFO | the *Instance* page, the name tags' slots and the AFK mark (12), Discord's party (13) |
| 0x96 | WORLD_NOTICE | one toast or running line per event (19.5.6) |
| 0x97 | MEMBER_INFO | a member's name, level and relation, before they are first mentioned |
| 0x9A | PARTY_STATE | the party page and its invite |
| 0x9B | OFFER | the go-along notice and box (19.30) |
| 0x9C | SNAPSHOT_ASK | uploads the load snapshot of the visit once more |
| 0x9D, 0x9E | CHAT, CHAT_RESULT | the chat log and the answer to an own line (19.34) |
| 0x9F | STAFF_OP | a moderator's operation for an engine at home |
| 0xA0 | FOLLOW | the party's follow offers, their status and end (19.36) |
| 0xA1, 0xA5 | GESTURE_OF, RUN_TOTALS_OF | 6.3 "Round 040" (release 0.4.0, protocol 63) |
| 0xA7 | STAFF_LOAD | guest monster read request (19.14.1) |

**What else changed against the rooms' messages:**

- **WELCOME** names the member as u32, the flags *resumable*, *presence v2*,
  *checkpoints*, *world*, *seat held*, *staff* and *equip any*, the instance
  (`wid`) the member belongs to and the character's box. A WELCOME that does not
  name the client's instance says that the instance is gone (19.6.10).
- **RESUME** names the stage the engine plays, so a client that continues alone
  is known at its stage (19.15).
- **HEADING** carries `asked`, the slots the exit port asked on the mat for this
  departure and that stay (`ExitPort::asked` without the leavers): they get no
  go-along notice for it.
- **BARRIER** carries the plan id (0xFFFF: *New instance* without a prompt, test
  runs) and the member's own settings, which count when a new instance starts
  from it. Its *token* is always 0.
- **BARRIER_OK** carries `wid`, the host, the visibility, the arrival, the
  settings and their hash, the story's owner key, the story mode (merge or
  replace), a redirect stage and point, and since protocol 59 the server's event
  rates. *Merge* is the merge of 8.2 at tick 0; *replace* writes the whole story
  subset (19.8.3, 19.30.4).
- **BARRIER_WAIT** has the reason 5 *choice* (OPTIONS follows, 19.7.5), and
  since protocol 58 flag 2: the join waits for the target's START menu.
- **JOIN_REQ** has a kind: *join*, *home* (its slot byte is the mask), *go*
  (with stage and point) and *staff*. The solo leader answers all four with
  JOIN_AT.
- **INTENT** has kind 3 *leave* and kind 4 *go along* (argument: the offer; 0
  *Cancel*; -1 the stamped GO ended without a departure).
- **STATE** has flag 16 *no living member*, sent at once.
- **STORY** and **STORY_ACK** name the owner key; reason 12 *owner* refuses a
  set for another owner than the visit's.
- **PRESENCE** and **PRESENCE2** to a client name the member as u32 with
  relation flags.
- **Tick events:** JOIN names its spawn; HOME (a slot mask and a reason) forks
  as `ForkKind::home`; GO (slot, point, stage) forks as `ForkKind::go`, every GO
  of one step together. At a fork, a waiting event follows its slot. STAFF and
  BONUS are applied at their tick like every other event.
- ROOM 0x8A and ROSTER 0x8D are retired; their numbers stay reserved, as do
  0x1A, 0x1C, 0x93, 0x94, 0x98 and 0x99, which no build sends.

**What a client may skip** is in 6.3. An undecodable OPTIONS means that there is
nothing to choose (19.7.5).

What each protocol number brought is the table of 6.12.

### 19.19 REST API (v1)

The calls the game makes. The base address is in `server_config.hpp`; the
request builders and the readers of the answers are in `api.hpp`,
`lobby_api.hpp`, `character.hpp`, `cloud_save.hpp` and `achievement_api.hpp`,
tested by `online_api` and `online_lobby` without a server. After the login
every call carries the account's token. An error is a problem document with
`code` and a text; the client reacts to the status and to `code` and shows the
text.

| Call | Use |
| --- | --- |
| `GET /status` | the accepted protocols and versions, maintenance, the relay's port, the news line |
| `POST /auth/login`, `/auth/register`, `/auth/recover` | the token; the recovery code is shown once |
| `POST /auth/logout`, `/auth/logout-all`, `/auth/password` | the account screen |
| `GET /me` | the account; also the check of a remembered login |
| `POST /world/enter`, `/world/ticket`, `/world/leave` | 19.17.3; `box`, `protocol`, `dataHash`, `clientVersion` |
| `GET /world` | "Online now": players and instances |
| `GET /me/online-prefs`, `PUT /me/online-prefs` | 19.17.1; any subset can be written |
| `GET /friends` | friends, incoming and outgoing requests |
| `POST /friends/requests`, `POST /friends/requests/{name}/accept`, `.../decline`, `DELETE /friends/requests/{name}`, `DELETE /friends/{name}` | 19.11 |
| `GET /quests` | the daily and weekly quests with their progress |
| `GET /online-character`, `PUT /online-character`, `POST /online-character/reset` | 9.1.5, 9.1.6 |
| `/cloud-save` (`GET`, `PUT`), `/cloud-save/meta`, `/cloud-save/restore/{n}` | the backup of the local save |
| `POST /achievements/unlock`, `POST /stats` | section 11 |

426 on any call means that the game is too old (what a game reads that was in
the world when it became too old: 19.36.6), 401 that the login has ended, 403
`password_change_required` that a temporary password has to be changed first.
The calls below `/rooms` belong to the old rooms and are answered with 410;
their readers are still in `lobby_api.hpp`.

### 19.20 Website

*Kept with the server project; the client needs only:* the addresses of the
own profile and of the leaderboards, which it opens in the browser
(`website.hpp`).

### 19.21 Client changes

Everything runs online only. Where to find it:

- **Engine** (`src/engine/online*.cpp`, `include/dw4/engine/online.hpp`):
  `pending_departure_choice` (19.7.4); `redirect_pending_stage` and the replace
  at a DISSOLVE (19.8.3) and at a guest's NEW (19.30.4); `online_home` with
  `ForkKind::home` (19.6.5); `online_depart_home` (19.6.10);
  `online_join_player`'s spawn next to a slot (19.9.3); `online_go` with
  `ForkKind::go` and its expiry (19.30.7); STATE's *no living member*; the
  settings at a restore and at a DISSOLVE (19.8.7).
- **Session** (`src/game/online/session.cpp`, `session_prompt.cpp`,
  `session_go.cpp`): one world session per account; member ids; the two
  confirmed stories and the owner key; the gate form's hold; the reconnect
  inside the instance; offers and INTENT 4; the party's follow and the chat.
- **UI**: the home screen, settings and friends (`online_ui.cpp`), the console
  pages (`console_pages.cpp`), the prompt (`online_prompt_ui.cpp`), the go-along
  notice and box, the *Instance* page and the player card, the line under the
  own status window, the toasts, the name tags' colours.
- **The Cheats tab**: its controls are disabled and its player buttons hidden
  while a session runs; the achievements' context carries the engine's real
  flags.
- **Data**: `data/online/areas.json` (19.30.2), exported by
  `dw4_presence_tests --export-areas`.
- **Command line** for test runs (`src/game/online_run.hpp`):
  `--online-login NAME` logs in from the test profile, `--online-play [BOX]`
  presses *Play*. Development builds read more switches: `DW4_ONLINE_AUTOCHOICE`
  answers the prompt (19.24), `DW4_ONLINE_TEST_GATE_FORM=0` turns the gate form
  off.

Not built: an observing engine for spectators, a help mode with its own context
values, travels from inside another instance, a safe position per slot.

### 19.22 From rooms to the world

*Kept with the server project; the client needs only:* a player's own story
stayed theirs when the rooms went, and the settings of the last room became
the online preferences of 19.17.1.

### 19.23 Online off and determinism

The engine paths of the world, all behind `Engine::online()`:

- the replace at a DISSOLVE and `redirect_pending_stage`;
- HOME (server-stamped, the home departure for a mask) and `ForkKind::home`:
  exactly the mask leaves; the side rule stays for every other fork kind;
- the JOIN spawn next to a slot (a function of the event and the state);
- `online_depart_home()`: a departure that is not stamped, allowed in two cases
  only, because nobody else replays the engine: at home, where a solo hub stage
  is never joined, and in a solo engine whose instance the server no longer
  knows (19.6.10). In a live instance the same departure comes as HOME;
- GO (a stamped event, the exit port's departure for the GO slots of one step
  with an exit's side rule, `ForkKind::go`, the target taken as named, the
  expiry after 300 ticks);
- the replace at a guest's NEW: a solo engine from home, parked at its barrier
  before its transition steps;
- the settings at a restore.

The gate form's hold changes no engine code: the engine sees a press later.
`pending_departure_choice()` reads only. The figures, tags, notices and windows
are presentation.

The proof is the one of section 15: `det.sh` twice (4004f056, audio 396cb219),
the story campaign frame-equal with main, the save state suite.

### 19.24 Tests

The client's tests are in section 16. For the world without rooms:

- **`DW4_ONLINE_AUTOCHOICE`** (development builds) answers the arrival prompt:
  `first` (the first row that can be chosen, else *New instance*), `new`,
  `cursor` (what is preselected), `back` (B), `travel` (*Go to* the host of
  the first row where that is possible), `enter` (*Enter at* the own stage on
  such a row, by the prompt's own buttons). A list such as `back,first`
  answers one prompt after the other; the last entry stays.
  `DW4_ONLINE_AUTOCHOICE_DELAY_MS` waits before each answer, so that a picture
  can be taken. `new` also makes a stage change from home ask for a new
  instance when no prompt came.
- **The counter-proof.** `DW4_ONLINE_TEST_NO_REPLACE=1` leaves a guest on
  their own story when they enter an instance (`engine_adapter.cpp`). The
  scenarios W1 and W30 must then fail with a desync; if they passed, they
  would prove nothing about the story of 19.8.
- `online_session` plays the whole path (enter, prompt, join, go along, home,
  reconnect) against the relay of the test.

The scenarios W1 and up start a real server and are kept with the server
project.

### 19.25 Round plan

*History; the server's lanes are kept with the server project.*

**Round I1a, the world without rooms.** The client's part: `story::replace`
and the engine's story mode (a guest's engine takes the host's story, the own
one comes back at home), the tick event HOME with a fork kind of its own
(`ForkKind::home`), *Play* through the title in one go (`title_driver.cpp`),
and `--online-play [BOX]` with `--online-camera` and `--online-light` for
scripted runs (`--online-fast` went with 0.3.0). When a barrier gets no answer
for five seconds, a solo group goes on by itself as a new stage.

**Measured first.** Four facts the design needed, measured before it was built.
`dw4_world_probe` (`tools/world_probe.cpp`, a development tool) repeats them:

| Probe | Result |
| --- | --- |
| `settings` | after restoring somebody's stage snapshot the cheat values of the snapshot stay until they are set again. The own settings therefore come back while the engine is parked for the way home, before the modules load again |
| `redirect` | changing the target of a pending stage change (`redirect_pending_stage`: the stage and the start point) right before the barrier is applied equals a stage change to that target |
| game over | after a HOME that takes only some members along, only the defeated ones who stay reach the original's game over |
| `guestnew` | a guest's new stage with the host's story and settings equals the host's own start of it, except for the lobby history |

Thirty ghost figures cost 0.40 to 0.45 ms per picture on the machine it was
measured on, so all of them move at the full rate (19.13).

**Round I1b, the prompt** (protocol 50): the arrival prompt (19.7), *Go along*
(19.30: `ForkKind::go`, an offer that ran out does nothing), *Report* and
*Remove* on the player card. The stage snapshot keeps one value more since
then (the shortest random wait of `ActionManager`), because machines that
restored a stage would have waited differently.

**The later rounds:** friends (I2) are 19.11; the instance browser (I3) is not
built, its join next to the host is (19.9); parties (I4) are 19.12 and 19.36;
places kept for a crashed game (I5) are a design (19.15); of I6 the quick
phrases came with the chat.

### 19.26 A real online feeling: the ideas, ranked

A collection of ideas; what was built of them is described in its own section.

### 19.27 Risks (added to section 20)

For the client: many figures in one lobby cost time per picture (19.13), a
stranger in a public instance is the host's to manage (visibility, *Remove*),
and a wrong story in an engine would part the machines (19.8, and the
counter-proof of 19.24). The rest is kept with the server project.

### 19.28 Changes elsewhere in this document

History; the sections already say what applies.

### 19.29 The review and what became of each point

History, kept with the server project; its results are in the sections.

### 19.30 Area instances and the go-along prompt (round 72 design)

(The round's name stays because code cites it; the text below describes what is
built.) An instance covers a whole area. Someone may join there; everybody may
go anywhere in it, dungeons included; it ends only when its host leaves the
area, which always means going home. When a member goes into a dungeon, the
others are asked whether they go along, except those who are in a dungeon
themselves.

#### 19.30.1 The reading, and what the facts change

Four facts of the disc's scripts shape it:

1. **The Fortress** (staggf01-04) is a walk between two areas: from Death
   Valley's stag0101 (matz01) through the gate fields to stag0205 point 1, a
   plateau of Dry Land's Power Plant that is walled in, with no way to the rest
   of Dry Land.
2. **The last floor of every story dungeon** behind its boss and the boss stages
   stagBS01-03 lead only to the lobby (stagML11), stagBS06 to the credits
   (stagIS20); the quest dungeons' ends lead to stagML11 too. A host who takes
   such an exit goes home and ends the instance; who wants to stay walks back
   the way they came. The exit prompt says so (19.5.4).
3. **Boss stages** are entered from the top floor of a tower dungeon
   (stagBS01-03), from a field (stagBS04, from stag0404) or from the boss stage
   before (stagBS05, BS06). They count as parts of a dungeon.
4. **The lobby's return mat** puts a player straight onto the stage of their
   last Security Gate: 27 stages have one, most of them dungeon floors. That is
   an arrival from home, not a member going into a dungeon.

#### 19.30.2 The area

- **Data.** `data/online/areas.json` (`dw4-areas/2`) has per stage its display
  name, `area` (`death_valley`, `dry_land`, `venom_jungle`, `machine_pit`; none
  for hub and UI stages), `kind` (`hub`, `field`, `dungeon`, `boss`), `dungeon`
  (the dungeon that a dungeon or boss stage belongs to: `dng205` for
  dng205b1-b3; stagBS01 `dng103`, BS02 `dng206`, BS03 `dng310`, BS04-06
  `zone_x`; `dngq1` to `dngq8`) and `gate` (the lobby gate's arrival stages
  after the training: stag0101, stag0201, stag0301, stag0401).
- The table is `src/game/presence_data.cpp`; `dw4_presence_tests --export-areas`
  writes the file and the ctest compares the two. The client compiles its own
  table. Stage names are compared case-insensitively everywhere (the scripts
  also write "StagML12"). Below, *dungeon stage* means the kinds `dungeon` and
  `boss`, *field* every other stage outside the hub.
- **The areas:**

  | Area | Fields | Dungeons (with their boss stage) |
  | --- | --- | --- |
  | Death Valley | stag0000 / 0001 (practice), stag0101-0104, the Fortress staggf01-04 and the plateau of stag0205 (point 1) | dng101b1-b2, dng102b1-b3, dng103f1-f2 with stagBS01 |
  | Dry Land | stag0201-0205 | dng204b1-b2, dng205b1-b3, dng206f1-f2 with stagBS02 |
  | Venom Jungle | stag0301-0304 | dng307b1-b2, dng308b1-b3, dng309b1-b4, dng310f1-f3 with stagBS03 |
  | Machine Pit | stag0401, 0403, 0404 | dng411b1-b3, dng412b1-b4, dngq1-8, stagBS04-06 (`zone_x`) |

- **An instance's area** is the area of the stage its host entered from home,
  for its whole life. Everything reachable from there without a hub stage
  belongs to it, so the Fortress walk to the plateau stays in a Death Valley
  instance.
- **The zone shuffle** mixes entrances only inside an area
  (`src/engine/randomizer.cpp`), so a shuffled entrance stays in it.

#### 19.30.3 Arrivals: one prompt per area

- An arrival from home at a stage is asked about the instances of that stage's
  area (19.7), not only about those with players there. The row shows the host's
  stage ("Ancient Ruins B2") and *Here (2)*.
- What *Enter at* does then: with a stage group of the instance at the arrival
  stage a JOIN at the entrance; without one a new stage group of that instance
  there, with the guests alone in it (19.30.4).
- *Story not here yet* greys a row whose story has not reached the arrival
  stage: a player would otherwise play the host's story where it never was. The
  row's *Go to* can still be possible (19.35).
- Members who are inside an instance are never asked at a barrier, a host alone
  in their instance included.

#### 19.30.4 Entering as a guest: the replace at a NEW

A group that enters an instance at a stage where the instance has no stage group
becomes a new stage group of it: BARRIER_OK NEW with the instance's `wid`, the
host's owner key and story, the story mode **replace** and the host's settings.
The engine comes from home on its own story, so it does 19.8.3 the other way
round:

- in `EngineLink::on_barrier_ok`, before the module reload: the host's modes and
  cheats (19.8.7);
- in the load step, at the top of `apply_barrier`, before the 503 rule and
  before `begin_stage_load` takes the snapshot: the story subset replaced with
  the host's;
- the own last dungeon set aside, and the host's world entered without one
  (3.7);
- the session context stays the group's, the personal values stay the member's
  own, as at any NEW.

The load snapshot then holds the host's story and settings, so co-arrivals on
this base and every later joiner get them.

**Measured** (`dw4_world_probe DATA guestnew`, the lobby on one story and one
set of settings, the gate's departure to stag0201 answered with a guest's NEW on
another story and other settings, against a Game Start with the host's values
that goes the same way; solo and as the base of a co-arrival of two): the load
step is the same in every case (frame 1511, with the host's fast loading 1502),
and the canonical load snapshots differ only in entries of the FLAG map that
hold zero in one engine and are absent in the other, in flags 931 and 932
(written by the lobby's own scripts and read only there), in the generator state
and in the sound state. Those are the departing lobby's history; nothing
compares with them, since this NEW starts the stage group that everybody else
restores. Counter-proof: with *merge* instead of *replace* story values differ.

#### 19.30.5 The go-along offer

**When.** A group of members leaves a field and arrives in a dungeon stage: the
server opens an offer for that dungeon, or adds the new entrants to the open
one. No offer is made for moves inside a dungeon, from a dungeon into a field,
from field to field, for arrivals from home, for HOME and a game over. Going in
and out of the same dungeon again soon makes no new notice.

**What the client gets** is OFFER: an id, open / changed / closed, flags, the
entrants, the stage of the first entrant still in the dungeon and the seconds of
the notice. There is one offer per dungeon, so at most four at a time.

**Who gets the notice:** members in a field. A member in a dungeon gets none;
one who is at a barrier or loading gets a *late* one on arrival in a field.
Members that the exit port already asked on the same mat for the same departure
(5.2) get none: the port knows them (`ExitPort::asked`), and HEADING sends their
slots. An offer without a notice still stands on the *Instance* page. The offer
follows its entrants inside the dungeon, and closes when the last of them has
left it, or for one member when that member goes along, enters a dungeon, leaves
or is removed.

#### 19.30.6 What the player sees

The notice is a window without input at the top centre, above the toasts, with a
bar that shrinks over its 20 seconds:

```
 <name> went into Ancient Ruins B1. Go along?                 View: answer
```

- A group: "\<name> and \<other> went into Ancient Ruins B1. Go along?"; late:
  "\<name> is in Ancient Ruins B2. Go along?". Two dungeons: two lines, the
  newest on top, at most three. The keyboard reads "F1: answer".
- **It takes no game button.** View / Back (F1), which opens the F1 menu anyway,
  opens it on the *Instance* page, whose first box is:

  ```
   Go along
   > <name> is in Ancient Ruins B1.              A: Go along
     <other> is in Sand Labyrinth B1.
   B: Close
  ```

  The offer is focused only once its notice has been on screen for half a
  second. A View press made earlier was meant for the menu: the page opens with
  the cursor below the box, so a reflexive A starts no departure. B closes the
  menu and this offer's notices for the player; the row stays on the page while
  the offer is open, and A there still goes along.
- **When it waits.** During the member's own scene (a talk, a recorder) or a
  demo of their stage group (a camera tour, an exit prompt), while they are
  defeated, at a barrier or loading, the notice waits and shows afterwards with
  its full time, if the offer is still open. With the F1 menu or the own status
  window open it shows at once.
- **A row that cannot be used now** is greyed with the reason: "(in a dungeon)",
  "(defeated)", "(loading)", "(waiting)" (another request runs), "(closed)".
- **When it ends.** The line of a notice on screen changes to "\<name> left
  Ancient Ruins." or "\<name> was defeated in Ancient Ruins B1." for three
  seconds, and so does its row. When the entrants go deeper the row reads
  "\<name> is in Ancient Ruins B2 now." and A goes there.
- **After A** the menu closes and one line runs until the departure: "Going
  along when \<name>'s floor is ready...". The player keeps control and plays on
  in the field; A on that row cancels. While the entrant fights a boss it reads
  "\<name> is in a boss fight. Going along when it ends.". Then "Going
  along...", the player leaves as through an exit, the loading screen reads
  "Joining \<name>...", and they appear on the floor.
- **A wait that ends without a departure** says why: "Couldn't go along: \<name>
  left Ancient Ruins.", "Couldn't go along: you were defeated.", "Couldn't go
  along: \<name>'s floor stayed busy." (the offer stays open), "Couldn't go
  along: a scene here took too long.", "Couldn't go along.".

#### 19.30.7 Yes: the GO departure

Going along stays inside the instance, on the host's story, toward a stage where
the instance is right now. So it departs straight to its target, without going
home first:

1. **INTENT** kind 4, argument the offer id; 0 is the player's *Cancel*, -1 the
   client's report that its stamped GO ended without a departure. The client
   sends it only while its own player can go: in a field, alive, not at a
   barrier, no request of its own waiting (`src/game/online/session_go.cpp`). A
   *Cancel* takes back a waiting request; once the GO is on its way the row says
   "Going along..." and nothing cancels it.
2. **The request waits in the field** until the target's floor is ready: loaded,
   its entry scene over, somebody alive there. The player plays on. While it
   waits the target follows the offer. The wait ends as in 19.30.6.
3. **The engine.** The GO comes as a tick event (slot, point, stage), in a
   solo-led stage group through JOIN_REQ kind *go* and the leader's JOIN_AT. It
   applies like an INTENT, before the first membership-safe step at or after its
   tick; the member's own window or talk closes as the gate disc closes it. The
   session collects every GO of that step and calls
   `Engine::online_go(mask, stage, point)` once: applied one by one, the first
   GO's fork would leave the second slot on the other side. A slot that is not
   present, already leaving or defeated at that step drops out of the mask on
   every machine alike. Then it is the exit port's departure:
   - the leavers are `exit_leavers(present, living, mask)`, the side rule of
     6.7: the defeated go along when no living member stays;
   - all present members leave: the original group move; else a fork of its own
     kind, **`ForkKind::go`**: an exit's side rule with a give-up's frame,
     because it is applied before a step. With `ForkKind::exit` its recorded
     side would be one frame early, and a replay or resync would take the wrong
     side;
   - in the leavers' copy the departure to the stage and point, with HEADING.
     Its NEXTSTAGE skips the randomizer's zone remap: the stage is the entrants'
     own target, remapped already.

   **Expiry.** A GO not applied within `kGoExpiryTicks` 300 (five seconds; a
   constant, since every engine must agree) expires on every engine alike, and
   the membership events behind it go on. So an exit prompt left open or a long
   camera tour cannot hold it. The client shows "Couldn't go along: a scene here
   took too long." and sends INTENT 4 with -1.
4. **The barrier** is one inside the instance: normally a JOIN into the
   entrants' stage group at the entrance they came through, from a checkpoint
   (6.13). If that floor became busy during the departure, the member waits on
   the loading screen: "Joining \<name>...", after 10 seconds "Waiting for
   \<name>'s floor..." with "{B} Back to the lobby", which is the member's
   *Leave instance* (the host is asked "End the instance for everyone?" first).
   There is no *Go alone* here: a stage group next to theirs would be a second
   copy of the floor. Only when nobody of the instance is there any more does
   the member start one: "\<name> left Ancient Ruins B1 before you arrived." or,
   while the offer is open deeper, "\<name> went on to Ancient Ruins B2.".
5. **Timing**, measured with real clients: a press right after somebody went in
   waits in the field for the floor's load and entry scene; from the stamp to
   control it is 3.3-3.4 s, of which the departure is 2.8 s (169 frames; the
   exit port's own departure through matz01 takes 110).
6. **Spawn:** the entrance point the entrants came through.

**Measured** (`dw4_world_probe DATA go`, two members in stag0201, one leaving
for dng204b1): the GO's barrier names the same stage and point as the exit
port's, also with the zone shuffle; the fork's recorded frame is the same; the
stayers' and the leavers' replays are equal over 2,642 and 1,334 frames; the
leavers' load snapshot differs from the port's only in frame and time, the
generator and sound state and the pads. Counter-proofs: with an exit's frame the
replay takes the wrong side, with the zone remap the GO lands on another floor.

#### 19.30.8 Edge cases

| Case | What happens |
| --- | --- |
| One member of a stage group goes in, others stay | those the port asked on the mat get no notice; every other member in a field does; the offer is on everybody's page |
| Several go in together | one offer: "\<name> and \<other> went into ..." |
| Another member goes into the same dungeon later | added to the open offer; the notice again for those who did not go and did not close it |
| A member walks in and out again and again | one notice, no closing lines |
| The offer closed with B | no further notice for it; its row still answers A |
| A member comes out of a dungeon while an offer is open | no notice; the offer is on their page |
| Two members go into two dungeons | two offers, two lines; going along with one closes the other for that member |
| The entrants go deeper before the answer | the offer and a waiting request follow them |
| The entrants go deeper while a stamped GO is on its way | a new stage group at the first floor, "\<name> went on to ..." |
| The entrants leave, or their game over takes them home | the offer closes with its line; a waiting request ends; a GO already stamped still runs and lands in a new stage group of the instance there |
| The entrants are defeated, not yet at their game over | the offer stays; a request waits, a barrier waits: there are no rescue joins |
| The member is in the F1 menu or their own status window | the notice shows at once |
| The member is in a talk, a recorder, a camera tour | the notice waits for its end |
| The member is defeated while their request waits, or before the GO's step | "Couldn't go along: you were defeated." |
| An exit prompt is open in the member's stage group | a stamped GO waits for its end, at most 300 ticks, then expires; a Yes there takes the member elsewhere and the GO does nothing (since 0.3.0 the client then ends its request with INTENT 4 and -1 before the BARRIER; "Going along..." stayed until it was home) |
| Two members of one stage group answer the same offer | one step, one `online_go`, one departure |
| The stage group forks while a GO waits | the GO follows its slot into that slot's copy |
| A defeated partner in the member's stage group | the side rule: they go along when the member is the last living one |
| The host goes in | an offer like anyone's; nothing follows the host automatically |
| The host's connection is lost | barriers inside the instance go on; the host gets a late notice when they are back |
| The instance ends while a request waits or a GO is on its way | the end wins: home |

#### 19.30.9 Server, protocol and data

*Kept with the server project; the client needs only:*

- **Protocol** (19.18): OFFER 0x9B; INTENT kind 4; HEADING's `asked`; JOIN_REQ
  kind *go*; the tick event GO; STATE's flag 16; OPTIONS' host stage, players at
  the arrival stage and the state *story not here yet*; BARRIER_OK's story mode
  *replace* for a guest's NEW; WORLD_NOTICE kind *go refused*.
- **Data:** `data/online/areas.json` (19.30.2).
- **Client:** the notice (`Session::go_notices`), the *Go along* box with
  *Close* and *Cancel*, INTENT 4, the GO event and its expiry, STATE's *no
  living member*, the replace at a guest's NEW.

#### 19.30.10 What decision 38 keeps and replaces

The decision that an instance covers an area leaves the rest of the model as
it is: free travel, no leash, no shared camera, own menus that pause nobody
else, at most four players, a host who never changes. It replaces the older
plan in these points: the prompt lists the instances of an area instead of a
stage; a lone host who moves on is never prompted; an exit that leads home is
the only way out of an area; *Go along* is offered at dungeon entries only, by
and to every member; the Fortress counts as fields of Death Valley.

### 19.31 Round I1a, the relay lane: what was built and decided

*Kept with the server project; the client needs only:* the messages of
protocol 49 in 19.18.

### 19.32 Round I1b, the prompt lane: what was built and decided

*History; what the round built is described where it belongs:* the two forms
of the prompt, the held press, the refresh and the races in 19.7, the second
step in 19.35, the layouts of PLAN, OPTIONS, CHOICE and BARRIER_WAIT 5 in
19.18 and the appendix "DW4R2 wire layout". The code is `session_prompt.cpp`
and `online_prompt_ui.cpp`. Decisions 43 and 46 to 49 (19.1) came from this
round.

### 19.33 Round fix-019: the review of 0.1.7

History, kept with the server project; nothing in the client refers to it.

### 19.34 Chat (release 0.2.6)

*Kept with the server project; the client needs only:* a line goes out as
CHAT_SEND and gets exactly one CHAT_RESULT; what others wrote comes as CHAT. Who
receives a line, which limits apply and what a refusal says is the server's
answer, and the client shows it. The channels and results are in 6.3, the
layouts in the appendix "DW4R2 wire layout"; what a player can do is in
[PLAYER_GUIDE.md](PLAYER_GUIDE.md).

The code: `src/game/online/session_chat.cpp` (the session's part),
`src/game/online/chat.cpp` (the line's parser and the log),
`src/game/online/chat_ui.cpp` (the box's state and keys),
`src/game/chat_overlay.cpp` (the drawing), `src/game/online/chat_page.cpp` (the
menu pages).

- **Presentation only.** Nothing of the chat reaches the engine, the sealed
  record, a snapshot, the tick state or NETFP. The session keeps the last 300
  lines in memory and never writes them to disk; the structured trace names a
  line's channel and length, never its text.
- **An own line** waits up to five seconds for its CHAT_RESULT, then reads "Not
  sent.". A line that still waits when the connection is lost goes out again
  after the reconnect's WELCOME with the same request id.
- **The line's language** (`chat::parse`). A plain line goes to the current
  channel. `/l` is the lobby, `/s` the room (the members on the same stage),
  `/i` the instance, `/p` the party; alone they switch the channel, with a text
  they send it there. `/w <name>` (or `/tell`) whispers, `/r` answers the last
  whisper, `/g` (or `/global`) reaches everybody and never becomes the current
  channel, `/notice` is for staff only. Every other line that begins with `/`
  is a command for the server and goes out as typed (channel 5); `/help` lists
  them.
- **Limits before sending:** 120 characters a line, 200 a command, 100 a notice,
  and only the characters of `data/online/chat_charset.txt`, which are those the
  game's font can show. A line that cannot go is answered here, without the
  network: "That line is too long.", "That line has a character the game can't
  show.", "You're not in an instance.", "You're not in a party.", "Lobby chat
  works only in the lobby.", "Room chat works only outside the lobby.", "Nobody
  has whispered to you yet.".
- **Keys.** T opens the line, the keypad's `/` opens it with a `/`, Enter sends,
  Esc closes and keeps the text. Up and Down bring back the last 20 sent lines,
  Page Up, Page Down and the wheel scroll the log, Tab completes a name or
  changes the channel, Ctrl+1 to Ctrl+8 insert an emote. An emote is a word like
  `:smile:` on the wire and a drawn face in the box.
- **Neutral pads while typing.** While the line is open the own pads run neutral
  through the normal sealed path, and every key, text and wheel event belongs to
  the line (F1 and F11 pass). After it closes the pads stay neutral until every
  key and button is up, so the Enter that sent a line never presses A. The
  arrival prompt's keys wait too.
- **The font.** Box, line and notice draw the glyphs of the game's NORMAL font
  with a dark outline. It has no `/` and no `;`; the client composes them from
  other glyphs.
- **The box** stands at the window's left edge with its foot at 62 % of the
  height: 6 rows, 12 while typing. A line shows for `[chat] fade` seconds (10)
  and fades out in 0.5 s. The box hides in movies and, with `hide_in_scenes`, in
  scenes. Missed whispers and party lines leave a short "new" mark.
- **Colours:** lobby and room white, instance light blue, party green, whispers
  pink, system lines grey, notices and warnings gold, Global orange with a "(G)"
  mark.
- **A notice** stands centred in a dark band at 32 % of the height, over
  everything, the F1 menu included: 4 s and 0.06 s a character, at most 12 s,
  one after the other.
- **Global** can be switched off on this machine (`[chat] global = off`): its
  lines are dropped when they arrive and `/g` is refused here with the place of
  the switch. Nothing on the wire changes.
- **Settings** `[chat]`: `box` (on, auto, whispers, off), `fade`, `timestamps`,
  `name_colours`, `hide_in_scenes`, `system_lines`, `global`, `scale`, `key` and
  `phrase1` to `phrase16`, the quick phrases. *Auto* is Android's default: the
  upper box stays brief while the second screen shows the log.
- **Controller and second screen.** One set of facts and requests
  (`OnlineUiState::chat`, `chat_ask`) feeds three pages: the F1 menu's Online
  tab with a keyboard of its own on the screen, the console menu's *Online >
  Chat* and the second screen's *Chat* tab. Another member's line opens their
  card: *Whisper*, *Block* (the command line `/block name`) and *Report* with
  reason 5 (REPORT, 19.18). While a field of the second screen has the keyboard
  the own pads are neutral as well.
- Offline, in local co-op and in LAN games there is no chat.

### 19.35 Join next to the host (release 0.2.6): the client's prompt

The wire is JOIN's `spawn`, OPTIONS' `travel` and CHOICE 4 (19.18); where the
engine puts the player is 19.9.3. This section is the prompt's part
(`src/game/online/session_prompt.cpp`, `src/game/online_prompt_ui.cpp`),
presentation only.

**The second step.** *A* on an instance row sends nothing yet. It opens the
row's step in the same window, headed "\<host>'s instance - \<host> is in
\<stage>", with up to two lines:

| Line | Answer | When it can be chosen |
| --- | --- | --- |
| "Go to \<host>" and a word from the table below | CHOICE 4 *travel* | the row's travel state is now, boss fight, reconnecting or busy; then it is preselected |
| "Enter at \<arrival stage>" | CHOICE 1 *join*, the walk-in | the row's own state can be chosen (19.7.2) |

- A row opens when at least one of the two can be chosen: a *Story not here yet*
  row by its travel alone, with "Go to \<host>" only. A full row never opens.
- The cursor rests on lines that can be chosen. *B* goes back to the list with
  the cursor on the row.
- A refresh (19.7.3) keeps the step on its row, found by `wid`, with the new
  words. A row that went or can no longer be opened closes it.

**The words of the travel state:**

| State | Word | Can be chosen |
| --- | --- | --- |
| 0 now | none | yes |
| 1 boss fight | "(boss fight: waits)" | yes, the join waits |
| 2 reconnecting | "(reconnecting: waits)" | yes, the join waits |
| 3 busy | "(busy: waits)" | yes, the join waits |
| 4 other quest | "(other quest)"; "(on a later floor)" for a host on a dungeon's later floor | no |
| 5 too long | "(too far to catch up)" | no |
| 6 hub | "(saving)" | no |

**On the loading screen.** A travel reads "Joining \<host>...", whether or not
anybody plays at the arrival stage.

**The boss question** (BARRIER_WAIT with reason 3, *boss lock*):

- After a travel: "\<host> is in a boss fight. A: Wait B: Enter at \<stage>".
  After a walk-in: "\<name> fights a boss. A: Wait B: Go alone".
- *A* sends BARRIER_CHOICE 0 *wait*. The question stays with "Waiting." or
  "Waiting for the fight to end." in place of A, so *B* is still open; the five
  seconds of 3.4 do not run while the server holds the barrier.
- *B* sends BARRIER_CHOICE 1 *alone*: "Entering at \<stage>..." or "Going
  alone...".
- It reads the pad's A and B and the keyboard's Enter and Backspace, as fresh
  presses only, and never while the F1 menu or the chat line is open.

**What BARRIER_OK says after a travel** (its `notice`): *went alone* (5) reads
"You entered at \<stage>.", *hold expired* (4) "\<host> was busy; you entered at
\<stage>.". Later barriers read the notices as always.

**Scripted runs** (`DW4_ONLINE_AUTOCHOICE`, 19.24) answer without the step, so
`travel` sends CHOICE 4 directly; `enter` takes the first row that offers both
and goes through the step with its own keys (A, Down, A).

### 19.36 The party's Follow and join later (release 0.2.10)

When the party's leader leaves the lobby and arrives in a field or a dungeon,
the members in a lobby are asked whether they follow. Later any member who is
out can be joined, from the Party page or with `/follow` and `/join`. The
follower arrives next to the member as a guest on the host's story. The
client's part is `session_follow.cpp`; nothing of it is in the simulation or
in a tick.

#### 19.36.1 The messages of protocol 58

Protocol 58 added these messages and changed nothing in the ticks, so games
of protocol 57 and 58 played together. Since protocol 59 (6.12) every game in
the world knows them.

PARTY_OP: op u8 | argument u32 | name str.

| Op | Argument | Name |
| --- | --- | --- |
| 7 follow, 9 stay | the offer's id | empty |
| 10 join | the member id of a PARTY_STATE row, or 0 | with 0: a name, or empty for the leader |
| 11 cancel | 0 | empty |
| 12 the departure could not start | the request's id | empty |

FOLLOW (server, 0xA0): op u8 | id u32 | member u32 | inst u32 | visit u32 |
state u8 | reason u8 | seconds u16 | name str | stage str. Unused fields are 0
or empty.

| Op | Meaning |
| --- | --- |
| 1 OFFER | the leader is out: the offer's id, who, where, how many seconds to answer |
| 2 OFFER_CLOSED | the offer's id and a reason |
| 3 STATUS | the request's id, its target, its state, the seconds left (0: no limit) |
| 4 END | the request's id (0: refused before there was one) and a reason |
| 5 DEPART | leave the lobby stage `inst` / `visit` now |
| 6 KNOCK | somebody waits at the receiver's START menu: who, and how many (in `state`) |

States: 1 waiting, 2 a boss fight, 3 the START menu, 4 leaving, 5 joining, 6 no
free slot yet, 7 nobody alive there.

Reasons: 0 none, 1 arrived, 2 cancelled, 3 not in the party, 4 the target is
not out, 5 offline, 6 full, 7 removed, 8 not available, 9 other game data, 10
already there, 11 others play in the follower's own instance, 12 a guest
elsewhere, 13 busy, 14 timed out, 15 too long to catch up, 16 failed, 17 the
target moved on, 18 yourself.

An op, state or reason the client does not know is no error: it shows its
general text. BARRIER_WAIT's flag 2 says that a held join waits for the
target's START menu.

#### 19.36.2 Offers and requests

- **The offer** is a popup in the member's own lobby: *Follow* or *Stay*. It
  shows only while the player is free; while they talk, shop or have a menu
  open its clock stands still. Presses count only after half a second and once
  A and B were both up, so that a press meant for the game does not answer it.
  Without an answer it says *Stay*. A setting switches the question off; the
  chat then tells where the leader went.
- **The request** starts with *Follow*, *Join* or the command. Its state is a
  line at the top of the screen, and it can be cancelled until the departure.
  There is one at a time.
- A request waits while the target loads, plays a scene, fights a boss or has
  nobody alive. The visibility of the instance does not matter for a party
  member, nor does how far the own story is.
- **Who can leave:** a member in a lobby, or alone in a field of their own. A
  host with guests, and a guest elsewhere, are refused with a line, because
  somebody else's instance would end or lose a player.

#### 19.36.3 The way

From a lobby the client takes the home departure when DEPART names its current
visit (it answers op 12 when it cannot start just now); from an own field the
departure comes as the tick event HOME. At the barrier the relay sends the
follower to the target's stage, and the join places them next to the target
(19.9).

A way that breaks off ends in the own lobby on the own story, with a line that
says why. A follower who has arrived is an ordinary guest and stays one when
the party ends.

#### 19.36.4 The START menu and joins that never apply

A player alone in a stage pauses the game with START (5.3), and a join could
not apply in a paused game. On KNOCK the client closes the menu through its own
pad: the engine sees an ordinary press, in the log like any other, so no
machine computes differently.

A join that the relay gave up while the client had just applied it leaves an
engine in a visit that gets no ticks any more. `Session::on_barrier_ok`
recognises this (`given_up`) and takes the way of any other failed join: back
to the stage or the lobby the barrier names.

#### 19.36.5 Counters

*Kept with the server project; the client needs only:* nothing.

#### 19.36.6 A running game loads the character again after a trade

A trade on the website changes the character. A game that was still running
then has to load it again: its reconnect is answered with `ERR ticket`, a save
of it with 409 (9.1.6). The session ends or stops saving, and the player reads
that *Play* loads the character again. A save the server did not take stays in
`backups/`. *Play* itself is never refused for this.

The same holds for a game that is too old. A game of 0.2.10 (protocol 58) that
is in the world while the server is updated to 0.3.0 asks for a ticket for its
reconnect every two seconds. A 426 to that call would let it ask without end
("Connection lost, reconnecting...", as every game before 0.3.2, 19.17.3), so
`POST /world/ticket` answers it like any other, and the relay's handshake,
which looks at the protocol first, refuses it with `ERR protocol`. 0.2.8 to
0.2.10 end their session on it ("The
server runs another version of the game's online protocol (this game's is 58):
the game or the server needs an update.") and keep the save on the PC, where
the updated game finds it. That save holds the character as it was at the end.
Its story is the last one the server confirmed, so story progress made alone
after the connection went is lost. `POST /world/enter` and the login answer 426
as before; a game whose protocol the relay still speaks, but which is refused
for its version, gets `ERR ticket` and at its next *Play* the 426.

A report of unlocks or counters from a game that is too old is answered with
503 `client_outdated`, not with 426: a game drops what is refused for good, and
keeps and repeats what gets a 5xx.

#### 19.36.7 `/goto name`: the member's exact position

`/goto` is a request of 19.36.2 with every wait and text of it. After the
arrival the member is placed once at the target's position. The placement is
the engine's own teleport event: in a stage group as a tick event, so every
machine moves the figure in the same step, in a lobby stage as STAFF_OP
(19.14). It waits until both figures stand on the ground outside a scene and a
fight and no own window is open; when that takes too long the member stays
where they arrived and reads a line. In the same stage or lobby stage as the
target `/goto` moves nobody.

A target in a lobby stage works too. The member goes home on their own story
then, always into `stagML11`; `stagML12` and `stagML13` only where their story
has opened these stages in the same way (from phase 4 on, or in phase 1 or 2
when both are in the same phase). `stagML02` is never a target, because its
scripts move the story on.

The client does not name such a teleport in its uploads: it changes nothing
that is saved.

#### 19.36.8 `/tp` of an admin who hosts others (release 0.3.0)

*Kept with the server project.* On the wire nothing changed for it: the barrier
is held with BARRIER_WAIT, as for the party's Follow (19.36.4).

## 20. Risks

What to keep in mind when changing the client:

| Risk | Where it is handled |
| --- | --- |
| Something of the original reads *the* camera or *the* first player, and behaves differently with four cameras | 4, ctest `online_cameras` |
| A value of the simulation is missing in the snapshot or in the tick state: a member who joined computes differently later | 6.13, 7, ctest `tick_state` |
| Two compilers or processors compute differently | 6.12, [ANDROID.md](ANDROID.md) |
| Presentation (pictures, sound, figures) writes into the simulation | 4.4, 6.8 |
| A lost packet on TCP is felt as a stall | 6.4 |
| A player in an own window can be hit | 5.3, decided so |
| After a fork each side goes on alone; what the other side changed in that stage is gone for it | 5.2, 6.7 |
| A change of the simulation without a new protocol number lets different machines meet | 6.12 |

## Appendix: evidence

The measurements and logs behind this design are kept with the server
project. What the client can repeat by itself is in section 16.

## Appendix: byte layouts of round S1 (membership lane)

What an engine hands to another one: the stage snapshot, a player's carry and a
barrier's result. The server passes these bytes on. All of them use the save
state's archive (`include/dw4/engine/state_archive.hpp`): little endian, `bool`
and `u8` one byte, `int`, `i32`, `u32` and `f32` four, `u64` eight; a string or
vector is a u32 count and its elements, a `std::optional` a bool and the value,
a `std::map` a u32 count and key / value pairs in key order, a `std::array` has
no count, an enum is written as its underlying type.

The layout version of all three is the snapshot's (`kSnapshotVersion`, now 48,
`src/engine/save_state.cpp`). `decode_carry` and `decode_barrier` refuse another
version, another magic, a cut buffer and trailing bytes. Only save state files
may be older, back to 43 (`kOldestLoadableSnapshot`).

**Stage snapshot** (`encode_snapshot`): the save state's fields, and for online
play after the sound state:

| Since | Block | Type |
| --- | --- | --- |
| 43 | OnlineRules | enabled bool, player_cameras u8, leash_off bool, scoped_scenes bool, near_share bool, present u8, leaving u8, boss_lock bool: 8 bytes |
| 43 | the members' personal values | 4 x optional PersonalSession: gate_stage_name optional string, gate_stage_no i32, flags map i32 to u8 |
| 44 | `random_wait_min` | f32 |
| 45 | the staff state, and `classic_keeper` | the staff state's own fields; bool |
| 48 | `classic_xdata`: a restored offline state from before 48 keeps the X-Data shop's old prices until the next stage load | bool |
| 46 | `equip_any` | u8, one bit a slot |
| 47, 48 | the event rates | `engine::BonusRates`, field by field |

The canonical form (`SnapshotForm::canonical`) is the same bytes with 0 for
every stream's `frames_read` (u64). It is what SNAPHASH hashes. An offline
snapshot holds the empty values of all these blocks.

**PlayerCarry** (`encode_carry`, `decode_carry`): magic u32 0x59524143 ("CARY"),
layout version u32, then

1. the PlayerSlot as the snapshot writes it: joined, unique id, name, Digimon,
   weapons, HP and MP, stats, devices, bank, disks, bits, bank bits, X-Data, the
   up and down counters, the equipment lists, the technique list, the base
   tables, cards, the base flags, folder and counters;
2. the BitChip: stage string, position 3 x f32, bits i32, EXP i32, Digimon
   string;
3. the PersonalSession;
4. the player's record, a vector of u8. Nothing follows it.

A carry goes to the server as a blob of at most 65,532 bytes, because it becomes
a JOIN event, whose length is a u16. A new character's is about 2 KB.

**BarrierResult** (`encode_barrier`, `decode_barrier`):

| Field | Type |
| --- | --- |
| magic, layout version | u32 0x52524142 ("BARR"), u32 |
| decision | u8: 0 NEW, 1 JOIN, 2 DISSOLVE, 3 CO_ARRIVE (the engine's numbers; the wire's are one higher) |
| slot map | 4 x i32, old slot to new slot, -1 none |
| co-arrivals | u32 count, at most 4, then per co-arrival the slot i32 and a carry without magic and version |
| own slot | i32 |
| story | optional RoomStory: flags 1024 x u8, folder 12 x u8, counters 16 x i32, revision u32 |
| story mode | u8: 0 merge, 1 replace (19.8.3) |
| dropped flags, folder, counters | three vectors of i32 |
| OnlineRules | 8 bytes as above |
| equip_any, event rates | u8, then the rates field by field |

It never travels: the session builds it from BARRIER_OK and hands it to the
engine (`Engine::set_barrier`).

**The test tools' pad log** (`DW4_PAD_LOG`, `DW4_PAD_REPLAY`,
`src/game/game_main.cpp`; the log in every run, 6.13.9, the replay in test runs
only): per step the host frame before the step as u32, then 4 pads of connected u8, left x and y, right x and y as f32 and
buttons u32: 88 bytes a step. It is not the wire's pad (6 bytes, 6.4).

## Appendix: DW4R2 wire layout (round S1, pinned)

The one layout of client and server, as of protocol 59 (6.12). The code is
`src/game/online/wire.hpp`, `prompt_wire.hpp`, `pad_wire.hpp` and their `.cpp`
files; `tests/online_wire_tests.cpp` holds golden byte vectors, and the server
project holds the same ones. What the messages are for is in 6.3 and 19.18.

**Basics.** Little endian; `f32` is IEEE single.

| Name | Layout |
| --- | --- |
| `str` | u8 length and printable ASCII; a stage name is 1 to 24 of A-Z a-z 0-9 _ |
| `text` | u16 length and strict UTF-8, at most 800 bytes |
| `blob` | u32 length and bytes |
| `pad` | buttons u16, left x, left y, right x, right y as i8 in -74..74 |
| `settings` | 11 bytes: difficulty u8 (0-2), camera u8 (0-1), light u8 (0-1), fast loading u8 (always 1 since 0.3.0 and not read), seed u32, drops u8 (0-1), enemies u8 (0-2), zones u8 (0-2) |
| `rates` | 24 bytes: EXP, bits, drops, X-Data u16 each (percent, 100-1000), five colours u16 (blue, green, yellow, orange, purple; basis points, together at most 10,000), Mods u16 (basis points), least number of Mods u8 (0-5), party EXP u8 (percent, at most 100), boss colour u8 (0-5), flags u8 (1 weapons, 2 armour, 4 bound to the level) |
| `level` | 6 bytes: cap u16 (0-999), grade u16 (1 to cap), exempt slot u8 (0-3, 0xFF none), flags u8 (1 item limits for every guest); none is 0, 0, 0xFF, 0 (6.3) |
| `inst`, `visit` | u32 each: the stage group's id and its stage load count |
| masks | bits 0-3 for the slots 0-3 |

**Handshake.** The client sends one line, the server answers with one:

```
DW4R2 <ticket> <protocol> <dataHash> <settingsHash>\n
OK <member> <serverTimeMs>\n        or        ERR <code>\n
```

Protocol and data hash are decimal, the settings hash is 16 hex digits and sent
as 0 since protocol 49. The ticket comes from `POST /world/enter` (19.5.1) and
is good for one connection. The member id is a u32. The codes are `protocol`,
`ticket`, `data`, `full`, `busy` and `banned`.

**Frames** follow in both directions: type u8, length u32, payload, at most 1
MiB. WELCOME is the server's first frame. State goes in chunks of at most 60
KiB.

**Settings hash** (in BARRIER_OK): FNV-1a 64 (offset basis 0xcbf29ce484222325,
prime 0x100000001b3) over the ASCII text below, numbers in decimal;
`rand=0,0,0,0` while the randomizer is off (seed 0 or no mode on). Since 0.3.0
`fast` is always 1.

```
DW4R2-settings/1;protocol=P;data=D;difficulty=N;camera=N;light=N;rand=SEED,DROPS,ENEMIES,ZONES;fast=1
```

**Tick record** (SEALED, LIVE, STATE_DATA): mask u8 (the slots whose pads
follow), event count u8, the pads in slot order, then the events, each with type
u8, payload length u16 and payload. The mask only says which pads follow; what a
pad does is decided by the engine's own present and leaving slots (6.5).

| Event | Payload |
| --- | --- |
| JOIN 1 | slot u8 (bit 7: this player may wear any equipment), entrance point u8, spawn u8 (0xFF the entrance point; 0-3 next to that slot's player; 0x80-0x83 the same for a moderator's transfer), the carry to the end |
| LEAVE 2 | slot u8 |
| INTENT 3 | slot u8, kind u8 (1 go without, 2 give up, 3 leave, 4 go along), argument i32 |
| LEAD_FROM 4 | tick u32: the member who stays leads alone from it |
| DELAY 5 | slot u8, delay u8: only that member's sampler uses it |
| HOME 6 | mask u8, reason u8 (1 leave, 2 ended, 3 removed, 4 staff) |
| GO 7 | slot u8, point u8, stage str |
| STAFF 8 | 22 bytes: id u32, slot u8, op u8, four arguments i32 (`engine::StaffOpKind`) |
| BONUS 9 | rates |
| LEVEL_CAP 10 | level |
| TEST 0xF0 | development builds only; every other build skips it |

An unknown event type is skipped; a slot above 3 is an error.

**Client to server:**

| Type | Name | Payload |
| --- | --- | --- |
| 0x01 | INPUT | inst, visit, first tick u32, count u8 (1-32), pads |
| 0x02 | LOG | inst, visit, first tick u32, count u16 (1-1200), pads without a gap to the ones before |
| 0x03 | HEADING | inst, stage str, point u8, context hash u64, asked mask u8 |
| 0x04 | BARRIER | inst, visit, barrier tick u32, stage str, point u8, alive mask u8, present mask u8, context hash u64, own carry blob, token u32 (0), plan u16 (0 none, 0xFFFF *New instance*), own settings |
| 0x05 | BARRIER_CHOICE | inst, choice u8 (0 wait, 1 alone) |
| 0x06 | SPLIT | inst, visit, fork tick u32, leavers u8 (the side that moves to the child, not 0), kind u8 (0 exit, 1 in the stage) |
| 0x07 | SNAPSHOT | inst, visit, total u32, offset u32, chunk (the rest; in order from 0) |
| 0x08 | SNAPHASH | inst, visit, canonical hash u64 |
| 0x09 | READY | inst, visit, tick u32, net fingerprint u64, replay rate u32, carry blob, flags u8 (only when not 0: 1 rebuilt from a checkpoint). The tick is a multiple of 60, or after a checkpoint of T the check tick T + 14 or a later multiple of 60 |
| 0x0A | JOIN_AT | inst, visit, tick J u32 |
| 0x0B | NETFP | inst, visit, tick u32 (a multiple of 60, or the check tick of an own checkpoint), hash u64 |
| 0x0C | STATE | inst, visit, tick u32, flags u8 (1 joinable, 2 membership-safe, 4 boss lock, 8 load ended, 16 nobody alive), context hash u64, reason u8 (0 none, 1 entry scene, 2 scene, 3 menu, 4 loading, 5 boss, 6 fork pending, 7 hub) |
| 0x0D | INTENT | inst, visit, kind u8 (as the event; 0x7F development builds), argument i32 |
| 0x0E | STORY | inst, visit, revision u32, phase u8 (0 no claim, 1-7), flags: count u16 and u16 each, keys: count u8 and u8 each, lines: count u8 (at most 32) and counter u8, inst, visit, growth i32 each; owner member u32, owner box u8 |
| 0x0F | PRESENCE | stage str (may be empty), inst, x, y, z, yaw f32, species u8, level, HP, most HP, MP, most MP u16 |
| 0x10 | RESUME | inst, visit, slot u8, last executed tick u32, stage str |
| 0x11 | RATE | replay steps per second u32 |
| 0x12 | PONG | nonce u32, client ms u64 |
| 0x13 | BYE | reason u8 |
| 0x14 | PRESENCE2 | version u8 (1), the PRESENCE fields, clip str (at most 16), flags u8 (1 the clip loops, 2 busy, 4 away), warp counter u8, sender ms u32, weapon str (at most 24). A later version appends; 256 bytes in all (12.1) |
| 0x15 | STATEHASH | inst, visit, tick u32, hash u64, load end u32, flags u8 (1 bytes kept, 2 load end only) |
| 0x16 | CHECKPOINT | inst, visit, tick u32, hash u64, load end u32, total u32, offset u32, chunk |
| 0x17 | CHECKPOINT_BAD | inst, visit, tick u32, reason u8 (1 version, 2 decode, 3 load end, 4 topology, 5 hash), section str |
| 0x18 | PLAN | plan u16, purpose u8 (1 gate, 2 return mat, 3 other), stage str, point u8, context hash u64, group u8 (players who arrive, 1-4) |
| 0x19 | CHOICE | plan u16, inst, visit, choice u8 (1 join, 2 new, 3 back, 4 travel, 5 return, not used), wid u32, visibility u8, flags u8, back point u8 (0xFF: stagML11 point 3) |
| 0x1B | INSTANCE_OP | op u8 (1 visibility, 2 remove, 3 end), argument u32 (the visibility, the member, 0) |
| 0x1D | PARTY_OP | op u8 (1-7, 9-12), argument u32, name str (at most 20) (6.3, 19.36.1) |
| 0x1E | REPORT | member u32, reason u8 (1 griefing, 2 cheating, 3 name, 4 other, 5 offensive chat), wid u32 (0 none) |
| 0x1F | CHAT_SEND | request id u32, channel u8, target str (at most 20), text |
| 0x20 | STAFF_DONE | id u32, result u8, where u8, value i32 |
| 0x21 | GESTURE | op u8, gesture u8, inst, visit, tick u32 |
| 0x22 | RUN_TOTALS | inst, visit u32, dungeon str, ticks u32, flags, players u8, damage, defeated, best hit u32 |
| 0x25 | STAFF_LOADED | inst, visit, op id u32, result u8 (19.14.1) |

In PLAN and the gate form's CHOICE `plan` names the question and inst and visit
are 0; at a held barrier `plan` is 0 and inst and visit name the barrier.

**Server to client:**

| Type | Name | Payload |
| --- | --- | --- |
| 0x80 | WELCOME | member u32, inst, visit, slot u8, mode u8 (0 hub, 1 solo-led, 2 sealed), stage str, last tick u32 (0xFFFFFFFF none), delay u8, longest catch-up in seconds u16, flags u8 (1 resumable, 2 PRESENCE2, 4 checkpoints, 8 world, 16 seat held, 32 staff, 64 any equipment), wid u32, box u8 |
| 0x81, 0x82 | SEALED, LIVE | inst, visit, first tick u32, count u16, tick records |
| 0x83 | JOIN_REQ | inst, visit, slot u8 (a mask for *home* and *staff*), the leader's delay u8, kind u8 (1 join, 2 home, 3 go, 4 staff); for *go* the stage str and point u8 |
| 0x84 | BARRIER_OK | the table below |
| 0x85 | BARRIER_WAIT | inst, reason u8 (1 co-arrival, 2 not joinable, 3 boss lock, 4 snapshot, 5 choice: OPTIONS follows), seconds left u16, names: count u8 and str each, flags u8 (1 answer with BARRIER_CHOICE, 2 the target's START menu holds the join) |
| 0x86 | STATE_DATA | inst, visit, total u32, offset u32, chunk of the state blob |
| 0x87, 0x90 | PRESENCE, PRESENCE2 | member u32, relation u8 (1 friend, 2 party, 4 staff, 8 the own instance), then the client's fields |
| 0x88 | RESYNC | inst, visit; a STATE_DATA with the purpose *resync* follows |
| 0x89 | STORY_ACK | revision u32, story blob (1,100 bytes or empty), flags u8 (1 the answer to an own STORY), refused: count u16 and kind u8 (0 phase, 1 flag, 2 key, 3 counter), index u16, reason u8 (`engine::StoryRefusal`) each; owner member u32, owner box u8 |
| 0x8B | PING | nonce u32, server ms u64, arrival margin ms i16, suggested delay u8 |
| 0x8C | CLOSE | reason u8 (1 left, 4 replaced, 5 protocol, 6 abuse, 7 timeout, 8 stopping, 9 account; 2 and 3 retired), text str |
| 0x8E | REASSIGN | old inst, visit, new inst, from tick u32, mode u8, flags u8 (1 departing) |
| 0x8F | NETSTAT | round trip ms u16, spread ms u16, delay u8, margin ms i16, sealed u32, filled u32, late u32, flags u8 (1 in a stream) |
| 0x91 | OPTIONS | the table below |
| 0x92 | CHECKPOINT_ASK | inst, visit, tick u32 (0: the next state-safe tick), flags u8 (1 periodic, 2 diagnosis) |
| 0x95 | INSTANCE_INFO | wid u32 (0: at home), host u32, visibility u8, settings, area str, story label str, members: count u8 and member u32, stage str, level u16, flags u8 (1 connected, 2 lagging, 4 staff, 8 host, 16 in the own stage group, 32 away), slot u8 (0-3 in the own stage group, else 0xFF) each; seats taken, held, reserved u8, grace seconds u16, own role u8 (0 host, 1 guest, 2 staff, 3 spectator) |
| 0x96 | WORLD_NOTICE | kind u8 (1 joined, 2 left, 3 went to, 4 visibility, 5 removed, 6 host away, 7 host back, 8 ended, 9 lagging, 10 lag over, 11 shared progress, 12 restart in, 13 go refused, 14 report, 15 plays apart), member u32, name str, argument u32, text str |
| 0x97 | MEMBER_INFO | member u32, name str, level u16, flags u8 (as the relation above) |
| 0x9A | PARTY_STATE | party u32 (0 none), rows: count u8 and member u32, name str, stage str (at most 16), wid u32, level, HP, most HP u16, flags u8 (1 leader, 2 connected, 4 you) each; the oldest open invite: id u32 (0 none), from u32, name str, party size u8, seconds u8 |
| 0x9B | OFFER | id u16 (not 0), op u8 (1 open, 2 changed, 3 closed), flags u8 (1 show the notice, 2 late, 4 unnamed, 8 the own request waits, 16 the own GO is on its way, 32 a boss fight there, 64 closed with B, 128 opened again without a notice), entrants: count u8 (at most 4) and u32 each, stage str, notice seconds u8, close reason u8 (0 none, 1 left, 2 defeated, 3 ended, 4 over for this player, no closing line) |
| 0x9C | SNAPSHOT_ASK | inst, visit |
| 0x9D | CHAT | channel u8 (0-9), flags u8, sender u32, sender name str, other name str, text (6.3) |
| 0x9E | CHAT_RESULT | request id u32, result u8 (0-10), seconds u32, name str (6.3) |
| 0x9F | STAFF_OP | inst, visit, then STAFF's 22 bytes |
| 0xA0 | FOLLOW | op u8, id, member, inst, visit u32, state u8, reason u8, seconds u16, name str, stage str (19.36.1) |
| 0xA1 | GESTURE_OF | member u32, slot, op, gesture u8, inst, visit, tick u32, reason u8 |
| 0xA5 | RUN_TOTALS_OF | member u32, slot u8, the row of RUN_TOTALS |
| 0xA7 | STAFF_LOAD | inst, visit, op id u32, monster u8 (19.14.1) |

WORLD_NOTICE's argument: for *ended* 1 the host left, 2 was defeated, 3 lost the
connection, 4 a moderator, 5 empty, 6 a server stop; for *go refused* 1 closed,
2 defeated, 3 busy, 4 moved, 5 ended, 6 not offered; for *report* 0 sent, 1
limit, 2 not available, 3 failed.

**BARRIER_OK**, in this order:

| Field | Layout |
| --- | --- |
| the barrier it answers | old inst, old visit |
| decision | u8: 1 NEW, 2 JOIN, 3 DISSOLVE, 4 CO_ARRIVE |
| the stage group | new inst, new visit, stage str, point u8 |
| own slot | u8; the upper four bits are the slots that may wear any equipment |
| slot map | 4 x i8, old slot to new slot or -1 |
| mode, delay | u8, u8 |
| co-arrivals | count u8 (at most 4) and slot u8, member u32, carry blob each |
| story | revision u32, blob (1,100 bytes: flags 1024, folder 12, counters 16 x i32; or empty) |
| notice, names | u8 (0 none, 1 other context, 2 full, 3 too long, 4 hold expired, 5 went alone, 6 join failed); count u8 and str each |
| the instance | wid u32 (0 home), host u32, visibility u8, arrival u8 (0 none, 1 new, 2 joined without a prompt, 3 co-arrival, 4 a guest's NEW) |
| settings | settings, settings hash u64; at a DISSOLVE the member's own |
| story owner | member u32, box u8, story mode u8 (0 merge, 1 replace) |
| redirect | stage str (empty: none), point u8 (19.8.3) |
| level sync | level, always there; none at JOIN and DISSOLVE |
| event rates | rates, only at NEW and CO_ARRIVE; left out they are the normal ones. A JOIN brings them in the state |

**OPTIONS**, in this order: plan u16, inst, visit, stage str, flags u8 (1
refresh, 2 starting, 4 nothing to choose), visibility u8 (the player's default),
preselected row u8 (0xFF: *New instance*), own round trip ms u16, notice u8 (0
none, 1 full, 2 ended, 3 not open any more), the notice's name str, then count
u8 (at most 8) and rows:

| Field of a row | Layout |
| --- | --- |
| instance, host | wid u32, host u32, host name str |
| relation | u8 (1 party, 2 the host is a friend, 4 friends inside), friends inside u8 |
| where | host's stage str, players u8, players at the arrival stage u8 |
| seats | taken, held, reserved u8 |
| story | label str, same story point u8 |
| settings | difficulty u8, badges u8 (1 randomizer, 2 other settings) |
| state | u8 (0 joinable, 1 boss fight, 2 loading, 3 host away, 4 full, 5 arriving, 6 other quest, 7 story not here yet, 8 too long) |
| visibility | u8, 0xFF when it is not told |
| ping | highest round trip in the instance, ms u16 |
| members | count u8 (at most 4) and name str, level u16, species u8 each |
| travel | u8, the states of 19.35 |

**State blob** (STATE_DATA put together): purpose u8 (1 join, 2 co-arrival, 3
resync, 4 resume), slot u8, codec u8 (0 or 2), snapshot blob as the member who
loaded first uploaded it, forks: count u8 and tick u32, leavers u8, kind u8,
side u8 (0 the stayers', 1 the leavers' leads here) each; with codec 2 the load
ticks (count u32 and tick records), the checkpoint's tick u32, hash u64, flags
u8 (1 agreed) and blob; then first tick u32, count u32 and tick records. LIVE
goes on with the next tick.

**Rules the client must follow:**

- The pads of a sealed NEW for the ticks 0 to d-1 go out together with SNAPHASH.
- A joiner replays LEAVE, LEAD_FROM and DELAY of the history like any record,
  but takes LEAD_FROM and DELAY for itself only live: in the history they were
  meant for whoever played then.
- Every copy ignores events for slots that are not on its side of a fork (6.7).
  A JOIN goes with the side that keeps the id.
- BARRIER goes out after the barrier tick. Ticks of the old visit that still
  arrive are dropped.
- A client takes only the BARRIER_OK for its own barrier: it names the inst and
  visit the member parked in, also when a NEW reuses the id with the next visit.
- A held barrier is an answer: the five seconds after which a solo client goes
  on alone (3.4) count from the last BARRIER_WAIT. A prompt and a boss question
  wait without a limit.
- After REASSIGN frames on their way may still name the old id.
- The solo leader answers every JOIN_REQ with JOIN_AT(J), also when the joiner
  went meanwhile. From then on it samples ahead, repeats its last pad for the
  solo ticks before J, logs them and sends the LOG up to J-1; from J on it
  executes sealed ticks only.
- HEADING and BARRIER carry the context hash: only equal contexts meet (3.7).
- A CO_ARRIVE names the others by slot; the engine comes from the snapshot in
  STATE_DATA, not from their carries.
- RESYNC counts only while sealed. A STATE_DATA that reaches a parked member is
  dropped. The own LEAVE in a live sealed tick means that the member goes on
  alone until its next barrier.
- One NETFP per tick number.
