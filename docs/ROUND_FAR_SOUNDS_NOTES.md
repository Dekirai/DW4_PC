# Round far-sounds (what is heard online): notes

Branch `fix-far-sounds` from main 353cbe5f (release 0.2.5: game 0.50.0, online protocol 54, LAN 46). The owner's report
of 12 December 2026: online one hears the sounds of other Digimon across the whole map; that should only be so when
you see each other on the screen; the talks of others and switches are heard everywhere too.

**Client only, presentation only.** No protocol change, no server change: a fixed client plays with 0.2.5 clients on
a 0.2.5 server. Each machine decides for its own ears.

## 1. The cause

The original keeps a co-op party on one screen and plays every sound at full volume, without a place: its sound
driver gets a name and a volume, never a position. Online the leash is off (SEAMLESS.md 5), every machine simulates
the whole instance, and the output played all of it: 0.2.4 only took out the sounds of another member's *windows*
(docs/ROUND_FIX_OWS_NOTES.md). What a far member did in the stage was "the instance's" and played everywhere.

**Do another member's talk windows still leak?** No. The window itself (opening, cursor, next page, closing) is the
member's own copy and stays on its machine, as 0.2.4 made it. What carried across the map were three other sounds
around it: the map recorder's own opening and closing (`WINDOW_OPEN2` / `WINDOW_CLOSE2`, cues of `n_recorder` and
`n_recorderdng`), the strike that starts the talk, and, found in this round, the **quick panel** (L / R: open, cursor,
cancel, close) and the **exit prompt**, which only their member sees but every machine played.

## 2. The rule

Online, outside the hub stages (`Engine::scenes_scoped`):

| Sound | Heard on a machine |
| --- | --- |
| started by, for or on its own member (steps, strikes, techniques, hits given and taken, the switch it presses and the door that opens for it, the recorder it reads) | always |
| any source within 100 units of the Digimon this machine's picture shows (behind the camera, just past an edge) | always |
| of a source nobody caused (an enemy's or a boss's own sequence: wind-ups, roars, shots; torches, cannons, a lift's loop) that is not nearer another member's Digimon than this machine's | always (a member alone hears all of them, as in the original) |
| of any other source in the stage: another member's Digimon, the enemies it fights, projectiles, effects, the switches, doors, chests and lifts it moves, map recorders, NPCs, the level up panel and status icons over a Digimon; what nobody caused nearer another member | while the source is in this machine's picture |
| another member's quick panel and exit prompt | never |
| an own window or talk (SEAMLESS.md 5.3) | on its member's machine only (as since 0.2.4) |
| music, jingles, ambience; shared windows and scenes; a wave's or floor's information window; the HUD; shared countdowns (`z3COUNT*`) and earthquakes (`cmQUAKE`) | always |
| everything while a scene that all members watch holds the camera | always |

"In the picture": the source's sphere (middle and size of its body boxes or its model's bound) against this
machine's camera of the same step, with the widescreen widening; it comes in up to 5 % of half a picture past the edge
and goes out from 15 % on, so a source on the edge does not flicker; a sound that plays already keeps 15 % more of the
near circle and of the nearest-member test. A running sound follows its source: 60 ms fade in,
150 ms fade out; out of the picture it runs on silently and comes back where it is by then. Every sound starts at the
level its source has, without a fade.

## 3. Where sounds start, and how each gets its source

Counted over the game's data (2273 documents, 2902 scripts, 197242 cue rows):

| Start | Source |
| --- | --- |
| SE sets of a model's sequences (`update_sounds`): nearly every effect and voice, 31 enemies, 17 final boss parts, 181 stage objects, 60 effects and projectiles, 16 players, the recorders | the model; its members are the one it is, the one it shoots for, and those whose script, strike or technique started the sequence (`ModelRam::sound_members`) |
| `SOUND PLAY` of scripts (53 patterns): music and jingles except the hits of `hit_p_*` (`PC_DMG*`), the countdowns, the final boss's end and the earthquake | the target of the strike and its two members; countdown and earthquake are everyone's |
| a strike's script (`hit_*`) | the model struck, for the member that struck it |
| floor switches (NEAR map) | the switch, for the member standing on it, from the first commands of its sequence on |
| a step mat's script | the members that step on or off, at the first one's Digimon |
| the script of a cleared wave | caused by the members that struck the wave's enemies; the sound's place is the door or gate it opens |
| demo works and posted messages | what they were started with (`DemoWork::origin`, `DeferredMessage::origin`); after a join or restore, where the state only keeps the trigger, the trigger's member |
| refused confirms (`CURSOR_NG`), the quick panel, the exit prompt | their member's window |
| windows (`i_*`, `j_*`) otherwise | the instance's, on every screen |

