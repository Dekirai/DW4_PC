# Digimon World 4 PC

A native Windows port of **Digimon World 4** (GameCube, USA). It plays the game
from your own disc image, without an emulator, and adds widescreen, high frame
rates, modern controllers, fast loading, GameCube save import and an online
world. An Android version runs on the AYN Thor handheld.

**[Download the latest release](https://github.com/Dekirai/DW4_PC/releases)** ·
[Player guide](docs/PLAYER_GUIDE.md) ·
[Troubleshooting](docs/PLAYER_GUIDE.md#troubleshooting) ·
[Report a problem](#reporting-problems) ·
[Discord](https://discord.gg/Ge6Csp2qrq)

> [!IMPORTANT]
> You need your own copy of the game: the USA disc (game ID `GDJEB2`). This
> project contains no game data and does not help you get it.

You can play from a new game to the ending, alone or with up to four players.
It is not yet a complete 1:1 reconstruction, so you may meet differences or
bugs. Please [report them](#reporting-problems).

## What you get

- **The whole game as a native program:** story, dungeons, quests and all
  three difficulties, with one to four players on one PC.
- **A better picture:** widescreen, borderless fullscreen, anti-aliasing and
  smooth motion on fast displays, or the *Original* look with one click.
- **Fast loading:** about a quarter of a second instead of 7 to 15 seconds.
- **Your saves:** GameCube saves can be imported, and there are four save
  states offline.
- **Your controller:** Xbox, PlayStation, Switch, Wii U and GameCube
  controllers, each with its own button pictures.
- **An online world** with parties, chat and friends, and direct play over LAN.
- **German:** a fan translation comes with the game. If you own the European
  PlayStation 2 disc, you can import its German, Spanish or Italian text.
- **Extras:** the Digimon Lexicon, results after every boss, fast travel in the
  lobby, a randomizer, 117 achievements, cheats offline, texture packs and mods.

## What you need

- **The game:** Digimon World 4, USA (`GDJEB2`, revision 0), from a disc you
  own, as an `.iso`, `.gcm` or Dolphin `.rvz` image or as a folder extracted
  with Dolphin.
- **A PC** with 64-bit Windows and a graphics card with OpenGL 3.3. Or an AYN
  Thor with Android 13 or newer; other Android devices are not supported.
- **Disk space:** about 15 MB. An `.rvz` image and the Android version need
  about 1.4 GB more for a full copy of the disc.

## Install and play

1. Open the [Releases page](https://github.com/Dekirai/DW4_PC/releases). Under
   *Assets* of the newest release, download
   `DW4_PC-<version>-windows-x64.zip` (not *Source code*).
2. Extract it into a folder of its own, for example `C:\Games\DW4_PC`. Do not
   use `C:\Program Files`: the game keeps its saves and settings in its folder.
   ([Is my download the real one?](docs/PLAYER_GUIDE.md#installing-and-updating))
3. Start `DW4_PC.exe`. If Windows says that it protected your PC, choose *More
   info* > *Run anyway*: the program is not code-signed.
4. Choose your disc image or your extracted folder. The game remembers it.

**Controls.** Keyboard and controllers work right away. You walk with W A S D,
confirm with Enter, go back with Backspace and jump with J.
[All controls](docs/PLAYER_GUIDE.md#controls)

**F1** (View, Back, Share or − on a controller) opens the menu with every
setting. **F11** switches fullscreen.

**Saving** is automatic online. Offline and on LAN, use the save room. Your local save is
`saves\savedata.dat` in the game's folder. To bring a GameCube save over, open
F1 > *Saves*.

**Updates.** The game looks for a new release when it starts, downloads it and
installs it when you quit. Your saves and settings stay. If you still have
0.2.8 or older, extract the new zip over the old folder once.
[More about updates](docs/PLAYER_GUIDE.md#installing-and-updating)

**Android (AYN Thor).** Download `DW4_PC-<version>-android-arm64.apk` from the
same page and open it on the device. Never uninstall the app to update it: that
deletes your saves. [More about Android](docs/PLAYER_GUIDE.md#android-ayn-thor)

**Updating to 0.6.0.** Everyone playing online or on LAN needs this update.
Install it on every device before starting a group. See [timed challenges](docs/TIMED_RUNS.md)
and [Ultimate](docs/ULTIMATE.md) for the new modes. On Windows x64 you can try **Rollback
(experimental)** under **F1 > Settings > Players > Online**. Restart the
game after changing it. The option starts off.

## Playing online

Choose **Online** on the title screen and make an account. There is nothing to
set up and no port to open. Write down the **recovery code** you are shown: it
is the only way back in if you forget your password.

- Your online character starts from zero and is kept on the server. Your local
  save is not touched.
- You start in your own lobby. When you leave it, you host a new instance or
  join a running one, with up to four players.
- To play with a friend, form a party in F1 > *Online* and use **Join** there.

[Everything about online play](docs/PLAYER_GUIDE.md#online-play) ·
[LAN without a server](docs/PLAYER_GUIDE.md#lan-and-direct-play)

## Reporting problems

Look at [Troubleshooting](docs/PLAYER_GUIDE.md#troubleshooting) first. Then use
the [Issues page](https://github.com/Dekirai/DW4_PC/issues) or ask on
[Discord](https://discord.gg/Ge6Csp2qrq). Say what you did and what happened,
and attach the log that fits:

- `saves\game.log`, or `saves\game.previous.log` after a restart
- `saves\online.log` for online play, `saves\controllers.log` for controllers
- after a crash, the newest report in the `crash` folder

Never post your password, your recovery code or files of the game.

## For developers

[DEVELOPMENT.md](https://github.com/Dekirai/DW4_PC/blob/main/docs/DEVELOPMENT.md)
says how the port works, how to build it and what a contribution has to keep
to. The other documents lie in
[docs](https://github.com/Dekirai/DW4_PC/tree/main/docs). The online server is
a separate project that is not public. This repository holds everything needed
to build the game and play it offline and over LAN.

## Legal and credits

The project's own code is under the [MIT license](LICENSE), which does not
cover Digimon World 4 or its content. The repository and the releases contain no
game data and no part of the original program. The one file derived from the
game's text is the project's own German translation (`lang/de/game.tsv`). Please
do not share disc images, extracted game files or texture packs made from the
game.

This is an unofficial fan project. It is not affiliated with, endorsed or
sponsored by Bandai Namco, Toei Animation, Nintendo or any other rights holder.
All trademarks belong to their owners and are named only to describe
compatibility.

Built with SDL, Dear ImGui, pl_mpeg, stb, Zstandard and code adapted from
enbrip. Everything used, with its licenses, is in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
