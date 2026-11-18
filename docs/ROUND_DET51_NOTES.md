# Round det51: the determinism line with round 0.2.1 (progress notes)

Goal of the round: Android (AYN Thor) plays online and LAN together with PCs, 1:1 the same game, on a branch that can
become the next release after 0.2.1. The determinism line `feat-android-cdet` (dw4::sim: the original's MSL routines on
every platform, also in the audio and the test bots; `sim::fma`, NaN canonical in every hash, `fctiwz` conversions,
`-ffp-contract=off` / `-fsigned-char` with their configure check, the math self-test as the online gate, the det pair
4004f056 / 396cb219 on the PC, the emulator and the Thor) reaches players only with its own protocol bump (51) after the
0.2.0 release. Branch `feat-android-det51`, worktree `DW4_PC-wt/det51`; scripts, builds and logs in `build/m51/`
(gitignored). Not merged into main, not pushed.

## Stage 1: the merge (18.11.2026)

Branch `feat-android-det51` from `feat-android-cdet` b6078b8b (19 own commits over feat-android 0dc24e67). Merged
`int-021` at its head of that moment, **2f44debd** ("docs: DEVELOPMENT "Test runs": --env DW4_NO_ERROR_BOX=1 counts
wherever it stands"; round 0.2.1: main a304d6c9 = release 0.2.0 with the Android UX line `feat-android-cux` and the
console F1, the relay and client lanes of 0.2.1 and their fix stage; protocol 50), `--no-ff`, one merge commit. int-021
moves on after this (its fix stage ships 0.2.1); a later stage merges its newer head or main.

Rules of the resolution: the determinism line's self-test gate and `kSimMathAwaitsProtocolBump` stay for now (the
next stage removes them with protocol 51); the UX line's Android texts and the LAN hello's platform tag stay for now;
main's / int-021's behaviour everywhere else (relay-facing client code, engine fixes, install rules, README as the
players' landing page, the 0.2.1 fixes).

| File | Conflict | Resolution |
| --- | --- | --- |
| `src/game/online/cpu_gate.hpp` / `.cpp` | cdet: `online_cpu_refusal` = Android refused ("Online play is not available on Android yet."), else the protocol bump's gate (a `DW4_ONLINE_DEV` loopback server only), else the self-test; `lan_refusal` = the bump's gate (loopback or a `DW4_ONLINE_DEV` build). int-021 (cux): `online_refusal_for(android, crt_path)` (Android refused, the PC wants the CRT's path 3), `lan_refusal_for(android, loopback)`, the LAN tag (`lan_game_for`, `lan_game_problem`), `cloud_refusal`, the texts `kAndroidRefusal` "Online play on Android comes with a later update.", `kAndroidLanRefusal`, `kPcLanAndroidRefusal`, the cloud texts | `online_refusal_for(android, development_server, self_test_failure)`: cdet's rule with int-021's Android text (the CRT's path no longer counts: dw4::sim); `online_cpu_refusal()` passes `server_endpoint().development` and the start-up self-test's result (Android: neither). `lan_refusal_for` as int-021's; `lan_refusal` = `lan_refusal_for` (Android) plus cdet's gate. The LAN tag, the cloud refusal and every text of int-021 as they are; cdet's `kProtocolBumpRefusal`, `kSelfTestRefusal`, `ipv4_loopback` kept. The header's comment says both |
| `tests/online_cpu_gate_tests.cpp` | cdet's `this_machine` (the self-test gate) and `lan_gate`; int-021's `platform_rules` | `this_machine` as cdet's (Android: int-021's text); `online_rules` (the new `online_refusal_for` through its arguments: Android, the bump's gate, the self-test text), `lan_rules` (int-021's platform rule and LAN tag checks, cdet's bump gate on `lan_refusal`), `cloud_rules` (int-021's) |
| `src/game/netplay.cpp` | the two comments above `lan_refusal` | one comment naming both rules |
| `src/engine/online.cpp` | the presentation env list: cdet's `DW4_APP_ROOT`, int-021's `DW4_UI_SCALE` / `DW4_TOUCH_UI` / `DW4_FRAME_STATS` | both |
| `.gitattributes` | cdet's `/tools/android/*.sh` eol=lf, int-021's `/tools/menu/**` eol=lf | both |
| `docs/ANDROID.md` | the status paragraph; "Floating-point environment"'s refusal sentence; the determinism section (cdet) and the UX sections (int-021) at the same place | the status names both lines and this branch; the refusal sentence names main's text and that both refusals go with protocol 51; both sections kept (determinism first). The determinism section's notes on the Android text and the protocol numbers (online 50 since this merge) and "The main merge of 16.11.2026"'s note on this merge updated |

Merged by git without a conflict and checked by reading: `CMakeLists.txt` (cdet's `sim_selftest.cpp` line, the
`sim_flags.cmake` include, the `msl_math` tests; int-021's release layout and install rules), `cmake/android.cmake`
(cdet's flags through `sim_flags.cmake` and `DW4_ANDROID_DET`), `game_main.cpp`, `campaign.cpp`, `online_script.cpp`,
`test_path.cpp`, the engine files both sides changed (`engine.cpp`, `managers_core.cpp`, `mat_ctrl.cpp`,
`online_exits.cpp`, `save_state.cpp`), `app_paths.hpp`, `docs/SEAMLESS.md`.

**The simulation's math in int-021's new code**: every line int-021 added under `src/` and `include/` since the merge
base 0dc24e67 searched for host libm calls (`sin cos tan asin acos atan atan2 exp log log10 pow hypot`, their float
forms, `fma` / `fmaf`) and for float-to-integer casts: the only libm call is `console_nav.cpp`'s fling decay
(`std::exp`, the console menu's scrolling: presentation, never the simulation); the casts are UI and log lines
(`console_menu.cpp`, `console_pages.cpp`, `host_view.cpp`, `screen2_android.cpp`) and the menu script's virtual stick
(`menu_script.cpp`: a value clamped to [-1, 1] times 32767, in range).