The 50 ms repeat lock (SOUND PLAY) belongs to the simulation and stays the instance's. When it swallows a second
member's equal sound, the running one gets that member's source as well: both hear it, each for its own strike.

## 4. How it is built

- `Engine::OriginScope` / `SoundOrigin` (engine.hpp): the source of what starts now, carried through scripts, works,
  posts and model updates. Off (one branch) offline, in LAN sessions and in the hubs.
- `src/engine/sound_origins.cpp`: `SoundManager::follow_started` files the origin under the play id,
  `follow_sounds` (once a step, after the managers) finds the source and tests it against the picture, `step_levels`
  ramps the level per AX frame (5 ms).
- `SoundManager::mix_frame`: the level on the streams (steady 0 keeps the decoder running) and on the voices of the
  audio's SNDF copy, by the play id the voice started for, main and reverb sends alike. A level of 1 leaves the mix bit
  for bit as it was.
- None of it is in the tick state, the save states, the fingerprints or on the wire; a state that is read drops the
  entries (what still runs then plays to its end).
- `DW4_TRACE_SOUND=1` names each sound's source ("sound origin") and each decision ("sound heard" / "sound out of the
  picture"); "mix drops" is the output that leaves a sound out.

## 5. Tests

- **Unit tests** (`online_tests`, `far_sounds`): the picture test (the edge, the margin, the source's size, the
  widescreen widening, behind the eye, past the far plane); two engines of one instance in stag0101, one listening as
  member 0 and one as member 1, far apart (strikes, a recorder talk, strikes at once, the quick panel), together, a
  member walking out of the other's picture and back (fade out, fade back, no cut), apart again (the lever and the
  lift): every sound goes by its source, music and ambience play on, both engines give the same fingerprints and hold
  the same sounds; a shared countdown is not followed; offline nothing is followed. All 77 ctest tests pass.
- **Offline unchanged**: the release build's two-by-two `det` runs of the new game to dng101b1 (6000 frames) give the
  0.2.5 fingerprint lines and the 0.2.5 audio dump bit for bit.
- **LAN unchanged**: a two-player LAN session in dng101b1 (the floor map, a broken weapon) with the sound trace on:
  fixed host + fixed guest, fixed host + 0.2.5 guest and 0.2.5 + 0.2.5 give the same fingerprint lines, host and guest
  equal, and no line of the rule (no origin, no decision, no drop) on a fixed machine.
- **FAR1** (two fixed clients, dng101b1): b stays at the start while a fights to the door, opens it and reads the map
  recorder. b's machine leaves out a's strikes, steps, hits, the enemies a fights, the door and the recorder's opening
  and closing (about 270 decisions "out of the picture"); a's own window sounds never reach b. Then b reads the
  recorder beside a: both machines play the recorder and each other's strikes. A member's own sounds are never out of
  the picture on its machine. Fingerprints equal over the whole run.
- **FAR1X** (the same with b on the 0.2.5 client, on the 0.2.5 server): both play through, the fixed machine follows
  the rule, the 0.2.5 machine plays as before (no origin lines), fingerprints equal over every shared tick.
- **OWS1, PL1, MAP1** (own windows, the pause loadout, the floor map's own marker) pass unchanged with the rule on,
  fingerprints equal.

## 6. What could not be attributed, and limits

- **The desert train** (`r_trainz02`, stag0203): its model stands at the origin and runs along the track inside itself,
  so it has no usable place; it is heard everywhere, as before.
- **A stolen voice**: the original has four streams for streamed effects and 48 sample entries, shared by the instance
  in the simulation. A sound nobody here hears still takes one, so in a very crowded stage a near sound can be cut
  short as before. Changing that would change the simulation and need a protocol bump.
- **Right after a join** the sounds that were already running play to their end, whatever their source.
- The volume does not fall with the distance inside the picture: the original has no such thing and the report did
  not ask for it.
- **"In the picture" is the camera's frame, not what is drawn in it**: a source behind a wall but inside the frame
  and the far plane is heard. Testing walls would need the stage's collision against the camera every step for every
  running sound; the report asked for "on the screen", which the frame gives.
- **One sound, two sources**: when the repeat lock joins two members' equal sounds (two steps, two strikes within
  50 ms), the trace line "sound heard" names the first source only; the "sound origin ... also:" line before it names
  the second, which can be the listener's own (FAR1: a's far step heard on b because b stepped at the same time).

