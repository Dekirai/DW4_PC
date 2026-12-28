# Rollback, stage B2: the arena prototype and its verdict

The design is [SEAMLESS.md](SEAMLESS.md) 6.13.6: the client simulates ahead
of the sealed ticks with predicted pads and, when a sealed tick differs,
restores the last confirmed state and simulates again. Stage B2 had one
question: can this engine be restored and simulated again every tick, bit for
bit and fast enough? It is a test program, not a feature. The game plays
exactly as before, and nothing here is built unless the CMake option
`DW4_ROLLBACK_PROBE` is on.

## Verdict

**GO for the arena on the PC. Android passes on the emulator; a real handheld
is not measured yet and stays in today's delayed mode until it is.**

- Restoring and simulating again is exact: no mismatch on any confirmed tick
  in any run, on any of the four stages, on Windows and on Android.
- None of the three NO-GO conditions holds: no state outside the arena that
  cannot be fixed, no host write left open in the probe, and a rollback of
  four ticks costs 3.1-3.8 ms at the 95th percentile (the limit for a NO-GO
  was 6 ms).
- Not every goal was met. The costs at the 95th percentile sit on their limits,
  mostly just above them, and the picture writes more pages than wanted in two
  of four stages. By the plan's own rule that moves the picture's caches out
  of the arena (the "render split") into stage D2.
- The portable tick state is no fallback for this: it costs about four times
  as much and refuses ordinary predictions.

This proves the mechanism in a test program. It does not prove the game's own
host code, the sound or play over a network.

## What was built

| Part | Files |
| --- | --- |
| The state arena behind one interface (`StateArena`: begin, collect, restore, commit) | `src/rollback/state_arena.hpp` |
| Windows: a region with `MEM_WRITE_WATCH` and a full shadow copy | `src/rollback/state_arena_win.cpp` |
| Android: a memfd shadow, a private copy-on-write view, a `/proc/self/pagemap` scan, optionally the often written pages kept (`keep_hot`) | `src/rollback/state_arena_android.cpp` |
| An allocator whose whole state lies inside the arena, with a poison mode and a heap walk | `src/rollback/arena_heap.*` |
| `operator new` / `delete` replaced in the probe only: new goes by the thread's open scope, delete by address | `src/rollback/arena_new.cpp` |
| Host memory for the engine's statics and thread-locals (`HostAlloc`, `DW4_ON_HOST_HEAP`); plain `std::allocator` without the option | `include/dw4/host_alloc.hpp` |
| Detectors for state that escapes the arena | `src/rollback/escape_scan.*` |
| The probe itself | `tests/rollback_probe.cpp` |

One epoch per tick, as the product would run it: restore to the confirmed
tick, simulate the newly confirmed tick with the true pads, commit the pages
it wrote, simulate the predicted ticks to the frontier, draw the picture.

## What counts as evidence

A fingerprint taken right after a restore reads arena memory only, so it is
equal almost by construction and proves nothing about state that lives
elsewhere. The verdict therefore rests on these:

