# Round remove-DO (Data Overflow removed): notes

Branch `remove-data-overflow` from main c26a1f2c (release 0.2.2: game 0.47.0, online protocol 51, LAN protocol 44,
server schema 14). The owner's decision (2 December 2026): Data Overflow, the port's own survival mode (not in the
original game; rounds O1a, O1b and DO balance), is discarded completely and removed. Its planned progression work
is discarded too; its branches and drafts are not touched by this round (the owner decides about them separately).

## 1. What was removed

- **The run engine** (`dw4_engine`): `include/dw4/engine/overflow.hpp`, `overflow_director.hpp` and
  `src/engine/overflow/` (the rules, the native player hit and field start, the donors, the director, the spawner,
  the abilities, the offers, the human bot, the Guardians, the gear, the tables). With them `Engine::set_overflow_rules`,
  `overflow()`, `overflow_run()`, `host_call`, `load_overflow_donors` and `SoundManager::add_named_sounds`.
- **The engine's hooks** (each an untaken branch in every story engine): H2 (the run's donors at load state 3),
  H3 (`request_stage`, the console reset and soft reset locks), H4 / H5 / H8 (combat.cpp: the buff times, the skill
  rule, the technique lock, the EXP curve and factor, the level-up's HP / MP fractions and meters, the
  notifications; lua_host.cpp: always-hit, dealt, drain, soften, taken, enemy defeated; items.cpp: the pickup
  reach and the item notifications; status.cpp: poison's last HP; model_ctrl.cpp: the walk factor), H6 (the port
  hitboxes: `ModelCtrlManager::port_hitbox`, `update_port_hitboxes`, `set_muteki`, the struck check in CHKBULLET,
  `ModelScriptContext::port_tag`), H9 (the director's step), H10 (the native run scripts) and H0 (the lobby talk
  box's observe-only `talk_box` port event; the original's talk hitbox 60000 stays). `Engine::route_donor` lost the
  run's `scripts_only` parameter (the randomizer always passed false).