## 7. What falls under which rule (counted in FAR1)

Origins the fixed machine gave the sounds of one FAR1 run (about 1100 starts): the members' Digimon (`p_*`, about
590: strikes, steps, hits, techniques), enemies (`e_*`, about 270), effects and projectiles (`x_*`, about 90), stage
objects (`g_*`: rocks, barrels, the boss symbol, cannons, torches, the lift, the lever, the door; about 130), the
map recorder (`n_recorderdng`), own windows (6: a member's own window opening, its cursor and its closing, heard on
its machine only) and a single sound of the instance (`imOPEN01` of the Digimon information window `i_dminfown`, a
window of no member). Every placed source was located; none fell back to "no place found".

## 8. Review corrections

A review of the branch found four points; all four hold and are fixed (client only, presentation only, no protocol
change).

- **Too much was cut.** The first rule silenced every placed source the listener did not cause as soon as it left its
  frame, also for a member alone in its instance and for members side by side: an enemy's or a boss's own wind-up,
  roar or shot behind the camera or just past an edge (its own sequences carry no member, `select_sequence`), a torch,
  a cannon or a lift's loop just off the frame. Offline, in LAN and in 0.2.5 all of it plays. Now a placed source is
  also heard within 100 units of the Digimon the picture shows, and a source nobody caused unless it is nearer
  another member's Digimon than that one (both with 15 % more for a sound that plays already). The camera stands
  about 95 units from its Digimon and shows about 60 to each side there, so the near circle takes in what is beside,
  below and just behind the camera; an enemy that attacks the member is always inside it. A member alone hears
  everything, as in the original; what another member causes far away is still left out.
- **OWS2 was not run again.** Its blanket `!a: mix drops` would have caught exactly the point above (a lone member in
  stag0101). It stays blanket: alone nothing may be dropped, and the comment says so.
- **A joined source restarted the level.** When the repeat lock joined a second member's equal sound to one that was
  mixed already, `follow_refused` marked it fresh again, so the next step set the level straight to 0 or 1 with the
  narrow margin: a heard sound whose source stood 5-15 % past the edge was cut within one AX frame, a silent one
  jumped to full volume mid-waveform. Now it keeps its level and margin and fades if the verdict changes.
- **A floor switch's first commands had the last presser.** The presser was written into `sound_members` after
  `select_sequence`, whose `run_commands` already ran the first batch of `SQ_SW*` under the origin of the switch's own
  update, which held the member who pressed it before. `update_ai_map` now puts an `OriginScope` with the presser's
  bit around `select_sequence`. (Whether a switch of the game data opens anything in its first batch was not checked;
  the order alone was wrong.)

Tests of the corrections:

- **Unit tests** (`far_sounds`): a sound nobody caused at the lever, nearer member 0, far out of 0's picture, is heard
  on 0's machine and not on 1's; one at the lift, nearer member 1, the other way round; member 1 placed 70 units
  beside 0 where 0's picture does not reach strikes, and both machines play it; a member alone in stag0101, walking
  and striking, has 38 sounds followed and none left out, among them a sound nobody caused at the lift, far out of
  its picture. 544 online checks pass; ctest `online`, `tick_state` and `pause_loadout` pass.
- **OWS2** (a alone in stag0101) passes: 23 decisions, all "heard", no "mix drops".
- **FAR1** passes with equal fingerprints: of 1046 followed sounds b's machine leaves 379 out (78 of them nobody's,
  the enemies a fights), a's machine 349 while b is far.
- Not run again: FAR1X, OWS1, PL1, MAP1, the LAN runs and the offline `det` runs. Offline and in LAN the origin
  scopes do nothing and `sound_members` is read by nothing but the online output, so they cannot change there; the
  mixed run with a 0.2.5 client tests the protocol, which this does not touch.

