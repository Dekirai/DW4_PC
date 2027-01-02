# Releases: the Windows zip and the Android APK

One release number, one commit, one protocol: a DW4_PC release is the Windows
package and the Android APK (AYN Thor), built from the same clean commit. The
script `scripts/release.ps1` on the owner's PC checks both packages, signs the
APK and runs the det gates before anything lands in `dist/release/`. It builds
the packages itself, or takes the ones GitHub built from the public code
(section 1a).
Android's side of the port: [ANDROID.md](ANDROID.md). The online server is a
separate project with releases of its own; what a release needs from it stands
under "The protocol change" in section 2.

**SteamVR in the Windows release** (0.8.0 and later)

The local owner build expects Valve OpenVR v2.18.4 (89a78f2224fae83a99334ee87609be92daed17f1)
under `build/openvr`. Keep the SDK paths `headers/openvr.h`, `lib/win64/openvr_api.lib`,
`bin/win64/openvr_api.dll` and `LICENSE`. The script checks the four hashes and
builds the Windows tests and package with DW4_STEAMVR and DW4_VR_ADDON enabled.
The DLL and Touch bindings ship inside the game so older updaters still see
the same 17 files. Keep the Valve notice in THIRD_PARTY_NOTICES.md. See
[SteamVR](STEAMVR.md) for controls and headset checks.