- **The host** (`dw4_game`): `src/game/overflow_{run,host,driver,lobby,screens,text,profile}`, `overflow_text.inc`,
  `sim_ui.{hpp,cpp}` and `presentation_actor.{hpp,cpp}` (only Data Overflow used them). In `game_main.cpp`: the
  meta file's open (`saves/overflow.dat`), the story switch to a run and back, the Simulator Keeper Gekomon in
  stagML11 with its dialog and screens (talk, choice, select, Plug Lab, records, help, recount), the fades, the F1
  tab *Gameplay* (*Show the simulator NPC*, *Data Overflow (test)*), `--overflow-run`, the test variables
  `DW4_OVERFLOW`, `DW4_OVERFLOW_SCREEN`, `DW4_OVERFLOW_SEEN`, `DW4_OVERFLOW_TEST_RUN`, `DW4_OVERFLOW_TEST_CHEATS`,
  `DW4_OVERFLOW_PROFILE` (and their entries in `online.cpp`'s environment lists), the LAN page's lock "Leave Data
  Overflow first.", `Settings::overflow_npc` / `ops::set_overflow_npc`, the console menu's "Gameplay" one-shot,
  `RemotePresentation::overlay`, `GlRenderer::forget_kept_picture`; the run's Discord status went with
  `overflow_host.cpp`.
- **Tests and tools**: `tests/overflow_{host,profile,screens,rules,scripts,director}_tests.cpp` (15 ctest names:
  overflow_host, _profile, _screens, _rules, _scripts, _offers, _rng, _guardians, _gear, _finale, _spawn, _gap,
  _human, _poison, _balance), the LAN page test's lock check, `tools/overflow_probe.cpp` (`dw4_overflow_probe`).
- **Docs**: `docs/SURVIVAL.md`, `SURVIVAL_O1A.md`, `OVERFLOW_DIRECTOR.md`, `OVERFLOW_HOST.md`; the living mentions
  in README.md, PLAYER_GUIDE.md, DEVELOPMENT.md, CONSOLE_MENU.md, ANDROID.md, L10N.md, ROADMAP.md, RELEASE.md and
  SEAMLESS.md. OVERFLOW_HOST.md 9 described the host view; ARCHITECTURE.md "The host view" replaces it.

## 2. What stayed, and why

- `src/game/host_view.{hpp,cpp}`: the story loop's shared parts (round O1a moved them out of `game_main.cpp`), the
  online ghost figures and name tags, the F1 settings sections. `HostView::gain` stays: it mutes the game behind
  Play's loading cover and during a focus pause. The new line `view.gain = covering || focus_paused ? 0 : 1` is bit
  for bit the old `StorySwitch::gain() * (...)`, whose factor was exactly 1.0f without a run.
- The original's MUTEKI (`ModelRam::muteki`), the main lobby's talk hitbox 60000, `Engine::main_lobby`,
  `Messenger::PortOnly` and every other port event kind; `GameSystem::form_stats` / `grown_stats` (the Digi-Lab
  view uses them); `Engine::route_donor` and the randomizer; ghost figures, overhead labels, presence data, Discord
  presence, `write_file_atomic` / `read_whole_file`; `DW4_TRACE_NET` (a general net and canonical trace now).
- Not Data Overflow although the words match: the story bot's "Survival" (campaign.cpp), Gekomon, ShogunGekomon
  and Tonosama Gekomon (the game's own; achievement 82), the BIT Board and `story_plugs`, `merge_overflow`, every
  numeric overflow.
- History: docs/ROUND_*_NOTES.md and docs/changelog/ keep their text; their links to the deleted docs stay dead by
  rule.

## 3. Protocol and the tick state (owner decision 1, option A)

- **LAN protocol 44 unchanged.** Data Overflow had nothing on the LAN wire (Hello, Welcome, Start, Input,
  Fingerprint, Desync, Leave, Reject, SessionStart); `data_hash` hashes the catalogue and the mods, not code;
  `Engine::fingerprint` held nothing of it; the lock was local. A 0.2.2 build and this one share a LAN game (in a
  0.2.2 story engine every hook is an untaken branch).
- **Online protocol 51, snapshot 44, tick layout 2 (tick_state_version 44002) unchanged.** The only Data Overflow
  part of the online format was the tick state: per MODELCTRL sequence hitbox 26 bytes (int32 tag, u8 aimed, f32
  yaw, f32 shift, u8 repeat, int32 max_targets, u32 struck count, int32 share = -1) and per model RAM a second,
  always empty box list (u32 0). The story never sets them. The fields are gone from `ModelRam::Hitbox`; the tick
  state writes the same bytes as constants through `TickArchive::same` ("hitbox padding") and a reader refuses any
  other value (TickStateError: CHECKPOINT_BAD and the classic join, a path 0.2.2 data never takes). STATEHASH and
  STATE_DATA stay byte for byte those of 0.2.2, so mixed rooms of 0.2.2 and this build stay compatible. The padding
  goes with the next layout or protocol bump (comment at `kTickLayout`).
- **Server**: untouched (DW4Online has no Data Overflow part: no table, migration, endpoint, page, achievement or
  board). Schema 14, `Play:MinimumProtocol` / `CurrentProtocol` 51 and `MinimumClientVersion` stay; no server
  release, no migration, nothing dropped or deleted.
- Option B (drop the bytes now) would need tick layout 3, online protocol 52, the server's
  `WorldProtocol.Version` 52, `Play:MinimumProtocol` / `CurrentProtocol` 52, a server release before the client and
  an update for every 0.2.2 player; LAN would stay 44.

## 4. Players' files

- `saves/overflow.dat`, `.bak`, `.damaged`, `.economy1` (and a `.tmp` of an interrupted write): the only reader and
  writer was `src/game/overflow_profile.cpp`, opened once at the start (`meta().open`). The game no longer opens,
  reads, writes, renames or deletes them; there is deliberately no clean-up or migration, so a downgrade to 0.2.2
  finds the file as it was. No other path touches them (card_store, the online character, net_log, token_store,
  online achievements, `scripts/install_dist.ps1`, which removes only the previous installation's manifest files,
  never `saves/`; Android keeps `saves/` in the app folder, allowBackup=false). The cloud backup never held Data
  Overflow. Data Overflow never wrote the story save, the online character or the cards.
- `settings.ini` `[overflow] npc`: no longer read or written; `Ini` keeps unknown sections and keys through a load
  and save (`include/dw4/ini.hpp`) and `Settings::store` sets only named keys, so the line stays unused.
- A crashed run's temporary card folders (`%TEMP%/dw4_overflow_cards_<pid>_<stamp>`) stay where they are.
- PLAYER_GUIDE.md (the file table and the settings.ini reference), README.md and RELEASE.md say so. The next
  version's changelog says it too once the release is decided (not part of this branch).

## 5. Owner decisions taken (each the plan's recommendation; still open to change)

1. The tick state: option A (constant padding, protocol 51 and the server unchanged), section 3.
2. The F1 tab *Gameplay* held only Data Overflow's two switches: removed (8 tabs become 7; `DW4_MENU_TAB=Gameplay`
   falls back to the default tab, the console menu's one-shot for "Gameplay" is gone).
3. `settings.ini` `[overflow] npc` of existing players: left as it is (unused).
4. Players with a `saves/overflow.dat`: told by the docs (and the next changelog) only, no in-game note.
5. The discarded work (branches `feat-do-r1`, `fix-do-balance`, the worktrees `do-r1`, `dobal`, `_designs`, the
   local Data Overflow check scripts): untouched; the plan's recommendation is to keep them until this removal is
   merged and released, then archive `feat-do-r1` as a local tag and delete the rest. The owner decides.

## 6. Commits

| Commit | What |
| --- | --- |
| C1 fdba6f65 | tests: tick_state_tests prints the canonical and raw tick-state hashes of its dump range (the byte check of C5) |
| C2 46f65177 | game: the story loop without Data Overflow (meta file open, lobby NPC, run switch, fades, F1 Gameplay tab, `--overflow-run`, the lobby's test variables, the LAN lock, `[overflow] npc`, the talk box event) |
| C3 a4935bae | game: the host files and their tests deleted (`overlay`, `forget_kept_picture`, `talk_box`, the last two test variables) |
| C4 333a2bf3 | engine: the run engine and its hooks deleted (hitbox fields still there, tick layout unchanged) |
| C5 8424ca69 | engine: the hitbox fields go; tick layout 2 writes their bytes as constants |
| C6 | docs: the four Data Overflow docs deleted, the living mentions updated, ARCHITECTURE.md "The host view", these notes |

About 18,200 lines of code and tests and 3,700 lines of docs fewer. No changelog entry and no version bump here: both
belong to the next release commit (its notes: "Data Overflow removed; saves/overflow.dat and settings.ini [overflow]
stay on disk unused").

## 7. Checks

All hidden and muted, at idle priority, one heavy step at a time behind a load gate (local scripts in the
worktree's ignored `build/`); Release builds with MSVC and Ninja, `-j4`.

| Check | Result |
| --- | --- |
| C1 baseline | the tick-state dump of the 0.2.2 engine code (development form of `dw4_tick_state_tests`: stagBS02 with 4 players, 1,600 steps, dump 300-1,600; dng101b1 with 2 players, the own window at 700, the same range): 1,241 and 521 state hashes |
| C2 | dev build; ctest lan_page, online, online_env |
| C3 | dev build; ctest online_env, online, presence, ghosts, labels, port_events, lan_page |
| C4 | rel and dev builds (no new warning); ctest 71 of 71 (86 before: the 15 Data Overflow tests are gone); det (the det.sh pair, `newgame_dng101b1`, 6,000 frames, muted) twice: 4004f056 / 396cb219 in all four runs; the tick-state hash lists equal to C1's |
| C5 | dev build; the tick-state hash lists (canonical and raw, 1,762 states) byte for byte equal to C1's (the 0.2.2 code's): STATEHASH and STATE_DATA unchanged; ctest tick_state, online, port_events |

The end gate on the docs commit (builds, ctest, Python tests, det, the save-state suite, the menu scripts, a LAN
loopback session, the F1 pictures, the package dry run, the APK and the grep sweep) follows in section 8.
