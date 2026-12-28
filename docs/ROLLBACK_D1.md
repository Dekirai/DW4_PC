# Rollback, stage D1: the contract in the game

The follow-up of [ROLLBACK_B2.md](ROLLBACK_B2.md) (the arena prototype and its
verdict); the design is [SEAMLESS.md](SEAMLESS.md) 6.13.6. D1 puts an online
session's engine into the state arena inside the game itself and makes every
host access keep the arena's rules. It predicts nothing yet: no player feels a
difference, and the session, the frontier and the F1 switch are later stages.

Status: built and tested on the Windows PC ("What the first build showed", at
the end). Offline, with both options off and with them on, the game plays,
sounds and looks exactly as before; online play without the switch has not been
compared yet ("Not shown yet"). Android has not been built.

## Switches

| Switch | Where | Effect |
| --- | --- | --- |
| `DW4_ROLLBACK` | CMake option, off | the arena library, the replaced `operator new` in `dw4_game`, the engine's entry scopes |
| `DW4_ROLLBACK_PROBE` | CMake option, off | the same library and scopes for the probe; the game stays as it is |
| `DW4_ROLLBACK=1` | environment, a `DW4_ROLLBACK` build | an online session's engine lives in the arena |
| `DW4_ROLLBACK_ARENA_MB`, `DW4_ROLLBACK_KEEP_HOT=0` | environment | the arena's size (256), Android's `keep_hot` off |
| `DW4_ROLLBACK_GUARD=<modes>` | environment | the detectors, below |
| `DW4_ROLLBACK_TORTURE=<seed>[:every[:depth]]` | environment | the torture mode, below |

Both CMake options define `DW4_ROLLBACK_ARENA`. Without them no source compiles
differently. With the build option on and the environment switch off, or
offline, nothing allocates differently: `det` must give the same results in
all three cases.

## Where the engine lives

`EngineHome` (src/game/engine_home.hpp) holds the program's one engine and
replaces it in place. The `Engine` object keeps its address for the program's
life. With the switch on the arena is made once at the program's start and the
object is always its first block; only an engine made for an online session
(`EnginePlace::session`) is built inside the arena's scope, so
`Engine::home_heap()` is null for every other one and no entry opens the arena.
The home is also registered (`rollback::set_home`) only while such an engine
lives: an offline engine's own members lie in the arena's range too, and an
entry that finds its object by the address must not open the arena for them.

Between two sessions `StateArena::reset()` empties the arena instead of making
a new one. It never takes the region's first page away: the heap's own fields
lie there, and any thread's `operator delete` reads them at any time to find a
block's owner. What a session's engine leaves behind (someone outside still
holds it) is a line on stderr.

An exception of a session engine's constructor arrives as a
`std::logic_error` or `std::runtime_error` of the host's with the same text: the
original may hold arena memory, which the next `replace()` empties. For the same
reason an exception that leaves an entry must not be kept over a restore or a
`replace()`; nothing checks that yet.

Before the first scope the home warms up what the C++ runtime builds lazily and
keeps for good (the `codecvt` facet and its list node of the first file
stream, the locale of the first string stream). A build with MSVC's iterator
debugging refuses the arena: its containers allocate a proxy each when they are
made, the engine's process-wide lists too.

## Entries

Whoever changes an engine from outside goes through an entry
(include/dw4/state_scope.hpp). An entry opens the engine's own heap, so that
what it allocates belongs to the state; the outermost entry of the thread is
what the detectors see.

- Every public function of `Engine` that changes it begins with
  `DW4_ENGINE_ENTRY(kind)`, every host-called one of a manager with
  `DW4_OBJECT_ENTRY(kind)`.
- A rare plain write (`engine.cheats()`, a field of `GameSystem`, a message the
  host sends) stands in a block with `DW4_ENGINE_WRITE(engine)`.
- Kinds: `step`, `write`, `picture`, `sound`. A `write` belongs to a confirmed
  state: at a predicted one the next restore undoes it.
- A const function that fills a cache of the engine must not do so for a caller
  outside an entry (`Engine::get<T>()`, `Messenger::candidates` and
  `CollisionWorld` show how: they answer without keeping).
- Reading takes no share: a `shared_ptr`'s count lies in the state, so a copy of
  one is a write (`MotionChannels::list()` beside `list_owner()`).
- What the host calls in every pass (`set_port_events`,
  `set_title_online_entry`, `set_picture_widen`, `set_mix_gains`, the `take_*`
  functions) opens an entry only when there is something to change. `pads()` is
  kept up to date by the step, a restore and `end_own_scenes`, so that asking
  for it writes nothing.
- `save_tick_state` and `tick_state_hash` are entries (`step`) although they
  only read: their archive serves both directions. Their bytes are the host's.
