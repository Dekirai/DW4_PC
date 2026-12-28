# Rollback stage D2: what the disc alone decides lives outside the state

Stage D1 (docs/ROLLBACK_D1.md) put a session's engine into the state arena, with everything it had loaded. A package's
bytes, the objects parsed from them and what is decoded from those never change, though: a commit need not copy them, a
restore need not bring them back, and a load that was only guessed need not read them again. They live in **host stores**
now. The state holds plain references.

The documents, the sound's banks and stream files are in such stores; what a picture keeps for the next one lies outside
the state as well, so a picture writes nothing into it.

It is so in every build. With both CMake options off, and for every engine outside the arena, a store lets go at once,
where the engine's own pointers did before.

## The store

`include/dw4/host_store.hpp`: `HostStore<T>` owns the objects, by a `SourceKey`.

- **Key.** Where the bytes come from: the opened disc (`MountedResources::mount`), the archive and the entry, or a mod's
  file by its logical path. Not the content: two equal files are two documents. `instance` tells the copies apart that
  one engine names at the same time: a file that is loaded a second time while the first one is still named has always
  been a document of its own, with its own nodes and its own number in the tick state.
- **Reference.** `StoreRef<T>`: an address without a count. A count in the state would go back with a restore.
- **Client.** One engine, `StoreMembership`, the first member of `Engine`: it leaves the stores when the engine ends.
- **Release.** Only in a sweep, for which the engine lists what its state names now (`Engine::store_roots`):
  - `SweepRule::confirmed`, right after `EngineHome::commit()`: the live state is the confirmed one, and no restore goes
    behind it. What the engine named at an earlier sweep and names no more goes. What it acquired and never named in a
    confirmed state stays for 32 commits: the load of a wrong guess comes back a few steps later, or its tick is not
    confirmed yet. **Never at a predicted state**, whose next restore may name again what it has let go of.
  - `SweepRule::at_once`, for an engine outside the arena: at the end of `begin_stage_load`, and at the end of a step
    while something is unsettled.
- **Pin.** A host thread takes a real `std::shared_ptr`. A pinned entry stays, can be found again, and goes at a sweep
  after the last pin. Only the main thread makes pins, so "nobody has it" cannot change behind a sweep.
- **Failure.** What the maker throws ends in the store; its text comes back by value, and nothing is kept.

Before something goes, `EngineHome::drop()` runs, as before a restore: the draw lists may point to a geometry of it.

## Documents

`include/dw4/engine/document_store.hpp`: a `StoredDocument` is a document and what is decoded from it alone, each part at
its first use and on the host heap, whoever asks first (a step, a guess or a picture):

| | Before | Now |
| --- | --- | --- |
| Geometry of a mesh | `SceneCache`, by attribute | `StoredDocument::geometry` |
| Transform sequences | shared by the nodes | `StoredDocument::sequence`, a plain pointer in the node |
| Skeleton and clips of an animation database | `AnimationDatabase` | `ClipLibrary`; the loop modes a MOTIONSET sets stay in `AnimationDatabase`, in the state |

Nodes, attributes, clocks, poses and the recorded matrices are state and stay in the arena. The water changes its mesh:
it takes a copy of its own (`SceneCache::own_geometry`), in the state, which every later picture draws.

`Engine::acquire_document(path)` and `acquire_member(member)` are the only ways a load takes. A mod's file is read every
time and shared only with equal bytes. The parse that only measures a file's loading time is not kept. The fonts'
document is a stored one as well.

A tool's, a test's or a room figure's own document is in no store (`StoredDocument::of` gives null): `SceneCache` and
`AnimationDatabase` decode for themselves, as they always did.

`IgbDocument::serial()` is a number no other document of a run has. The renderer's records, the prompts' glyph cells and
the texture reader's scans are kept by it, so a document at the address of one that has gone is another document. That
ended two things of D1: `GlRenderer::forget_documents()`, which dropped the records after a restore over a load, and the
rule that a session hands no document to the reader's thread. `HostView::note_stage` gives it pins, in a session too, so
the read-ahead of a texture pack works there again.

Inside the engine, caches by address stay. They go back with the state, a document the state names never goes, and all of
them are emptied at a stage change. The last one counts more than before: a document that is still in the store when the
stage comes again is found at **the same address**. A new cache keyed by a document needs its line in
`Engine::begin_stage_load` or in a manager's `clear_stage`.

## Sound banks and stream files

`include/dw4/engine/sound_store.hpp`: two host stores, `bank_store()` for the sfp banks with their decoded samples and
`adx_store()` for the whole ADX files of the music, the ambience and the streamed effects. In the state are references
(`sndf::BankRef`, `adx::FileRef`): in the bank list, in the driver's voices, tracks and waiting notes, in the audio's
copy of the driver (`sndf::Mirror`) and the calls it has not replayed, and in the streams' decoders. A decoder's place,
its history and the block it has just decoded are its own, so two streams may read one file.

