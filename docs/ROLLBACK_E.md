# Rollback, stage E: guesses in an online session

[The arena](ROLLBACK_D1.md) keeps a confirmed copy of the engine. [The stores](ROLLBACK_D2.md) own immutable files
outside it. Rollback uses the same server and input packets as the delayed game. It changes which state a local player
sees while waiting for the server.

## Integration on protocol 64

In 0.5.1 the Windows x64 package builds with `DW4_ROLLBACK=ON` and `DW4_ROLLBACK_PROBE=OFF`. Players can enable it
under F1 > Settings > Players > Online. The switch is local, off by default, and read once at startup. From 0.6.1
the Android packages also offer it on the **Online** page of the console menu. See [the Android checks](ANDROID.md#optional-rollback-in-online-co-op).
In a development build, `DW4_ROLLBACK=1` enables prediction for an automated client.
The heap guards, arena tuning and torture run are development tools. A probe alone does not enable a session.

- **Clock and input.** The session uses `Frontier` for an opted-in sealed member. A solo player, an observer and a
  client catching up use their existing clocks. Sample the live controls once per pass even if the relay sent no new
  tick. Preserve a brief press between ticks. Only a due input advances the attack rhythm. During a backlog, consume
  the sealed inputs in order. When the leader returns to solo play, retain the input already shown locally.
- **Confirmed steps.** The engine is confirmed whenever the session reads it. `confirmed_outputs` checks this before
  handing control to the code that updates gestures, sends messages, consumes port events, saves a character or mixes
  audio. Keep the network fingerprint in the existing position. Traverse each tick before the next checkpoint,
  including the last tick of a batch. Keep the local save-state tape out of online play. World sessions
  use their own character saves and always leave through a fresh title screen.
- **Picture.** `RollbackPicture` commits after the host's changes, including changes on a pass with no sealed step.
  Each step ahead uses the local input already sent and the other players' last sealed inputs. Check for a transition,
  a group split, a movie, a card request or a load before each step. The only consumers of the guessed engine are the
  preview effects and the picture. Restore after drawing the scene, before the menus, the next sound pull or the
  network pump. An exception in a predicted step discards the preview. Never commit a prediction.
- **Lifetimes.** Drop pointers into the engine after each restore. Keep interpolation matrices by value and refresh
  the current picture when a correction leaves the displayed tick unchanged. A debug ID pass requires a live draw
  list. A headless test can reuse the same picture between ticks. Reuse must count a stall at the depth limit too.
- **Sound.** The ordinary mixer and music position advance on confirmed pulls. `EffectLane` retains its own pinned
  samples for short effects, matches a subsequent confirmed start to a preview and avoids a second attack sound.
  A sound the listener has heard cannot be undone. An engine replacement discards the lane.
- **Diagnostics.** Record execution at the guessed step and presentation at the swap. Count dropped pads when the
  server seals them. Full heap and shadow comparisons are recorded in elapsed work but excluded from the adaptive
  budget. They must be able to exercise the restore they check.

### Reproducing the checks

Run CTest with the game data and `DW4_SERVER_DIR` set. The session, wire and frontier tests include simulated
stalls and corrections at 60 and 144 Hz. `dw4_rollback_frontier_tests <data> 20000` compares four members against
an ordinary engine using the same tape. It checks every sealed fingerprint and event, exercises the mixer, and
tries a forbidden commit, movie and stage transition. `rollback_effect` checks the effect lane separately. For
network tests use the server repository's `tools/online_test/run.py rollback first` and `rollback all` with
`--capabilities rollback_session` in the local development setup. The game data, cards, database, test credentials
and logs stay local. Keep the two-hour mixed-client run separate from benchmarks. The original measurements below
describe the development steps that preceded integration.

### Android checks for 0.6.1

The x86_64 API 33 test emulator ran the standalone allocator probe and
the four-member test against the disc image. The probe passed 20,029
checks, including restoration of 587 swapped pages. With
`DW4_ROLLBACK_GUARD=confirmed,shadow,stop`, 20,000 confirmed fingerprints
and 1,000 ordered events agreed with ordinary execution. The second route
ran without access to pagemap and matched all 1,200 fingerprints and 47
events. Neither run reported a guard finding. These were native tests with
scripted input and no network or presentation. The arm64-v8a release APK
was built unsigned and checked for alignment. Input latency, heat, memory
pressure and frame pacing on a physical device still need measurement.

### Windows checks on the 0.5.0 base

- Before the first audio move a 60,000-frame campaign had the same 247 events and 100 fingerprints in the same order as
  the unmodified client. The bot cannot unlock achievements. `rollback_home` separately tries to post a provisional
  reward, restores and verifies that the confirmed event alone reaches the consumer. The achievement suites run separately.
- After the move, two 6,000-frame runs per rule set matched both original fingerprint/audio pairs, `4004f056 / 396cb219`
  and `e26ee78c / be9894c9`. The output and the stream portion, also with extra audio pulls within one field, matched
  the 0.5.0 WAV files byte for byte.
- Two local clients ran RB1 with `DW4_ROLLBACK=1`, `DW4_ROLLBACK_GUARD=all`, `DW4_STORE_CHECK=1`, `DW4_AUDIO_MIX=1`
  and `DW4_ROLLBACK_TORTURE=1:7:8`. The guest saved, joined from a checkpoint, resynced after the injected network
  mismatch, left and saved again. The clients ran 5,445 and 3,015 speculative steps. All 1,182 and 657 restores
  matched, with no guard finding. The network checks covered 4,500 ticks together, 2,700 after resync. The background
  trials do not measure perceived input delay or play speculative sounds.
- `dw4_rollback_frontier_tests <data> 20000` ran four slots in stag0102 with a simulated relay and the real arena and
  engine. Replay of the same sealed inputs on an ordinary engine matched all 20,000 network fingerprints and all 1,000
  ordered events (250 weapon inputs per slot). Of 99,838 speculative steps, 19,982 seals corrected the most recent
  input guess. None corrected a local pad. The separate 1,200-tick route with longer excursions also matched the
  changing slot readiness mask and all 47 events. This exercises the engine and clock together without a real relay,
  character uploads, audio playback or a window. The short CTest version runs both routes for 1,200 ticks each.

## The shared headers

| Header | What | Written by | Read by |
| --- | --- | --- | --- |
| `src/game/online/frontier.hpp` | the clock: what to confirm, how far to guess, which pads to send, the cost cap | E1 | session, host loop |
| `src/game/online/rollback_line.hpp` | the ten-second log line | E1 | the scenarios |
| `src/game/online/confirmed_facts.hpp` | what the session reads from the engine between the ticks, copied at the sealed state | session | session |
| `src/game/confirmed_outputs.hpp` | what one confirmed step brought for the host (events, achievements, pads) | host loop | host loop |
| `include/dw4/engine/sound_step.hpp` | what one step asked of the sound | engine host | mixer |

The log line, every 600 confirmed ticks. Its text is a contract, `tests/online_frontier_tests.cpp` holds it:

    rollback: on p 4 of 5, depth avg 3.4 p95 4 max 9, ticks 600 re-run 2040 corrected 212 own 0, stood 0, cost 2.1 / 3.0 / 5.2 ms, restores 598, falls 0

| Word | Meaning |
| --- | --- |
| `p 4 of 5` | the picture is 4 ticks ahead of the clock, the input delay is 5 |
| `depth` | guessed ticks on the screen, for each new picture |
| `ticks`, `re-run` | confirmed ticks, and guessed steps |
| `corrected`, `own` | confirmed ticks whose guess was wrong, and those where the own pad was: the relay had filled it |
| `stood` | fields in which the picture was due and could not move at the prediction limit while waiting for a sealed tick. A hold does not count |
| `cost` | restore, steps and commit of a pass with a restore: median, 95th percentile, largest |
| `falls` | ways into the delayed mode (costs, three failed guesses, a second resync) |

## The clock

Every number is the next tick, as `Session::tick()` counts.

    clock      passes a tick a field, at the relay's rate (0.1 % faster or slower), and runs on when SEALED is late
    own pads   for tick clock + d, decided once as the clock passes and kept for the guesses (d: the input delay)
    picture    clock + p, at most 20 past the confirmed tick, never past a hold, never back

- With `p = d` an own press runs in the pass that read it. With `p = 0` nothing is guessed: the delayed mode. There the
  picture stays behind the clock, so that one and a half ticks wait for it as in `PaceController`. A tick that comes late all
  the same puts it back by just that much, at most 3 ticks, and it comes nearer again slowly. So the picture is as smooth as
  without rollback. A press waits `d` ticks and this distance; its pad has left earlier by about as much.
- `p` moves by a tick in eight, so the world runs at 9/8 or 7/8 for a moment and neither jumps nor stands. From 0 it takes
  0.7 s to a delay of 5, 0.9 s to 7, 1.2 s to 9, 1.9 s to 14.
- `p` is the smallest of the delay, what the machine can afford and 15. It is 0 for an observer and while the confirmed
  state itself is at a hold.
- When sealed packets stop arriving the clock can run ahead of confirmation. The picture normally stops
  15 ticks past confirmation. Up to five more ticks can cover a gap if the measured budget fits them and the
  frame-time guard has not lowered the limit. The reserve never changes the input delay, pad deadlines or
  target for p. If the budget drops, keep the last displayed tick until confirmation catches up.
- A sealed tick is confirmed in the pass it comes in, up to where the picture is.
- The clock's place is the median arrival of the last second. Three quarters of a tick wait on the average as a pass begins,
  half as much as in `PaceController`. A stall does not move it, and neither does the burst after it.
- Without SEALED the clock runs 30 ticks on and waits then. The pads are at most 45 ticks past the newest sealed one.
- When it is wrong by a tick for half a second it takes one more or waits one. Far off, it takes or waits all at once.
- DELAY counts as the clock passes its tick, or at once if it has. The lead of the pads grows at once and falls by a tick
  in eight, so no pad is left out and none is sent twice. Changes between samples are kept for up to eight fields in
  the prediction clock. The stream delivers button edges in order and preserves brief pushes of either stick.
- `starved()`, `drained()`, `level()` are for the link's log lines and mean what they mean without rollback: ticks that were
  not there when the clock passed them, ticks it was moved forward by, and the sealed ones waiting as a pass begins.

### Holds

The caller asks `next_guess(hold)` before every guessed step, with the hold of the state the last step left. At a hold the
picture stands, the clock comes nearer, and `p` is what is left of the distance: after it the picture goes on from there.

Two moments do take the picture back, and both are meant: a re-run that finds a hold earlier than the guess before it, and
a guessed step that threw.

### What the machine can afford

    budget  the smaller of 8 ms and 60 % of the display's frame time
    p       at most (budget - restore - commit - step) / step, medians of the last 300 steps

A step and a commit are measured in the delayed mode as well. The restore is kept as a share of the commit beside it: its
milliseconds from the slow moment that ended the guesses would bar the way back. The limit rises only with a fifth of a
guess to spare. When 95 of 100 passes do not stay below 90 % of the frame time it falls by one, and rises again by one per
6 s in which one more would fit. Even a one- or two-tick lead reduces latency. With no spare tick for 5 s the client
enters delayed mode. One affordable tick for 3 s permits prediction again. Repeated overloads require 6 s, then at most
12 s. A long stalled pass can contribute only half a second toward recovery. The relay buffer remains independent.

The indicator shows the measured rolling mean from sampling a pad to executing it, counting a prediction only if
presented. RB shows the local prediction lead and the relay buffer in ticks. F1 explains a fallback. These numbers
do not include input device or monitor latency.

Three failed guesses in a minute, or a second resync in a stage, end the guesses until the next stage.

### Without rollback

`Frontier(false)` uses `PaceController` and samples only on delayed steps. When delay increases the current sample fills
the gap. With fewer ticks to fill, `PadStream` keeps the pending button edges and stick pushes. The test compares this
with the 0.5.0 session rules step for step over 200 random runs with stalls, joins and DELAY events.

`Frontier(true)` with `p = 0` is not the same: its clock runs on in a stall, and its pads leave earlier.

## Original E1 model measurements

`online_frontier_tests --table`, on a made-up link: a relay that seals a tick a field and fills a late pad, 2 ms of jitter
each way, a lost message costs a round trip and three fields and holds back what follows it. Two minutes a row, the same
delay for both. Late: own pads that came after their tick was sealed.

| Round trip, delay | loss | own press, without rollback | with: median, 95 % | guesses | picture stood | late, without | late, with |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 20 ms, 3 | 0 | 50 ms | 0, 0 | 3 | 0 | 0 % | 0 % |
| 40 ms, 5 | 0 | 83 ms | 0, 0 | 5 | 0 | 0 % | 0 % |
| 80 ms, 7 | 0 | 117 ms | 0, 0 | 7 | 0 | 0 % | 0 % |
| 120 ms, 9 | 0 | 150 ms | 0, 0 | 9 | 0 | 0 % | 0 % |
| 200 ms, 14 | 0 | 233 ms | 0, 0 | 14 | 0 | 0 to 35 % | 0 % |
| 40 ms, 5 | 1 % | 83 ms | 0, 0 | 5, at most 11 | 0 | 8 to 34 % | 4 % |
| 80 ms, 7 | 1 % | 117 ms | 0, 0 | 7, at most 15 | 0 | 13 to 51 % | 7 % |
| 120 ms, 9 | 1 % | 150 ms | 0, 0 | 9, at most 15 | 2 to 4 % | 17 to 68 % | 9 to 10 % |
| 200 ms, 14 | 1 % | 233 ms | 0, 118 to 134 ms | 14, at most 15 | 9 to 10 % | 31 to 100 % | 14 % |

The range is over displays of 59.94, 60.000 and 144 Hz. Without rollback the clock falls behind in every stall and comes
back slowly, which is most of its late pads. A model is no network: a real link and the relay's choice of the delay are
for the scenarios.

The place of the clock, 64 rows (four links, four displays, 2 and 8 ms of jitter, with and without loss, uneven passes):

| Ticks waiting on the average | rows with more late pads than without rollback |
| --- | --- |
| 1.5, as `PaceController` | 22 |
| 1.0 | 0 |
| 0.75 | 0 |
| 0.5 | 0 |

An earlier clock costs up to one guess more per tick.

Where nothing is guessed, a delay of 7, no loss, two minutes, the mean of three runs. Ticks without a picture of their own,
without rollback -> with it at `p = 0`:

| Jitter each way | 59.94 passes a second | 60.000 | 144 |
| --- | --- | --- | --- |
| 2 ms | 8.8 -> 0 % | 0 -> 0 % | 0 -> 0 % |
| 8 ms | 9.7 -> 0 % | 0 -> 0 % | 0 -> 0 % |
| 20 ms | 0.7 -> 0.1 % | 0 -> 0 % | 0 -> 0 % |
| 30 ms | 11.4 -> 0 % | 0 -> 0 % | 0 -> 0 % |
| 40 ms | 7.4 -> 0 % | 0.1 -> 0 % | 0 -> 0 % |
| 2 ms, `SEALED` in pairs | 0 -> 0 % | 0 -> 0 % | 0 -> 0 % |
| 2 ms, in threes | 28.3 -> 0 % | 0 -> 0 % | 0 -> 0 % |

(59.94: passes exactly in step with the ticks, which no display has for long.) No picture came more than a pass late in any
row. An own press takes at most a tick longer than without rollback, and two where the sealed ticks come in pairs or threes.

## Rules for the caller

- The order of a pass is in the head of `frontier.hpp`. The own pads go out before the sealed ticks run.
- `restored()` before `confirm()` whenever `guessing()`: a sealed tick on a guess throws.
- `delay_event` as soon as the SEALED came, not when its tick runs. It may come before the own JOIN has run.
- Call `sealed_pad(tick, pad)` when the relay confirms the local input. On a backlog use `late(first, pads)` before sending
  the block. The correction must reach the ring as well as the network.
- The own JOIN: `join()` while its tick is `confirmed()`, before `confirm()`.
- LEAD_FROM: restore, then `shown_own(confirmed())` are the pads for the ticks the picture has shown. They end where the last
  pass left it, so at a hold it stands at.
- A resync, a load: `begin()` anew, with `goes_on` when the same ticks go on: a DELAY told for one of the ticks still in hand
  counts then. In another instance it must not. The measured costs and the counts of the log line stay.
- `cost().resynced()` only for a resync that came while `p` was above 0; `cost().new_stage()` at every stage.
