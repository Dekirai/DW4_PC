# Round comfort (quick wins): notes

Branch `feat-comfort` from main c6360575 (game 0.49.0, online protocol 53, LAN 45). Four player-facing quick wins,
each with every new option's default being the original behaviour: crash reports, a volume per sound group, the
GameCube save import on Android, an icon of its own. No version bump, no protocol change (nothing on the wire or in
the simulation changed). Released with 0.2.5 (docs/ROUND_INT_025_NOTES.md); the commits named below are the round's
own steps, merged as one commit.

## 1. What changed

| Item | What | Where |
| --- | --- | --- |
| Crash reports | Windows: an unhandled exception (a stack overflow in any thread among them), `abort()`, an uncaught C++ exception (with its text, also in a worker thread), an invalid CRT parameter or a pure virtual call writes a `crash.log` entry (version, commit, the exception, the place and up to 32 frames as `module+offset`) and a marker first, then a copy of the run's game log and a minidump (threads, stacks, modules; no heap) into `crash\` next to the program; one report per run (section 4). Android: a signal handler (on its own stack) writes the signal, pc / lr / sp and a backtrace as `library+offset` into `files/crash/` (the first line and the marker by `write(2)` alone, then `crash.log`'s entry, the registers and the backtrace, which take locks) and hands the signal on to Android's own handler. The next start shows a notice naming the file (20 s; `crash.log` when no report file could be written) and logs `crash report: ...`; five reports are kept. `DW4_NO_CRASH_HANDLER=1` turns it off, `DW4_TEST_CRASH=N[:abort\|:call]` crashes a test run on purpose (both on online.cpp's presentation list) | `src/game/crash_report.*`, `game_main.cpp`, `tests/crash_report_tests.cpp` |
| The game log | `saves\game.log` (a run started without a console or pipe, as from Explorer) is opened for others to read while the game runs: `_wfreopen_s` had opened it for the game alone, so no editor could read it during a run and the crash report's copy of it always failed (sharing violation). stdout now goes to NUL first, then the log's descriptor (`_wsopen_s` with `_SH_DENYWR`: others read, never write; text mode as before) takes its place. A crash whose log copy fails says why in its `crash.log` entry (`no log copy (error N)`); one with a copy names it (`log <name>.log`). | `src/game/program_output.cpp`, `src/game/crash_report.cpp` |
| Volumes | Music (the BGM stream), Effects and voices (ambience, sound effect streams, the SNDF voices and their reverb sends) and Movies (Sofdec) next to the master volume: settings.ini `[audio] music` / `effects` / `movies` (0..100, default 100, written only once changed), the PC F1 Audio section, Android's console menu (General > Sound). Applied inside `SoundManager::mix_frame` before the compressor, ramped across one AX frame; at 100 the code path does not touch a sample | `managers.hpp`, `managers_core.cpp`, `settings.*`, `menu_ops.*`, `host_view.cpp`, `console_pages.cpp` |
| GC save import on Android | F1 > Saves > *Import a GameCube save ›*: *Choose a file...* opens the system's picker (Android: every file, the documents UI's `content://` URI read through `SDL_IOFromFile`; the PC: the save types first); the file's boxes with *Leave out* / *Into box N*, the slot, *Import the chosen boxes* and *Replace the whole save* (confirms with *Cancel* focused, locked during a LAN game); the PC's `import_save` underneath. The PC's Saves tab reads its path through the same SDL reader now (UTF-8 names) | `src/game/save_import_page.*`, `console_pages.cpp`, `f1_actions.hpp`, `game_main.cpp`, `tests/save_import_page_tests.cpp` |
| Icon | Our own "4" in the shape language and colours of the "4" in the game's title logo (the owner's decision of 10.12): heavy italic, closed top, a pale yellow face warming to orange at the foot, a thin dark keyline, a thick blue rim with bevelled facets, a blue counter; built by `tools/icon/make_icon.py` from its own numbers (never traced; no picture or texture of the game used, committed or packaged): `DW4_PC.exe`'s icon (16-256 px, 16-32 px a plainer "4"; `src/game/res/dw4_pc.rc`; SDL takes it for the window too), Android's adaptive icon (vector foreground with the face's gradient, a blue-violet background, monochrome; `mipmap-anydpi`) replacing the probe's placeholder, `tools/icon/dw4_icon.svg` | `tools/icon/`, `src/game/res/`, `android/app/src/main/res/` |

## 2. Checks

The checks ran on the working tree of this commit. The game log's fix (`program_output.cpp`, `crash_report.cpp`) came
after the first pass: `rel` and `dev` rebuilt with it (no warning in the rebuilt files), then ctest, det, the crash
test and the game log's test again; the volume, import, menu and save state runs before it are unaffected (their
output goes to a file the runner opens, which the fix does not touch), and so is the APK (the fix is Windows code).

