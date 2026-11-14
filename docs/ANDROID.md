# DW4_PC on Android (AYN Thor)

The Android port runs the same source tree as the PC version: one CMake root,
one version number, one protocol. `android/` is only a Gradle wrapper whose
native build is the repository's own `CMakeLists.txt` (its `if(ANDROID)` path,
`cmake/android.cmake`). The target device is the AYN Thor (Base/Pro/Max:
Snapdragon 8 Gen 2, Adreno 740, Android 13); other devices are not supported
officially.

Status: **phase B done** (13.11.2026): the game itself runs on the emulator
(SwiftShader and the host GPU) up to the title screen with sound, from the
first start's file picker on, with the F1 menu by controller, Back key and
touch and HOME and back; the PC build is unchanged in its checks ("Phase B"
below, with what is left for phase C). Phase A (toolchain, the Gradle build
offline, the device probe) is done. Phase B's APK reached the title on the
owner's Thor (13.11.2026). main 12f6a1a8 (the display languages with the
live switch, the remaster's Graphics options and texture streaming) is merged
in (14.11.2026, "The main merge of 14.11.2026" below). Phase C's determinism
(C1, C2; branch `feat-android-cdet`, not merged: it needs its own protocol
bump after the I1b release) is done: the simulation's math is the original's
MSL routines everywhere and the det pair 4004f056 / 396cb219 is the same on
the PC, the x86_64 emulator and the Thor ("Determinism across platforms").

## Decisions this port follows

- The Thor's lower screen shows online panels (instance list, friends, lobby
  status) and a status mirror (party, HP/SP) switchable by tabs, the F1 menu by
  touch on demand, and "off" as a setting. Every one of these also exists on
  the PC as an overlay or F1 panel; there is no Android-only UI.
- Touch serves menus only (both screens); gameplay uses the controller.
- Simulation math: the original's bit-exact MSL routines on every platform.
  The det reference is re-based once and must then match on PC, emulator and
  Thor (done on `feat-android-cdet`, "Determinism across platforms"; the
  re-based pair is the old one).
- Distribution: an APK sideloaded, signed with the project's own release key
  (phase F; later a download link through DW4Online). Application id
  `org.dw4pc.game`, minSdk 33 (Android 13).
- Storage: `Android/data/org.dw4pc.game/files` (with import/export); the disc
  is chosen once and copied into the app's storage.
- One version from CMake for both platforms (below).
- The USB controller readers (GameCube adapter, Switch 2 Pro) on Android are
  an optional later phase.
- No new `#ifdef _WIN32` without an Android branch or an explicit "Windows
  only" note.

## Toolchain (phase A, 13.11.2026)

| Part | Version | Note |
| --- | --- | --- |
| Android SDK | `%LOCALAPPDATA%\Android\Sdk` | `ANDROID_HOME` is not set; `android/local.properties` names it |
| NDK | `ndk;30.0.16248370` (r30) | clang 21.0.0, `Android (16134705, based on r574158c)`, libc++ `_LIBCPP_VERSION` 210000 |
| CMake | `cmake;3.31.6` (SDK package) | with Ninja 1.12.1 |
| JDK | Oracle JDK 17.0.12 | `JAVA_HOME=C:\Program Files\Java\jdk-17` |
| Gradle | 8.9 (wrapper in `android/gradle/wrapper`) | always through `android/gradlew-dw4.cmd`: DW4_PC's own Gradle user home `%USERPROFILE%\.gradle-dw4` ("Gradle user home") |
| Android Gradle Plugin | 8.7.3 | needs Gradle 8.9 or newer |
| Platform / build tools | `platforms;android-35`, `build-tools;34.0.0` | compileSdk and targetSdk 35 |
| Emulator | 36.6.11, WHPX | |
| Emulator image | `system-images;android-33;default;x86_64` rev 2 | AOSP with SystemUI, GLES up to 3.1 |
| SDL | 3.4.16 (`fa2c02bb`, `cmake/third_party.cmake`) | `libSDL3.so` on Android, static on the PC; a local copy must have the pinned version (Building, 2.) |

libc++ 21 has `std::from_chars` for `float` and `double` (the code uses it in
`src/lua4.cpp`, `src/engine/engine.cpp` and `src/game/online/json.cpp`): a
test built for arm64-v8a and x86_64 links with `-static-libstdc++` and parses
decimal and hexadecimal floats correctly on the x86_64 emulator.

ABIs: `arm64-v8a` (the Thor) and `x86_64` (the emulator), `c++_static`.

## Layout

| Path | Contents |
| --- | --- |
| `cmake/third_party.cmake` | The FetchContent sources (SDL3, imgui, pl_mpeg, stb, zstd) for the PC and the Android build: one list; checks a local SDL copy against the pinned version |
| `cmake/android.cmake` | The Android path of the root `CMakeLists.txt`: SDL3 shared, the PC's target `dw4_game` as `libmain.so`, the floating-point flags |
| `src/game/app_paths.hpp` | `app_root()` and `private_root()`: the game's folders on each platform |
| `src/game/platform_android.cpp` | Android only: stdout and stderr into logcat (tag `DW4`) |
| `src/android/probe_main.cpp` | Phase A's device probe (`-DDW4_ANDROID_PROBE=ON` builds it as `libmain.so` instead of the game) |
| `android/` | Gradle wrapper project: `settings.gradle`, `build.gradle`, `app/build.gradle`, manifest, resources, `DW4Activity.java` |
| `android/gradlew-dw4.cmd`, `android/gradlew-dw4.sh` | The Gradle entry points: `gradlew` in DW4_PC's own Gradle user home ("Gradle user home") |
| `android/ndk-core-check.cmd` | Compiles `dw4_core`, `dw4_engine`, `dw4_online` with the NDK for both ABIs |
| `android/gradle/cache-retention.init.gradle` | The cache retention (365 days) that `gradlew-dw4` copies into its Gradle user home's `init.d` before every run |
| `tools/android/gles_check.cpp` | A plain `adb shell` executable (EGL pbuffer, no app) that runs the renderer's OpenGL ES paths of the Graphics options and the texture streaming on a device ("GLES checks without the app") |
| `tools/android/det_android.sh` | det.sh on a device by `adb shell` with the det executable `dw4_det` ("The det runs on Android") |
| `cmake/sim_flags.cmake` | The simulation's floating-point flags on every compiler and the configure check ("Determinism across platforms") |
| `include/dw4/sim_math.hpp`, `src/engine/sim_selftest.cpp` | `dw4::sim` (the MSL routines for every simulation and audio call, NaN and conversion rules) and the start-up self-test |
| `tools/msl_golden.py` | Golden vectors of the MSL routines from the DOL's own instructions (a small PowerPC interpreter) |

SDL's Java classes (`org.libsdl.app.*`) are never kept in the repository: the
Gradle task `copySdlJava` copies them at build time from the same SDL source
tree that `libSDL3.so` is built from (`<deps>/sdl3-src/android-project/app/
src/main/java`), because `SDLActivity` refuses to start when its version and
the native library's differ. `DW4Activity` extends `SDLActivity`; it loads
`SDL3` and then `main`.

The manifest: `INTERNET` and `VIBRATE`, no camera, microphone or storage
permissions, `allowBackup="false"`, `hasFragileUserData="true"` (uninstalling
asks whether to keep the data), OpenGL ES 3.0 required, landscape.

## Version

`project(DW4_PC VERSION MAJOR.MINOR.PATCH)` in the root `CMakeLists.txt` is the
`versionName`; `app/build.gradle` reads it. The `versionCode` is

    MAJOR * 10000000 + MINOR * 10000 + PATCH * 100 + BUILD

with `BUILD` 0..99 (`-Pdw4.build=N`, default 0) for a rebuild of the same
version. 0.46.0 is 460000. Any change of the version happens in
`CMakeLists.txt` only.

## Building

Prerequisites:

1. The SDK packages above (`sdkmanager "ndk;30.0.16248370" "cmake;3.31.6"`).
2. The third-party sources offline: the PC build's FetchContent copies in
   `build/Release/_deps` (build the PC version once). A worktree or another
   checkout names the directory in `android/local.properties`:

       sdk.dir=C\:/Users/<you>/AppData/Local/Android/Sdk
       dw4.depsDir=C\:/Users/<you>/source/repos/DW4_PC/build/Release/_deps

   Nothing in that directory is ever written. Its `sdl3-src` must be the
   pinned SDL: `cmake/third_party.cmake` keeps the pin's version next to it
   (`DW4_SDL3_VERSION`, 3.4.16) and stops the configure when the copy's
   `include/SDL3/SDL_version.h` names another version, because a local copy
   bypasses the pin's `URL_HASH`. (A different commit of the same version is
   not caught; the copy from a current PC build is the pinned one.) The SDL
   Java classes come from the same directory, so Java and native SDL always
   match.
3. The Gradle 8.9 distribution, the Android Gradle Plugin 8.7.3 and its
   dependencies in DW4_PC's own Gradle user home `%USERPROFILE%\.gradle-dw4`:
   one online run fills it ("Gradle user home" below).

Then, from the repository root (`gradlew-dw4` sets the Gradle user home,
`JAVA_HOME` if it is not set, and the project directory `android`):

    android\gradlew-dw4.cmd --offline --no-daemon assembleDebug

or in Git Bash `sh android/gradlew-dw4.sh --offline --no-daemon assembleDebug`.
`-Pdw4.nativeJobs=N` caps the native build's parallel compile and link jobs
(CMake job pools; unset: Ninja's default), `--max-workers=1` builds the two
ABIs one after the other (both used while another job needs the CPU: at most
N jobs at a time).
Never run `android\gradlew.bat` directly: it uses the shared
`%USERPROFILE%\.gradle` (`settings.gradle` warns when a build runs there).
`android/gradle.properties` sets `android.builder.sdkDownload=false`, so a
missing SDK package stops the build instead of being downloaded.

The APK is `android/app/build/outputs/apk/debug/app-debug.apk`, signed with
the SDK's debug key (`%USERPROFILE%\.android\debug.keystore`, which the build
only reads). Release signing comes in phase F: a key of this project
kept outside the repository (never another project's key); `.gitignore`
excludes `*.jks`, `*.keystore`, `*signing*.properties` and
`*keystore*.properties` (the usual `keystore.properties`).

The wrapper: `gradle-wrapper.jar` is Gradle 8.9's own (SHA-256 `49849512...`,
the same file as `lib/plugins/gradle-wrapper-main-8.9.jar` of the 8.9
distribution), and `gradle-wrapper.properties` carries the distribution's
published SHA-256 (`distributionSha256Sum`), which the wrapper checks when it
downloads the distribution (an installed one is not checked again); the
download into DW4_PC's Gradle user home on 13.11.2026 passed that check.

### Gradle user home

DW4_PC's Gradle runs use a Gradle user home of their own,
`%USERPROFILE%\.gradle-dw4` (`DW4_GRADLE_USER_HOME` names another one), never
the shared `%USERPROFILE%\.gradle`. `android/gradlew-dw4.cmd` and
`android/gradlew-dw4.sh` set `GRADLE_USER_HOME` to it and copy
`android/gradle/cache-retention.init.gradle` into its `init.d` before every
run. Nothing of the shared home is changed (no `init.d` there, no settings).

Why: Gradle 8 cleans the user home it runs in at most once a day, at the end
of a build, and deletes downloaded dependencies and wrapper distributions that
no build there used for 30 days. In the shared home, a DW4_PC build can delete
other projects' caches and theirs can delete DW4_PC's. The retention script
keeps them for 365 days in DW4_PC's home (checked on Gradle 8.9: 365 instead
of 30; created resources keep Gradle's 7 days), so a rarely built Android
project still builds offline. A build that does run in the shared home logs a
warning ("DW4_PC: this build runs in the shared Gradle user home ...").