- **Which loads are one bank.** The key is the document's source, the object in it and whether it is a stage's or a
  common bank. A stage's end frees the loops of the banks that go by the bank's address, so three things must never be
  one object, however equal their bytes are: a common and a stage bank, and a bank that something still sounds from and
  the one that is loaded now. `acquire_bank` therefore takes the first entry with these bytes that the engine does not
  name yet.
- **What keeps a bank.** Everything `SoundManager::store_roots` lists. A one-shot of the last stage, a loop the audio
  still has to free and a track that has ended all keep their bank after it has left the list. `sound_settled` says so.
- **When it goes.** In a session with the sweep after a commit. An engine outside the arena looks at the end of its step
  (`Engine::settle_stores`), while `sound_settled` is false or after a stream has let its file go
  (`SoundManager::stores_moved`). That is a step later than the last pointer went before.
- A movie's sound has a buffer of its own, made from the film; its decoder owns it (`adx::Decoder(std::vector)`).
- The common banks' document is read, parsed and dropped on the host's heap.

The tick state is the same: a bank is written by its name and kind, a sequence as an offset into the bank's bytes.

## The picture writes nothing

`Engine::render` is in `src/engine/engine_picture.cpp`. In the arena, and with a camera for each member everywhere, a
picture is a pass of its own: `traverse_scene()` does what the simulation needs from a traversal once a step (it notes
the step, and `render` catches up when nobody has called it), and the picture's pass only reads the state. An engine
outside the arena with the shared camera keeps the one pass that simulates and draws, as the original does.

What a picture keeps for the next one is in `PictureCache` (`include/dw4/engine/picture_cache.hpp`), host memory with
one owner, the engine. No step may read it, but for the widening: the far sounds' levels ask for it, which only the
machine's own output hears.

| | Before | Now |
| --- | --- | --- |
| Particle quads | `Node::particle_geometry` | `PictureCache::particles`, a buffer for each record of a timer; its address stays, because smooth motion pairs the items of two pictures by it |
| Poses for the time between two steps | the action's RAM | `PictureCache::peek`, computed at every call |
| Level of detail | the node's margin, also by a picture | the picture finds its child on copies |
| The actor of a copied model | found by whoever came first | kept by the simulation alone; a picture before it finds it for itself |
| Light of the shadow | a field of the manager | a parameter |
| Nodes a member does not see, shifted maps | fields of the engine | locals of the pass |
| Widening, times of the traversals | fields of the engine | `PictureCache` |

The detector `pictures` (`DW4_ROLLBACK_GUARD=pictures`, part of `all`) reports a page that a picture has written, with
the allocation and the bytes. The render that catches up runs the simulation's traversal as an entry of its own (`step`)
before the picture's, so it is no finding.

## Looking after it

- `DW4_STORE_CHECK=1`: every entry of the disc that is found is read again and compared; other bytes end the program.
- `StoreCounts` (made, found, released, entries, pinned, bytes): `document_store().counts()`.

| Test | What it holds |
| --- | --- |
| `host_store` (every build) | the store alone |
| `document_store` (every build) | an engine outside the arena: loads, a mod's file, a stage again and again with the documents gone and kept, a reading thread |
| `rollback_store` | a session: guesses over loads, unloads and stage changes; straight and with wrong guesses the same net fingerprints and, before every stage change, the same tick state |
| `sound_store` (every build) | decoders that share a file; which loads are one bank; after every step the stores hold what the engine names, over five stages |
| `rollback_sound` | 1,500 ticks through three stages and four loads with up to 12 guessed steps before each: the same state, the same sound, nothing made twice; over one load a sound of the stage's own bank rings on, and its bank stays beside the new one; 5,000 restores with music; the detectors |
| `rollback_picture` | no picture, one and five a step, in the arena and as the one pass outside it, offline, online with a shared camera and with one for each member: the same net fingerprint after every step, the same tick state at the end, the same picture, no page written |
| `scene` | the level of detail and the copied model, without game data |

## What the documents' half showed (Windows PC)

The development PC, shared with other work: no time below is a clean measurement.