**The numbers**: the release number is `DW4_PC_RELEASE` in `CMakeLists.txt`,
always three parts, because the tag `v<release>` is what the installed games
compare themselves with. It names the folder `dist/release/<release>/`, the
Windows zip, the APK and the changelog. Up to 0.2.10 it followed the server's
number; now it is the game's own, and a release made together with a server
release has the same number as that. The game keeps its own version beside it
(CMake's `project(DW4_PC VERSION ...)`, 0.62.0). It sets the APK's versionName
and versionCode (620000 for build 0), the start-up line of every program of the release and
the version the online client sends. The game's minor version moves
with every online protocol change (0.3.2 is the exception: its protocol 61 came
late, and it stayed 0.56.1). A client release that keeps both protocols
raises its patch version, as 0.2.7 did with game 0.51.1 and 0.3.3 with 0.56.2.
The snapshot version (`kSnapshotVersion` in `src/engine/save_state.cpp`) follows
the snapshot format. It was 44 from 0.2.0 through 0.2.5 and 45 from 0.2.6 through
0.2.7. Release 0.2.8 used snapshot 46. Scheduled bonuses in 0.2.9 require snapshot 47. Snapshot 48 of
0.3.0 has the event rates, the byte for the X-Data shop's old prices (`classic_xdata`), the level sync's order and
the players' caps.
The online tick state's version
is the snapshot version times 1000 plus the tick layout (`kTickLayout`, 3 since
0.2.3 and 4 since 0.3.0), giving 47003 for 0.2.9, 48004 for 0.3.0
and 49004 for release 0.4.0 (snapshot 49, `Cheats::play_rules`).
Release 0.5.0 uses snapshot 50 and starts a new tick series at layout 1,
giving tick state 50001. Release 0.6.0 keeps these numbers and uses the
space reserved for timed runs. Release 0.7.0 uses snapshot 52 and tick state
52001 for shared battle variants and Randomizer quest credit in Undead Yard.

**0.7.1** builds with boat and train shortcuts use online protocol 67,
LAN 57, snapshot 52 and tick state 52002. These builds cannot share a session
with the signed 0.7.0 packages.

| Release | Game | Online protocol | LAN protocol | Packages |
| --- | --- | --- | --- | --- |
| 0.2.1 (18.11.2026) | 0.46.0 | 50 | 43 | Windows zip (`scripts/package_windows.ps1`), by hand |
| 0.2.2 (not published) | 0.47.0 | 51 | 44 | Windows zip, Android APK: `scripts/release.ps1` (a signed draft) |
| 0.2.3 (02.12.2026) | 0.48.0 | 52 | 45 | Windows zip, Android APK: `scripts/release.ps1` (the first published release by it) |
| 0.2.4 | 0.49.0 | 53 | 45 | Windows zip, Android APK |
| 0.2.5 | 0.50.0 | 54 | 46 | Windows zip, Android APK |
| 0.2.6 | 0.51.0 | 55 | 47 | Windows zip, Android APK |
| 0.2.7 | 0.51.1 | 55 | 47 | Windows zip, Android APK: an optional update that plays with 0.2.6 |
| 0.2.8 | 0.52.0 | 56 | 48 | Windows zip, Android APK: a new protocol, every player updates |
| 0.2.9 | 0.53.0 | 57 | 49 | Windows zip, Android APK: favorites, weapon mods, scheduled bonuses; a new protocol, every player updates |
| 0.2.10 | 0.54.0 | 58 (57 admitted) | 49 | Windows zip, Android APK: party follow, `/goto`, the lone START menu makes way; 0.2.9 games keep playing |
| 0.3.0 | 0.55.0 | 59 | 50 | Windows zip, Android APK: a new protocol, every player updates; LAN needs 0.3.0 on every machine |
| 0.3.1 | 0.56.0 | 60 | 50 | Windows zip and Android APK. Kuzuhamon Maid Mode is restricted to online admins during testing. |
| 0.3.2 | 0.56.1 | 61 | 51 | Windows zip, Android APK: a new protocol and LAN version, every player updates; repairs of the simulation, the comfort update, the 3D weapon preview, the results after a boss and the Digimon Lexicon |
| 0.3.3 | 0.56.2 | 61 | 51 | Windows zip, Android APK: an optional update that plays with 0.3.2; Play finds a character with Kuzuhamon again, the lobby fast travel no longer gets stuck |
| 0.4.0 | 0.57.0 | 63 | 53 | Windows zip and Android APK. Four online characters, gestures, results, new combat and menu options and Security Hole services. All players must update. |
| 0.5.0 | 0.58.0 | 64 | 54 | Windows zip and Android APK. Randomizer characters, Discord booster looks and more monsters for `/spawn`. Everyone playing online or on LAN must update. |
| 0.5.1 | 0.58.1 | 64 | 54 | Windows zip and Android APK. Optional Windows x64 rollback. Both play with 0.5.0. |
| 0.6.0 | 0.59.0 | 65 | 55 | Windows zip and Android APK. Ultimate, Boss Rush and weekly challenges. Everyone playing online or on LAN must update. |
| 0.7.0 | 0.60.0 | 66 | 56 | Mandatory update. Randomizer quest counts, snapshot 52, connection retries and optional Android rollback. |
| 0.7.1 | 0.61.0 | 67 | 57 | Required for online play. Repeat rides, split screen, touch controls and optional direct input. |
| 0.8.0 (in development) | 0.62.0 | 68 | 58 | Local testing of Randomizer and weekly rules. |

**For 0.7.1** build Windows and Android locally at the same clean game commit.
Supply the published 0.7.0 manifest to `-PreviousManifest` and its
`DW4_PC-0.7.0-windows-x64.zip` to `-CompareWith`. Confirm protocol 67,
LAN 57, Android versionCode 610000 (build 0) and the existing signing identity.
Use `DW4_ROLLBACK=ON` and `DW4_ROLLBACK_PROBE=OFF` on both platforms.
Rollback remains off until the player enables it. Test the upgrade from 0.7.0
with existing saves and settings. Check the update prompt on an older client,
a reconnect during Undead Yard and [timed challenges](TIMED_RUNS.md).
Keep the release in draft until the server is ready. After publication check
that `releases/latest` names `v0.7.1`.

A release needs the model of Kuzuhamon Maid Mode, `local/kuzuhamon.dw4form` in
the release checkout ([the converter](../tools/forms/README.md)); without it she
looks like Agumon. It never enters Git. A build on the owner's PC compiles it
into both programs. The programs GitHub builds read it as a file
(section 1a). Either way it is the one file whose size and SHA-256 stand in
`src/game/form_file.hpp`: a new model changes that line, or the preflight stops.

0.2.5 raises both protocols: the dungeon floor map's own classes
([ROUND_FIX_MAP_NOTES](https://github.com/Dekirai/DW4_PC/blob/027be8840cf67befdf05f7c28290fd0e807b28c3/docs/ROUND_FIX_MAP_NOTES.md)) move the map and its markers inside the
simulation, and the start weapons' Break and Sell ([ROUND_WEAPON_NOTES](https://github.com/Dekirai/DW4_PC/blob/027be8840cf67befdf05f7c28290fd0e807b28c3/docs/ROUND_WEAPON_NOTES.md))
answer the same button presses differently. A 0.2.4 and a 0.2.5 game would
part at the first floor map or the first such sale, online and on LAN, so
neither plays with the other: online 54, LAN 46. It also brings the comfort
round ([ROUND_COMFORT_NOTES](https://github.com/Dekirai/DW4_PC/blob/027be8840cf67befdf05f7c28290fd0e807b28c3/docs/ROUND_COMFORT_NOTES.md)) and the notice before a planned restart of
the server.

0.2.6 raises both protocols again (docs/SEAMLESS.md 6.3 "Round 026"): online
55 for the chat, the staff tools, the join teleport and the snapshot 45 (the staff
state, and every player slot's loot box number, record bytes 1-3); LAN 47 for
weapon fusion and the loot boxes, because the Appraisal Keeper's new menu of
three lines answers the same presses differently from 0.2.5's list. A 0.2.5
game gets "Update required" online and is refused on LAN by either side's
hello.

0.2.7 is a client release that keeps both protocols (online 55, LAN 47) and
the game data hash: smooth motion draws a group's pictures between the steps
(the pace's phase, `PaceController::phase`, `Session::present_accumulator`),
where before every picture of a sealed or observing session stood at the
previous step; the steps, the sealed ticks, the pads and the fingerprints are
unchanged (the det gates' reference stays). So 0.2.6 (0.51.0) and 0.2.7
(0.51.1) play together: online in one instance (the relay's hello names the
protocol, the data hash and the settings, never the game's version), and on LAN
(the hello compares the LAN version, the game's tag and the data hash).

0.3.3 is another one (online 61, LAN 51, the same data): a model that ends in the
step in which a window freezes the stage no longer stays frozen, which had stopped
the lobby fast travel. That changes the simulation, so it holds only where nobody
else computes the step (`Engine::steps_shared`): offline and online in the lobby.
In a dungeon online and on LAN the steps stay those of 0.3.2 until the next protocol.

0.2.4 fixes the sounds of a member's own windows online ([ROUND_FIX_OWS_NOTES](https://github.com/Dekirai/DW4_PC/blob/027be8840cf67befdf05f7c28290fd0e807b28c3/docs/ROUND_FIX_OWS_NOTES.md)),
which changes the online tick state: a 0.2.3 client and a 0.2.4 client in one
instance would disagree on its hash, so the online protocol goes to 53. Its
LAN protocol stays 45: no LAN session has own windows, and a 0.2.3 and a 0.2.4
game play a LAN session with equal fingerprints and audio.

0.2.2 was skipped (the owner's decision of 2 December 2026): its draft, signed
from d30249d6, is never published, and players update from 0.2.1 straight to
0.2.3 ([ROUND_INT_023_NOTES](https://github.com/Dekirai/DW4_PC/blob/027be8840cf67befdf05f7c28290fd0e807b28c3/docs/ROUND_INT_023_NOTES.md)). What these docs date "from 0.2.2" (this
script, the Android APK and its release key, the German fan translation in
the packages) reaches players with 0.2.3; the player docs (README.md,
docs/PLAYER_GUIDE.md) name 0.2.3. `docs/changelog/0.2.2.txt` says so in its
second line, and `release.ps1` never takes a release of its `$neverPublished`
list (currently 0.2.2) as the previous one (step 2).

## 1. How the client was released before this script

Found on 14.11.2026:

- **No client zip was made until 0.2.1.** The PC client went out as one file:
  the player build `build/Game/dw4_game.exe` (Release, `DW4_BUILD_APP=ON`,
  `BUILD_TESTING=OFF`, the pins from `local/online_pins.txt`, the third-party
  sources from `build/Release/_deps`) copied by hand into the player's folder,
  next to what the game itself made there (`settings.ini`, `saves/`): the
  player's data, never part of a package.
- **Release 0.2.1** (18.11.2026, round int-021) made the first Windows zip,
  `DW4_PC-0.2.1-windows-x64.zip`, with `scripts/package_windows.ps1`: the
  release layout of the root `CMakeLists.txt`'s install rules and its content
  rules (docs/DEVELOPMENT.md "Release packages"). That layout is the only one:
  `release.ps1` calls the same script for every release since 0.2.2.

The Windows zip holds `DW4_PC.exe` (the game, `dw4_game` in the build: the
single entry point), `dw4_catalog.exe`, `README.md`, `LICENSE`,
`THIRD_PARTY_NOTICES.md`, `licenses/`, `docs/PLAYER_GUIDE.md` (the player
docs only; the development notes stay on GitHub), `tools/verify_game.py` and
every committed language pack's `lang/<code>/language.ini`, `textures.tsv`
and `game.tsv` (from 0.2.2 the German fan translation in the shipped form: no
English text, [L10N.md](L10N.md) 2) and `lang/pal_map.tsv` (the PAL import's
map: places and hashes, no text, [L10N_PS2.md](L10N_PS2.md) 8); no
`dw4_inspect`, no PDB, never another `game.tsv` (a translator's full catalog,
the official PAL text, which players import from their own disc). A player extracts it into the
old folder (settings.ini and saves stay, the game finds them next to the
exe); an old `dw4_game.exe` from before 0.2.1 is deleted (the changelog's
file list says so). Nothing of a player's folder (settings, saves, logs, the
disc) and nothing game-derived is ever in a package. The build trims the
build machine's paths out of the programs (`cmake/trim_build_paths.cmake`),
and `package_windows.ps1` refuses a file that names a profile folder.

## 1a. Built by GitHub

So that everybody can see that a download was made from the public code, GitHub
can build it: `.github/workflows/release.yml`, started by the tag `v<release>`.

| Who | Does what |
| --- | --- |
| GitHub, two Windows machines | Build the tag's commit with `scripts/github_build.ps1`: the tests that need no game data, `DW4_PC-<release>-windows-x64.zip`, and `DW4_PC-<release>-android-arm64-unsigned.apk`. Rights: read the code, nothing else |
| GitHub, a third machine | Signs a record of the two files (*build provenance attestation*: repository, workflow, tag, commit, SHA-256) and puts them into a **draft** release. It runs no code of this repository |
| The owner's PC, `release.ps1 -FromGitHub` | Checks the record, tests with the game data, det gates with GitHub's `DW4_PC.exe`, adds the model to the APK, signs it, names the files to upload |
| The owner | Uploads them into the draft and publishes |

The release key and its password never leave the owner's PC. The workflow holds
no secret. The server's two pins are public values (every program holds them);
the workflow reads them from the repository variable `DW4_ONLINE_PINS`
(`<in use>,<spare>`), and as long as that variable does not exist, it builds
nothing.

**Fixed versions.** The actions by commit id; the third-party sources by SHA-256
(`cmake/third_party.cmake`); the MSVC toolset (`-VcToolset`); NDK, CMake, build
tools and platform by `android/app/build.gradle`; Gradle by the SHA-256 in its
wrapper; what Gradle downloads by `android/gradle/verification-metadata.xml`. The
machine image itself cannot be fixed: GitHub renews it weekly. Its version and
the compiler's stand on the run's page.

After a change of the Android Gradle Plugin or its Gradle, write that file anew: build an APK once online, then
`android\gradlew-dw4.cmd --offline --write-verification-metadata sha256 assembleRelease`. Gradle may leave out files it
had read before (it did for 18 of 322); the trial run on a branch names each of them, with its SHA-256.

**The model** is not in the public code and so in no program GitHub builds. It
goes out as a file of its own, `kuzuhamon.dw4form`:

- *Windows*: beside `DW4_PC.exe`. A game that lacks it downloads it from its own
  release (`WindowsUpdater`, with the automatic updates on), checks size and
  SHA-256 and keeps it. That is also how an update from 0.3.2 ends with the model
  in place: the updaters up to 0.3.2 accept a zip with exactly 17 files, so the
  zip never holds it. A new model is a new hash: the game then fetches the new
  file.
- *Android*: an asset of the APK, added on the owner's PC before the signature. The
  app needs no download for it, and the APK's signature covers it.
- Without the file, or with another one, the game is a build without the model:
  she looks like Agumon, and the game says so.

**One release this way** (the steps of section 2, with these differences):

1. Only use this path if the owner has enabled hosted builds. Keep the candidate
   and tag local until the publication check in section 2 passes. Check that the
   tag and local `main` name the same reviewed commit. With the owner's approval
   push that branch and tag. Publishing the tag starts the workflow.
2. The owner's PC, in the checkout of that commit:

       powershell -ExecutionPolicy Bypass -File scripts\release.ps1 -WithoutServerCheck -FromGitHub

   (or through the server's release command, which hands `-FromGitHub` on). It
   needs the GitHub CLI, logged in, because only the owner sees a draft:
   `gh auth login` once. `-Gh <gh.exe>` names one that is not on the PATH;
   `-GitHubFolder <folder>` takes files that were downloaded by hand.
3. The run names three files: the signed APK, `kuzuhamon.dw4form` and
   `SHA256SUMS.txt`. Upload them into the draft. The zip, its `.sha256` and the
   unsigned APK are there already and stay as they are. The text is
   `CHANGELOG_<release>.txt`, to its last line: *Built by GitHub from commit ...*
   with the run's link is what the player guide sends players to. Then publish as in
   section 2 step 4. The updaters read the published release only.

If a run or its determinism check fails, leave the draft unpublished. A pushed
commit is already public. Even with a private draft, signed-in visitors can
download a public run's artifacts for 14 days. The updater cannot distinguish
a corrected build with the same version. The owner should remove a failed
run promptly and use a new version if anyone may have downloaded its files.
To reuse a number before any artifacts have circulated,
first verify the release is still a draft and has never been published. Only
the owner may delete that draft and its remote tag on the website, then remove
the matching local tag with `git tag -d v<release>`. Verify that both tags are
gone before tagging the corrected commit and repeating all checks. Keep every
published tag intact. Never force a push.

A trial without a release: *Actions* > *Release* > *Run workflow* on a branch. It
builds and tests; the two files stay with the run for 14 days. GitHub shows that
button only when `release.yml` is on `main` too.

**The compiler.** GitHub's image `windows-2025` has Visual Studio 2026, the owner's
PC an Insiders edition of it, and either one's newest toolset changes with the
updates. Both have the toolset 14.44 (Visual Studio 2022 17.14) beside it, and so has
the image `windows-2022`. The release is built with that one. That a program computes
the same on every compiler is the rule of `cmake/sim_flags.cmake`; that this
program does is shown for every release:

- Windows: the det gate runs GitHub's own `DW4_PC.exe`, twice, and must give the
  det pair (section 3). A package built with 14.44 gave the same pair on 26.12.2026 as
  the ones built with 14.52 before it;
- Android: the same NDK gives the same files, whatever the folder. The run builds the
  APK once more on the owner's PC and compares every file with GitHub's. When one
  differs, the run stops; `-AcceptOtherApk` goes on, and then `-Device` has to
  show the det pair on a real device;
- both: `math self-test: passed` at every start, and the tests on GitHub's machine.

### How a player checks a download

*The easy way.* On the release's page every file shows its SHA-256. The page of the
workflow run (its link stands at the end of the release's text) shows the SHA-256
of the files GitHub built. For `DW4_PC-<release>-windows-x64.zip` both must be the
same. Windows shows the SHA-256 of your own download with

    certutil -hashfile DW4_PC-<release>-windows-x64.zip SHA256

*The strict way.* With the [GitHub CLI](https://cli.github.com):

    gh attestation verify DW4_PC-<release>-windows-x64.zip --repo Dekirai/DW4_PC

*Verification succeeded* means: GitHub's machines built this very file from the
public code of this repository. The answer names the commit and the workflow.

*Android.* The APK you install has two things more than the one GitHub built: the
owner's signature, without which Android installs nothing, and the model of
Kuzuhamon Maid Mode. So check the unsigned APK as above, and then compare the two
(Python 3 and the source code of the release):

    python tools/android/check_apk.py DW4_PC-<release>-android-arm64-unsigned.apk DW4_PC-<release>-android-arm64.apk

It says that the APK holds exactly the files GitHub built and the model the public
code names, or it names every difference.

What this does not say: that the code is free of faults. It says that nothing was
slipped in between the code and the download.

## 2. One release

1. Write the release notes in English as `docs/changelog/<release>.txt`
   (players read them: `Changelog (dd.mm.yyyy) - DW4_PC <release>` and `*`
   bullets; the run writes its own day into that first line,
   `scripts/release_notes.ps1`, so the draft may keep the placeholder or any
   date) and commit them with the two numbers, both at the top of
   `CMakeLists.txt` and nowhere else: the release's
   (`set(DW4_PC_RELEASE "x.y.z")`) and the game's
   (`project(DW4_PC VERSION ...)`). Lines that wait for the next release's notes stand under *Waiting for the next release notes*
   at the end of this section; the release commit moves them into the notes
   and deletes them there.
2. From a clean checkout whose `HEAD` is that commit: the main worktree on
   `main`, or the worktree of the release branch (the script takes
   `local/online_pins.txt` and `build/Release/_deps` from the checkout, else
   from the main worktree; `dist/release/<release>/` lands in the checkout
   it runs in). The commit the run builds is the release: `manifest.json`'s
   `commit` and the `DW4_PC_COMMIT` of every program name it. So afterwards
   `main` and the tag `v<release>` point at exactly that commit: a run in a
   branch's worktree is followed by `git merge --ff-only <branch>` on `main`
   (never a merge commit, which would be another commit), then the tag on
   that commit, then the push; and its `dist/release/<release>/` is copied
   to the main worktree's `dist/release/`, where the next release's run gets
   its `manifest.json` from (below). Before pushing either ref, review every
   new commit and run the local publication check on the exact candidate
   and tag against the last published branch. Continue only on `RESULT ok`.
   Repeat after any change to the candidate, tag or published base.
   The push publishes
   every commit between the last pushed `main` and the release commit, older
   states of files included (`git log -p origin/main..HEAD` shows them): when
   one must not become public, squash the branch before the run, since the
   run builds the commit into every program and a later squash needs a new
   run (for example `git switch -c release-<release> origin/main`, `git merge
   --squash <branch>`, `git commit`, then the run on that branch):

       powershell -ExecutionPolicy Bypass -File scripts\release.ps1 -DryRun
       powershell -ExecutionPolicy Bypass -File scripts\release.ps1 -WithoutServerCheck

   (`-WithoutServerCheck`: nothing in this repository can tell whether the
   server speaks the release's online protocol. A real run started on its own
   therefore stops without this switch; whoever gives it has compared the
   protocols by hand, "The protocol change" below. A release made together with
   the server is started by the server's own release command instead. That one
   makes a dry run with `-PlanFile`, compares the two sides, and names the
   commit it compared in the environment variable `DW4_PAIRED_COMMIT`: the real
   run begins only for exactly that commit. A dry run needs neither.)

   (`sh scripts/release.sh -DryRun` in Git Bash.)

   **The previous release.** The run needs the `manifest.json` of the last
   published release: the online protocol is compared with it (*The protocol
   change* below), and its zip is what the new file list is compared with. It
   takes the newest manifest below its own release in the `dist/release/` of
   the checkout it runs in. A release branch's worktree has none, so name the
   file there with `-PreviousManifest <main worktree>\dist\release\<previous
   release>\manifest.json` (or copy it into the worktree's own
   `dist/release/<previous release>/`, which git ignores, and pass
   `-CompareWith` the previous zip). The
   preflight's *previous release* check fails without a manifest, with one of
   a test run, with one that is older than the last published release and with
   one that is not a game release's (`format` `dw4pc-release/3`; the releases up
   to 0.2.10 wrote `/2`, which is read, too).
   Which release that is, it reads from the notes in `docs/changelog/`: the
   newest below this one whose second line is not `NEVER RELEASED: `. A signed
   draft that never goes out gets that mark and a place in the script's
   `$neverPublished` list, as 0.2.2 did. Its folder may stay in
   `dist/release/`, it is skipped there and refused as `-PreviousManifest`.
   Only a `-TestSign` run does without a manifest. The same check fails when
   the game's versionCode is not above that release's, since an installed app
   refuses such an update: raise the version in `CMakeLists.txt`, or pass
   `-Build N` for a rebuild.

   **The game data for the tests.** `-TestData <folder>` (default: the
   environment variable `DW4_TEST_DATA`) names the extracted game for the
   run's `ctest`, which only reads it. Without it the run goes on, `ctest`
   names the tests that check nothing as skipped, others run only in part,
   and the preflight and `release.log` say so. A release should have it.

   **A run that failed, or whose packages reached no player,** may be
   repeated under the same number: move `dist/release/<release>` out of
   `dist/` (not to another place in it: a second manifest of the release there
   could be taken for the previous one later), then run again without `-Build`.
   `-Build N` is for packages players already have. No game offers such a
   rebuild by itself: the update checks compare the release number alone.

   The dry run prints the values and every check and builds
   nothing (it asks for no password and never opens the key). The real run
   asks for the keystore's password at its start, in the preflight (or reads
   it from the environment variable named by `-KeystorePasswordEnv`), and
   checks it with `keytool` before anything is built; then it takes about half
   an hour at idle priority (0.2.10: 22 minutes) and stops at the first failed
   check. The checkout
   needs no `android/local.properties`: the Gradle step gets the SDK the
   preflight found (`ANDROID_HOME`). The preflight's key scan looks at the
   files git tracks or would add (`git ls-files -co --exclude-standard`), so
   ignored leftovers of other work do not stop it.
3. The Thor's det gate only on the owner's word: `-Device <serial>` (its
   `adb devices` serial). It runs `dw4_det` by `adb shell` (no app, works on a
   locked device) in `/data/local/tmp/dw4c` and removes that folder.
4. Publish by hand, and only when the server admits the release's online
   protocol ("The protocol change" below): until then every player who updates
   reads "Update required".
   Before the clients go out, the release APK runs on a real device (the
   owner's Thor; a release installs over the one before it with
   `adb install -r`): the update keeps the app's files, what the
   release changed on Android works, LAN with a PC of the same run, and, once
   the server admits the protocol, online with a PC in one instance. The run's
   det gates start `dw4_det` on the emulator, never the app, and an APK
   players have cannot be taken back: a problem found here is fixed by a new
   commit and a new run before anything goes to the players. Then the
   GitHub release of the tag `v<release>` (README.md sends players to its
   *Assets*): make it as a draft, which the installed games do not see, and
   publish it when everything is attached. Its text is
   `dist/release/<release>/CHANGELOG_<release>.txt`
   (the run's date, the files and their SHA-256), not
   `docs/changelog/<release>.txt` (the draft keeps its placeholder date in
   the tagged commit); the players' assets are the zip and its `.sha256`, the
   APK and `SHA256SUMS.txt`, whose lines name exactly the zip and the APK, so
   `sha256sum -c SHA256SUMS.txt` beside the downloads checks every line. The
   APK is sideloaded on the AYN Thor (`adb install -r`, or copied over and
   opened there; an update keeps the app's data; **the first release-signed APK
   on a device that has a debug APK needs one uninstall with a backup first**,
   section 4).

`dist/release/<release>/` then holds:

| File | Contents |
| --- | --- |
| `DW4_PC-<release>-windows-x64.zip`, `.sha256` | The Windows package (section 1), made by `scripts/package_windows.ps1`, and its `sha256sum -c` line |
| `DW4_PC-<release>-android-arm64.apk` | The APK: `org.dw4pc.game`, the game's versionName and versionCode, arm64-v8a only, minSdk 33, signed with the release key (APK Signature Scheme v3 only: the run turns apksigner's v1 (JAR) and v2 signatures off, which Android 13 never checks) |
| `CHANGELOG_<release>.txt` | The notes of `docs/changelog/<release>.txt` (the run's date in the first line) and a list of the files with their SHA-256, the game's version, the protocols and the commit |
| `manifest.json` | Release number, game version, versionCode, both protocols, commit, data_hash, the packages' SHA-256 and sizes, the APK's certificate, SDK levels, permissions, the det results, the update test, the tools' versions (format `dw4pc-release/3`; up to 0.2.10 `dw4pc-release/2`) |
| `SHA256SUMS.txt` | `sha256sum -c` lines for the players' packages, the zip and the APK |

**The protocol change**: the online protocol (`kOnlineProtocol`) is compared
with the previous release's `manifest.json` (step 2; a `-TestSign` run
without one counts the protocol as changed). The
preflight prints whether it changed. The server's status answer names the oldest
and the newest protocol it admits: a release whose protocol lies outside stays a
draft until the server is updated, and once the server no longer admits the
older protocol, every player needs the new release. The same goes for the shared
files in `data/online`: the server must hold the release's version of them.

**Waiting for the next release notes** (step 1: the release commit moves each
item into `docs/changelog/<release>.txt` and deletes it here): none built yet.
0.2.5's release commit moved the comfort round's four items (the volumes, the
crash reports, the GameCube save import on Android, the icon) into
`docs/changelog/0.2.5.txt`, as 0.2.3's did with the items that waited before.
One item is decided for a later client release (the owner's answer to the
restart warning's question 3; not built, its design is still to be written);
its line goes into the notes of the release that brings it:

- *A planned stop no longer freezes co-op*: when the server stops in order (CLOSE server stopping after the restart
  warning), a member of a co-op instance goes home at once and plays on alone on its own story while the server is
  down, as it does today after it is back, instead of holding with "Connection lost, reconnecting..." for the whole
  downtime. A client change, no server change expected.

## 3. What the run checks

**Preflight** (also the dry run; every check is listed, a failed one stops a
real run):

- the working tree is clean (no change, no untracked file); its `HEAD` is the
  release's commit;
- `local/online_pins.txt` (of the checkout, else of the main worktree, or
  `-PinsFile`) holds exactly two different SPKI pins and is not tracked;
- the third-party sources (`build/Release/_deps`, `-DepsDir`) are there;
- the game data for the tests (`-TestData`, `DW4_TEST_DATA`): the folder is an
  extracted game, or there is none and the line says so;
- the pinned tools: `ndkVersion`, the CMake package and `buildToolsVersion` of
  `android/app/build.gradle` installed in the SDK, `platforms;android-35`, JDK
  17, Gradle 8.9 in DW4_PC's Gradle user home (offline), Visual Studio's C++
  tools, Python 3, Git Bash, adb, `work/dref/checks/det.sh` with its input;
- the versions: the game's `VERSION` fits the versionCode formula
  (`MAJOR*10000000 + MINOR*10000 + PATCH*100 + BUILD`, `-Build N` for a
  rebuild), the release number (`DW4_PC_RELEASE`) is `x.y.z` and its tag stands
  on no other commit, the online and LAN protocols;
- the commit and its history hold the game only: no file under `server/` or
  `tools/online_test/`;
- the comparison with the server (section 2 step 2): `DW4_PAIRED_COMMIT` names
  this commit, or `-WithoutServerCheck` was given (a dry run and a `-TestSign`
  run pass without either and say so);
- signing: `android/release_certificate.txt` holds the release key's
  certificate digest (not a refused one), the keystore exists outside the
  repository and its worktrees and is neither `%USERPROFILE%\.android\*` (the
  SDK's debug key) nor named after another project; no key
  or signing file anywhere in the checkout; a real run checks the password
  with `keytool` (a dry run only looks whether the keystore file is there);
- the det gates' emulator (the AVD `-Avd`, default `dw4cux33`, or
  `-Emulator`) and `-Device`;
- the last published release's `manifest.json` (section 2, step 2), whose
  versionCode is below this run's; the output folder must not exist (a release
  is never overwritten);
- `docs/changelog/<release>.txt` exists and its first line is
  `Changelog (<anything>) - DW4_PC <release>` (the run writes its date there).

**Windows**: the tests in `build/Release-<release>/tests` from nothing
(`Release`, `BUILD_TESTING=ON`, `DW4_ONLINE_DEV=OFF`,
`DW4_ONLINE_REQUIRE_PINS=ON`, the pins file, `DW4_PC_COMMIT=<commit>`,
`DW4_GHOST_PROBE=OFF`, `DW4_ROLLBACK=ON`, `DW4_ROLLBACK_PROBE=OFF`; the cache
is read back), the configure must report two pins; `ctest`, with the game data
when it is named; the Python tests (`tests/test_*.py`, `tests/cli_tests.py` with
`dw4_inspect.exe`, `tests/catalog_cli_tests.py` with `dw4_catalog.exe`). Then the zip:
`scripts/package_windows.ps1 -Version <release>` with the same pins file,
commit and third-party sources (`-BuildDirectory
build/Release-<release>/win-package`, `-OutputDirectory` the run's staging
folder): the release game without tests (`DW4_GAME_CONSOLE=OFF`: a Windows
program), `cmake --install` and its content rules (exactly the layout's files,
a `game.tsv` only as the committed fan translation's shipped form, no PDB, no
profile path, PE subsystem 2, no C++ runtime DLL, exactly the pins of the
file). The run checks the zip again: no forbidden file (a file named `game.*`
other than `lang/<code>/game.tsv`, the game's content types of `.gitignore`,
pictures, sounds, keys, `online_pins.txt`, `settings.ini`, `saves/`, `mods/`,
`data/`, logs, PDBs), the required files (`lang/de/game.tsv` among them),
every `lang/<code>/game.tsv` the committed one in the shipped form
(`Test-PackagedLanguage`, `scripts/lang_rules.ps1`; the APK's
`assets/lang/<code>/game.tsv` likewise), `lang/pal_map.tsv` the committed map
holding only places, positions and hashes (`Test-PackagedPalMap`; the APK's
`assets/lang/pal_map.tsv` likewise), and `DW4_PC.exe` must contain the
commit and both pins.

**Android**: `android/gradlew-dw4.cmd --offline assembleRelease` with
`-Pdw4.abis=arm64-v8a`, `-Pdw4.build`, `-Pdw4.commit`, `-Pdw4.pinsFile`,
`-Pdw4.requirePins=true`, `-Pdw4.onlineDev=false` and `-Pdw4.depsDir` (the
Windows build's values; the command line's `-Pdw4.onlineDev=false` wins over
a `gradle.properties` of the Gradle user home or the project; Gradle's log
must say `DW4_ONLINE_DEV: OFF`, and the native build's CMake cache of every
ABI is read back: `DW4_ONLINE_DEV:BOOL=OFF`, `DW4_ONLINE_REQUIRE_PINS:BOOL=ON`,
the commit); its native release build is `RelWithDebInfo`,
stripped in the APK, and is rebuilt from nothing:
`android/app/.cxx/RelWithDebInfo` and
`android/app/build/intermediates/cxx/RelWithDebInfo` are removed first, which
another RelWithDebInfo build of the same checkout, e.g. a profile build, then
makes again); no download; the unsigned APK must be zip-aligned (4-byte, .so
on pages); `apksigner sign` with the release key, v3 only (`--v1-signing-enabled
false --v2-signing-enabled false`); `apksigner verify --print-certs`: v3 the
only verified scheme, no JAR signature file (`META-INF/*.SF`, `.RSA`) in the
APK, one signer whose certificate is the one in
`android/release_certificate.txt` and none of the refused ones (another
project's, the machine's debug key, any `CN=Android Debug`); `aapt2 dump badging`:
`org.dw4pc.game`, the versionCode and versionName (the game's), minSdk 33,
targetSdk 35, exactly the permissions `INTERNET`, `REQUEST_INSTALL_PACKAGES`
and `VIBRATE`, not debuggable, `native-code: 'arm64-v8a'` only; the APK's files:
`lib/arm64-v8a/libmain.so` and `libSDL3.so` only, assets only
`lang/<code>/language.ini`, `textures.tsv`, `game.tsv` (the committed fan
translation's shipped form, `Test-PackagedLanguage`; `lang/de/game.tsv` is
required) or `*.po`, and `lang/pal_map.tsv` (required, `Test-PackagedPalMap`),
no forbidden file;
`libmain.so` must contain the commit and both pins.

**det gates** (the det pair `4004f056` / `396cb219` of
`newgame_dng101b1`, 6000 frames, every run):

- the PC: `det.sh` twice on a copy of the packaged `DW4_PC.exe`;
- the x86_64 emulator: `dw4_det` of the same commit (the game target as a
  headless executable, `-DDW4_ANDROID_DET=ON`, RelWithDebInfo as the APK's
  native code, the same pins and commit) by `tools/android/det_android.sh` on
  the app's disc copy in the emulator (the AVD must have had the game's first
  start once); the run starts the AVD headless (`-Avd`, default `dw4cux33`,
  port `-EmulatorPort`) once the det executables are built and stops it with
  `adb emu kill`, or uses an emulator started apart from it (`-Emulator
  emulator-NNNN`: the run waits up to `-EmulatorWaitMinutes`, default 30, for
  it to have booted, and leaves it running);
- `-Device`: the same on that device with its ABI's `dw4_det`.

Every run must print the game's version, the release's commit and protocol
(the start-up line `DW4_PC <version>, commit <commit>, online protocol <n>`),
`math self-test: passed` and a `data_hash`; the `data_hash` must be the same
on every platform (`manifest.json` keeps it).

**The update test** (`-UpdateTest`, on the emulator or `-UpdateSerial`): the
app must be installed there, signed with the same certificate as the new APK
(checked on the pulled `base.apk`), with a lower versionCode; the device must
run one of the APK's ABIs (the AOSP x86_64 emulator image has no ARM
translation: a test run adds x86_64 with `-TestAbis`); every file of the
app's folder (`Android/data/org.dw4pc.game/files`, the disc copy included) is
hashed before and after `adb install -r`; afterwards the versionCode is the
new one, `firstInstallTime` unchanged (an update, not a new install) and every
file the same. On the Thor the owner's own update is the same `adb install -r`
(never an uninstall: the app's storage holds the disc copy and the saves).

The run's logs: `build/Release-<release>/logs/` (one `.cmd` and `.log` per step,
`release.log`; `win_package.ps1` is the call of `package_windows.ps1`).
`-ReuseBuild` (test runs only) keeps an existing build.

## 4. The release key

The APK is signed with DW4_PC's own key. Android accepts an update only from
the same key, so **without this key no update of an installed DW4_PC is ever
possible again** (the players would have to uninstall, which deletes the app's
disc copy and saves unless they export them first). It is never another
project's key (the script refuses the ones it knows) and never in the
repository (`.gitignore` excludes `*.jks`, `*.keystore`, `*.p12`, `*.pfx`,
`*signing*.properties`, `*keystore*.properties`).

**Create it (the owner, once)**, in `cmd`:

    mkdir "%USERPROFILE%\.dw4-signing"
    "C:\Program Files\Java\jdk-17\bin\keytool.exe" -genkeypair -storetype PKCS12 -keystore "%USERPROFILE%\.dw4-signing\dw4pc-release.p12" -alias dw4pc -keyalg RSA -keysize 4096 -validity 10950 -dname "CN=DW4_PC, O=DW4_PC"

keytool asks for a password twice (at least 6 characters; a PKCS12 keystore
uses it for the key too). 10950 days are 30 years. The `-dname` is shown to
anyone who inspects the APK: no personal name is needed.

The owner created it on 19.11.2026 (PKCS12, RSA 4096, 30 years, `CN=DW4_PC,
O=DW4_PC`); its certificate is the `release:` line of
`android/release_certificate.txt` (`11909cb4...395e`), which never changes:
every APK of DW4_PC is signed with this key from 0.2.2 on.

**Write its certificate into the repository** (done for this key):

    powershell -ExecutionPolicy Bypass -File scripts\release.ps1 -ShowCertificate

asks for the password and prints `release: <64 hex digits>`; that line replaces
`release: PLACEHOLDER` in `android/release_certificate.txt`, committed (the
digest is public: every installed APK shows it). The same digest comes from
`keytool -list -v -keystore ... -alias dw4pc` (its `SHA256:` line without the
colons, in lower case).

**Back it up** before the first release, twice, offline:

1. Copy `%USERPROFILE%\.dw4-signing\dw4pc-release.p12` onto two separate
   offline media (e.g. two USB sticks kept in different places; not a cloud
   folder that syncs on its own).
2. Keep the password apart from the file (a password manager, or on paper with
   the second stick).
3. Check each copy once: `keytool -list -v -keystore <copy> -alias dw4pc` must
   print the same `SHA256:` as the original.

**The first release-signed APK on a device with a debug APK** (for players
0.2.3, the first published release with the APK: every APK before 0.2.2 was a
debug or profile test build, and the 0.2.2 draft was never published;
players who never had one install the release APK directly). Android installs
an update only when its certificate is the installed app's, so `adb install
-r` of the first release-signed APK over a debug one fails with
`INSTALL_FAILED_UPDATE_INCOMPATIBLE`. Once, on that device:

1. Back up the app's folder: `adb pull /sdcard/Android/data/org.dw4pc.game/files
   <a folder on the PC>`. It holds everything that is kept: both save slots
   and the save states (`saves/`), the offline achievements
   (`saves/profile.dat`; an old `saves/overflow.dat` of the removed Data
   Overflow mode comes along unused), `settings.ini` and `mods/` (the disc
   copy `data/dw4.iso` is 1.4 GB and can be imported again instead). A player
   without a PC uploads the save with F1 > Saves > *Cloud backup* instead,
   which keeps **slot A only**: slot B, the save states, the offline
   achievements and the settings are then lost. The app's internal folder
   (`saves/online`: the remembered login and, per account, the online card
   cache, `achievements.dat` and the online unlocks not sent yet in
   `achievements.dat.pending`) is lost with the uninstall and cannot be
   backed up from a build that is not debuggable (`run-as` needs a
   debuggable one; the owner's TEST APK is not). Log in again afterwards.
   A test build from before 0.2.3 (the game 0.47.0 or older) could never play
   on the public server, so nothing in it waits to go up: skip the online
   round. Only a later debug build (0.48.0 or newer, with the server's pins)
   that played on the public server plays online once more before the backup,
   so nothing waits to go up.
2. Put a disc image where the new first start can pick it: the original
   image, or the backed-up `data/dw4.iso`, copied to the device's `Download/`
   (`adb push <image> /sdcard/Download/`). The new app's own folder cannot
   take it before its first start (a folder `adb` makes belongs to the shell,
   below), and an extracted folder cannot be picked on Android.
3. Uninstall the debug APK: Settings > Apps > DW4_PC > Uninstall (or `adb
   uninstall org.dw4pc.game`). The app declares `hasFragileUserData`, so
   Android asks whether to keep the app's data: answer no. Kept data stays
   bound to the debug key's signature: a differently signed app does not get
   it back, and Android refuses to install one over it until it is removed;
   the backup is what carries the data over.
4. Install the release APK and start it once (the first start asks for the
   disc image: pick the one in `Download/`, which can be deleted after the
   import).
5. Put the backup back while the game is not running, then start it again:
   the files with `adb push` into the app's folder
   (`/sdcard/Android/data/org.dw4pc.game/files/...`), or the save from the
   cloud backup (F1 > Saves > *Cloud backup*, download into slot A). Leave
   out `lang/de/game.tsv`: 0.2.3 brings the German fan translation (the game
   copies it into `lang/de` at start), and a catalog of another form put back
   there (a translator's full catalog with the English column, as the one
   on the owner's Thor) is kept by the game and hides the shipped one.
   `run-as` (docs/ANDROID.md, "Putting a game.tsv on the owner's Thor") works
   only for a debug build. A file pushed into a folder the app made itself
   (`saves/`, `lang/` after the first start) is readable for it; a folder
   `adb` makes belongs to the shell and the app cannot enter it until `adb
   shell chmod 777 <folder>` (its files `666`; docs/ANDROID.md, "Mods, PNG
   texture packs and offline achievements on Android"). A file manager works
   only if it can reach `Android/data` (Android 13 hides other apps' folders
   there from most).

From then on every update is `adb install -r` (never an uninstall).

**Test signing** (`-TestSign`): the pipeline's test signs with the SDK's debug
key (`%USERPROFILE%\.android\debug.keystore`, the public password `android`);
it needs neither the release key nor its password. Every output is marked:
the folder `dist/release/<release>[-b<N>]-TEST`, the
APK `...-TESTSIGNED.apk`, `"test_signed": true` in `manifest.json` and a TEST
line at the top of the changelog. A real run refuses the debug key's
certificate, so a test-signed APK can never come out as a release.

**The version players see**: the release number names the folder, the packages
and the changelog's first line `Changelog (<the run's date>) - DW4_PC 0.2.7`,
and the game shows its own version (0.51.1: the APK's versionName, the start-up
line, the online client's version). The changelog may name both.

## 5. Parameters

| Parameter | Meaning |
| --- | --- |
| `-DryRun` | Preflight and plan only (no password asked, the key never opened) |
| `-TestSign` | Sign with the debug key, outputs marked TEST (section 4) |
| `-WithoutServerCheck` | A real run without a comparison with the server (section 2 step 2) |
| `-PlanFile FILE` | Writes the preflight's values as JSON (`dw4pc-plan/1`: release, game version, TEST or not, build number, protocols, commit, checkout, output folder) when every check passed, with `-DryRun` too; an older file of that name is removed when one fails |
| `-Keystore`, `-KeyAlias`, `-KeystorePasswordEnv` | The release key (default `%USERPROFILE%\.dw4-signing\dw4pc-release.p12` or `$env:DW4_RELEASE_KEYSTORE`, alias `dw4pc`, the password asked for) |
| `-ShowCertificate` | Print the keystore's certificate line for `android/release_certificate.txt` |
| `-Build N` | The versionCode's BUILD (a rebuild of the same game version: the folder `<release>-b<N>`; the APK keeps the release's name, which the app's update looks for, and only a `-TestSign` run's says `...-build<N>-...`; publish from that folder, not from `<release>`) |
| `-PinsFile`, `-DepsDir` | Another pins file or third-party source folder |
| `-Avd`, `-EmulatorPort`, `-Emulator`, `-EmulatorWaitMinutes` | The emulator of the det gate (default: the run starts AVD `dw4cux33` on port 5580; `-Emulator` names one started apart from the run) |
| `-Device` | A real device's det gate (the Thor: only on the owner's word) |
| `-UpdateTest`, `-UpdateSerial` | The update install test (section 3) |
| `-TestAbis arm64-v8a,x86_64` | (`-TestSign` only) The APK with x86_64 as well, for the update test on the x86_64 emulator: the AOSP x86_64 image `system-images;android-33;default;x86_64` has no ARM translation (`ro.product.cpu.abilist` is `x86_64`), so it cannot install an arm64-v8a-only APK |
| `-PreviousManifest` | The last published release's `manifest.json` (default: the newest one below this release in the checkout's own `dist/release/`; a release run fails without it, section 2 step 2) |
| `-CompareWith` | A zip or folder whose file list the new zip is compared with (default: the previous release's zip; read only) |
| `-Jobs` | Parallel compile jobs (default 4) |
| `-ReuseBuild` | Keep an existing build (test runs only) |
| `-Python` | Another Python 3 |
| `-FromGitHub`, `-GitHubFolder`, `-Gh` | Finish the release GitHub built (section 1a); the draft's files downloaded already; the GitHub CLI |
| `-AcceptOtherApk` | (`-FromGitHub`) Go on although GitHub's APK differs from the one built here |
| `-FormFile` | The model of Kuzuhamon Maid Mode (default `local/kuzuhamon.dw4form`) |

## 6. The pipeline's test runs (14.11.2026)

(On branch `feat-android-f`, before release 0.2.2's changes: the game 0.46.0
named the packages, the run made the Windows zip itself, and the protocol was
49. Round int-022's checks of the pipeline for 0.2.2: [ROUND_INT_022_NOTES](https://github.com/Dekirai/DW4_PC/blob/027be8840cf67befdf05f7c28290fd0e807b28c3/docs/ROUND_INT_022_NOTES.md).)

On `feat-android-f`, the PC at idle priority with at most 4 compile jobs, the
x86_64 emulator `dw4cux33` (AOSP `android-33;default;x86_64`, headless) with
the app's disc copy, every APK signed with the debug key (`-TestSign`); the
logs in `build/phf/` and `build/Release-0.46.0/logs/` of that worktree.

| | Run 1 (5b500a8b) | Run 2 (1ec99949) | Run 3 (2d58e7c2) |
| --- | --- | --- | --- |
| Call | `-TestSign -Build 1 -UpdateTest -Emulator emulator-5594` | `-TestSign -Build 1 -TestAbis arm64-v8a,x86_64 -UpdateTest -Emulator emulator-5594` | `-TestSign -Build 2 -TestAbis arm64-v8a,x86_64 -UpdateTest -Avd dw4cux33 -EmulatorPort 5594 -ReuseBuild -CompareWith <the hand-filled folder>` |
| Preflight | every check ok (the bump's warning) | the same | the same; previous release: run 2's manifest |
| Windows | from nothing: configure 36 s, build 384 s, ctest 80 of 80 (39 s), Python 31 tests (6 + 8 + 5 + 12); the zip 263 files, 6.3 MB | from nothing: build 285 s, ctest 80 of 80, the same zip | the build reused (56 s for the new commit), ctest 80 of 80, the same 263 files |
| Android | assembleRelease (arm64-v8a) 320 s, no download, aligned, signed (scheme v3), badging ok; 10.7 MB, 13 files | assembleRelease (both ABIs) 633 s; 22.4 MB, 15 files | 648 s; versionCode 460002 |
| det, PC | 4004f056 / 396cb219 in all four runs (20 fingerprint lines each) | the same | the same |
| det, emulator | `dw4_det` x86_64 (501 s to build): 4004f056 / 396cb219 in both runs | the same | the AVD started by the run (booted in 31 s) and stopped by it; the same |
| Identity | `DW4_PC 0.46.0, commit 5b500a8b..., online protocol 49`, `math self-test: passed` in every run; data_hash 1c693d45198dd6c1 on the PC and the emulator | the same with 1ec99949...; 1c693d45198dd6c1 | the same with 2d58e7c2...; 1c693d45198dd6c1 |
| Update test | stopped: the image runs `x86_64` only (no ARM translation), an arm64-v8a-only APK cannot install there; hence `-TestAbis` | 460000 (the emulator's debug APK, the same debug key) -> 460001: the same certificate, `firstInstallTime` kept, the app's 15 files (the disc copy, settings.ini, saves, the language packs) unchanged | 460001 -> 460002 (a release over the previous one): the same |
| Output | none (stopped before it) | `dist/release/0.46.0-b1-TEST/`: zip, APK, changelog, manifest.json, SHA256SUMS.txt | `dist/release/0.46.0-b2-TEST/`: the same; `sha256sum -c SHA256SUMS.txt` OK; the changelog's draft lists the commits since run 2 |

Afterwards the emulator got its own debug APK back (`adb install -r -d` of
the pulled `base.apk`, 460002 -> 460000: the image is debuggable): DEBUGGABLE
again, `firstInstallTime` kept, the 15 files unchanged. Besides: the save state
suite (a private copy of `work/dref/checks/st`) on run 1's `dw4_game.exe` 17 of
17 identical after loading; the zip read by Python's `zipfile`: 263 entries,
forward slashes only, every CRC right; `git merge-tree` of the branch with
main b98f9c88, int-i1b, feat-android-cux 1abaadb3 (its profile build type and
the same `dw4.abis` block), feat-android-cdet, feat-remaster and feat-l10n: no
conflict.

The comparison of the zip with a player's hand-filled folder (run 3's
`-CompareWith`) found no file in common. A comparison's lists stay in the
build's `logs/compare.txt`; the manifest keeps only the counts (a player's
folder names their accounts).

What the test runs found in the script (fixed on the branch): `start /b /wait`
does not pass a step's exit code on (a wrapper writes it into a file); a tool
waited on the run's stdin (closed now); PowerShell's comma binds tighter than
`+` (the det build's step lines); an emulator started from the run inherited
its output pipe and kept the run waiting (it starts through ShellExecute now);
a stopped run's zip in the staging folder; Windows PowerShell's byte order
mark in manifest.json and CR line ends in SHA256SUMS.txt; apksigner's v4
`.idsig` next to the APK. The last two changes (the comparison's lists out of
the manifest, the changelog's final line end) came after run 3 and were run on
their own against run 2's zip and the folder.