**The one-time online step (done 13.11.2026, owner's approval):** a fresh
Gradle user home holds nothing, so its first `gradlew-dw4` run must be online:

    android\gradlew-dw4.cmd --no-daemon --info --continue assembleDebug

It downloads the Gradle 8.9 distribution (`gradle-8.9-bin.zip`, checked
against `distributionSha256Sum`, unpacked 151 MB; the wrapper deletes the zip
after unpacking) and the Android Gradle Plugin 8.7.3 with everything it needs
to assemble a debug APK: 322 files, 104.5 MB (125 jars, 181 POMs, 16 Gradle
module files; 104 from `dl.google.com`, 218 from `repo.maven.apache.org`),
among them `com.android.tools.build:gradle:8.7.3`, `builder`, `bundletool`,
`aapt2:8.7.3-12006047:windows`, `com.android.tools:sdk-common`/`sdklib`/
`repository`/`ddmlib` 31.7.3, Kotlin stdlib 1.9.20, netty, grpc, guava and
bouncycastle (`--info` logs each one as `Downloading <url>`; the list of
13.11. is `work/android_research/gradle_downloaded_urls.txt`, gitignored).
`--continue` lets independent tasks finish when one fails, so a failing
native build does not leave execution-time artifacts such as `aapt2`
undownloaded. The home then holds 488 MB (most of it the unpacked
distribution and Gradle's transformed jars). From then on every build is
`--offline`.

Checked on 13.11.2026 after the online step: with `android/.gradle`,
`android/build`, `android/app/build` and `android/app/.cxx` deleted,
`android\gradlew-dw4.cmd --offline --no-daemon --info assembleDebug` builds the
APK from nothing (39 tasks, both ABIs' native builds, 4 min 47 s at
below-normal priority) with no `Downloading` line and an unchanged
`modules-2`; `sh android/gradlew-dw4.sh --offline ...` in Git Bash (without
`JAVA_HOME`) finds the same home. The shared `%USERPROFILE%\.gradle` had no
file newer than the start of these runs. The warning "This version only
understands SDK XML versions up to 3 but an SDK XML file of version 4 was
encountered" comes from the newer SDK packages next to AGP 8.7.3 and does not
matter.

**Another project's cache (EmuSaveSync):** before DW4_PC had its own home,
phase A's first Gradle 8.9 run (creating the wrapper, 13.11.2026 06:05) ran in
the shared `%USERPROFILE%\.gradle`. Its cleanup deleted the AGP and AndroidX
jars from September 2026 that EmuSaveSync's Android build had left there
(older than 30 days; any other Gradle run would have done the same). Only
their metadata remained (`caches/modules-2` 2.5 MB); the `gradle-8.9-bin`
distribution in `wrapper/dists` and `caches/build-cache-1` stayed.
EmuSaveSync's next Android build therefore needs network once. DW4_PC never
runs Gradle in the shared home again, so it cannot happen through DW4_PC a
second time; whether the shared home gets a retention script of its own is
EmuSaveSync's owner's choice (the same `cache-retention.init.gradle` in
`%USERPROFILE%\.gradle\init.d` would do it).

### NDK compile check

    android\ndk-core-check.cmd [build dir]

configures the root `CMakeLists.txt` with the NDK for arm64-v8a and x86_64
(`-DDW4_ANDROID_APP=OFF`: no SDL) and builds `dw4_core`, `dw4_engine` and
`dw4_online` with `ninja -k 0`, so every compile error shows. It runs the
builds at below-normal priority and ends with exit code 1 and "errors" when
either ABI fails (it names the ABI), 0 otherwise.

## The emulator

AVD `dw4thor33` (its own; the AVD `emusync33` belongs to another project and
is never touched): API 33 `default` x86_64 image, upper screen 1920x1080 at
400 dpi, landscape, 4 GB RAM, hardware keyboard, no audio, no camera, and the
Thor's lower screen as a second display 1240x1080 at 330 dpi. `hw.ramSize` in
the AVD's `config.ini` is a plain number of MB (`4096`, guest `MemTotal`
4008536 kB): with `4096M` the emulator fell back to its 2048 MB minimum
("Increasing RAM size to 2048MB").

    emulator -avd dw4thor33 -no-window -no-audio -gpu swiftshader_indirect ^
             -no-snapshot -no-boot-anim -port 5580 -multidisplay 1,1240,1080,330,0

- `-multidisplay` takes one comma-separated argument (`index,width,height,
  dpi,flag`); with spaces the emulator refuses the command line.
- Flag 0 means "the emulator's default", not "no flags": the emulator writes
  `hw.display1.flag = 1739` into the AVD's `config.ini`, Android's virtual
  display flags PUBLIC | PRESENTATION | OWN_CONTENT_ONLY | SUPPORTS_TOUCH |
  ROTATES_WITH_CONTENT | SHOULD_SHOW_SYSTEM_DECORATIONS | TRUSTED. Inside the
  guest DisplayManager reports display 2 "Emulator 2D Display" 1240x1080 with
  `Display` flags 0xc8 (PRESENTATION, SHOULD_SHOW_SYSTEM_DECORATIONS,
  TRUSTED), state ON, listed in `DISPLAY_CATEGORY_PRESENTATION`. Phase E
  compares these with what `dumpsys display` reports for the Thor's lower
  screen. On the emulator it is a virtual display: `screencap -d` cannot
  capture it.
- `-gpu swiftshader_indirect` and `-gpu host` both work without a window;
  `host` reaches the NVIDIA GPU (GLES 3.1). The very first boot of the fresh
  AVD with `-gpu host` and `-multidisplay` ended (exit 127) right after the
  app started; two later boots (`host` alone, `host` with `-multidisplay`)
  ran the app and `screencap` without a problem.
- Stop it with `adb -s emulator-5580 emu kill`.

Install, start, look:

    adb -s emulator-5580 install -r android\app\build\outputs\apk\debug\app-debug.apk
    adb -s emulator-5580 shell am start -W -n org.dw4pc.game/.DW4Activity
    adb -s emulator-5580 shell "am start -n org.dw4pc.game/.DW4Activity --es dw4args '--seconds 10'"
    adb -s emulator-5580 exec-out screencap -p > probe.png
    adb -s emulator-5580 logcat -d -s DW4probe

The intent extra `dw4args` becomes the program's arguments
(`DW4Activity.getArguments`, split at white space); phase C uses it for the
det runs. `adb shell` joins its arguments into one shell line on the device,
so the whole `am start` goes in one pair of quotes and the extra's value in
its own inner quotes; `... --es dw4args "--seconds 10"` without them reaches
the app as just `--seconds`. The probe logs what it got (`arguments 2:
[--seconds] [10]`). Only a debuggable build (`FLAG_DEBUGGABLE`, every debug
APK) takes the extra: the launcher activity is exported, so a release build
ignores it (and logs "dw4args ignored") instead of letting any app pass
arguments. Two arguments exist for such runs: `--mute` (no audio device
this run: silent on a device nobody listens to, settings.ini and the
device's volume untouched) and `--env NAME=VALUE` (an environment variable
set before the run reads any: the test switches such as `DW4_GL_CHECK=1`,
`DW4_LANGUAGE=de` or a test run's Graphics options, which Android cannot
pass otherwise). Both work on the PC too. Checked on the emulator (13.11.2026): the debug APK logs
`arguments 2: [--seconds] [3]` and quits after 3 s; the same APK without
`android:debuggable` logs "dw4args ignored" and `arguments 0: none`.

## The device probe (phase A's app)

`src/android/probe_main.cpp` opens an OpenGL ES 3.0 context through SDL,
clears to `#2060C0` and draws a `#F0B020` triangle with a `#version 300 es`
shader from a vertex buffer, and logs to logcat (tag `DW4probe`):

- its arguments (`dw4args`), SDL's compiled and linked version, the Android
  SDK version, the ABI, clang and libc++;
- `SDL_GetBasePath`, `SDL_GetPrefPath`, the internal, external and cache
  paths, the external storage state;
- `GL_VERSION`, `GL_RENDERER`, the GLSL version, the uniform limits
  (`GL_MAX_VERTEX_UNIFORM_VECTORS` and others), highp/mediump precision, the
  watched extensions (`GL_EXT_depth_clamp`, ASTC, BPTC/S3TC/RGTC, `KHR_debug`,
  ...), every extension and every compressed texture format, EGL version and
  extensions;
- the displays from Android's DisplayManager with their flags, state, mode,
  dpi and the activity's own display (`DW4Activity.displayReport` through
  JNI), and display events (`DisplayListener`);
- game controllers SDL sees (name, vendor, product), key, button and touch
  events, the lifecycle events with the thread they arrive on, frame times
  every 5 s, and the first frame's centre and corner pixel.

### Results on the emulator (x86_64, 13.11.2026)

| | `-gpu swiftshader_indirect` | `-gpu host` |
| --- | --- | --- |
| `GL_VERSION` | OpenGL ES 3.0 (SwiftShader 4.0.0.1) | OpenGL ES 3.1 (4.5.0 NVIDIA 621.01) |
| `GL_RENDERER` | Android Emulator OpenGL ES Translator (Google SwiftShader) | ... (NVIDIA GeForce RTX 5070 Ti) |
| GLSL | ES 3.00 | ES 3.10 |
| `GL_MAX_VERTEX_UNIFORM_VECTORS` | 256 | 1024 |
| `GL_MAX_UNIFORM_BLOCK_SIZE` | 16384 | 65536 |
| fragment highp / mediump | 23 / 23 bit | 23 / 10 bit |
| `GL_EXT_depth_clamp` | no | no |
| ASTC (`KHR_..._astc_ldr`) | yes (28 formats) | yes (28 formats) |
| BC (BPTC, S3TC, RGTC) | no | no |
| ETC2/EAC | 10 formats | 10 formats |
| Frame time | 16.67 ms (60 Hz vsync) | 16.67 ms |

The screencap shows exactly the two test colours (the triangle 12.6 % of
the picture, the expected 12.5 %); after HOME and a restart (`LaunchState
HOT`) the picture is the same. The Thor's own numbers (Adreno 740) come from
the same probe once it may be installed there.

These first results came from a test APK assembled by hand with the SDK's
`aapt2`, `javac`, `d8`, `zipalign` and `apksigner` while Gradle could not yet
build offline. The Gradle-built debug APK (13.11.2026, `--offline` from a
clean build directory; 7.4 MB, `lib/arm64-v8a` and `lib/x86_64` each with
`libSDL3.so` and `libmain.so`, versionCode 460000, versionName 0.46.0,
`DEBUGGABLE`, signed with the SDK's debug key) gives the same: installed
fresh on `dw4thor33` (`-gpu swiftshader_indirect`, second display), Android
picks `primaryCpuAbi=x86_64`; it starts cold in 487 ms, the screencap has
exactly `#2060C0` 87.5 % and `#F0B020` 12.5 %, the same after HOME and a
restart (`HOT`); the log shows SDL compiled and linked 3.4.16, clang 21.0.0,
the same paths, GL limits and display list (display 2 1240x1080, flags
0xc8), all five lifecycle events on the SDL main thread, 16.65-16.97 ms per
frame, and `dw4args '--seconds 3'` arrives as `arguments 2: [--seconds] [3]`
and quits after 3.0 s.

Findings for phase B:

- `SDL_GetBasePath` is `./` and `SDL_GetPrefPath` the internal
  `/data/data/org.dw4pc.game/files/`; `SDL_GetAndroidExternalStoragePath` is
  `/storage/emulated/0/Android/data/org.dw4pc.game/files` (read and write).
  The game needs one central `app_root()`.
- The lifecycle events (`WILL_ENTER_BACKGROUND`, `DID_ENTER_BACKGROUND`,
  `LOW_MEMORY` on HOME, `WILL_ENTER_FOREGROUND`, `DID_ENTER_FOREGROUND`)
  reached an `SDL_AddEventWatch` callback, never `SDL_PollEvent`; the game's
  lifecycle handling goes into such a watch. The watch runs on the SDL
  thread: SDL 3.4.16 queues the events from the Java side and delivers them
  in `Android_PumpEvents` (also while it blocks in a pause) through
  `SDL_SendAppEvent`, which only calls the event watchers. The probe logs
  the thread: all five events arrived on the thread that runs `SDL_main`.
- The emulator's GLES translator draws nothing without an enabled vertex
  attribute array (an attribute-less `gl_VertexID` triangle stayed
  invisible); the renderer always draws from buffers anyway.
- 256 vertex uniform vectors (the GLES minimum, SwiftShader) are less than the
  renderer's bone palette needs today (about 295): the palette goes into a
  uniform buffer.
- No depth clamp and no BC formats on either GPU; ASTC LDR everywhere.
- The emulator's keyboard appears as a gamepad ("qwerty2", 0x0627:0x0001);
  BACK arrives as the key "AC Back".

## Phase B: the game on Android (13.11.2026)

### Build

- `cmake/android.cmake` turns the root `CMakeLists.txt`'s own game target
  `dw4_game` into the shared library `libmain.so` (`OUTPUT_NAME main`):
  SDL3 shared, `OpenGL::GL` an interface target on `GLESv3` and `EGL`, no
  tests (`BUILD_TESTING` off), the Android parts added after the target
  exists (`cmake_language(DEFER)`: `platform_android.cpp`, `android`, `log`).
  `game_main.cpp` includes `SDL_main.h` on Android only, so `main` is the
  `SDL_main` SDLActivity calls. Gradle builds only `dw4_game`
  (`targets 'dw4_game'`), with every third-party source from the PC build's
  `_deps` (`FETCHCONTENT_SOURCE_DIR_*`).
- The root `CMakeLists.txt` changes only under `if(ANDROID)` / `NOT ANDROID`:
  SDL static on the PC only, `find_package(OpenGL)` on the PC only, the
  `DW4_PC.exe` install rule on the PC only. The Windows libraries were
  already under `if(WIN32)`. Its `add_executable(dw4_game ...)` line is the
  PC's own, unchanged (branches that add a game source change only that
  line): `cmake/android.cmake` overrides `add_executable` for the one target
  `dw4_game`, which becomes `add_library(dw4_game SHARED ...)` there; every
  other target goes to the built-in command (`_add_executable`).