| | Before (D1 on 0.3.0) | Now |
| --- | --- | --- |
| Arena and shadow of a session (`rollback_home`'s) | 44.9 and 44.7 MB | 27.1 and 26.9 MB |
| Pages of its average commit | 219 | 208 |
| `det` with both options off, with `DW4_ROLLBACK` built, and with `DW4_ROLLBACK=1 DW4_ROLLBACK_GUARD=all` | `4004f056` / `396cb219` | the same three times, and with `DW4_STORE_CHECK=1` |
| Bytes of 57 tick states (raw and canonical) and 6 snapshots over five stages | | the same |

- A sweep that releases nothing: 0.6 microseconds with 10 files.
- `rollback_store` goes through 21 stage changes twice, once straight and once with a wrong prediction of 12 steps before
  every fourth confirmed one: 1,760 predictions, 45 over a load, 22 over a stage change. The fingerprints of all confirmed
  frames are the same. 298 documents were read on the straight way, 176 on the other: what a prediction read ahead is there
  when the load is confirmed. With every guard: no finding in either; one in the part before it, a stage change that the
  test itself asks for at a predicted state.
- Pictures, with D1's throw-away build that puts an offline engine into the arena, and the torture mode (docs/ROLLBACK_D1.md):
  four players, dungeon and new game, without a texture pack and with one, against the build with both options off. 390
  pictures, 5,629 restores, 0 mismatches; fingerprints and sound equal, and the pictures up to the noise of two runs of one
  program (one step of a colour in at most ten pixels, in the dungeon's set only). The pack's reader scanned the documents
  there as it does offline. No restore undid a package's load by itself there: that the renderer never draws a new document with the texture
  of one that has gone rests on the serials, not on a picture.
- Each check was seen to fail with its fault put in: an engine that frees another's documents, a release too early, never, or
  at a predicted state, a release without `drop()`, a pin that holds nothing, a decode or an error's text on the state's
  heap, a mod's old bytes, one document for two loads of a file, the water writing into the shared mesh. **Not so** a Lua
  chunk's key that outlives its stage: the same document gives the same program, and another one at its address is luck.
- `rollback_picture` compares tick states since a review: with the shared camera it ran offline, where an engine has none, and
  a level of detail or a copied model's actor that only the pass of its own left behind went unseen. Both faults fail it now.

## Both halves together, on 0.3.1

What D2 gained, measured on the development PC with one throw-away program linked against D1 on 0.3.0, against D1 as it was
built on 0.2.10 and against this state: a scripted visit in the arena, one picture, one block of sound and one commit each
tick, 1,500 ticks after the load. The net fingerprints of D1 on 0.3.0 and of this state are the same in all four visits.

| Visit | Arena in use: D1 | D1 on 0.3.0 | D2 | Pages of an average commit: D1 | D1 on 0.3.0 | D2 | Most pages: D1 on 0.3.0 | D2 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Town, two members | 45.6 MB | 45.6 MB | 12.9 MB | 240 | 240 | 211 | 324 | 245 |
| Town, four members | 48.4 MB | 48.4 MB | 13.3 MB | 272 | 270 | 250 | 338 | 293 |
| Dungeon, two members | 42.6 MB | 42.6 MB | 11.0 MB | 164 | 164 | 145 | 2,085 | 174 |
| Dungeon, four members | 45.6 MB | 45.4 MB | 11.4 MB | 203 | 207 | 180 | 2,114 | 211 |

- The shadow is as large as the arena, so a session needs about 65 MB less of both.
- An average commit writes 7 to 13 % fewer pages. The large commits in the dungeon's play are gone: they were a stream file
  that came into the state when the music changed.
- A load's largest commit is still 2,700 to 3,300 pages (before: 2,900 to 3,400): the nodes and attributes of a stage are state.
- The time of a commit is 0.13 to 0.16 ms in both, on a machine shared with other work: no difference that could be called one.
- The bytes against 0.3.1, both options off: 24 visits (six stages, two and four members, the shared camera and one for each),
  384 ticks, each state raw and canonical, and the 24 snapshots of the stages: the same.

The extra form's host half (`ExtraFormView`) decodes its own meshes and pictures outside every engine and knows a model by its
`AddressKey`. Its figure in the hub is drawn from the host's own nodes.

Online, two hidden games over a local server (`tools/online_test`), on the merged state:

| Scenarios | The two games | Result |
| --- | --- | --- |
| S1, JR, RB1, LSP1, LSP2, W24w, S22a | both `DW4_ROLLBACK=1 DW4_ROLLBACK_GUARD=all` | pass, no finding, no fingerprint apart but the one JR and RB1 cause on purpose |
| S1, JR | both options off | pass |
| S1, JR | one of each kind: the switch with every guard, and the build with both options off | pass: 178 of 178 fingerprints of S1 equal, 120 of 121 of JR (the one caused on purpose) |

The arena was seen in both games of a running scenario. LSP1 and LSP2 draw: the agent that ran them looked at the pictures,
and LSP1's arrival by a join shows the scene of an earlier picture of 0.3.0. Nobody compared the menus with a run without the
arena, nor any picture by the pixel.

S22a's equal fingerprints say nothing about its speed. In the first of two runs the input delay rose to 14 ticks with more
than 110 backlogs, in the second to 3 with at most 19; a run without the arena, two days before, had 2 and none. The load of
the PC explains it as well as the arena with every detector does. Which of them it was is open: it takes a run with both
options off and one with both on, one after the other on a quiet PC.

Not run: the torture mode online on this state, and Android.