- A manager handed to `add_manager` outside a step is made under
  `DW4_ENGINE_WRITE`.

Values cross by a deep copy: `cross_in` for a by-value parameter, `cross_out`
for a field the host takes, `host_copy` for a returned value built inside. A
shared pointer may cross only to an object the host owns and nobody changes.
The one exception is the memory card (`save::MemoryCard`), which the engine
writes in the save room: `SaveUtilManager` runs that write with the host heap
open, so the bytes the card keeps, and the old ones it frees, are the host's.
What a session hands over from the wire (a load snapshot, a tick state) crosses
as bytes and is decoded inside the entry (`Engine::restore_bytes`; a
`StageSnapshot` given to `Engine::restore` from outside takes the same way).

Statics and thread-locals of the engine that hold heap memory take it from the
host (`HostAlloc`, `HostScratchAlloc`, `DW4_HOST_HEAP_SCOPE`,
include/dw4/host_alloc.hpp): they outlive every restore. The marks have no
effect in the core library's sources (dw4_core knows no arena): a static there
is made by engine code on the host heap before the entry, as
`SoundManager::render` does with the resampler's table.

The test `rollback_contract` (tests/rollback_contract_tests.cpp, in every build)
holds these rules against the sources as far as their text shows them: the
statics, the plain writes of the game, the pointers its headers keep. A new
exception goes on the test's list, with its reason. A namespace's variable
without `static` counts as one unless it is const, and a static whose elements
own memory beyond its `HostAlloc` (strings in a map) must add them on the host
heap. An owner behind an alias (`using Key = ...`) stays invisible to it.

## The picture

`Engine::render` takes what the host asks of one picture as a parameter
(`PictureView`: the previous view of smooth motion, the debug camera). The
debug camera still ends with the engine it was set for, as when it was one of
its fields. The widening stays a value of the engine (`set_picture_widen`),
because the far sounds of a step ask for it too; the setter writes only a change.

The draw lists are host memory: the lists, the light lists of their items and
the skin palettes are made on the host heap also while the picture's entry is
open. Their pointers to nodes, geometry and textures still lead into the engine
and are good until its next step or restore. The caches the traversal keeps
(SceneCache, the recorded matrices, picture-only state) stay in the arena. (What
SceneCache decodes from a document left it in D2, docs/ROLLBACK_D2.md.)

## What the host may keep

A restore leaves every surviving object at its address; what a predicted tick
made is gone, and what it had replaced is back. So the host keeps no pointer to
a manager, a model, a node, a window or a document over a restore:

- it looks managers up again in every pass and after every call that may step or
  restore;