- Clang flags on `dw4_core`, `dw4_engine`, `dw4_online` and `dw4_game`:
  `-ffp-contract=off -fno-fast-math -fsigned-char` (no fused multiply-adds
  as MSVC x64, `char` signed as on x86; since phase C the libraries' flags
  come from `cmake/sim_flags.cmake` for every Clang or GCC build, which
  checks them). `dw4_game` also gets
  `-Wno-error=format-security` (the NDK's default error; the F1 menu's
  wrapped text helpers pass literal formats through a variadic lambda).
- Data Overflow builds unchanged (it reaches the paths through
  `program_dir()`, which is `app_root()` now).

### Floating-point environment

`FpEnvGuard` (`src/engine/online_detail.hpp`, `online.cpp`) replaces the
x86-only MXCSR guard at every simulation entry (`MxcsrGuard` stays as its
name for the call sites): MXCSR 0x1F80 on x86 / x86-64 as before; on
AArch64 FPCR with RMode round to nearest, FZ, FIZ, DN, AH, NEP and every
trap enable off, put back on exit. `Engine::mxcsr_repairs()` counts either;
`tests/online_tests.cpp` checks FPCR on AArch64 the way it checks MXCSR on
x86. Online play stays refused on Android (`online_cpu_refusal`, since phase
C with its own text "Online play is not available on Android yet.") until
phase D; the simulation math is the MSL routines everywhere since phase C
("Determinism across platforms").

### Paths and logs

