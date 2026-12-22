# Digimon World 4 PC

A native Windows port of **Digimon World 4** (GameCube, USA). It plays the game
from your own disc image, without an emulator, and adds widescreen, high frame
rates, modern controllers, fast loading, GameCube save import and an online
world.

**[Download the latest release](https://github.com/Dekirai/DW4_PC/releases)** ·
[Player guide](docs/PLAYER_GUIDE.md) ·
[Troubleshooting](#troubleshooting-and-faq) ·
[Report a problem](#reporting-problems) ·
[Building from source](#building-from-source) ·
[Discord](https://discord.gg/Ge6Csp2qrq)

**Community:** the official Discord server for Digimon World 4 PC is
**[discord.gg/Ge6Csp2qrq](https://discord.gg/Ge6Csp2qrq)**.

> [!IMPORTANT]
> You need your own copy of the game: the USA disc (game ID `GDJEB2`). This
> project contains no game data and does not help you get it.

**Contents:** [Status](#status) · [Highlights](#highlights) ·
[What you need](#what-you-need) ·
[Download, install and update](#download-install-and-update) ·
[First start](#first-start) · [Playing online](#playing-online) ·
[Troubleshooting](#troubleshooting-and-faq) ·
[Reporting problems](#reporting-problems) ·
[Building from source](#building-from-source) ·
[Documentation](#documentation) · [Legal](#legal) ·
[Credits](#credits-and-third-party-software)

## Status

The game is playable from a new game to the ending, alone or with up to four
players on one PC. Automated story runs play it through (also without any
cheats), and scenes are compared frame by frame with the original running in
Dolphin. It is **not yet a complete 1:1 reconstruction**: smaller parts of the
original engine are still missing, so you may meet differences or bugs (please
[report them](#reporting-problems)). Online play has its own
[known limits](docs/PLAYER_GUIDE.md#known-limits); developers find the plan in
the [roadmap](https://github.com/Dekirai/DW4_PC/blob/main/docs/ROADMAP.md).

Windows and, since release 0.2.3, Android: the APK is made for the AYN Thor
handheld (Android 13; other Android devices may work but are not supported).
It plays the same game with the same saves, online, LAN and the cloud backup
together with PCs ([Android](#android-ayn-thor) below).

## Highlights

- **The whole game, rebuilt as native PC code:** the story, every area and
  dungeon, the quests, the six boss stages and the ending, with the Normal,
  Hard and Very Hard difficulties unlocked as in the original.
- **Local co-op for 1-4 players**, one controller each (player 1 can also use
  the keyboard).
- **PC presentation:** borderless fullscreen, widescreen, a resizable window,
  anti-aliasing, smooth motion on high refresh rate screens (the game still
  runs at 60 updates per second), better texture filtering, sharpening and
  sharper shadows. One click for the *Original* or a *Modernized* look.
- **Fast loading** (optional): the loading between stages drops from 7-15
  seconds to about a quarter of a second (the fades and scenes stay).
- **Your saves:** the save file is byte-identical to Dolphin's, GameCube saves
  (Dolphin, GCMM, Swiss, GameShark, Action Replay / MaxDrive, memory card
  images) import in the menu, and offline play has four save state slots.
- **Controllers:** Xbox, DualSense, DualShock 4, Switch Pro, Switch 2 Pro
  (USB), Wii U Pro and original GameCube controllers through an adapter, each
  with matching button pictures; every control can be rebound.
- **Online:** an online world on the project's own server, up to four players
  per instance; also direct play over LAN.
- **German:** the project's own German fan translation of the game text comes
  with the game (F1 > Settings > *Language* > *Deutsch (Fan-Übersetzung)*);
  players with different languages play together. Owners of the European
  PlayStation 2 disc can import its official German, Spanish and Italian
  text from their own disc image (*Import from a PS2 PAL disc...*,
  [L10N_PS2.md](https://github.com/Dekirai/DW4_PC/blob/main/docs/L10N_PS2.md)
  section 8).
- **Optional extras:** a randomizer (enemies, item drops, dungeon entrances;
  online a setting of the instance's host, for now without item drops),
  rebalancing and cheats (not in the online world), 117 achievements, Discord
  Rich Presence, name tags, texture packs and content mods.

## What you need

| Requirement | Details |
| --- | --- |
| **Game** | Digimon World 4, USA disc (`GDJEB2`, revision 0), from a disc you own: an `.iso` / `.gcm` image, a Dolphin `.rvz` image or a folder extracted with Dolphin. Disc images of other regions or revisions are refused; an extracted folder must come from the USA disc as well. |
| **System** | 64-bit Windows (developed and tested on Windows 11). Nothing else to install: no Visual C++ runtime, no .NET. Or the AYN Thor (Android 13 or newer, 64-bit ARM, OpenGL ES 3.0) with the APK. |
| **Graphics** | A graphics card and driver with OpenGL 3.3. |
| **Disk space** | About 15 MB. An `.rvz` image is converted once into a full disc image next to the program: about 1.4 GB more. |
| **Online play** | An internet connection and a free account (made in the game). The game computes the original's math itself on every machine, so the CPU no longer matters; it checks that math once at start-up, and if the check fails on a PC the game says so after you log in. Offline play is not affected. |

## Download, install and update

1. Open the **[Releases page](https://github.com/Dekirai/DW4_PC/releases)**
   and, under *Assets* of the newest release, download
   `DW4_PC-<version>-windows-x64.zip`. Not *Source code*: that is the code,
   not the game.
2. Extract it into a folder of its own that you can write to, for example
   `C:\Games\DW4_PC`. Not into `C:\Program Files`: the game keeps its
   settings, saves and logs in its own folder.
3. Start **`DW4_PC.exe`**. Windows may show *Windows protected your PC*: the
   program is not code-signed. Choose *More info* > *Run anyway*.

### Updating

Install 0.2.9 once by hand if you are on 0.2.8 or earlier. From 0.2.9,
the installed Windows game checks this repository's latest stable release
at startup and downloads a newer build in the background. Quit normally
to install it. Start the game again to use the update. The previous files
are kept under `.dw4-update/previous-<version>`. If that folder is already
there, the next update leaves it as it is and uses
`previous-<version>-2`, `-3` and so on. The game never deletes these
folders; you can, once you need nothing from them. To disable this or check
again, open **F1 → Settings → Updates**.

0.2.9 and 0.2.10 cannot update while a `previous-` folder with their own
number is there: they announce the same update at every start. Move that
folder out of `.dw4-update`, or update by hand once.

For a manual update, extract the new zip into the same folder and replace the files. Your
`settings.ini`, `saves\`, `mods\` and `data\` (the languages imported from
your PS2 disc among it) are not in the zip and stay. The zip's
`lang\de\game.tsv` (the German fan translation) replaces a `game.tsv` of your
own there: copy yours elsewhere first. When the online server needs a newer
version, the game says *Update required*.

### Uninstalling

Back up `saves\`, then delete the folder.

### Android (AYN Thor)

1. Under *Assets* of the same release, download
   `DW4_PC-<version>-android-arm64.apk` onto the Thor (or copy it there from
   a PC) and open it; Android asks once to allow installing apps from that
   source (the browser or the file manager). Or from a PC with USB debugging:
   `adb install DW4_PC-<version>-android-arm64.apk`.
2. Start *DW4_PC*. The first start asks for the disc image (`.iso`, `.gcm` or
   `.rvz`; an extracted folder cannot be picked on Android) and copies it into
   the app's own folder (about 1.4 GB: keep that much free); the image you
   picked can be deleted afterwards. Saves and `settings.ini` live in
   `Android/data/org.dw4pc.game/files` of the device's storage.
3. Play with the Thor's controller; the *Back* button (or a tap on the menu
   button right of the picture, or in the top right corner) opens the F1 menu.

From 0.2.9 the app checks for updates on startup. Android asks you to
approve installation at the title screen. On the first update, allow this
app to install packages when Android asks. The switch and **Check now**
are under **General → Updates**.

For a manual update, install the newer APK over the installed one (open it, or `adb
install -r`). Android keeps the app's data: the disc copy, the saves and the
settings stay. Never uninstall to update: uninstalling deletes the app's
folder with the disc copy and the saves.

**Once, if you had a test build** of the Android version (an APK from before
0.2.3: those were signed with a debug key, so Android refuses to install the
release over them, and uninstalling deletes the app's folder):

1. Copy the app's folder to a PC: `adb pull
   /sdcard/Android/data/org.dw4pc.game/files`. That keeps everything: both
   save slots and the save states (`saves/`), the offline achievements
   (`saves/profile.dat`; an old `saves/overflow.dat` of the removed Data
   Overflow mode comes along unused),
   `settings.ini` and `mods/`. F1 > Saves > *Cloud backup* keeps **slot A
   only**: without a PC it saves that much, and the rest is lost. There is
   no online round to play first: no test build could ever play on the
   online server, so no online unlock or save of it waits to go up.
2. Keep a disc image on the Thor for the new first start (your original
   image, or the pulled `data/dw4.iso`, copied to `Download/`).
3. Uninstall the test build and answer *no* when Android asks whether to
   keep the app's data.
4. Install the release APK and start it once (it imports the disc again).
5. Put the files back
   ([RELEASE.md](https://github.com/Dekirai/DW4_PC/blob/main/docs/RELEASE.md)
   section 4; not `lang/de/game.tsv`: 0.2.3 brings the German translation),
   or download slot A from the cloud backup. Then log in to the online
   account again: the remembered login does not survive the uninstall.

## First start

**Game data.** The first start asks for a *Disc image...* (`.iso`, `.gcm` or
`.rvz`) or an *Extracted folder...* (Dolphin: right-click the game >
*Properties > Filesystem > Extract Entire Disc*), checks it and remembers it
in `settings.ini`. An `.rvz` is converted once into `data\<name>.iso` next to
the program; the game then uses that ISO. WIA, CISO and NKit images must be
converted to ISO or RVZ in Dolphin first (right-click > *Convert File...*).

**The log.** The game opens no console window: it writes what it found and
the reason when something stops it to `saves\game.log` next to the program.

**Controls.** Keyboard and controllers work right away; F1 > *Controls*
rebinds everything (up to three inputs per control).

| Game button | Keyboard | Controller |
| --- | --- | --- |
| Walk (main stick) | W A S D | Left stick |
| D-pad (menus, quick panel cursor) | Arrow keys | D-pad |
| C-stick (quick panel cursor) | Keypad 8 4 2 6 | Right stick |
| A (talk, confirm) | Enter, Space, K | South (A on Nintendo controllers) |
| B (cancel) | Backspace, L | East (B on Nintendo controllers) |
| X (jump) | J | West |
| Y | I | North |
| START | Esc, Tab | Start |
| L (disk panel) | Q | Left trigger or left shoulder |
| R (technique panel) | E | Right trigger |
| Z | Z | Right shoulder |

**F1** (or the controller's View, Back, Share, Create or − button) opens the
menu, **F11** switches fullscreen, **F5** / **F9** save and load save state 1.
Player 1 plays on the keyboard and the first controller, controllers 2-4 are
players 2-4. Holding B, X and START on a controller for more than three
seconds resets the game, as on the GameCube.

**The F1 menu** changes settings while you play and saves them in
`settings.ini`. F1 > *Settings* > *Preset*: *Original* is the GameCube's look
and timing; *Modernized* turns on widescreen, smooth motion, anti-aliasing,
fast loading and the sharper graphics options and skips the intro.

**Saves.** The game saves as on the GameCube, in the save room onto the
memory card in slot A or B. Slot A is `saves\savedata.dat` next to the
program (slot B `saves\savedata_b.dat`, the previous version is kept as
`.bak`). It holds exactly the bytes of Dolphin's `B2-GDJE-NDMWSaveData.gci`,
so renaming it moves a save between the two. To bring a GameCube save over,
use **F1 > Saves** (`.gci`, `.gcs`, `.sav`, card images `.raw` / `.gcp`, GCI
folders): you see each saved character (save box) first, and your current
save is backed up.

All settings, controllers, saves and features in detail:
**[player guide](docs/PLAYER_GUIDE.md)**.

## Playing online

The title screen has a third entry, **Online**. The released game already
knows the project's server: nothing to set up, no port to open (all traffic
goes through the server).

- **Account:** register in the game (or on the server's website). Keep the
  **recovery code** you are shown once: it is the only way back in if you
  forget the password. An e-mail address is optional; password resets by
  e-mail are not offered yet.
- **Online character:** it starts from zero and is saved on the server. Your
  local save is not used online, and nothing comes back into it.
- **The world:** *Play* takes you to your own lobby on your own story. Leaving
  it puts you into an *instance* of that area: a running one you may join, or
  a new one you host (*Public*, *Friends* or *Private*). Up to four players
  share an instance; it plays its host's story, and everyone keeps their own
  EXP, items and Bits.
- **Playing with a friend:** add each other as friends on the server's
  website, then take a gate into the area where your friend plays: the game
  lists their instance when you arrive (unless it is *Private*). Or take the
  same gate at about the same time (neither of you on *Private*: *Private*
  never lands you in anyone else's instance, not even a friend's). Joining a
  friend directly from the list comes later
  ([known limits](docs/PLAYER_GUIDE.md#known-limits)).
- **The server's website** (its address is in the notes of each release on
  the [Releases page](https://github.com/Dekirai/DW4_PC/releases)) keeps your
  friends list, blocked players, profile and online achievements, and has a
  privacy page about what the server stores. In the game, **Online > Friends**
  uses the same list. Send and answer requests, see who is online and invite
  friends to your party while playing.
- **Cloud backup:** F1 > Saves > *Cloud backup* keeps a copy of your local
  save on the server.
- When the server needs a newer game version, the game says *Update
  required*: download the newest release.

**LAN / direct play** needs no server and no account: start
`DW4_PC.exe --host --players 2` on one PC and
`DW4_PC.exe --join <host's IP address>` on the others, up to four PCs (type
the command in a Command Prompt opened in the game folder, or add the options
to a shortcut's target). The host allows the program in the Windows Firewall
and, for guests outside the local network, opens port 52040 on the router.

More: [player guide, online play](docs/PLAYER_GUIDE.md#online-play).

## Troubleshooting and FAQ

<details>
<summary><b>"This disc is ..., not Digimon World 4 USA" or "not a GameCube disc image"</b></summary>

Only the USA disc (`GDJEB2`, revision 0) works. Convert WIA, CISO and NKit
images to ISO or RVZ in Dolphin (right-click > *Convert File...*); an RVZ
with bzip2 or LZMA compression must be converted again with Zstandard
(Dolphin's default) or to ISO. If the path in the message is where your image
used to be, see the next question.
</details>

<details>
<summary><b>"This is not a GameCube disc image the runtime can read" after I moved or deleted my disc image</b></summary>

The game remembers the path from the first start. Correct `path=` under
`[data]` in `settings.ini` next to the program, or delete that line: the game
then asks for the game data again. The same happens after moving an extracted
folder. With an `.rvz` the game uses the converted `data\<name>.iso`, so do
not delete that file.
</details>

<details>
<summary><b>"Windows protected your PC" or my antivirus blocks DW4_PC.exe</b></summary>

The program is not code-signed, so Windows does not know it yet. Choose
*More info* > *Run anyway*. Download the game only from the
[Releases page](https://github.com/Dekirai/DW4_PC/releases); if your
antivirus program still quarantines that file, [report it](#reporting-problems).
</details>

<details>
<summary><b>The game does not start: an error box about OpenGL or the window</b></summary>

The game needs OpenGL 3.3: install the current driver for your graphics card.
</details>

<details>
<summary><b>My controller does nothing</b></summary>

F1 > *Controls* lists the controllers the game sees and says what is wrong,
for example a GameCube adapter in Wii U mode without its WinUSB driver
(install it with Zadig, as for Dolphin) or another program such as Steam
holding a Switch 2 Pro Controller (which plays only over a USB-C data cable).
Each start writes `saves\controllers.log`; attach it to your
[report](#reporting-problems). Details:
[controllers](docs/PLAYER_GUIDE.md#controllers-and-button-pictures).
</details>

<details>
<summary><b>Online: "does not answer", "maintenance", "Update required", "cannot play online"</b></summary>

- *The server does not answer*: check your connection, then *Try again*.
- *The server is in maintenance*: try again later.
- *Update required*: download the newest release.
- *This PC cannot play online*: the game's math self-test failed on this PC
  (the message names the check): it would not compute exactly like the other
  players' machines, so a session with them would part. Offline play works;
  please [report](#reporting-problems) it with the check's name.
- *Online play is not available in this build yet*: a build made from the
  source code (without the server's certificate pins); use a release.

When online play lags, attach `saves\online.log` to your
[report](#reporting-problems) (F1 > *Online* has *Copy path* and *Open
folder*; it holds no password or token). Forgot the password? Use *Forgot the
password?* with your recovery code.
</details>

<details>
<summary><b>How do I reset all settings?</b></summary>

Close the game and delete `settings.ini` next to the program. The next start
uses the defaults and asks for the game data again; your saves stay.
</details>

## Reporting problems

Bugs and questions go to the
**[Issues page](https://github.com/Dekirai/DW4_PC/issues)**. Say what you did
and what happened, and attach the log that fits: `saves\controllers.log` for
controllers, `saves\online.log` for online play, else `saves\game.log` (after
a restart, the start before is in `saves\game.previous.log`). When the game
closed on an error, the next start names a crash report in the game's `crash`
folder (on Android `Android/data/org.dw4pc.game/files/crash`): attach that file
too. Never post your password or recovery code, and no game files.

To talk with other players, find people to play online with or ask a quick
question, join the official
**[Digimon World 4 PC Discord server](https://discord.gg/Ge6Csp2qrq)**.

## Building from source

Windows x64 with Visual Studio (*Desktop development with C++*); the first
configure downloads the pinned libraries.

```bat
powershell -ExecutionPolicy Bypass -File scripts\build.ps1 -Jobs 4
```

This builds `build\Release` and runs the tests; `-Package` installs a
ready-to-copy folder in the release layout into `dist\DW4_PC`, removing what an
earlier `-Package` put there that the layout no longer has
(`scripts\package_windows.ps1` makes the release zip). Self-built games play
offline and over LAN but cannot connect to the online server. Everything else:
[docs/DEVELOPMENT.md](https://github.com/Dekirai/DW4_PC/blob/main/docs/DEVELOPMENT.md).

A release (the Windows zip and the Android APK from one clean commit, with the
det gates, the package checks and the signed APK) is made by
`scripts\release.ps1`; the commands, the procedure and the release key:
[RELEASE.md](https://github.com/Dekirai/DW4_PC/blob/main/docs/RELEASE.md).

**Contributing:** read
[DEVELOPMENT.md](https://github.com/Dekirai/DW4_PC/blob/main/docs/DEVELOPMENT.md)
first; the project's rules (English everywhere, no game data in Git, no GitHub
Actions, local validation) are in
[AGENTS.md](https://github.com/Dekirai/DW4_PC/blob/main/AGENTS.md).

The online server is a separate project that is not public; this repository
holds everything needed to build the game and play it offline and over LAN.

## Documentation

| Document | For |
| --- | --- |
| [PLAYER_GUIDE.md](docs/PLAYER_GUIDE.md) | Players: settings, controls, controllers, saves, randomizer, achievements, online, mods, texture packs, command line |
| [DEVELOPMENT.md](https://github.com/Dekirai/DW4_PC/blob/main/docs/DEVELOPMENT.md) | Developers: how the port works, building, tests, test runs, the online client |
| [ROADMAP.md](https://github.com/Dekirai/DW4_PC/blob/main/docs/ROADMAP.md) | For developers: the acceptance gates and the plan |
| [SAVES.md](https://github.com/Dekirai/DW4_PC/blob/main/docs/SAVES.md) | The save files and the GameCube save import in depth |
| [TEXTURES.md](https://github.com/Dekirai/DW4_PC/blob/main/docs/TEXTURES.md) | Textures, graphics options, the texture pack format |
| [ARCHITECTURE.md](https://github.com/Dekirai/DW4_PC/blob/main/docs/ARCHITECTURE.md) | The engine's design |

## Legal

- **License:** the project's own code is MIT licensed ([LICENSE](LICENSE)).
  Adapted code and the libraries the program uses keep their own licenses
  ([THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)). The MIT license covers
  this project's code only, not Digimon World 4 or its content.
- **No game data:** this repository and its releases contain no game data and
  no part of the original program (no executable bytes, no disassembly, no
  disc files, pictures or sounds); the engine is new C++ source written to
  behave like the original. You supply your own copy of the game. One file is
  derived from the game's text: the German fan translation
  (`data/lang/de/game.tsv`, in the packages `lang/de/game.tsv`), the
  project's own German translation of the game's lines. It is not Bandai's
  German text and holds no English game text (only a hash of each English
  line, to match it). Please do not share disc images, extracted game files,
  texture dumps or texture packs made from the game.
- **Not affiliated:** this is an unofficial fan project, not affiliated with,
  endorsed or sponsored by Bandai Namco, Toei Animation, Nintendo or any other
  rights holder. Digimon and Digimon World 4 are trademarks of their
  respective owners. Other product names (GameCube, Wii U, Nintendo Switch,
  Xbox, PlayStation, DualSense, DualShock, Discord, Dolphin, AYN Thor) belong
  to their owners and are named only to describe compatibility.

## Credits and third-party software

Built with [SDL](https://github.com/libsdl-org/SDL),
[Dear ImGui](https://github.com/ocornut/imgui),
[pl_mpeg](https://github.com/phoboslab/pl_mpeg),
[stb](https://github.com/nothings/stb) and
[Zstandard](https://github.com/facebook/zstd); the animation decoder adapts
[enbrip](https://github.com/korenkonder/enbrip) and the Switch 2 Pro
Controller support adapts SDL's own driver. Research references include
[ivanno4317/dw4-gc](https://github.com/ivanno4317/dw4-gc), mateon1's IGB notes
and Dolphin's GameCube format code. Pins, licenses and provenance:
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md); the license texts ship in
`licenses\` next to the program.