1. **Every confirmed tick** has the net fingerprint of a straight run on the
   normal heap, and every twentieth safe tick the same tick state hash, also
   after deep trials (1-60 ticks of wild pads on every slot, with the
   members' own START windows, with joins).
2. **Escape detectors.** Host memory freed inside a scope, statics built
   inside a scope, and after every deep trial a scan of the program's data,
   the thread's locals and the process heap for pointers into the arena. Planted
   escapes were reported while the fingerprints stayed equal.
3. **The region is compared with its shadow** byte for byte after every deep
   trial, which checks the write tracking itself.
4. **Host writes** between the scopes are counted. This covers the calls the
   probe makes, not the game's own host code (stage D has to repeat it there).
5. **A poison pass**: freed blocks are filled and the heaps are walked after
   every restore.
6. **Repeatability**: two runs give the same digest, which takes in the
   predicted frontiers, the trials' end states and the allocator's state.
7. `det` (two runs of a new game with audio) unchanged with the option off
   and on.

The times come from blocks that do no extra look at the write tracking, with
the rates and depths in a shuffled order over the whole visit. "Total" is
restore, one confirmed step, commit, the predicted steps and one picture
traversal (no GPU work). Everything is headless.

## Results on the PC

The final set is the full first visit of each stage (13,000-20,000 ticks where
the stage lasts that long). The reference PC was never fully idle: other
programs took 10-40 % of the processor. Only the two runs of `stag0102` were
nearly undisturbed, so the limits are judged by those. For the boss stage the
two earlier runs of the same probe stand; its visit ends after 2,337 ticks.

Correctness, per run:

| Stage, members | Confirmed ticks | Deep trials | with a window | topology changed | joins | Mismatches |
| --- | --- | --- | --- | --- | --- | --- |
| stag0102, 4 | 14,609 | 324 | 89 | 87 | 0 | 0 |
| stag0101, 2 | 19,999 | 439 | 205 | 255 | 53 | 0 |
| dng101b1, 4 | 13,055 | 288 | 117 | 115 | 0 | 0 |
| stagBS02, 4 | 2,337 | 219 | 32 | 36 | 0 | 0 |

In all of them: 0 pages written by the host, 0 host blocks freed inside a
scope, 0 pointers into the arena, 0 pages that differ from the shadow, 0 heap
faults (999 or 1,499 walks of each heap per stage).

Against the plan's criteria (`stag0102`, four members, ms, both runs):

| Criterion | 60 Hz | 144 Hz | Limit | Verdict |
| --- | --- | --- | --- | --- |
| Confirmed ticks equal, two runs identical | yes | yes | all | PASS |
| Host writes, heap faults | 0 | 0 | 0 | PASS, for the probe's own calls |
| Depth 4, total p50 | 2.53 / 2.50 | 2.41 / 2.38 | - | |
| Depth 4, total p95 | 3.58 / 3.56 | 3.84 / 3.14 | 3.5 | narrowly missed (1 of 4 within) |
| Depth 4, total p99 | 4.56 / 4.61 | 7.14 / 3.88 | 5 | met in 3 of 4 |
| Depth 8, total p95 | 5.59 / 5.84 | 5.12 / 4.86 | 5.5 | on the limit (2 of 4 within) |
| Depth 4, restore + commit p95 | 0.81 / 0.84 | 0.91 / 0.76 | 0.8 | on the limit (1 of 4 within) |
| Pages added by the picture, of the predicted steps' | 0.51 | 0.50 | 0.5 | missed (depth 4 on the limit, other depths up to 0.57) |
| `det`, option off and on | unchanged | | unchanged | PASS |
| Unit tests, option off and on | 85 of 85, 86 of 86 | | all | PASS |

- **Most of the time is the game's own step.** At depth 8 the re-simulation
  takes 2.6 of 3.5 ms at the median, and the tail comes from the busy moments
  of the stage. Restore and commit stay near 0.6 ms at every depth.
- **The other stages** at depth 4, total p50 / p95 (more disturbed runs):
  stag0101 1.9 / 2.5, dng101b1 2.1 / 3.5, stagBS02 1.3-1.5 / 2.0-2.9.
- **Pages added by the picture:** stag0101 0.40-0.45, dng101b1 0.18-0.22,
  stagBS02 0.41-0.57. Short runs had shown 0.31-0.43 for stag0102; the full
  visit corrected that.
- **Single slow ticks** of 20-40 ms appeared in the deeper blocks, in
  different places in the two runs. They look like other programs, which is not
  proven. The matrix of stage G has to look at them.
- **Memory:** 47-55 MB of arena in use and the same again as its shadow.

Against the portable tick state on the same ticks: 8.8 ms at the median of
depth 4 where the arena takes 2.3 ms (`stag0102`). Per tick it takes 3.9-4.5
times as long at depth 4 and 2.9-3.7 times at depth 8 (the three longer
stages). It also ends at ordinary predictions: a predicted topology change
makes the restore refuse.

## Results on Android

Emulator, x86_64, API 33, kernel 5.15, inside the app in an optimized build;
`stag0102` with four and `stag0101` with two members, 5,000 ticks, three runs.

| Criterion | Result | Limit | Verdict |
| --- | --- | --- | --- |
| Confirmed ticks equal | 0 mismatches; the reference chains equal the PC's | all | PASS |
| Depth 4, restore + commit p95 | 0.52-0.75 ms | 1.5 ms | PASS |
| The same with the page faults it causes in the steps, p95 | 1.06-1.38 ms | 1.5 ms | PASS, little margin |
| Restore with the written pages swapped out | 587 of 587 pages right; 57 and 59 swap trials | all | PASS |
| Depth 4, total p95 | 2.8-4.6 ms | none for the emulator | |
| With the often written pages kept (`keep_hot`), tracking with faults p95 | 0.60-0.73 ms | 1.5 ms | |

A harsher estimate of the page faults puts the third row at 1.35-1.55 ms.

For a handheld this only allows an estimate: total 5-8 ms at the median of
depth 4, 3-6 ms with `keep_hot`, against a wished 8 ms at the 95th percentile.
Without `keep_hot` it would probably miss that. The arm64 code has
only passed a syntax check (without the entry file) and has never run.

## On top of 0.2.10

This branch holds the prototype merged with 0.2.8, 0.2.9 and 0.2.10. `det` is
the same as the release's with the option off and on, 89 of 89 unit tests pass,
and the reference chains of `stag0101` and `stag0102` are the ones of 0.2.7.
5,000 ticks each on both stages: 0 mismatches and no finding of a detector,
with 46 of 61 and 39 of 59 trials that changed the weapon in hand by the D-pad.

## What 0.2.8, 0.2.9 and 0.2.10 changed for the arena

The merge had no conflicts. A comparison of the writable data symbols of all
engine and core objects (0.2.7 against 0.2.10) shows **no new static with
heap content**: only four more `manager_type_id` numbers, which hold no arena
memory. The new simulation state (`OnlineRules::equip_any` and `bonus`,
`ModelRam::item_bits_rate`, `ItemDevice::favorite`, `legacy_controls_`,
`ModelScriptContext::crowned_on_hit`) lies inside the Engine and is covered
without any work.

What the next stage must know:

| New | Why it matters |
| --- | --- |
| The D-pad cycles the equipped weapons in play | One predicted press recalculates the player, makes a weapon model (a topology change) and may load a package. Undone loads were rare before and are ordinary now, so the document store is needed from the first playable build. The probe has trials for it. |
| Minimap, `GlobalMap::replace_floor` | A second holder of copied draw items, with their palette `shared_ptr`s, across frames (`filtered_`). Rule 2 of the contract applies to it as to the interpolator. |
| Minimap, `MapMarkers` and `GlobalMap::upload` | Host caches keyed by the stage's name and snapshot serial and by a "built" flag. A stage load that is undone and done again can meet the same serial; drop these caches after a rollback across a load. |
| New host setters `set_equip_any`, `set_bonus_rates`, `set_guest_level` (0.3.0), `online_forget_gate_stage`, the redirect of a JOIN | They write engine memory outside a step and need the arena scope, at the confirmed tick. |
| `redirect_pending_stage` and the exact `/tp`, `/goto` | They act on a sealed tick or a barrier, which the frontier must not pass. |
| A lone member's START closes for a join (0.2.10) | The host writes the own pad from what the engine shows. The pad must be decided once, at the frontier, and re-simulation must use the stored one. |
| START alone in an instance uses the shared window and pauses the stage | The other members' windows stay own programs. Alone there is nothing to predict. |
| `crowned_on_hit` in the kill event, the event toast | Outputs: from confirmed ticks only, or they repeat. |
| Late pads counted as runs, a lower delay after humps (0.2.10) | Under rollback a filled own pad is a visible correction of the own character. The relay needs a stricter late target for predicting members, by a flag per member. |

Found while listing these, older than 0.2.8: the host writes plain engine
fields, some in every frame (`picture_widen`, `picture_previous_view`,
`title_online_entry`), some on occasion (the debug camera, the display text).
Each is a host write into the arena that the contract forbids. They become parameters of
`Engine::render` or setters with a scope.

## What the next stage takes over

Next is **D1, the contract in the game itself**, in this order:

1. The arena, its allocator and the replaced `operator new` in `dw4_game`,
   opened only for an online session with rollback on. Offline and with the
   switch off nothing may allocate differently (`det` decides).
2. The Engine placed in the arena; scopes at every host entry (setters, joins,
   barriers, restore, the picture); `get<T>()` as the probe has it.
3. The CRT's `codecvt` facet and list node are made before the first scope
   (open one file stream), and the engine's lazily built tables stay on the
   host heap as the probe has them.
4. The detectors of the probe as a debug mode of the game: host writes,
   foreign frees, the root scan, the shadow comparison, the poison mode. The
   probe exercises only its own host calls, so D1 is where the first real
   findings are to be expected.
5. The plain host writes named above.
6. Pointers the host keeps. A restore leaves every object at its address, but
   what a predicted tick made is gone after it and what it had replaced is
   back. So no pointer to a manager, model, node or window may outlive a
   restore. 0.2.10 fixed a crash of this kind: the frame loop had kept the
   title manager while a join's state made the managers anew. With rollback
   the chance for it comes every tick.
7. Sound serials and the snapshot serial roll back too and are given out
   twice. Host caches keyed by them need the rollback's count beside the
   number. The counters that do not roll back (`GeometrySerial`, the models'
   generation, `manager_type_id`) are read only by the renderer, the title
   entry and the test driver, not by the simulation; the price is a repeated
   upload of the water and text meshes made again.
8. On Android `keep_hot` on, with the host-write check in debug builds only
   with it off.

The serializer stays the torture test's cross-check and the join's format. It
is not a fallback any more: see the comparison above.

## Remaining stages

The plan's unit is an agent day. B2 was planned at 5-7 of them and took about
one working day (by the commit times, without the waiting for a free test
machine), so the unit is generous for isolated test code. That ratio must not
be carried over: the coming stages change the game's own
code, need reviews and have parts only players can judge (sound, corrections).

| Stage | Content | Agent days | Can start |
| --- | --- | --- | --- |
| D1 | The contract in the game, above; built and tested on the PC, [ROLLBACK_D1.md](ROLLBACK_D1.md) | 4-7 (was 6-9; allocator, statics, detectors exist) | done but for Android |
| D2 | Host stores for documents and sound banks, draw lists and palettes, and the picture's caches out of the arena | 6-14 | with D1 |
| D3 | The sound split: the mixer on the host, music from confirmed ticks, effects once | 3-6 | after D1 |
| D4 | Outputs from confirmed ticks only: achievements, story, uploads, a pending-write layer over the memory card | 3-7 | after D1 |
| E | The session: the frontier, reconciling, the cap, holds at barriers and loads, falling back to the delayed mode, counters in the log | 4-8 | now, against the serializer as a test backend |
| F | Presentation: blending corrections, taking over effects, the F1 switch | 3-5 | after E |
| H | Android product backend and runs on the device | 2-4 (was 3-5; the backend exists) | after D1 |
| G | Scenario matrix with latency and loss, joins, 144 Hz with GPU work, a long soak | 4-6 | last |
| | **Sum** | **29-57** | |

Order of risk: D2 (a document or a sound bank still held by another thread
after a restore is a crash), D3 (audible faults), then E.

**What can ship first**

- **0.3.0:** no rollback a player can feel. Useful and harmless there: the pad
  recorder (a switch, off by default), so that real partner pads show how
  often a prediction is wrong, and the host stores of D2 as a change without
  effect on play, which then get tested by everybody before rollback depends
  on them.
- **The first usable part is "instant input, PC only":** an F1 switch, off by
  default, in sealed fields and dungeons; lobbies, loads and forks stay as
  they are. It needs D1, D2, a simple D3, D4, E, the switch of F and a short
  test matrix, about 23-45 of the days above. Rollback stays inside one client and every
  confirmed tick stays bit-identical, so no protocol change is needed and
  players with and without it share an instance.
- **Handhelds** follow with H when a measurement on the device allows it.
  Until then they play in the delayed mode.
- The serializer-only PC version once considered as a quicker first step is
  not worth building (see the comparison).

## Running the probe

    cmake -S . -B build/rbprobe -G Ninja -DCMAKE_BUILD_TYPE=Release -DDW4_ROLLBACK_PROBE=ON
    cmake --build build/rbprobe --target dw4_rollback_probe
    dw4_rollback_probe --unit
    dw4_rollback_probe GAME_DATA --stage stag0102 4 --ticks 20000

`--cold` leaves out the warm-up and shows which statics it hides, `--depths`
and `--rates` pick the blocks, `--keep-hot` and `--pageout-every` are for the
Android backend ([ANDROID.md](ANDROID.md), "The rollback arena probe").