`app_paths.hpp`: `app_root()` is the PC's program folder
(`SDL_GetBasePath`) and on Android the app's external files folder
`/storage/emulated/0/Android/data/org.dw4pc.game/files` (settings.ini,
saves/, mods/, data/). There is no fallback to the internal folder (it would
be a new first start without the player's settings, saves and disc copy):
when the external storage cannot be written at start-up, the game stops with
a message (`app_root_problem()`). `private_root()` is the same on the PC and the
internal `/data/data/org.dw4pc.game/files` on Android: the remembered online
login (`saves/online`), `online.log`, `controllers.log`. Every former
`SDL_GetBasePath` caller (`game_main.cpp`, `settings.cpp`) goes through
them; the paths are decoded as UTF-8 everywhere now (before, some callers
took SDL's UTF-8 text as the ANSI code page), and the start-up line
`data: PATH` prints the path as UTF-8 (`path::string()` throws on MSVC for
characters outside the ANSI code page; the game has no UTF-8 code page
manifest). On Android stdout and stderr go
to logcat line by line (tag `DW4`, stderr as warnings), so the game's own
lines and the error texts before their message boxes are there.

### The one window

`open_game_window()` opens the game's window with its OpenGL context, ImGui
and fonts once; whoever needs it first opens it and the game keeps it (on
Android SDL has exactly one window):

- the RVZ conversion's progress (before: its own SDL window and renderer),
- the LAN lobby of `--host` / `--join` (before: its own window "Digimon World
  4 PC - Online"); a test run draws it only with `DW4_RENDER=1`, hidden,
- Android's first-start import.

`status_frame()` draws one ImGui panel (lines, a progress bar, Cancel) in
it. Checked on the PC: a hidden LAN session (`--host` and `--join` on
127.0.0.1, `DW4_RENDER=1`, 120 frames) logs "the lobby drew in the game
window" on both, starts both players and ends with the same fingerprint.

### The first start and the disc

- The PC is unchanged: a message box (disc image or extracted folder), the
  file or folder dialog, an RVZ converted once into `data/`.
- Android: the message box offers the disc image only (SDL has no folder
  picker there), then `SDL_ShowOpenFileDialog` with the filter `*` (with
  `iso;gcm;rvz` Android's picker would hide `.rvz` / `.gcm`, which have no
  MIME type). The picker returns a `content://` URI; `import_disc` reads it
  with `SDL_IOFromFile` (SDL opens content URIs through the
  `ContentResolver`). Before anything is copied it reads the first 0x80
  bytes and stops on a file that is no GameCube ISO / RVZ (the magic at
  0x1C; an RVZ's disc header at 0x58) or not GDJEB2 disc 0 revision 0, and
  when the copy (plus an RVZ's converted ISO, plus 64 MB) does not fit into
  the free space. A provider that streams through a pipe (no seek back to 0,
  no size, e.g. a cloud provider: SDL makes such a descriptor a `FILE*`) gets
  the head written first and the rest after it; the progress then uses the
  RVZ's own size or a whole GameCube disc (1,459,978,240 bytes). It copies
  it into `data/dw4.iso` of the app's folder
  (progress and Cancel in the game window; an RVZ image is copied to
  `data/dw4.rvz.part`, converted with the PC's converter, and the copy
  removed), checks it like the PC (`check_game_data`: GDJEB2 revision 0,
  `ndmw.igb`; an unusable copy is removed again) and saves the path in
  settings.ini.
- Debug builds take `--import-disc PATH` (through the `dw4args` extra) for a
  test of the same import from a plain path, without the picker.
- Every start logs the game data's identity, `data: PATH, data_hash
  0123456789abcdef` (the value LAN and online peers compare).

### Renderer on OpenGL ES 3.0

`gl_renderer.cpp` keeps one set of shader sources (written for OpenGL 3.3
core) and one code path, with these differences on a GLES context
(`gl_is_es()`, the `GL_VERSION` string):

- `compile()` swaps the `#version 330 core` line for `#version 300 es` with
  `precision highp float; precision highp int; precision highp sampler2D;`
  (the alpha test compares 8-bit values; mediump is 10 bits on the NVIDIA
  host GPU). ImGui's backend gets `#version 300 es`.
- The skinning palette (64 matrices) is a 4 x 64 `RGBA32F` texture on unit 2
  that the vertex shader reads with `texelFetch` (exact floats), on the PC
  too. Neither plain uniforms (about 295 vectors, GLES guarantees 256) nor
  a uniform block works on the emulator: SwiftShader counts a block's
  members against the 256 vertex uniform vectors ("Vertex shader active
  uniforms exceed GL_MAX_VERTEX_UNIFORM_VECTORS (256)").
- Depth clamping: `GL_DEPTH_CLAMP` where the context has it (OpenGL 3.3, or
  `GL_EXT_depth_clamp` on GLES); otherwise the vertex shader clamps
  `gl_Position.z` into `[-w, w]` (`u_depth_clamp`), which only the
  orthographic 2D layers use. The per-vertex clamp equals GL_DEPTH_CLAMP's
  per-pixel one only for triangles wholly on one side of the near and of
  the far plane (orthographic: depth is linear across the triangle); a
  triangle that crosses one gets a different depth inside. That this never
  happens is an assumption that `DW4_CHECK_DEPTH_CLAMP=1` checks on any
  platform (a CPU check, no picture change): it counts the orthographic
  triangles that cross a plane and logs `renderer: depth clamp check: N of
  M orthographic triangles cross the near or far plane` at 1, 10, 100, ...
  (silent while none does) and the total when the renderer ends. On the PC
  the route `newgame_dng101b1` (6000 frames, rendered hidden with
  `DW4_RENDER=1`: the new game's menus and talk, the HUD, the dungeon) ends
  with `0 of 3442592 orthographic triangles crossed the near or far plane`
  (13.11.2026). The renderer logs which clamp it uses.
- `keep_picture`: GLES copies no multisampled framebuffer into a texture;
  the window's picture is blitted (resolved) into the kept texture's
  framebuffer. The PC keeps `glCopyTexSubImage2D`. Android asks for an
  RGBA8 surface (the blit needs the texture's format).
- No `GL_MULTISAMPLE` switches on GLES (multisampling follows the surface).
- `read_depth` returns nothing on GLES (no depth read-back in ES 3.0): the
  overhead name tags never hide behind the scene there yet (phase C).
- `GL_SRC_ALPHA_SATURATE` is a source factor only on GLES; as a destination
  (never seen; GX has no such factor) it becomes `ONE` with one log line.
- The full-screen strips (movie, kept picture, sharpening) draw with
  attribute 0 enabled on a small buffer (the emulator's translator draws
  nothing without one).
- A failed shader link names the driver's reason.
- With main's texture streaming and Graphics options (merged 13.11.2026,
  main bb95abb5): the Sharpening option copies the window's picture; on
  GLES the multisampled window is resolved first by a blit (the same
  rectangle on both sides, as GLES wants it) into a window-sized texture
  and copied from there (`Impl::copy_window_es`), and `GL_DEPTH_CLAMP` is
  only switched where the context has it. Texture packs: BC7 needs OpenGL
  4.2 or `GL_ARB_texture_compression_bptc`, on GLES
  `GL_EXT_texture_compression_bptc`; BC1 / BC3
  `GL_EXT_texture_compression_s3tc` (`caps_`). A GPU without them (the
  emulator's) gets the pack's DDS files decoded to RGBA8 on the loading
  thread (the path `DW4_TEXTURE_CPU_DECODE=1` tests on the PC); the Thor's
  Adreno 740 has all three and takes them compressed (gles_check,
  14.11.2026; phase B's note that Adreno had neither was wrong). Pack
  textures go up into immutable storage (`glTexStorage2D`, core in GLES
  3.0) in bands of 256 KiB, as on the PC (before 14.11.2026 GLES uploaded
  each level whole). Anisotropic filtering follows
  `GL_EXT_texture_filter_anisotropic` (the menu offers only the levels the
  GPU has, none without it); sampler objects and the LOD bias in the
  shader are GLES 3.0 already.
- `DW4_GL_CHECK=1` (any platform; on Android `--env DW4_GL_CHECK=1` in
  `dw4args`): the GL errors raised in every presented frame and before
  the texture uploads (which clear the error flags to tell a refused
  upload) are logged (`renderer: GL error 0x... <where> (frame N)`, the
  first 20) and counted (`renderer: GL error check: N errors in M checks`
  when the renderer ends).
- `reset_context()` (a lost context) also forgets the samplers, the game's
  and the pack's textures, refused uploads, the upload in progress and the
  sharpening objects, and starts the loading thread again with the same
  configuration; the pack's textures come again as they are drawn
  (untested: no context loss could be provoked).

### Lifecycle and input

- An `SDL_AddEventWatch` logs `lifecycle: entering the background / in the
  background / low memory / entering the foreground / in the foreground /
  terminating` (SDL hands these only to watches). In the background the game
  loop stands in `SDL_PollEvent` (SDL's `ANDROID_BLOCK_ON_PAUSE`) and SDL
  pauses the sound output.
- `SDL_EVENT_RENDER_DEVICE_RESET` (SDL made a new EGL context after the old
  one was lost): ImGui's OpenGL backend is shut down and started again, the
  renderer forgets every object name and makes its objects again
  (`GlRenderer::reset_context`), the prompt pictures are uploaded again. An
  Android-only event watch takes SDL's new context handle into the game
  window (SDL replaces it internally; run() destroys the live one at the
  end), and `status_frame` (the first start's import, the LAN lobby; no
  renderer yet) rebuilds ImGui's GL objects itself.
- A failed GL context closes the window again (`open_game_window`), so a
  later call does not hand out a window without a context.
- Android's Back key is trapped (`SDL_HINT_ANDROID_TRAP_BACK_BUTTON`) and
  opens and closes the F1 menu (`SDLK_AC_BACK`), as the controller's View /
  Back button does (the Thor's own controller through SDL's Android gamepad
  backend). A touch in the window's top right corner (x >= 90 %, y <= 12 %)
  toggles it too, unless it lands on an open menu's window (ImGui's hit
  test, `FindHoveredWindowEx`: then the tap is ImGui's); ImGui takes touches
  as SDL's mouse events, so the menus work by touch. Both are Android-only
  (`SDL_PLATFORM_ANDROID`): on the PC a keyboard's or mouse's browser Back
  key stays a bindable key and a Windows touch screen's tap stays a click.
  Every toggle logs `menu: open|closed (input)`.

### Results on the emulator (x86_64, `-gpu swiftshader_indirect`)

- First start from a clean app (`pm clear`): the message box, "Disc
  image..." opens Android's picker (DocumentsUI, logged `first start: the
  file picker`); a copy of the disc image pushed to `/sdcard/Download`
  (never the user's folder itself) picked there arrives as
  `content://com.android.providers.downloads.documents/document/msf%3A...`,
  1459978240 bytes, copied in about 25 s with the progress in the game
  window, checked, saved.
- `data: /storage/emulated/0/Android/data/org.dw4pc.game/files/data/dw4.iso,
  data_hash 1c693d45198dd6c1`: the same value the PC logs for the same
  image and for the Dolphin extraction.
- The renderer: `OpenGL ES 3.0 (OpenGL ES 3.0 SwiftShader 4.0.0.1) on
  Android Emulator OpenGL ES Translator (Google SwiftShader), depth clamp in
  the vertex shader`. The logos, the opening movie and the title screen
  (`stagis10`) draw; about 25-40 ms per frame on SwiftShader.
- Sound: `dumpsys audio` lists the app's AAudio player (usage MEDIA) as
  `started`; `dumpsys media.audio_flinger` shows its track active on the
  speaker output (48000 Hz, stereo, 16 bit, no underruns) with the output's
  frames written growing.
- The F1 menu: by touch (the corner), by Android's Back key
  (`input keyevent KEYCODE_BACK`), and by a controller: a virtual Xbox 360
  pad made through `/dev/uinput` (root on the emulator image;
  `work/android_research/emulator/vpad.c`) appears as "Xbox 360 Controller"
  045e:028e in SDL's Android gamepad backend, and its View button opens and
  closes the menu. A touch switches the menu's tabs.
- HOME and back (`LaunchState HOT`): the lifecycle lines in order, the game
  goes on drawing (no black picture, no new context needed).
- The emulator's own keyboard ("qwerty2") counts as a controller for SDL
  but has no View / Back button in its gamepad mapping; `input gamepad
  keyevent` comes from the virtual keyboard device, not a controller.

### Results on the emulator (`-gpu host`, the Gradle APK)

The debug APK from `gradlew-dw4 --offline assembleDebug` (versionCode
460000, versionName 0.46.0, `DEBUGGABLE`, `primaryCpuAbi=x86_64`), installed
over the earlier one (the imported disc and settings.ini stayed):
`renderer: OpenGL ES 3.1 (4.5.0 NVIDIA 621.01) on Android Emulator OpenGL ES
Translator (NVIDIA GeForce RTX 5070 Ti/PCIe/SSE2), depth clamp in the vertex
shader`, the same `data_hash 1c693d45198dd6c1`, the title screen, the
AAudio player `started`, the menu by touch and by the virtual pad's View
button, HOME and back `HOT` with the lifecycle lines. While the PC built at
the same time, the emulator's own System UI showed "isn't responding"
dialogs (not the game's).

### The PC after phase B

- `build/Clean` from scratch (MSVC, Ninja, Release) and `ctest`: 66 of 66.
- `work/dref/checks/det.sh` twice: `4004f056` / `396cb219` both runs, both
  times.
- The save state suite (a private copy of `st_all.sh`): 17 of 17 identical
  after loading.
- Screenshots of `newgame_dng101b1.txt` at frames 1500, 4300 and 5000
  (the title, the dungeon with the skinned partner and the HUD) are
  pixel-identical to main `463c7a5b`'s.
- The same disc logs the same `data_hash` as on Android, as an image and
  as the Dolphin extraction.

### The phase B review fixes (13.11.2026)

The review's findings are fixed on feat-android, with main bb95abb5
merged in (the texture streaming and the Graphics options; see the
renderer section). Checked:

- The PC: `build/Clean` from scratch and `ctest` 76 of 76 (main brought
  the texture and graphics tests); `det.sh` twice on an exe copy,
  `4004f056` / `396cb219` in both runs both times; the depth clamp check
  on `newgame_dng101b1` (renderer section): 0 crossing triangles.
- `git merge-tree` of feat-android with main, int-i1b and feat-remaster:
  no conflict (CMake keeps main's `add_executable(dw4_game ...)` line).
  With feat-l10n: exactly the five conflicts main itself has with it
  (CMakeLists.txt, gl_renderer.cpp/.hpp, texture_pack.cpp/.hpp: main's
  texture streaming against l10n's texture swaps); feat-android before
  the main merge (e934cd39) had none with it.
- The emulator (SwiftShader, the Gradle APK built offline, both ABIs with
  the new code): the title with the same `data_hash 1c693d45198dd6c1`;
  a tap in the top right corner opens and a second one closes the menu;
  with the menu's window dragged into the corner a tap there goes to
  ImGui (no toggle); the Back key opens and closes it.
- The import: `--import-disc` of a 1 MB file of zeros stops at once with
  "The chosen file is not a GameCube disc image (ISO) or RVZ image." (no
  copy). The import through a FIFO (a writer `cat`s the ISO into it: no
  seek, no size, as a streaming provider) copies 1,459,978,240 bytes in
  about 16 s, passes `check_game_data` and starts with the same
  `data_hash`; the title follows.
- The Sharpening option on GLES (`sharpening=high` in settings.ini): the
  title draws with it on SwiftShader and on `-gpu host` (NVIDIA through
  the translator), no GL error or crash in logcat; the logo's edge
  strength rises by a third against the unsharpened title. Neither
  emulator surface is multisampled (the menu says "now 0x" for msaa=4),
  so the multisampled resolve of `copy_window_es` and of `keep_picture`
  waits for the Thor.
- Home and back to the app: the lifecycle lines in order, the game draws
  on.

### Open for phase C (and later)

- Depth read-back for the name tags on GLES; a debug walk through every
  menu with `DW4_GL_CHECK=1` (the title, the new game, the dungeon, the F1
  menu and the Graphics options are checked, 14.11.2026).
- ImGui's size on the Thor's 400 dpi screen (the menus are drawn at 1x),
  fullscreen without the status bar (immersive mode), a visible menu button
  for touch.
- Pausing the sound and saving settings when going to the background;
  `LOW_MEMORY` (the texture cache).
- A context loss is handled but was not provoked on the emulator (nor the
  texture pack streaming after one).
- On the Thor, in the game itself: a multisampled surface (msaa=4) with
  the kept picture and the Sharpening option, a texture pack (BC7 / BC1 /
  BC3 compressed on Adreno), the language switch (gles_check ran the same
  GL calls without the app, 14.11.2026); a full external storage (the
  import's space check) and an unmounted one (`app_root_problem`), neither
  provoked on the emulator.
- Measure on the Thor (correct, possibly expensive on a tiler):
  `keep_picture` blits the whole (with msaa=4 multisampled) window every
  frame, an extra resolve in the middle of the frame after which ImGui
  loads the tiles again (alternatives: keep only when a stall is likely,
  or every few frames); the skinning palette goes up with
  `glTexSubImage2D` per skinned item into the one texture earlier draws of
  the frame still read, which drivers answer by copying the texture
  (alternative: all of the frame's palettes in one larger texture, one
  upload, a row offset per draw). The Sharpening option adds a second
  resolve and copy on GLES. gles_check's figures on the Thor (1920 x 1080,
  4x multisampled, 60 rounds, each with `glFinish`): the kept picture's
  blit 0.53 ms, the sharpening's resolve, copy and pass 2.42 ms (without
  multisampling 0.49 / 1.10 ms); measured with the screen locked, so the
  GPU's clock may have been low.
- Texture packs on a GPU without BC formats: CPU-decoded RGBA8 needs 4x
  (BC7) to 8x (BC1) the memory of the compressed files (not the Thor's
  case: Adreno 740 takes BC7, BC1 and BC3, and ASTC LDR / HDR).
- The debug APK's native code is built without optimization (Gradle's
  Debug build type: `CMAKE_BUILD_TYPE=Debug`, no `-O`); performance on the
  Thor is measured with an optimized build (a release build type or
  `RelWithDebInfo` for the native part).
- The F1 menu shows PC-only entries on Android too (Fullscreen (F11), the
  window size buttons, "Dump textures"); they go or change with phase C's
  menu work.
- The RVZ import was not run on the emulator (no RVZ of the game); it uses
  the PC's converter on the copied file.

## The main merge of 14.11.2026 (main 12f6a1a8)

main 12f6a1a8 brought feat-l10n (game text catalogs laid out at display
time, the live language switch in F1 > Settings > Language, the German
pictures, the composed glyph cells of the font atlas, the l10n tools and
lint; docs/L10N.md) and the remaster tools' review rounds; the texture
streaming and the Graphics options were merged before (main bb95abb5).
The merge commit had no conflict: l10n's renderer changes are CPU side
(texture records keyed by the USA texture's hash and the language
picture's, the composed glyph cells painted into the font atlas's pixels
before an upload, a pack's font00 decoded to RGBA8 for it) and sit next to
phase B's GLES paths. The changes after it, for Android:

- **Language packs in the APK.** The PC build copies `data/lang/<code>/`
  next to the program (`cmake/copy_lang.cmake`, now PC only); Android has
  no program folder, so Gradle (`copyLangAssets`) puts the committed pack
  files (`language.ini`, `textures.tsv`; never a file named `game.*`) into
  the APK's assets `lang/<code>/`, and the game copies them into `lang/` of
  its folder (`Android/data/org.dw4pc.game/files/lang`) at every start
  where they differ (`install_bundled_language_packs`,
  `platform_android.cpp`; logged as `language: N language pack files from
  the APK into ...`). Without a `game.tsv` the German pack is "pictures
  only" (two of its three pictures come from the player's own disc; the
  travel dialog's is drawn from game.tsv's text). The game text catalog
  (`game.tsv`) is derived from the game's script: it is never committed and
  never in an APK; a player puts their own into `files/lang/de/`.
- **Putting a game.tsv on the owner's Thor (a local step).** `adb push`
  into `Android/data/org.dw4pc.game/files` creates folders owned by the
  shell (`drwxrws--- shell ext_data_rw`), which the app (no member of
  `ext_data_rw`) cannot enter: the folder must be the app's own. So:

      adb push local\lang\de\game.tsv /data/local/tmp/dw4c/game.tsv
      adb shell "run-as org.dw4pc.game mkdir -p /storage/emulated/0/Android/data/org.dw4pc.game/files/lang/de"
      adb shell "cat /data/local/tmp/dw4c/game.tsv | run-as org.dw4pc.game sh -c 'cat > /storage/emulated/0/Android/data/org.dw4pc.game/files/lang/de/game.tsv'"
      adb shell rm -rf /data/local/tmp/dw4c

  (a debug build only: `run-as` needs `debuggable`). A file pushed into a
  folder the app made is readable (`-rw-r--r-- shell`), as on the
  emulator. A game.tsv copied in while the game runs is read when the
  language is chosen again; the menu's entry follows it (before, it kept
  saying "pictures only" until the next start; checked on the PC the other
  way round: a game.tsv removed after the start, the switch at frame 3000,
  the entry then says "(pictures only, no game.tsv)").
- **The renderer on GLES**: immutable storage for pack textures and BC7
  through `GL_EXT_texture_compression_bptc` (renderer section above),
  `DW4_GL_CHECK=1`.
- **Test aids**: `--mute`, `--env NAME=VALUE` (the emulator section),
  `DW4_MENU_SECTION=Graphics` (the F1 Settings tab scrolled to its Graphics
  section, for menu screenshots); a test run's F1 menu now shows the
  Graphics options the renderer uses (the environment's), not settings.ini's
  (test runs never save settings.ini).
- `-Pdw4.nativeJobs=N` for Gradle (Building).

What the Graphics options and the languages do on GLES:

| Feature | OpenGL ES 3.0 (emulator, SwiftShader) | OpenGL ES 3.2 (Thor, Adreno 740) |
| --- | --- | --- |
| Texture quality, streaming | BC7 / BC1 decoded to RGBA8 on the loading thread, uploaded in bands | BC7 / BC1 / BC3 uploaded compressed in bands |
| Texture filtering | Bilinear and Trilinear only (no `GL_EXT_texture_filter_anisotropic`): the menu offers no anisotropic level and says "This GPU offers no anisotropic filtering"; a settings.ini value of `anisotropic16` shows and samples as Trilinear | up to Anisotropic 16x (maximum 16) |
| Mip LOD bias | the shader's bias, as on the PC | the same |
| Sharpening | the window resolved by a blit, copied, the pass drawn (`copy_window_es`) | the same, with a 4x multisampled window |
| Shadow quality | RGBA8 colour attachment up to 1024 x 1024 | the same (max texture size 16384) |
| Texture memory | the same budget | the same |
| Language | packs from the APK; German text and the composed glyph cells (ä ö ü ß „ “) | the same GL calls (gles_check); the game run is still open (below) |

Checked on 14.11.2026:

- `git merge-tree` of feat-android's head with int-i1b 446595aa,
  feat-remaster 150f42a2 and main / feat-l10n 12f6a1a8: no conflict.
- **The PC** (`build/Clean`, MSVC, after the merge and every change):
  `ctest` 78 of 78 (main brought the i18n and l10n lint tests);
  `det.sh` twice on an exe copy, `4004f056` / `396cb219` in both runs both
  times; the save state suite 17 of 17. Hidden UI runs (test runs, no
  window shown, no sound, `DW4_GL_CHECK=1`, the new game route
  `newgame_dng101b1`): the F1 Settings tab open while `DW4_L10N_SWITCH=
  2400:de,3900:en` switches the language (the Language entry shows
  "Deutsch (Fan-Übersetzung)" and the game text behind it is German, then
  English again); German from the start (the name entry's "Gib den Namen
  deines Digimon ein. Drücke zum Abschluss START." with ü); the Graphics
  section (`DW4_MENU_SECTION=Graphics`) with Anisotropic 16x, Sharpening
  High, Shadow quality Ultra and a synthetic texture pack (below) in the
  dungeon; 0 GL errors in every run.
- **The emulator** (`dw4thor33`, SwiftShader, OpenGL ES 3.0, the debug APK
  built offline at idle priority with `-Pdw4.nativeJobs=6`): installed over
  the earlier APK (the disc copy stayed), started with `dw4args '--mute
  --env DW4_GL_CHECK=1'`: `language: 2 language pack files from the APK
  into .../files/lang`, the title; the Back key opens F1, the Language
  entry offers "Deutsch (Fan-Übersetzung) (pictures only, no game.tsv)";
  chosen by touch: `language: de: no game.tsv ... 2 of 3 pictures ready`;
  with a game.tsv pushed into the app's folder and German chosen again:
  `game.tsv 4515 texts, 0 rejected ..., 3 of 3 pictures ready`; back to
  English, settings.ini `language=en`; logcat without errors. Two test
  runs through `dw4args` (`--smoke-test`, the route's input script and a
  card folder in the app's folder, `--screenshot` BMPs pulled with adb):
  German from the start shows the same German name entry as the PC; the
  Graphics run (`DW4_TEXTURE_PACK` = the synthetic pack, anisotropic16,
  sharpening high, shadow quality ultra, `DW4_MSAA=4`) draws the pack's
  checkerboards in the dungeon, the menu shows Trilinear and the note that
  the GPU has no anisotropic filtering; `renderer: GL error check: 0
  errors` in 4300 and 5023 checks.
- **The synthetic texture pack** (`work/android_research/synth_pack.py`,
  local): format 2, eight textures of the title and the dungeon by their
  hashes and sizes only (from a dump run's file names; the dumped pictures
  were deleted), each a checkerboard of 4 x 4 texel blocks in two colours
  per mip level (BC7 mode 6, BC1 and RGBA8 DDS files, scale 4 down to 1):
  no game pixels, so it may go onto a device.
- **The Thor**: `adb install -r` of the new debug APK (the imported
  `files/data/dw4.iso` and settings.ini stayed, settings.ini byte for byte).
  Its lock screen is secure (a PIN or pattern; `KeyguardServiceDelegate
  secure=true`), so the game was not started there (no UI check while the
  owner is away): the title, F1 by the Back key and the language switch in
  the game on the Thor are still open. Instead gles_check ran by `adb
  shell` (below), and the owner's game.tsv was put into the app's folder
  as the local step above (`files/lang/de/game.tsv`, the app's own; the
  game adds `language.ini` and `textures.tsv` at its next start), so F1 >
  Settings > Language offers German with its text.

### GLES checks without the app (gles_check)

`tools/android/gles_check.cpp` is a plain executable for `adb shell`: an
EGL pbuffer of 1920 x 1080 (4x multisampled by default) with an OpenGL ES 3
context, no Activity and no SDL, so it runs while the device is locked. It
reads the renderer's shader sources from a copy of `src/game/
gl_renderer.cpp`, compiles them with the renderer's GLES header and runs the
GL calls of the Graphics options and the texture streaming as the renderer
makes them, `glGetError` after every step (the file's header lists them).
Build and run (the folder `/data/local/tmp/dw4c` is removed afterwards):

    %NDK%\toolchains\llvm\prebuilt\windows-x86_64\bin\clang++ --target=aarch64-linux-android33 -std=c++20 -O1 -s ^
        -static-libstdc++ tools\android\gles_check.cpp -lEGL -lGLESv3 -o gles_check
    adb push gles_check src\game\gl_renderer.cpp /data/local/tmp/dw4c/
    adb shell "chmod 755 /data/local/tmp/dw4c/gles_check && /data/local/tmp/dw4c/gles_check /data/local/tmp/dw4c/gl_renderer.cpp 4"

On the owner's Thor (14.11.2026): `OpenGL ES 3.2 V@0676.53 ... Adreno (TM)
740`, GLSL ES 3.20, max texture size 16384, max samples 4, 256 vertex
uniform vectors (the GLES minimum: the palette texture was the right
choice), 118 extensions, 78 compressed formats; anisotropic filtering (max
16), BPTC, S3TC, ASTC LDR and HDR, `GL_EXT_depth_clamp`, `KHR_debug`. Every
program links (the scene 32 active uniforms, the movie, the kept picture,
the sharpening); immutable RGBA8 storage 2048 x 2048 with 12 levels filled
in 93 bands (21.3 MiB in 22 ms) and BC7 / BC1 / BC3 in 30 / 20 / 30 bands;
a draw through a trilinear sampler with 16x anisotropy; the RGBA32F
palette; the shadow map at 128, 512 and 1024 texels complete, drawn and
read back; the multisampled window resolved by a blit, copied, sharpened,
and blitted into the kept picture; `GL_DEPTH_CLAMP_EXT` on and off:
**PASSED, 0 failures** (with and without multisampling).

## Determinism across platforms (phase C: C1 and C2, 14.11.2026)

Branch `feat-android-cdet` (from feat-android 0dc24e67). The decision of
question 6 (a): the simulation's math is the original's bit-exact MSL routines
on every platform, without a switch; the det reference is re-based once and
must then match on the PC (MSVC), the x86_64 emulator (Clang, libc++, Bionic)
and the Thor (arm64). **Merging this into main or int-i1b needs its own online
protocol bump after the I1b release**: a client whose simulation calls the
host libm must never meet one that calls MSL (the protocol number is not
changed on this branch).

### What makes the simulation compute the same bits everywhere

- **`dw4::sim`** (`include/dw4/sim_math.hpp`): every transcendental function
  that feeds the simulation state, a fingerprint, a save state or the audio
  is the original's MSL routine, for doubles and floats (a float goes through
  double and is rounded once, as MSL's `sinf` is `(float)sin((double)x)`).
  The call sites (43 calls in 13 files): the projection's `tan` / `atan`
  (`engine/math.cpp`, and through it the frustum cull), Enbaya's slerp
  (`acos`, `sin`), skinning's manual rotations, the pad's stick angle
  (`atan2`, as the guest's 80311AA4), the Lua 4 VM's `pow` (800A2D14),
  lua_host's yaw reads (`atan2`), model_ctrl's twelve sites (turns, homing,
  follow, CHKBULLET), managers_core's volume curve (`pow`) and particle turn,
  particles.cpp, and the audio: ADX's filter (`cos`), AXFX's comb
  coefficients (`pow`), the AX mix's dB table (`pow`) and resampler (`sin`),
  SNDF's mix levels (`pow`) and aux send (`log10`). The Gekko arithmetic
  (`dw4::engine::gekko`) already used the MSL trigonometry. Square roots,
  `fabs`, `floor`, `fmod` and the four operations are correctly rounded or
  exact in IEEE 754 and need no wrapper.
- **The fused multiply-add** is `dw4::sim::fma` (the Gekko's `fmadds`
  through `gekko::madds` and its kin, and every direct float fma of the
  simulation: collision, the frustum cull, animation_math, motion,
  managers_core, model_ctrl, scene_graph, actor, lua_host, the GX colour),
  never the host's `fmaf`: Bionic's x86_64 `fmaf` (the emulator's) rounds
  twice when the double sum of `a * b` and a much larger `c` lands exactly
  on a float tie (constructed ties: 19,864 of 19,864 wrong; random movement
  operands 2 in 3 * 10^9; in the game's own 1.65 * 10^10 calls of r25c's p5
  and k7 none, so the gap was latent). The float case computes `a * b`
  exactly in double, the sum rounded once and its rounding error exactly
  (TwoSum); a sum exactly on a float tie with an error moves one double ulp
  toward the error before the rounding to float (ties at bit 29 of the
  double's fraction, in the float's subnormal range at the odd multiples of
  2^-150). AArch64 uses its `fmadd` instruction (correctly rounded itself),
  an MSVC build FMA3's `vfmadd` where the CPU has it (since lane C2).
  Mixed argument types do not compile (a deleted overload: they would
  quietly take the double operation and round twice). The double `std::fma`
  is correctly rounded everywhere except the sign of a zero when `a * b`
  underflows completely (UCRT without FMA3, Bionic x86_64: +0 instead of -0;
  never in the game's range). Checked: `tests/fmaf_vectors.txt` (353 ties
  and cases from exact rational arithmetic, 220 of them ties a double
  rounding gets wrong) and 2,000,000 tie-making and game-like operands
  against UCRT's correctly rounded `fmaf` on the PC.
- **The MSL routines** (`src/msl_math.cpp`): sin, cos, asin, acos, atan and
  atan2 were transcribed before; tan (800A2BBC with `__kernel_tan`
  800A1FE4), exp (`__ieee754_exp` 8009FB40), log (800A00A0), log10
  (800A031C) and pow (800A042C) are new, with the fused multiply-adds where
  CodeWarrior made them (MSL's pow takes `x - 1` in its `|y| > 2^31` branch
  where fdlibm 5.3 has `|x| - 1`; over- and underflow in that branch are
  unsigned as in fdlibm 5.3, also for a negative `x` and an odd integer `y`:
  `pow(-2, 2^33 + 1)` is +inf, `pow(-0.5, 2^33 + 1)` +0). The table
  reduction beyond `2^20 pi / 2` (`ix > 0x413921fb`: `__kernel_rem_pio2`
  800A10F0) is transcribed too since lane C2 (until then an exact IEEE
  remainder stood in for it; the game's angles never get there; "Phase C
  leftovers of the determinism").
- **Golden vectors from the DOL itself**: `tools/msl_golden.py` is a small
  PowerPC interpreter that runs the DOL's own instructions of these routines
  (the player's `main.dol`; every floating point instruction rounded once,
  `fmadd` through Python 3.13's `math.fma`; needs `capstone`). It reproduces
  the Dolphin-logged vectors of `tests/gekko_math_tests.cpp`, and 66,000 of
  its vectors (6,000 per routine over the ranges the routines' branches
  split, the game's dB levels for pow) match the C++ transcription bit for
  bit (`dw4_msl_math_tests --vectors FILE...`). Their edges are a test of
  their own (ctest `msl_math_vectors`: `tests/msl_edge_vectors.txt`, 1,151
  results of the DOL's instructions for +-0, subnormals, inf, NaN, the
  branch thresholds 0x3FE59428 / 0x3FEF3333 / 7/16 ... 39/16, multiples of
  pi/2 up to 524,287 pi/2, the medium reduction's limit, exp's subnormal
  results and pow's scalbn and `|y| > 2^31` paths). No disassembly is kept
  in the repository; the tests keep result bit patterns only.
- **NaN**: x86 makes the default NaN 0xFFF8... (0xFFC00000 as a float),
  AArch64 0x7FF8.... dw4::sim's results are canonical (the Gekko's default
  NaN, `std::numeric_limits<double>::quiet_NaN()`), and every hash writes a
  NaN canonically: `Engine::fingerprint`, online.cpp's `Fnv` (the net
  fingerprint, the session context hash), the PlayerBox cameras' hash
  (`CameraManager::player_box_hash`, part of the net fingerprint: every
  float and matrix element through `sim::canonical`) and the canonical
  forms of the StateArchive (`encode_snapshot(canonical)`, the canonical
  TickArchive).
- **Text from numbers**: Lua 4's `string.format` makes `%e %E %f %g %G`
  with `dw4::sim::format_number` (`include/dw4/sim_format.hpp`): the digits
  from `std::to_chars` with a precision (printf's conversion by the C++
  standard, the same exact algorithm in MSVC's STL and libc++), never the
  host's printf. Bionic's `%g` keeps a trailing zero after an exact tie
  (923259740348605 as `%.14g`: "9.2325974034860e+14" against UCRT's and the
  C standard's "9.232597403486e+14"; 8 of 200,000 random values); a NaN
  prints as the canonical "nan". The flags, width and precision behave as
  printf's (the `#` flag goes to snprintf: it keeps the zeros, so the
  libraries agree). The same text as UCRT's printf for 2.8 million finite
  conversions (ctest msl_math). `%d %x` and `%s` of a number
  (`Lua4Value::describe`, `to_chars`) were the same everywhere already.
- **Float to integer out of range**: x86 gives INT_MIN, AArch64 saturates
  (and makes 0 of a NaN), C++ calls it undefined. `dw4::sim::to_i32` /
  `to_i64` follow the Gekko's `fctiwz` (truncation, saturation, NaN gives
  INT_MIN); the Lua number conversions use them (`to_int`, the status mask
  and kind, `string.format`'s `%d` and `%x`). Since lane C2 every other
  conversion of the simulation targets is audited ("Phase C leftovers of
  the determinism"); the UBSan run below looks for out-of-range ones at run
  time.
- **Compiler flags** (`cmake/sim_flags.cmake`): Clang and GCC build
  `dw4_core`, `dw4_engine` and `dw4_online` with `-ffp-contract=off
  -fno-fast-math -fsigned-char` (Clang contracts `a * b + c` into fused
  multiply-adds by default wherever the target has FMA, every AArch64 CPU;
  AArch64 makes plain `char` unsigned), Android's `dw4_game` too; MSVC keeps
  `/fp:precise` (no contraction on x64) and the hand-made Gekko and MSL files
  `/fp:strict`. A configure check stops the configure when a simulation
  target (or `dw4_game`) misses a flag, or gets fast math, contraction or
  unsigned `char` anywhere a compile line takes it from: `CMAKE_CXX_FLAGS`
  of any configuration, the target's `COMPILE_OPTIONS` (a later
  `target_compile_options` wins on the command line) or a source's
  `COMPILE_OPTIONS` / `COMPILE_FLAGS`, also inside a generator expression;
  MSVC: `/fp:fast` or `/fp:contract` there. A grep of the simulation's plain
  `char` arithmetic found only ASCII comparisons; `-fsigned-char` covers the
  rest.
- **The start-up self-test** (`src/engine/sim_selftest.cpp`,
  `dw4::engine::sim_self_test_failure`): golden vectors of every MSL routine
  (results of the DOL's instructions), the float path, the NaN and
  conversion rules, the Gekko arithmetic (`fmadds` rounded once, `fmuls`,
  `frsqrte`, the Newton square root) and a contraction-sensitive `a * b + c`
  (`a = 1 + 2^-27`, `b = 1 - 2^-27`, `c = -1` through volatile objects: 0
  rounded, -2^-54 fused), and `sim::fma` on a double tie: `(256 + 2^-15)(256
  - 2^-15) + (2^40 + 2^17)` must stay 2^40 + 2^17 (a second rounding makes
  2^40 + 2^18; the madds vector `(1 + 2^-13)(1 - 2^-13) - 1` before it is
  exact in double and could not see that). Every start logs `math self-test:
  passed` (or FAILED and the check's name).
- **The online gate**: `online_cpu_refusal()` asks the self-test instead of
  the static CRT's FMA3 choice (the simulation no longer calls the CRT's
  math; `crt_math_path()` stays for diagnostics). Android is refused with
  its own text ("Online play is not available on Android yet.") until phase
  D. With the protocol bump this opens online play to CPUs without FMA3 or
  AVX2 (Piledriver, older Intel).
- **Until the protocol bump** (`kSimMathAwaitsProtocolBump` in
  `src/game/online/cpu_gate.hpp`): this branch keeps main's protocol
  numbers (online 49, LAN 43), so its PC build could meet main's builds and
  the live server, and a longer mixed session would part (r25c's p5 leaves
  main's course at frame 38,540). Online play is refused ("Online and LAN
  play are off in this build: its simulation math waits for its protocol
  bump.") except against a `DW4_ONLINE_DEV` build's loopback test server;
  a LAN session only between programs on this machine (`--host` binds
  127.0.0.1, `--join` only a loopback address) or in a `DW4_ONLINE_DEV`
  build (the two-machine test kit). The bump sets the constant false.
  ctest `online_cpu_gate` checks the refusals.
- **The test bots** decide the pads a test run feeds the simulation, so
  their math is `dw4::sim` too: the stick of the GOTO / SEEK steering, the
  campaign driver and the online scenario bots (`game_main.cpp`), and every
  call of `test_path.cpp`, `campaign.cpp` and `online_script.cpp` (122),
  with `dw4::sim::hypot` (float: the exact squares summed in double, the
  correctly rounded square root; the host's `hypot` differs between
  libraries). Without that, r25c's segment p5 on the emulator left the PC's
  course at frame 3,796 (the player's yaw one float ulp apart after a stick
  from Bionic's `sin` / `cos`), with the steering fixed at frame 138,300.
- **Not on the MSL path**: Data Overflow (`src/engine/overflow`, paused: 30
  host libm calls; its runs are not cross-platform equal until they are
  routed), the renderer and other presentation (the free camera, ghost
  figures and their probes, the presence yaw, engine_adapter's replay
  benchmark pads).
- **`std::hash`** differs between MSVC's STL (FNV-1a) and libc++: the det
  line's `random` column hashes the generator's text with FNV-1a 64 now (the
  value MSVC's `std::hash` gave, so the PC's lines are unchanged). The
  engine's unordered containers serve lookups only (the S1 audit); the equal
  fingerprints below are the measurement.

### The det runs on Android (C2)

`dw4_det` is the game target built as a plain executable for `adb shell`
(`-DDW4_ANDROID_DET=ON` in a direct NDK CMake build, never Gradle's): no
SDLActivity, no window, no Java side, so it runs while the device is locked
(the Thor's lock screen is secure). Under `DW4_ANDROID_DET`: `app_root()` is
`DW4_APP_ROOT` or the current folder, no logcat routing (stdout and stderr
stay the shell's), no APK language packs, SDL's app name is set before
`SDL_Init` (its start-up log would ask Java for the package name and crash
on a null JNIEnv) and `SDL_PollEvent` reads nothing (SDL's Android event
pump waits for lifecycle events on a semaphore only SDLActivity creates: an
endless loop otherwise). `libSDL3.so` of the same build goes next to it
(`LD_LIBRARY_PATH`). Build (idle priority, 6 jobs; the third-party sources
from the PC build's `_deps`):

    cmake -S . -B build/det-arm64-v8a -G Ninja -DCMAKE_TOOLCHAIN_FILE=%NDK%/build/cmake/android.toolchain.cmake ^
          -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-33 -DANDROID_STL=c++_static ^
          -DCMAKE_BUILD_TYPE=RelWithDebInfo -DDW4_ANDROID_DET=ON -DFETCHCONTENT_FULLY_DISCONNECTED=ON ^
          -DFETCHCONTENT_SOURCE_DIR_SDL3=<deps>/sdl3-src ... (as the NDK compile check)
    ninja -C build/det-arm64-v8a -j6 dw4_game        (makes build/det-arm64-v8a/dw4_det)
    llvm-strip -o build/det-arm64-v8a/dw4_det_s build/det-arm64-v8a/dw4_det

`tools/android/det_android.sh EXE NAME` (a copy in `work/dref/checks/`) is
det.sh on a device: it pushes the executable and `libSDL3.so` (only when
changed) and the input script into `/data/local/tmp/dw4c`, runs the two runs
side by side with `DW4_TRACE_FINGERPRINT=300`, `DW4_AUDIO_DUMP`,
`--smoke-test 6000` and `--input newgame_dng101b1.txt` on the app's own disc
copy (`files/data/dw4.iso`, read only: the shell user is in the app folder's
group `ext_data_rw`), pulls the logs and WAVs and reduces them with det.sh's
pipeline (`grep fingerprint | md5sum | cut -c1-8`). `SERIAL`, `DATA`,
`SCRIPT`, `FRAMES` and `OUT` choose the device, disc, script and length;
`ADB` names adb (default: `adb` on the PATH, else `platform-tools` of
`ANDROID_SDK_ROOT`, `ANDROID_HOME` or the SDK's default folder
`%LOCALAPPDATA%\Android\Sdk`), and the script defaults to
`work/dref/scripts/newgame_dng101b1.txt` next to the copy in
`work/dref/checks`, else of the checkout, else of the repository's main
worktree (`git worktree list`): no path of one machine in the script.
The det input on the PC reads the Dolphin extraction; the ISO gives the same
pair (checked: 4004f056 / 396cb219 with either).

The debug APK's `dw4args` path (`--mute --smoke-test 6000 ... --env
DW4_TRACE_FINGERPRINT=300 --env DW4_AUDIO_DUMP=...`, the lines from logcat
with `logcat -v raw -s DW4`) gives the same: the APK of this branch's head
(unoptimized Debug native code) on the emulator logs `math self-test:
passed` and 4004f056 / 396cb219. It needs an unlocked screen (SDLActivity
starts the game only in front), so the Thor's runs use dw4_det.

### Results (14.11.2026)

The det pair before and after the re-base, per platform (two runs each, both
runs equal; logs in `build/phc/det/` of the worktree). det_walk3 is a stage 3
script of this branch (`work/dref/scripts/det_walk3.txt`, made by
`make_walk3.py` there): newgame_dng101b1's new game, then 18,000 frames of
walking with the analog stick (`STICK:x,y`) in turning directions with
attacks, NEXTSTAGE to stag0102 (the player walks on into stag0101) and to
dng102b1; newgame_lobby is work/dref's new game into the lobby.

| Route | PC (MSVC, UCRT) | x86_64 emulator (Clang 21, libc++, Bionic) | Thor (arm64, Bionic) |
| --- | --- | --- | --- |
| det, host libm (stage 0) | 4004f056 / 396cb219 | 4004f056 / 396cb219 | 4004f056 / 396cb219 |
| det, dw4::sim (stages 1, 2) | 4004f056 / 396cb219 (twice) | 4004f056 / 396cb219 (twice) | 4004f056 / 396cb219 (twice) |
| det_walk3 (22,000 frames, 3 stages), host libm | 5cf877ab / 2d1834b4 | 5cf877ab / 2d1834b4 | 5cf877ab / 2d1834b4 |
| det_walk3, dw4::sim | 5cf877ab / 2d1834b4 | 5cf877ab / 2d1834b4 | 5cf877ab / 2d1834b4 |
| newgame_lobby (8,000 frames, 4 stages), dw4::sim | 627a893c / b2a93735 | 627a893c / b2a93735 | 627a893c / b2a93735 |

- **The re-base changed nothing on these routes**: the new det pair is the
  old one, 4004f056 / 396cb219, and it applies to all three platforms. The
  libm results differ from MSL in the last bit only, and almost every
  simulation call site rounds the double to a float, which takes such a
  difference only when the double lies within 2^-29 of a float's rounding
  boundary. Stage 0 found no gap on these routes either: with the host libm
  the three platforms already printed the same fingerprints (on the emulator
  the det line's `random` column differed until it stopped using
  `std::hash`; the APK's `dw4args` run of the unchanged code gave the same
  fingerprints and audio and that column `ee784931a18dcc2a` instead of
  `20ae925e7128374f`).
- **The gap is real below the fingerprints** (`dw4_msl_math_tests --sweep`,
  100,000 arguments per routine over the routines' ranges): MSL's results,
  hashed, are the same on all three platforms for all eleven routines,
  while the host libm differs from them in this many cases:

  | | sin | cos | tan | asin | acos | atan | atan2 | exp | log | log10 | pow |
  | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
  | PC (UCRT, FMA3 path) | 2387 | 2520 | 3900 | 9117 | 268 | 1035 | 17541 | 9382 | 3646 | 13093 | 9563 |
  | emulator (Bionic x86_64) | 3021 | 3488 | 3506 | 6067 | 4613 | 3237 | 17578 | 9542 | 3651 | 13104 | 9494 |
  | Thor (Bionic arm64) | 1562 | 1507 | 1024 | 612 | 199 | 372 | 165 | 9613 | 3651 | 13086 | 9570 |

  The three host libraries differ from each other as well (acos: 268,
  4613 and 199 differences from the same MSL results), so before this
  change any double that reached the state through one of these calls could
  split the platforms.
- **Contraction**: the msl_math test built for arm64 with
  `-ffp-contract=on` (Clang's default) fails its probe on the Thor
  (`a * b + c` fused), and its MSL pow hash changes (db9d792d1fb8edfc
  instead of 85e32fdb5c21a9dc): the flags matter, and the self-test and the
  configure check catch them.
- **Save states across platforms**: a state saved by the PC's build of the
  unchanged code (det_walk3 at frame 4500, `DW4_STATE_FILE`) loads with
  `--load-state` in the new PC build, in the emulator's and in the Thor's
  dw4_det (892 steps replayed) and all four continue with the same
  fingerprints to frame 9000 (f4d32710): old states still load, and a state
  moves between x86-64 and arm64.
- **The PC's other references**: ctest 79 of 79 (the new msl_math suite);
  the save state suite 17 of 17 identical after loading; r25c 10 of 10
  segments reach their checkpoints, but **1,748,011 -> 1,725,856 frames**:
  nine segments run exactly as before, segment p5 (from checkpoint p5 to k7)
  takes 156,739 frames instead of 178,894 (twice the same; the unchanged
  build gives 178,894) and its save holds level 10 instead of 9, the same
  story state. With `DW4_TRACE_FINGERPRINT=1` the two builds part at frame
  38,540 of the segment in stag0301 while the player walks (the printed
  positions still agree to 0.01: a model's position differs in its last
  bits), meet again for three frames and part for good at 38,548; from
  there the campaign bot meets another situation, takes another course and
  reaches k7 sooner. r25c's reference for this branch is 1,725,856 frames
  (p5 156,739; the same with and without the bots' math on dw4::sim, and in
  a third run with `DW4_TRACE_FINGERPRINT=300`); checkpoint set r25c itself
  is unchanged.
- **r25c on the Thor** (stage 3: every segment by `adb shell` with the arm64
  dw4_det, `work/dref/checks/seg_android.sh EXE NAME SEGMENT SERIAL`: the
  segment's checkpoint card, segments.sh's environment and
  `DW4_TRACE_FINGERPRINT=300`; one segment after the other): all ten
  segments reach their checkpoints at the PC's frames and print the PC's
  fingerprint lines, 5,748 lines in all, bit for bit (per segment, e.g. p5
  c1e86c27, k9 b6167c06, k10 28baf9fa); the story ends in k10 as on the PC.
  The 1,725,856 frames took 638 s on the Thor (one segment at a time,
  headless, RelWithDebInfo: about 2,700 frames per second; the PC ran four
  at a time at idle priority in 370 s). Segment p5 gives the same lines on
  the x86_64 emulator too.
- **Old save states**: a state file of the unchanged build loads in the new
  one with the same continuation (above); the state format and
  `kSnapshotVersion` are unchanged.
- **UBSan** (`-fsanitize=float-cast-overflow,shift`, a dw4_det for x86_64
  built with `-DCMAKE_CXX_FLAGS=-fsanitize=float-cast-overflow,shift
  -DCMAKE_EXE_LINKER_FLAGS=-static-libsan`; `libSDL3.so` of that build needs
  `libclang_rt.ubsan_standalone-x86_64-android.so` next to it): det,
  det_walk3 and newgame_lobby on the emulator report nothing and print the
  same pairs as above. A three-line probe built the same way reports its
  out-of-range conversion and its 41-bit shift, so the checks are active.
- No ctest golden value moved (the suites pass unchanged); the APK builds
  offline with Gradle as before (`assembleDebug`, both ABIs). `git
  merge-tree` of the head with int-i1b 446595aa, feat-remaster 150f42a2 and
  main 12f6a1a8: no conflict (`sim_selftest.cpp` joins `dw4_engine` on a
  line of its own, next to int-i1b's new engine source).
- A harness trap found on the way: a card folder with `Card B` makes the
  title's slot select show a second slot mark (a generated model, so a
  different fingerprint); det.sh makes both folders, segments.sh only
  `Card A` (and so does `seg_android.sh`).

### Phase C leftovers of the determinism (lane C2, 14.11.2026)

**The cost of the MSL path** (the merge rule's measurement). The same
headless routes with `dw4_det` (RelWithDebInfo) of this branch and of its
parent (add95de4: feat-android 0dc24e67 with the det harness, the host
libm), run one after the other, alternating, by `work/c2/step_bench.sh`
(local; `step_bench_pc.sh` on the PC): `det_walk3` (22,000 frames) and the
first 38,000 frames of r25c's segment p5 (the battles of stag0301; the two
builds part only at frame 38,540 there), means of 4 and 3 rounds, wall time
per frame (the start-up included: 55-65 ms on Android, 0.7 s on the PC):

| | det_walk3, host libm | MSL | p5 38,000, host libm | MSL |
| --- | --- | --- | --- | --- |
| Thor (arm64) | 83.6 us | 83.0 us (-0.7 %) | 213.4 us | 211.5 us (-0.9 %) |
| x86_64 emulator (WHPX) | 213.6 us | 208.0 us (-2.6 %) | 464.6 us | 453.0 us (-2.5 %) |
| PC (MSVC, idle priority), `sim::fma` in software | 164.8 us | 179.5 us (+8.9 %) | 330.4 us | 376.0 us (+13.8 %) |
| PC, `sim::fma` by FMA3 (since 14.11.2026) | 164.1 us | 160.2 us (-2.4 %) | 336.1 us | 332.4 us (-1.1 %) |

(The host libm side on the PC is a PC build of `feat-android-cux`, whose
simulation is the parent's.) On Android the MSL routines cost nothing:
Bionic's libm (and on x86_64 its software `fmaf`) is no faster, and
AArch64's `sim::fma` is the `fmadd` instruction. On the PC the cost was
`sim::fma`'s float case, the software TwoSum path on x86: an experiment
build (not committed) with UCRT's `fmaf` there ran walk3 in 3,638 ms
instead of 3,951 and p5 in 12,707 ms instead of 14,425, as fast as the host
libm's build, with the same det pair. So MSVC builds now take FMA3's
`vfmadd` (`_mm_fmadd_ss`: correctly rounded, the same bits) where the CPU
has it (`cpuid`: FMA, OSXSAVE, AVX; XCR0's SSE and AVX state; asked once
at start-up into a plain flag, as a function-local static its guard cost
more than the instruction saved: +8 % / +5 %), and the software path
(`sim::detail::fma_float`, the fallback; the start-up self-test, the tie
vectors and the 2,000,000 operands check it too) elsewhere; Clang builds
are unchanged (AArch64 `fmadd`, x86_64 the software path). With it the MSL
path costs nothing measurable on the PC either. A first run of the fe2dae4d
head on the Thor gave the same picture as above (walk3 1,831 / 1,826 ms, p5
8,138 / 7,997 ms).

**`__kernel_rem_pio2` transcribed.** `__ieee754_rem_pio2`'s large branch
(|x| beyond 2^20 pi/2 cut into three 24-bit pieces) and `__kernel_rem_pio2`
800A10F0 (fdlibm 5.3's `k_rem_pio2.c`, prec 2) replace the exact IEEE
remainder: CodeWarrior's fused multiply-adds (the products' sums, the
24-bit splits, the trim below 8) as the DOL has them, fdlibm's tables (the
DOL's at 80413BC8, 80413D50 and 80413D60 equal them). `tools/msl_golden.py`
runs the routine now (stmw / lmw, CTR loops, integer division were
missing): all 8,496 of its results for sin, cos and tan (both signs, a
random argument per exponent from 21 to 1023 and 400 more, 2^20 pi/2
itself, 1e22, the largest double, 6381956970095103 * 2^797) match the C++
bit for bit on the PC, the emulator and the Thor; 300 of them joined
`tests/msl_edge_vectors.txt` (ctest `msl_math_vectors`). The sweep hashes
are unchanged (their arguments stay below 2e5).

**Float-to-integer conversions outside the Lua bridge.** Every
`FloatingToIntegral` conversion of `dw4_core`, `dw4_engine` and `dw4_online`
from clang's AST (`work/c2/f2i_scan.py`, local: 97 sites; Data Overflow's
36 left alone, paused). Routed through `sim::to_i32` / `to_i64` (fctiwz:
truncated, saturated, NaN INT_MIN; the plain cast's result everywhere
inside the range): the Lua arguments taken as ints (GameSystem's
`arg_int`, the MAT slot and mask, the exit ports' point, `strfind`'s
start), the collision grid's cells (`CollisionWorld::grid_cell`; a box over
more than 2^20 cells, which only a runaway position makes, takes the grid's
lists inside it instead of walking every cell: the same lists) and the
water grid's cell, the 30.8 clocks (`scaled_clock`, the node clocks,
`motion_timer`: NaN as x86 gave it), `frames_to_time`, the demo length and
the shake timers, the aux send words, the random wait span, the stepped
key index, the CRI fade index. A Lua number's text (`text_of`) is
`sim::number_text`: integer digits only below 2^63, else "%f" (before, a
`long long` of 1e20 or inf: LLONG_MIN on x86). The AX mix's 16-bit output
is `sim::to_pcm16`: `std::lrint` returns a `long`, 32 bits on Windows and
64 on Android, so an overloaded sample beyond 2^31 went to opposite ends;
the float is saturated first now (the same samples as before in the
range, checked over -40,000..40,000 in quarter steps). In range by
construction and left as they are: the GX colour bytes (clamped first),
the ADX predictor coefficients, the AX dB table, the SNDF levels (a send
of 0 never reaches the log), the disc timings, the shadow border
(constexpr), the movie frame, `msl_math`'s own; the online client's timing
and statistics (`session`, `pacing`, `net_stats`, `character`) and the
wire's stick steps (`pad_wire`, from a stick in -1..1) are no simulation
input. Tests: msl_math's `conversion_sites`.

A first version took every grid list for any box over more cells than the
grid held lists, also while a stage's triangles were indexed (an empty grid
then: a triangle went into no cell). det, the save state suite and ctest
did not notice; r25c's segment p5 did (its campaign bot stalled in
stag0301 at 410,000 frames). The fix (619cb5a6) walks every box of up to
2^20 cells as before.

**Checks of the head** (5356313f, the code of this round; logs in
`build/phe/` of the worktree):

- PC (`build/Clean`, MSVC, idle priority, 4 jobs): `ctest` 80 of 80
  (`msl_math` with the new checks: 143; `msl_math_vectors`: 1,804 vectors);
  the 8,496 large-argument vectors without a mismatch; det (a private copy
  of det.sh at idle priority) twice: 4004f056 / 396cb219 in all four runs;
  the save state suite 17 of 17; r25c 10 of 10 segments, **1,725,856
  frames** (p5 156,739): the reference holds (wall time 355 s in parallel,
  431 s with the software fma).
- The emulator (`dw4cux33`): `dw4_det` x86_64 by `det_android.sh` twice:
  4004f056 / 396cb219 in all four runs; `msl_math_tests` x86_64 (linked
  against the det build's libraries, `work/c2/msl_android.sh`): 141 checks
  passed, 10,300 vectors without a mismatch (Bionic's own `fmaf` still
  misses 221 of the 353 fmaf lines), the sweep hashes as before.
- The Thor (`adb shell`, thor.lock; the lock screen still shown, battery
  80 %, thermal status 0): `dw4_det` arm64 twice: 4004f056 / 396cb219 in
  all four runs; `msl_math_tests` arm64: 141 checks, 10,300 vectors without
  a mismatch, the same sweep hashes; `/data/local/tmp/dw4c` removed.

### Open after C1 and C2

- The merge into main: its own online protocol bump after the I1b release
  (6.12 in docs/SEAMLESS.md), with the S4 lane's two-machine test kit (the
  cost of the MSL path: measured in lane C2, "Phase C leftovers of the
  determinism").
- Data Overflow (paused) still calls the host libm in 30 places.
- `__kernel_rem_pio2` (arguments beyond `2^20 pi / 2`) is not transcribed.
  (Done in lane C2.)
- Float-to-integer conversions outside the Lua bridge were not audited one
  by one (UBSan found none out of range on the routes above). (Done in lane
  C2, but Data Overflow's: paused.)
- In-game parity on the Thor (C3), the lower screen (E) and online on
  Android (D) are not part of this branch.

## Compile status (NDK clang 21, phase A)

- `dw4_core`, `dw4_engine`, `dw4_online`: no errors for arm64-v8a and x86_64.
  The only blocker was `src/engine/online.cpp:19`, the unguarded
  `<xmmintrin.h>` of the MXCSR guard (x86 only). It is now included on x86
  only; elsewhere the guard does nothing until phase B's platform-neutral
  `FpEnvGuard` (FPCR on AArch64) replaces it. The PC build is unchanged
  (`tests/online_tests.cpp` guards its MXCSR test the same way).
- Two warnings remain: `src/sndf.cpp:249` (missing field initializer) and
  `src/engine/overflow/director.cpp:678` (switch without every enumerator;
  Data Overflow, paused).
- The game layer (`src/game`, the 48 sources of `dw4_game`) passes
  `-fsyntax-only` for arm64-v8a against the SDL3, imgui, pl_mpeg, stb and zstd
  headers without errors (warnings: `achievements.cpp:499` switch,
  `game_main.cpp:1091` deprecated `u8path`, `game_main.cpp:3935` non-literal
  format string). Linking and running it on GLES is phase B's work: OpenGL
  3.3 core to GLES 3.0 (shader header, uniform buffer for the palette, depth
  clamp in the vertex shader, depth read-back, `keep_picture` through an FBO,
  no `GL_MULTISAMPLE` toggles), the Windows-only libraries behind `WIN32`, the
  paths, the one-window rule (RVZ progress and lobby as ImGui), the
  lifecycle.

## The Thor

Nothing is installed on the Thor without the owner's approval. The first
steps are read-only and their output goes to `work/android_research/thor/`
(gitignored):

    adb devices -l
    adb shell dumpsys display
    adb shell dumpsys input
    adb shell getprop ro.build.fingerprint   (and the other ro.build.*, ro.product.*)

Connecting it:

1. Settings > About phone (or About device): tap "Build number" seven times;
   Android reports that developer options are on.
2. Settings > System > Developer options: turn on "USB debugging". Connect
   the Thor to the PC by USB-C and accept the "Allow USB debugging?" prompt on
   the Thor (with "Always allow from this computer" if wanted).
3. Without a cable: Developer options > "Wireless debugging" (PC and Thor in
   the same Wi-Fi), "Pair device with pairing code", then on the PC
   `adb pair <ip>:<pairing port>` with the six-digit code and
   `adb connect <ip>:<port>` (the port shown on the Wireless debugging page).
4. If Windows shows no ADB device over USB, the Google USB driver
   (`extras;google;usb_driver`) may be needed; wireless debugging works
   without it.

After that (with approval): install the probe APK for the real Adreno 740
limits, then phase E0's focus spike (does a touch on the lower screen take the
controller focus away in AYN's Focus Mode "Auto").

### Read-only results on the user's Thor (13.11.2026)

`adb devices -l`: `product:kalama model:AYN_Thor device:kalama`. Windows
showed the Thor as `USB\VID_18D1&PID_4EE1` (MTP only) until USB debugging was
on; Windows' own driver was enough for ADB, no Google USB driver needed.
Output in `work/android_research/thor/` (gitignored; it holds the serial).

| | |
| --- | --- |
| System | Android 13 (API 33), build `Thor_V1.0.0.377_20260206`, security patch 2024-01-01, locale `de-DE` |
| SoC / GPU | QCS8550 (`kalama`, the Snapdragon 8 Gen 2 family), Adreno; `ro.opengles.version` 196610 = **OpenGL ES 3.2** (+ AEP), Vulkan 1.3 (`vulkan.level=1`) |
| ABIs | `arm64-v8a` (32-bit `armeabi-v7a` too) |
| Frame pacing | `vendor.perf.framepacing.enable=1` |

**Displays** (`dumpsys display`, `cmd display get-displays`):

| id | name | logical size | panel | refresh | flags | touch |
| --- | --- | --- | --- | --- | --- | --- |
| 0 | "Integrierter Bildschirm" (built-in) | 1920 x 1080 (rotation 1) | 1080 x 1920 portrait, 369 dpi, HDR (420 nits) | mode 1 = 60 Hz now, mode 2 = 120 Hz (default mode) | SECURE, TRUSTED | `fts_ts`, viewport INTERNAL |
| **4** | "Screen-2" | 1240 x 1080 (rotation 1) | 1080 x 1240 portrait, 369 dpi | mode 4 = 60 Hz now, mode 3 = 120 Hz (default mode) | SECURE, **PRESENTATION**, TRUSTED | `fts_ts_3`, viewport EXTERNAL |

- The lower screen's display id is **4** on the Thor (2 on the AVD
  `dw4thor33`). Phase E must find it through
  `DisplayManager.getDisplays(DISPLAY_CATEGORY_PRESENTATION)` and the
  `DisplayListener`, never by a fixed id.
- Both panels are portrait panels the system rotates to landscape; the
  logical sizes above are what an app sees.
- Both run at 60 Hz in this state although 120 Hz modes exist; the game runs
  at its own 60 (frame pacing, gate 2) and should ask for the 60 Hz mode
  (`preferredDisplayModeId`) rather than rely on the current one.

**Input devices** (`dumpsys input`):

- **"Odin Controller"**: USB HID `2020:0111` (bus 3), classes KEYBOARD |
  GAMEPAD | JOYSTICK | EXTERNAL, controller number 1, key layout
  `/system/usr/keylayout/Vendor_2020_Product_0111.kl`:
  - buttons: `BUTTON_A` 0x130, `BUTTON_B` 0x131, `BUTTON_C` 0x132,
    `BUTTON_X` 0x133, `BUTTON_Y` 0x134, `BUTTON_Z` 0x135, `L1`/`R1`
    0x136/0x137, `L2`/`R2` 0x138/0x139, `SELECT` 0x13a, `START` 0x13b,
    `MODE` 0x13c, `THUMBL`/`THUMBR` 0x13d/0x13e; `DPAD_UP/DOWN/LEFT/RIGHT`
    0x220-0x223; `HOME` 0x66, `BACK` 0x9e, `APP_SWITCH` 0x244, volume keys.
  - axes reported: `X`/`Y` (left stick), `Z`/`RZ` (right stick), raw
    -32767..32767, flat 15; `GAS`/`BRAKE` (analog triggers, raw 0..32767);
    `HAT_X`/`HAT_Y` (D-pad, -1..1). The layout also names RX/RY/THROTTLE/
    RUDDER/WHEEL, which this controller does not report.
  - So the triggers come both as buttons (L2/R2) and as analog axes; SDL's
    Android joystick path sees a standard gamepad. The pad family code
    (`src/game/pad_family.cpp`) has no entry for `2020:0111` yet: phase E
    adds a "Thor" family (button labels per AYN's layout setting) instead of
    Generic.
- **"ODIN Station Virtual Mouse"**: the same USB id (version 0x00c8),
  CURSOR_ICON | EXTERNAL: AYN's mouse emulation. The game ignores mouse
  input from it.
- Touch: `fts_ts` (upper screen, display 0) and `fts_ts_3` (lower screen,
  display 4, EXTERNAL viewport).
- `gpio-keys`: volume, HOME, FOCUS, CAMERA; `pmic_pwrkey`, `pmic_resin`,
  `hall_switch` (lid/cover), headset jack.

### Phase B's APK on the Thor (13.11.2026, installed with the owner's approval)

The debug APK of phase B (`org.dw4pc.game` 0.46.0, arm64-v8a) on the real
device:

- First start: the message box and Android's picker; the owner picked the
  image from the SD card (`content://com.android.externalstorage.documents/
  document/<card>%3ARoms%2Fgc%2F...iso`), copied in 88 s into
  `files/data/dw4.iso`, `data_hash 1c693d45198dd6c1` (the PC's value).
- `renderer: OpenGL ES 3.2 V@0676.53 ... on Adreno (TM) 740, depth clamp
  GL_EXT_depth_clamp`: the real extension, so the vertex shader's emulation
  is not used here. Low latency audio is on.
- The intro and the title run without an error in logcat.
- The built-in controller: every button works in the game and in the menus,
  and the Back button opens and closes the menu (`menu: open (the
  controller's View / Back button)`). The title shows the Xbox-style menu
  glyph for START.
- The window is 1920 x 970: the status bar and the navigation bar stay
  visible. Phase C makes the game window immersive full screen.

The GL limits and compressed formats came from gles_check on 14.11.2026
("GLES checks without the app"): ASTC LDR and HDR, BPTC and S3TC, 16x
anisotropy, 256 vertex uniform vectors. Still unknown: the Focus Mode
behaviour of the lower screen's touch (phase E0).

On 14.11.2026 the new debug APK (main 12f6a1a8 merged) was installed with
`adb install -r` (data and settings.ini kept); the lock screen is secure,
so the game was not started while the owner was away ("The main merge of
14.11.2026").