- **Builds** (Release, Ninja): `rel` (the release game, `DW4_ONLINE_DEV` OFF) and `dev` (`DW4_ONLINE_DEV` ON
  with the tests), no error. **Warnings** against main c6360575 built the same way beside it: 137 / 150 lines, 31 / 33
  distinct warnings (line numbers left out) on both sides, none new.
- **ctest** in `dev`: 76 of 76 passed (the crash report's, the mix gains' and the import page's tests among them),
  before and after the game log's fix.
- **det.sh** twice on `rel`, before and after the game log's fix: all four runs 4004f056 / audio 396cb219 each time,
  20 fingerprint lines each: with every volume at 100 the sound is bit-identical to main's.
- **Volumes** (`rel`, the det route's first 6000 frames, `[audio]` in the run's settings.ini): every run's fingerprint
  4004f056 (the game is the same); the audio: music, effects and movies at 100 396cb219 (main's), `music = 0`
  f166fe0b (RMS 3570 -> 2090: the BGM gone), `effects = 40` 1afd360e (RMS 3254), `movies = 0` ecf33525 (RMS 3309:
  the opening movie's sound gone). Each setting changes only the output.
- **Crash reports** (`rel`, `DW4_TEST_CRASH`, the run's own card folder): a write through a null pointer at frame 200:
  exit code 139, the console's report (`exception 0xC0000005 (access violation writing 0x0000000000000000) at
  dw4_game.exe+0x1F0F49` and the frames), `crash/` with the minidump (143,886 bytes, `MDMP`), `crash.log` and the
  start notice's marker; `abort()` at frame 200 (exit code 3): the start's notice of the first crash, a second dump,
  `crash.log` with two entries; `DW4_NO_CRASH_HANDLER=1` (by `--env`): the run's line "crash report: no handler in
  this run", the notice of the abort still shown, the marker cleared; the next start: no notice, no handler line.
  The same after the game log's fix.
- **The game log** (`rel` with the fix; `build/comfort/crashlog.ps1`: `Start-Process`, hidden, no console and no
  pipe, as a start from Explorer): `saves\game.log` read 22 times during a 30,000-frame run, never refused (before
  the fix every read was refused); CRLF lines as before; a test crash then: `game.previous.log` kept, the crash's
  `dw4_crash_<stamp>.log` beside its dump (the same bytes as that run's `game.log`), `crash.log` naming both. Before
  the fix the entry said `no log copy (error 32)`: a sharing violation.
- **The import** (`rel`, `dw4_save_import_page_tests --write-sample`, a 90,176-byte GCI with Tamer and Rival): I1 0
  failed, slot A's save afterwards box 2 = Dorumon Lv 12, box 3 = Agumon Lv 5 (`dw4_game --save-info`).
- **Menu scripts** d1-d8 and e1 (`rel`, `DW4_MENU_STYLE=console`): 0 failed each.
- **Save states**: st 17 of 17 identical after loading.
- **Android** (Gradle offline; arm64-v8a and x86_64): the debug APK built
  (50,994,589 bytes); in it `res/mipmap-anydpi-v21/ic_launcher.xml` (an `adaptive-icon` with background, foreground
  and monochrome), the three vector drawables, the manifest's `@mipmap/ic_launcher`, minSdk 33, the German pack's
  assets. NDK warnings: 10 distinct (each for both ABIs; deprecated `u8path`, `slCreateEngine`, a switch, a field
  initializer, a format string), all in lines main has as well. **I2 on the emulator** (AVD `dw4cux33`, headless, `-no-audio`, port 5594): docs/ANDROID.md "The comfort
  round".
- **The package** (`scripts/package_windows.ps1 -Version 0.2.4 -NoPins` on the clean commit 2a3c6ef7, a fresh
  Release build in its own folder, the shared third-party sources, no download): exit 0, "Package
  DW4_PC-0.2.4-windows-x64 (commit 2a3c6ef7)", 17 files with the same names as the signed 0.2.4 zip (no `crash`
  folder, no icon or `.rc` file loose in it); its `DW4_PC.exe` carries one icon group with 9 images (16, 20, 24, 32,
  40, 48, 64, 128 and 256 px); the build's warnings: the 31 distinct ones of main, none new (the game log's fix
  included). The scan of the zip's programs, the APK's libraries and `rel`'s exe: version 0.49.0, no Data Overflow
  string.

## 3. Decisions and limits

- **No heap in the minidump, and filtered stacks.** Players attach the file to a public bug report: a heap would
  carry the save, the online login's token and the account name, and a raw stack carries what its functions work with
  (the main thread's always holds `run()`'s frame with the online account forms and the cloud backup's login). Of
  the stacks only the return addresses and stack pointers stay (section 5); with the registers and the module list
  they are enough for the place of the crash and the calls to it.
- **No PDB in the release.** The release builds stay without a PDB (docs/DEVELOPMENT.md "Release packages"), so the
  report's `module+offset` lines and the dump name no function. A later build of the same commit cannot stand in for
  it: with a PDB it links differently (`/DEBUG` turns `/OPT:REF`, `/OPT:ICF` off and incremental linking on), and a
  newer compiler moves the code too. Keeping the PDB of each release's own build privately (with `/PDBALTPATH` so no
  build path lands in the exe) is the owner's decision, to be made before a release whose reports should be read.
- **No hang watchdog.** A watch for a frozen main thread was left out: DW4_PC's loads and the online waits
  hold the main thread for seconds by design, so a watchdog would report false hangs.
- **The ambience counts as an effect**, not as music: it is the stage's sound, the music slider leaves only the BGM.
- **No bitmap launcher icons.** The app needs Android 13 (minSdk 33), which always takes the adaptive icon; legacy
  `mipmap-*dpi` PNGs would never be shown (and `*.png` is ignored by git for the game's pictures).
- **The picker shows every file on Android**: it knows no MIME type for `.gci` / `.gcs` / `.sav` / `.raw` / `.gcp`.
- **The icon: our own "4" after the title logo** (the owner's decision of 10.12, replacing the first draft's circuit
  emblem). The "4" of the title logo was looked at once in a hidden local run of the port (the picture deleted after
  the look); the icon's "4" is a construction of its own in `make_icon.py` (stem, cross bar, diagonal, slant and rim
  as numbers) that follows the logo's shape language (heavy italic, closed top, a lighter diagonal, the cross bar past
  the stem and past the diagonal's foot) and its colours (pale yellow face, orange foot, dark keyline, blue bevelled
  rim, blue counter). No circuit traces: the logo has none. No tile on Windows: the blue rim keeps the "4" readable
  on dark and light taskbars, and a free "4" is larger at 16 px. Android's background is a blue-violet radial
  gradient after the title screen's colours.
- **The master volume stays where it was** (on the output, after the compressor, as before); the group volumes act
  inside the mix before the compressor, as a lower level of the game's own would.

## 4. Review fixes (11.12)

The review of 4ea5b1c9 had eight findings (one to fix before the release, seven minor). Each was checked against the
code before its fix; none was wrong. Of the three the review had left unverified, 3 was confirmed by a small MSVC
program (`path(L"写真.png").string()` throws "no mapping for the Unicode character" under a Western code page); 5 and
8 follow from the UCRT's per-thread terminate handler and the main-thread-only stack guarantee, and their fixes are
covered by the handler tests below. Commit 729f462a, the tests' fix and this section after it.

| # | Finding | Fix | Checked by |
| --- | --- | --- | --- |
| 1 | `saves\game.log` was shared for writing (`_SH_DENYNO`): a second game from the same folder emptied the first game's log and both wrote into it (NUL gaps, mixed lines, a wrong crash copy) | `_SH_DENYWR`: others read, never write. The second game can neither move the log aside nor open it and writes into NUL, as before the comfort round | `crashlog.ps1`: game.log read 21 times during a run, never refused; two games at once: the first's log whole (1 start line, 0 NUL bytes), `game.previous.log` untouched by the second |
| 2 | A crash with neither dump nor log copy left `crash.log` in the marker, which the notice ignored | the notice takes `crash.log` too ("Its report is the last entry of crash\crash.log") | handler test `no-dump`; the game with the dump's name taken: entry `no dump (error 5)`, marker `crash.log`, the next start's notice names it |
| 3 | `path::string()` of a crash folder name the ANSI code page cannot hold threw before main's `try`: the game would no longer start | the names in the system's own form (`native()`) | `foreign_names`: `写真.png` and `dw4_crash_日本.dmp` beside six reports: no exception, five reports kept, the foreign file stays |
| 4 | A second crashing thread ended the process mid-report; `crash.log` and the marker came last; Android's busy flag was no atomic test-and-set | one report per run: the first crashing thread writes it, another one waits for the process's end (60 s at most, Android 10 s), a crash inside the report ends at once; `crash.log`'s entry and the marker first, then the log copy, the dump, the entry's last line and the marker naming the report; Android takes the report by compare-and-swap | handler test `two` (two threads crash at once) three times: one entry, a complete dump, the marker naming it |
| 5 | `std::set_terminate` is per thread in the UCRT: an exception leaving a worker thread was reported as a bare `abort()` | the `SIGABRT` handler reads the exception still in flight and reports its text | handler test `thread-throw`: `uncaught C++ exception: the worker's own text`, exit code 3 |
| 6 | The stack walk ended at once after a call through a null function pointer (start address 0) | the first frame may be 0; the walk goes on from the return address on top of the stack | handler test `call`; the game with `DW4_TEST_CRASH=200:call`: `#00 0x0000000000000000`, `#01 dw4_game.exe+0x1F11B2` and the frames below |
| 7 | The Android handler was called async-signal-safe but used `snprintf`, `dladdr` and the unwinder (locks); it had never run | no `snprintf` (digits by arithmetic, the build line a literal); the report's first line and the marker by `write(2)` first, then `crash.log`'s entry and the registers (`dladdr`), the backtrace last; the docs say so | the emulator (below) |
| 8 | A stack overflow outside the main thread had no stack left for the report (the 64 KB guarantee is the main thread's) | a reporter thread made at the install (256 KB, it only waits) writes a stack overflow's report; the faulting thread only signals it and waits | handler tests `main-overflow` and `thread-overflow`: exit code 0xC00000FD, the entry, the dump |

The handler tests: `tests/crash_report_tests.cpp` starts itself as a child that crashes on purpose (a write through a
null pointer with and without a game log, with the dump's name taken, a null call, a worker's exception, a stack
overflow in the main and in a worker thread, two threads at once) and checks the exit code, `crash.log`'s one entry
and its last line, the dump (`MDMP`), the log's copy (the same bytes), the marker and the next start's notice.

**Checks** (on 729f462a, the tests' and the scripts' small changes after it):

- **Builds** `rel` and `dev` from scratch: no error; warnings against main c6360575: 31 / 33 distinct on both sides,
  none new. The dev rebuild after the test's change: no warning.
- **ctest** in `dev`: 76 of 76 (`crash_report` 119 checks after the test's own fix: the no-dump case first lost its
  taken names to the child's clean-up of old reports; they are folders with a file in them now).
- **The game's crash** (`rel`, `crash.sh`, output into a file): null write at frame 200: exit 139, a 149,861-byte
  `MDMP` dump, `crash.log` with six frames and `report <name>.dmp`, the marker; `abort()`: exit 3, the first crash's
  notice; `:call`: see 6; `DW4_NO_CRASH_HANDLER=1`: "no handler in this run", the earlier notice still shown, the
  marker cleared; the dump's name taken: `no dump (error 5)`, marker `crash.log`, the next start's notice
  `crash/crash.log`; the start after that: no notice.
- **The hidden start** (`rel`, `crashlog.ps1`, no console and no pipe, as from Explorer): the crash's dump and log
  copy (846 bytes, the same as `game.log`), `crash.log`'s last line naming both, the marker; the next start's
  notice names the dump and clears the marker. Two games at once: see 1.
- **det** twice on `rel`: 4004f056 / audio 396cb219 in all four runs (unchanged; the reporter thread only waits).
- **Android**: the debug APK (arm64-v8a and x86_64, offline): built, 50,996,109 bytes; NDK warnings the same 10
  distinct ones as before, none in `crash_report.cpp`. The emulator (AVD `dw4cux33`, headless, no audio; `dw4args`
  runs with `DW4_TEST_CRASH`): null write, null call and `abort()` each wrote its `.txt` report, the `crash.log` entry
  and the marker, and debuggerd still wrote its crash dump afterwards (logcat's `Fatal signal` and the `F/DEBUG`
  frames): the hand-on through libsigchain works. The backtrace runs from the handler through the signal frame into
  the game (`test_crash_at`, `SDL_main`, `SDL_RunApp`, ...); each next start showed the notice of the crash before;
  the last start: the notice, the marker cleared, no new report.

Left as it is: a report that blocks inside itself (a lock another thread holds, such as the C runtime's stream lock
in `fprintf`) still waits as before; only a second crash bounds it (60 s). After a call through a null pointer on
x86_64 Android the backtrace ends at the faulting frame (x86_64 has no link register; arm64's `lr` line names the
caller).

## 5. Second review fixes (11.12)

The review of 362ed31c had three findings in the code and the docs (one to fix before the release, two minor). Each was checked against the
code first; none was wrong. Commit 84810411, this section after it.

| # | Finding | Checked | Fix |
| --- | --- | --- | --- |
| 1 | The minidump carried account data: `MiniDumpNormal` writes each thread's used stack whole, and the main thread's always holds `run()`'s frame with `OnlineUiState` (the user names, the e-mail address, which stays after registering) and `CloudBackupPanel` (the account, the typed password until the login's answer); the header, DEVELOPMENT.md and section 3 promised no logins | right. A probe program (MSVC `/O2`; text in two frames of the crashing thread and in a waiting worker's frame) found all three texts in a `MiniDumpNormal` dump, and in one with `MiniDumpFilterMemory` too: on x64 that flag is recorded in the header and the stacks stay byte for byte as they are | `filter_dump` (`crash_report.cpp`) after `MiniDumpWriteDump`, on the open file: in every memory range outside the modules' images each aligned 8 bytes stay only when they point into a module's image (return addresses) or into a dumped stack (saved frame and stack pointers); all else becomes 0. A dump that cannot be filtered is deleted (`no dump (error N)`), never kept unfiltered. This covers every stack and every later form, not only the two structs; the code bytes around the instruction pointers and the registers stay |
| 2 | RELEASE.md's waiting note named "F1 > Settings > Sound"; the PC's section is the CollapsingHeader "Audio" (`host_view.cpp`), Android's console menu has General > Sound (`console_pages.cpp`) | right | "PC: F1 > Settings > Audio; Android: F1 > General > Sound" |
| 3 | DEVELOPMENT.md said the offsets are read against a build of the same commit, but such a build makes no PDB either, one with a PDB links differently, and a newer compiler moves the code | right: the Release flags are `/O2 /Ob2 /DNDEBUG` and `/INCREMENTAL:NO`, no `/Zi`, no `/DEBUG` (this round's CMake cache); `/DEBUG`'s other linker defaults are the linker's documented ones | DEVELOPMENT.md and section 3 say what holds now. Keeping each release's own PDB privately stays the owner's decision (section 3), now with the reason it has to be made before the release |

**Checks** (on 84810411; Release, `DW4_ONLINE_DEV` OFF, the tests on; `dw4_game` and `dw4_crash_report_tests`):

- **Build**: no error; 137 warning lines, 31 distinct, as before, none in the crash report's files.
- **The probe** (local, not committed): of three dumps of the same crash (`MiniDumpNormal`, with
  `MiniDumpFilterMemory`, with `filter_dump`) only the filtered one holds none of the three texts and no printable run
  (6 ASCII or 4 UTF-16 characters) in any stack; a debugger's stack walk of every thread (the system's `dbgeng.dll`,
  `kn`, the probe's PDB) is line for line the same from the unfiltered and the filtered dump.
- **ctest** `crash_report`: 148 checks passed. The new child `secret` (text on the crashing main thread's stack and a
  waiting worker's): no 8 characters of it in a row in the dump, at least two addresses into the program in the
  crashing thread's stack. The same test built without the filter call fails ("the dump holds "main-for" of
  "main-form-player@example.invalid"").
- **The game's dumps** (`DW4_TEST_CRASH=200` and `200:call`, a copy of the game in its own folder): 149,589 and 149,233
  bytes, no printable run in any of the five threads' stacks (the main thread's: 101,592 bytes, 7,727 not zero); the
  debugger's walk from each dump gives crash.log's frames, `dw4_game+0x1f1720`, `+0x67dd3`, `+0x7ae21`, `+0x7899ff`,
  `BaseThreadInitThunk`, `RtlUserThreadStart` (the null call from `0x0` on, then `+0x1f1712`).
- **crash.sh** (the game's crash runs of section 4): null write, `abort()`, null call, the handler off, the dump's
  name taken (`no dump (error 5)`, marker `crash.log`) and the starts after them as before.
- **det** twice: 4004f056 / audio 396cb219 in all four runs, 20 fingerprint lines each.

Not run again: the volume, import, menu and save state runs, the package and the APK (the change is the Windows crash
report and docs; Android's report is untouched).