- a cache that needs an object's identity keys by `AddressKey`
  (src/game/address_key.hpp), which cannot be followed (`AddressMark` is the
  same for the test drivers' tables, which look the live object up again). What
  may be another object at the same address is told by its serial as well: the
  meshes and the picture's streamed particle parts (src/game/stream_geometry.hpp);
- the draw lists and everything copied from them go in the home's drop listener
  (`EngineHome::on_drop`; registered only with the arena), which runs after a
  restore, before an engine is destroyed and before a root scan. They go with
  their memory (`release_list`): a cleared list still holds the old pointers;
- a document goes to another thread only as a pin of its store, and a cache
  knows it by its serial (docs/ROLLBACK_D2.md). Before D2 a session handed none
  to the texture packs' reader, and `GlRenderer::forget_documents()` dropped the
  renderer's records after a restore over a package's load.

The serials of the state (`StageSnapshot::serial`, `Movie::serial`,
`MovieStill::serial`, the play ids of the sound driver) go back with a restore
and are given out twice. A host cache keyed by one uses the mark of
src/game/rollback_counts.hpp: the serial and how often a restore has undone one
of its kind. (Geometry serials never go back.)

## The order of a tick

`restore()`; the host's changes for the next confirmed tick (events, setters);
the step with the true pads; `commit()`; `predict()`; steps with predicted
pads; the picture. D1 calls only `commit()`, after every online step, which
costs what the probe measured and shows the tracking at work, and once more
after a pass of the session that restored a snapshot or replayed steps
(`GameEngineLink::take_engine_moved`: one for all of them). Restores happen in
the torture mode alone.

At a session's end the arena's costs, the detectors' counts and the torture
mode's go to stdout and online.log, one line each.

## Detectors

`DW4_ROLLBACK_GUARD=writes,frees,statics,roots,shadow,poison,confirmed,pictures,stop` or
`all` (src/rollback/arena_guard.hpp) is the probe's set of checks around every
entry of the running game: host writes without a scope (with the page, the
offset in the engine or the allocation), host blocks freed inside one, statics
that took arena memory, new pointers from outside into the arena, the shadow
compared after every restore and commit, freed memory poisoned, host writes at a
predicted state, and writes of a picture. Findings are lines on stderr, at most 20 of a kind (the
counts go on, also from one session to the next); `stop` ends the program at the
first one and is not part of `all`. An unknown word turns every detector off
and says so.

- `writes` keeps a copy of the pages, as much memory again as the arena uses, and
  so names the bytes before and after.
- `roots` takes stock at the engine's start and reports a later pointer once;
  one into the Engine object itself is allowed. `roots:N` scans every N commits
  instead of 600. A host block is named by who made it, and its words around the
  pointer are printed. Any 8 bytes with a value in the region count as a pointer,
  so the arena's address looks like no small numbers or text
  (`StateArena::kUsualBase`), and the stack below an entry is zeroed when the
  entry ends and before SDL's events are read: an object copied to the heap with
  its unwritten parts (padding, SDL's event entries) would otherwise bring the
  pointers of calls that have long ended.
- `statics` finds the new pointers in static data after an entry that built a
  static: a host global that changed in the meantime may be blamed with it.
- `pictures` finds a page written by an entry of the kind `picture`
  (docs/ROLLBACK_D2.md, "The picture writes nothing").
- An entry opened by another thread is one line on stderr, not a finding.

On Android the tracking cannot tell a second write to a page from the first, so
`writes` needs `keep_hot` off and exists in debug builds only; the root scan and
the stacks are Windows only.

## The torture mode

`DW4_ROLLBACK_TORTURE=<seed>` commits after a confirmed step, runs a few steps
with made-up pads and restores. The net fingerprint and every page must be what
they were; the other members' desync check proves the same from outside. It
runs at state-safe ticks and while a stage goes and the next one loads (due every
EVERY-th frame), and ends as soon as a memory card request runs. "over loads" in
its line counts the trials that met a load: without any, a run says nothing about
what a restore does to one. Play goes on after a mismatch;
the first ten are printed with their pads.

## Left to the later stages

- **D2:** done (docs/ROLLBACK_D2.md): documents, sound banks, the picture's
  caches and the renderer's borrowed pointers.
- **D3:** the sound output writes into the arena when the host mixes. Its
  writes after a commit belong to the next one, so a restore between them would
  repeat a piece of sound; the torture mode commits first and mixes nothing.
- **D3 or E:** the extra form's motion (`ExtraFormView`, src/game) starts where
  a picture first sees a sequence. A guess that began one the confirmed ticks do
  not have leaves its start behind, and a later sequence with the same number
  goes on from there: wrong for a moment to the eye, nothing of the state. The
  start should come from the state then.
- **D4:** a step still writes the memory card, achievements and the log at once.
  A restore to a point before a save does not take the card back, so the write
  has to wait until its step is confirmed, and the torture mode must not reach a
  save. The achievements' stage record starts over with every load, also with one
  a restore undoes, so "no damage" is right only once they read confirmed ticks
  alone.
- **E:** handhelds stay in the delayed mode until the device is measured, but no
  code says so yet: `DW4_ROLLBACK=1` puts the arena into any Android build that
  has the option (the measurement of stage H needs that). The session must
  decide it by platform, not by the arena.
- **E:** nobody calls `predict()` in play; the host's writes between the steps
  are not yet queued for the confirmed tick (the detector `confirmed` finds
  them). They are:
  - everything the session's pass applies (a game's start with its story and
    modes, the view slot, barriers, leavers, staff, the extra form's grant);
  - `set_display_text`, `set_title_online_entry` and
    `take_title_online_request`, `set_card_store` after a card conflict,
    `set_port_events` and `take_port_events`;
  - the sound: the mix of a step, the top-ups, the gains;
  - the traversal of a skipped picture and the render after a commit;
  - F1's loading and preset rows and its Debug stage load, and the test switch
    `DW4_ONLINE_TEST_DESYNC`, which draws from the system generator.

## What the first build showed (Windows PC)

`det` is the headless run of 6,000 frames from a new game, the story bot 60,000
frames from two saved characters with a save. The reference is the 0.2.10
development build. Machine: the development PC, shared with other work, so no
time below is a clean measurement.

| | Both options off | `DW4_ROLLBACK` built, switch off | built, `DW4_ROLLBACK=1`, offline |
| --- | --- | --- | --- |
| `ctest` | 90 of 90 | 93 of 93 | - |
| `det`: fingerprints and sound | the reference's | the reference's | the reference's, with `DW4_ROLLBACK_GUARD=all` too |
| Pictures (new game, 144 Hz, four players, town, dungeon, a loaded state, the debug camera with and without one) | equal, up to the noise of two runs of the reference | equal | equal |
| Story bot, 1,000 fingerprints per run | the reference's | the reference's | the reference's |

The noise of two runs of one program: one step of a colour in at most a dozen
pixels in two of the sets, and the "Loaded state" message, which names a time
and goes after seconds of the clock, not after frames.

The last column says nothing about the arena: an offline engine's state never is in
it ("Where the engine lives"), and none of the online clients below drew a
picture. So the way a session's textures take (no document read ahead, each
texture hashed before its first draw, the records forgotten after a restore;
`note_stage` in src/game/host_view.cpp, src/game/gl_renderer.cpp) was looked at
apart, with a throw-away build that puts the offline engine of a test run into
the arena as a session's and commits after every step. Compared with the build
that has both options off, fingerprints and sound were equal in every run, and
the pictures up to the noise above:

| Run (offline, throw-away build) | Pictures | Restores |
| --- | --- | --- |
| New game, town, dungeon, four players, 144 Hz, a loaded state, the debug camera | 237 | none |
| New game, town, dungeon with a texture pack | 122 | none |
| Four players, dungeon, online rules (`DW4_ONLINE=15`), torture mode with two seeds | 128 | 1,887, 0 mismatches |
| The same with one seed and a texture pack | 64 | 1,321, 0 mismatches |
| The same, every restore counted as one that undid a package's load, without and with the pack | 128 | 2,642, 0 mismatches |

The pack holds the textures those runs draw, twice as large and with their
colours turned, so that a missing or wrong replacement shows. No restore undid a
package's load by itself in these runs; the last row makes
`GlRenderer::forget_documents` run after each one.

- Probe: `--unit` 20,029 checks, `stag0102` with four players 20,039 checks, no
  failure; 14,609 confirmed ticks, 324 deep trials, 0 mismatches, nothing
  escapes.
- The tortured visit of `rollback_guard` in `stag0101`: 225 trials, 981 predicted
  steps, 244 pictures, 45 trials skipped at unsafe ticks, 0 mismatches, 0
  findings.
- The release's settings (`DW4_ONLINE_DEV` off, both options off): `det` and two
  picture sets the same as well.

Online sessions of two hidden clients over a local server (`tools/online_test`),
both with `DW4_ROLLBACK=1`:

| Scenario | Detectors (`DW4_ROLLBACK_GUARD=all`) | Torture mode (`DW4_ROLLBACK_TORTURE=1`) |
| --- | --- | --- |
| S1, a shared field | pass, 10,620 shared ticks equal, 0 findings; also without detectors | not run |
| J1, a join from a checkpoint | pass, 0 findings | not run |
| JR, a desync and its resync from a checkpoint | pass, 0 findings | no verdict: on the loaded PC the two missed each other at the gate; 494 trials, 0 mismatches |
| JS2, a joiner that drifts after its join | pass, 0 findings | not run |
| RB1, two saves around a join and a resync | pass, 0 findings | pass, 1,369 trials, 6,255 predicted steps, 0 mismatches |
| M1, J5, S11a, S11b; one client with the switch and one without | not run | not run |

A session's engine takes 45-54 MB of the arena, a commit 73-229 pages on average.
No session left a block behind that someone outside still held.

What was wrong, and where:

- The heap guard's root scan reported pointers that were none: bytes of a glyph
  table that looked like an address at the arena's first base, padding in the
  guard's own lists, and host objects that had copied unwritten bytes from the
  stack ("Detectors" above). The first two were traced to the very bytes; the
  third kind by its neighbours in the block (old stack addresses), and it was
  gone once the dead stack was zeroed. No real pointer was among them.
- `Engine::tick_state_hash` freed its host bytes inside the caller's entry.
- `rollback_entry` compared a session whose common sound banks came in after the
  stage's; a session of the game loads them first.

Not shown yet:

- The scenarios marked "not run" above.
- Online play with the option built in and the switch off. (Both options off, and
  one game of each kind: shown with stage D2, docs/ROLLBACK_D2.md.)
- Pictures of an online session in the arena, compared: the runs of the
  throw-away build above had no join, no resync, no names and no ghost figures.
  Stage D2's scenarios LSP1 and LSP2 draw a join, names and menus. The agent
  that ran them looked at the pictures, no person did; no picture was compared
  with one made without the switch.
- Costs on a quiet machine: the commit after every online step, the detectors,
  the torture mode. On the shared PC a commit took 0.12-0.18 ms on average in
  the runs without the torture mode (0.17-0.99 ms with it), with single ones far
  above that.
- Android: the CMake option alone, with the probe's and in `dw4_det`; the arena's
  `reset()` on the device (its hole in the memfd has never run); a release build
  with the Gradle property must stop.
