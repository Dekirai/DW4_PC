# Player guide

Everything about playing Digimon World 4 PC in detail. For a quick start
(download and first start) see the [README](../README.md).

The release's program is `DW4_PC.exe`. A build made from the source code
calls the same program `dw4_game.exe`; the command lines below use
`DW4_PC.exe`.

**SteamVR on Windows is experimental.** It has only been tested on Meta
Quest 2 via Virtual Desktop. Set up your game once, start SteamVR and hold
Shift while opening `DW4_PC.exe`. A shortcut with `--vr` works too. VR uses
your normal account and saves. Press A at the title, hold the right stick
button to open F1 and select **Display > VR comfort**. Press F8 to centre
your view. Start the game normally to return to the monitor.

**Android.** Since release 0.2.3 the same game runs on the AYN Thor as an APK
([installing and updating it](#android-ayn-thor)). Its files
(`settings.ini`, `saves/`, `lang/`, `mods/` and the imported disc copy
`data/dw4.iso`) are in `Android/data/org.dw4pc.game/files`. The *Back* button
or the touch menu button opens the F1 menu, which on Android is a console
style menu with the same settings, minus what only a PC has (window sizes,
fullscreen, the keyboard bindings, Discord, the USB adapters, the command
line). The GameCube save import is F1 > Saves > *Import a GameCube save*
there: *Choose a file...* opens Android's file picker (a file in Download, on
a memory card or a USB stick), then the boxes go as on the PC.
Online play, LAN games and the cloud backup work as on the PC, together with
PCs. An Android test build from before 0.2.3 (signed with a debug key) cannot
be updated to the release: its owner moves to the release APK once, with a
backup of the app's folder and an uninstall ("Once, if you had a test build"
in [Android](#android-ayn-thor)); every later release installs over it.

## Contents

- [Installing and updating](#installing-and-updating)
- [Game data](#game-data)
- [Files next to the program](#files-next-to-the-program)
- [The F1 menu](#the-f1-menu)
- [Display and graphics](#display-and-graphics)
- [Fast loading](#fast-loading)
- [Controls](#controls)
- [Controllers and button pictures](#controllers-and-button-pictures)
- [Play options](#play-options)
- [Gestures](#gestures)
- [The START menu: loadout and discards](#the-start-menu-loadout-and-discards)
- [The Appraisal Keeper: weapon fusion and loot boxes](#the-appraisal-keeper-weapon-fusion-and-loot-boxes)
- [The X-Data shop: raising values](#the-x-data-shop-raising-values)
- [Saves](#saves)
- [Ultimate difficulty](#ultimate-difficulty)
- [Boss Rush and the weekly challenge](#boss-rush-and-the-weekly-challenge)
- [Randomizer, rebalancing and cheats](#randomizer-rebalancing-and-cheats)
- [Results after a boss](#results-after-a-boss)
- [Achievements](#achievements)
- [Digimon Lexicon](#digimon-lexicon)
- [Name tags](#name-tags)
- [Discord Rich Presence](#discord-rich-presence)
- [Online play](#online-play)
  - [Online Randomizer characters](#online-randomizer-characters)
  - [Discord booster looks](#discord-booster-looks)
- [LAN and direct play](#lan-and-direct-play)
- [Content mods](#content-mods)
- [Texture packs](#texture-packs)
- [Troubleshooting](#troubleshooting)
- [Command line](#command-line)
- [settings.ini reference](#settingsini-reference)

## Installing and updating

The [README](../README.md#install-and-play) says how to install the game on
Windows. The game needs no other program: no Visual C++ runtime and no .NET.

**Updates on Windows.** From 0.2.9 the installed game checks the project's
latest release at startup and downloads a newer one in the background. Quit
normally to install it, and start the game again to use it. The previous files
are kept under `.dw4-update/previous-<version>`. If that folder is already
there, the next update leaves it as it is and uses `previous-<version>-2`,
`-3` and so on. The game never deletes these folders; you can, once you need
nothing from them. To switch this off or to check again, open
**F1 → Settings → Updates**.

0.2.9 and 0.2.10 cannot update while a `previous-` folder with their own
number is there: they announce the same update at every start. Move that
folder out of `.dw4-update`, or update by hand once.

**By hand.** Extract the new zip into the same folder and replace the files.
Whoever is on 0.2.8 or earlier does this once. Your `settings.ini`, `saves\`,
`mods\` and `data\` (the languages imported from your PS2 disc among it) are
not in the zip and stay. The zip's `lang\de\game.tsv` (the German fan
translation) replaces a `game.tsv` of your own there: copy yours elsewhere
first. When the online server needs a newer version, the game says *Update
required*.

**Kuzuhamon MM's model** is included in the Windows and Android
programs built locally for release. If a release instead lists
`kuzuhamon.dw4form` among its *Assets*, the Windows game downloads that file
once and keeps it beside `DW4_PC.exe`. If updates are off, download it from
that same release and put it there yourself. Until the model is available,
she looks like Agumon. The Android version includes the model in either case.

**Uninstalling.** Back up `saves\`, then delete the folder.

**Is my download the real one?** When the release's text ends with *Built by
GitHub from commit ...*, GitHub made the program from the public code, and you can
check that your file is that one:

1. Open a command prompt in the folder of the zip and enter
   `certutil -hashfile DW4_PC-<version>-windows-x64.zip SHA256`.
2. Open the link at the end of the release's text. The page lists the SHA-256 of
   the files GitHub built. The long number must be the same.

[RELEASE.md](RELEASE.md#how-a-player-checks-a-download) has a stricter check and
the one for Android.

### Android (AYN Thor)

The APK is made for the AYN Thor (Android 13 or newer, 64-bit ARM, OpenGL ES
3.0). Other Android devices may work but are not supported.

1. Under *Assets* of the release, download
   `DW4_PC-<version>-android-arm64.apk` onto the Thor (or copy it there from
   a PC) and open it; Android asks once to allow installing apps from that
   source (the browser or the file manager). Or from a PC with USB debugging:
   `adb install DW4_PC-<version>-android-arm64.apk`.
2. Start *DW4_PC*. The first start asks for the disc image (`.iso`, `.gcm` or
   `.rvz`; an extracted folder cannot be picked on Android) and copies it into
   the app's own folder (about 1.4 GB: keep that much free); the image you
   picked can be deleted afterwards. Saves and `settings.ini` live in
   `Android/data/org.dw4pc.game/files` of the device's storage.
3. Tap **Start** at the title screen. Without a controller, the on-screen
   pad appears automatically. Use the left stick to move, the right stick
   to look around in third person and the D-pad to select menu entries.
   Tap **A** to confirm and **B** to cancel. Hold several buttons at once
   to move while attacking or blocking.
4. Tap **Pad** to show or hide the controls, including when a controller
   is connected. In an online game, tap **Chat** to type using the Android
   keyboard. Press Enter to send. Back or the menu icon opens the F1 menu
   during play.

**Updates.** From 0.2.9 the app checks for updates on startup. Android asks you
to approve the installation at the title screen. On the first update, allow
this app to install packages when Android asks. The switch and **Check now**
are under **General → Updates**.

To update by hand, install the newer APK over the installed one (open it, or
`adb install -r`). Android keeps the app's data: the disc copy, the saves and
the settings stay. Never uninstall to update: uninstalling deletes the app's
folder with the disc copy and the saves.

**Once, if you had a test build** of the Android version (an APK from before
0.2.3: those were signed with a debug key, so Android refuses to install the
release over them, and uninstalling deletes the app's folder):

1. Copy the app's folder to a PC: `adb pull
   /sdcard/Android/data/org.dw4pc.game/files`. That keeps everything: both
   save slots and the save states (`saves/`), the offline achievements
   (`saves/profile.dat`; an old `saves/overflow.dat` of the removed Data
   Overflow mode comes along unused), `settings.ini` and `mods/`. F1 > Saves >
   *Cloud backup* keeps **slot A only**: without a PC it saves that much, and
   the rest is lost.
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

## Game data

The game reads the USA disc (`GDJEB2`, revision 0) straight from an
uncompressed disc image (`.iso` / `.gcm`) or from a Dolphin extraction
(*Properties > Filesystem > Extract Entire Disc*). Other discs are refused
("This disc is ..., not Digimon World 4 USA (GDJEB2, revision 0)").

- **First start:** a dialog asks for a *Disc image...* or an *Extracted
  folder...*, checks the choice and keeps it in `settings.ini`. A wrong choice
  shows the reason and asks again; *Cancel* quits.
- **RVZ:** Dolphin's RVZ images (Zstandard or uncompressed, GameCube only) are
  converted once into `data/<name>.iso` next to the program (a few seconds,
  bit-identical to the original disc; a progress window shows it, closing it
  cancels). The game then uses that ISO. An RVZ with bzip2 or LZMA
  compression has to be converted again in Dolphin, with Zstandard (the
  default) or to ISO. `DW4_PC.exe --convert-rvz IN.rvz OUT.iso` does the
  conversion from the command line.
- **WIA, CISO and NKit** images cannot be read; convert them to ISO or RVZ in
  Dolphin (right-click the game > *Convert File...*).
- **Changing it later:** the choice is `[data] path` in `settings.ini`;
  `--data PATH` overrides it for one run. When the stored path no longer
  works, the game shows the problem and closes: correct the line or delete it,
  and the next start asks again.

```ini
[data]
path=C:\Games\Digimon World 4 (USA).iso
```

- **Checking your copy:** `tools/verify_game.py` (in the release folder and
  in the source code; Python 3.10 or newer) checks a Dolphin extraction
  against the expected `main.dol` SHA-1 `e409a88a7379ed1a536f93b0a303a0ce7cd5d877` without copying
  data: `python tools/verify_game.py <extraction folder> [--iso <image>]`
  (`--iso` also compares an uncompressed ISO byte for byte).

## Files next to the program

The game is portable: everything it writes is next to the program.

| File or folder | Content |
| --- | --- |
| `settings.ini` | All settings (see the [reference](#settingsini-reference)). The game reads `local\settings.ini` or `settings.ini` in the working folder if one exists, else the one next to the program, and creates it there. F1 > Settings shows which file is used. |
| `saves\savedata.dat`, `savedata_b.dat` | The memory cards in slots A and B (`.bak`: the previous version) |
| `saves\backups\` | Copies of the save made before an import or a cloud download |
| `saves\states\` | Save states (`state<N>.dw4state`) |
| `saves\profile.dat` | Achievements and the Digimon Lexicon |
| `saves\overflow.dat` (`.bak`, `.damaged`) | Left from Data Overflow, a survival mode of earlier versions that was removed: the game no longer reads or writes these files; keep or delete them yourself |
| `saves\randomizer.ini` | The randomizer bound to each saved character, with a spoiler file per character |
| `saves\online\` | Remembered online logins (protected for your Windows account; no password is stored) |
| `cache\lexicon\` | The small pictures of the Digimon Lexicon, made on this PC from your own disc (about 2 MB). Delete them whenever you like, they are made again |
| `saves\game.log`, `saves\online.log`, `saves\controllers.log` | Logs to attach to a bug report (see [Reporting problems](../README.md#reporting-problems)); `saves\game.previous.log` is the game log of the start before |
| `crash\` | Only after the game closed on an error: a report per crash (`dw4_crash_<date>_<time>.dmp`, the game log of that run as `.log`) and `crash.log`, one entry per crash. The next start says which file it is; attach it to your bug report. The five newest reports are kept. Your saves are not in it. `running.txt` is there while the game runs (see [When the graphics driver resets](#when-the-graphics-driver-resets)) |
| `data\` | Disc images converted from RVZ; `data\lang\` the languages imported from your PS2 PAL disc (keep them to yourself) |
| `mods\` | Content mods (`mods\<id>`), texture packs (`mods\textures`) and texture dumps (`mods\dump\textures`) |
| `lang\` | Language packs (`lang\<code>\`) |

The game opens no console window. It writes what it found (lines such as
`saves: ...`, `mod: ...`, `language: ...`, `controllers: ...`) and the reason
when something stops the game to `saves\game.log`, anew at each start (the
start before is kept as `saves\game.previous.log`), also when it was started
from a command prompt (see [Command line](#command-line)).

## The F1 menu

**In the game**, press **START** and choose **Options** below Techniques.
Left and Right turn the pages of the game's folder window. Up and Down
move the cursor. **A** selects the next value, **X** the previous one
and **B** returns to Status. On the sound page the volume changes in
steps of ten. After 100 the next step returns to zero.

| Page | Settings |
| --- | --- |
| Combat | Fight rules, aim help, shield dash, healing, charge bar and weapon window |
| Gameplay | Menu speed, area changes, digivolution, Security Hole services, banking, fast travel and gear per form |
| Screen | Widescreen, smooth motion, stat and item details, effect timers and boss results |
| Players | Name tags, HP and MP numbers, arrows to team members and enemy health |
| Minimap | Map size, zoom, opacity, area fit and players |
| Markers | Enemies, bosses, NPCs, save points, items, boxes, objects, exits and spawners |
| Sound | Overall volume, music, effects and movies |

At the title, **Option → More options** opens three quick settings in
the original window. Use Left, Right or A to change menu speed, the global
map or the main volume. **B** or **Return** takes you back to camera and light.

These windows share settings with F1. An exclamation mark after a value
means it is locked. Online, gear per form stays off the list. Use a safe
spot when others are playing in the same area.

**On PC**, open **F1 → Settings** and pick one page at a time. In a short
window, the page selector moves above the settings. Saves, online services
and the other tools keep their own tabs.

**F1** (or a controller's View, Back, Share, Create or − button, unless a
binding uses it) opens the menu over the game and closes it; settings are
saved when it closes. (A button that opens the [gesture wheel](#gestures)
only closes the menu.) While it is open the game pauses
(*Pause the game while this menu is open*, `[menu] pause`). Online, F1 always
leaves the game running. Use START to pause when you are alone in your instance. *Pause the game while another
window is in front (Alt+Tab, minimized)* also pauses it, and mutes it, while
another program has the focus or the window is minimized
(`[menu] pause_unfocused`, off by default; offline only, never in a LAN or
online session).

| Tab | What is in it |
| --- | --- |
| **Settings** | Language, the *Original* / *Modernized* preset, loading speed (Original / Fast), lobby fast travel, display (fullscreen, menu size, widescreen, VSync, frame limit, smooth motion, anti-aliasing, window size), graphics, the second screen's panels over the game, sound (master volume, music, effects and voices, movies), name tags, Discord, achievements, the online status box, save states (four slots), mods, the two pauses (menu open, another window in front), skip intro, and where the save and the settings file are |
| **Controls** | The detected controllers, the button pictures, the Nintendo and GameCube layouts, the AYN Thor's controller style (with such a controller), keyboard and controller bindings |
| **Gestures** | Twelve gestures, three online booster gestures and two staff gestures, the wheel's eight places, its button and key, whether other players' gestures show; see [Gestures](#gestures) |
| **Saves** | Where the save lives, the boxes of slots A and B, importing GameCube saves, the cloud backup |
| **Online** | The online session: instance, host, members, *Leave instance*; below it the *LAN game* page (host or join a game on your network, see [LAN and direct play](#lan-and-direct-play)) |
| **Cheats** | Session cheats (god mode, infinite MP, one-hit defeats, refills, levels and Bits per player; off by default and never saved), plus the saved rebalancing and randomizer options |
| **Gear** | Save equipment sets, compare items and customise your appearance offline and online |
| **Achievements** | The 127 [achievements](#achievements), and *Results* with the tables of the [results after a boss](#results-after-a-boss) and your [best times](#best-times) |
| **Lexicon** | The [Digimon Lexicon](#digimon-lexicon): every kind of enemy you have met |
| **Debug** | Stage loader, player state, notes, script log |

Other keys: **F11** fullscreen on / off, **F2** a free camera (turned with the
right mouse button), **F5** / **F9** save / load save state 1.

**Gear.** Open the Gear tab or choose *Gear and appearance* on the
controller menu's Play page. Offline and online, each character has six named
sets per Digimon. Save or equip a set in the Main Lobby or Digi-Lab. A set remembers
all three weapons, the Core, the Board and their Mods. Keep the matching
items in your folder. If an item is missing the current equipment stays
in place. *Compare* previews stat changes and is also available on LAN
and online for your own character.

In *Appearance*, register identified weapons from your folder and bank.
You can keep their designs after selling them and use a matching design
with the same weapon class and grip. Pick a colour for the Digimon and a
finish for the weapon. The original 16 Digimon can also change the way
they carry a weapon. Kuzuhamon MM has her own animations. Other players
can see your look online if they have enabled *Looks of other players*.

**Presets.** *Original* is the GameCube: 4:3, 60 fps motion, no anti-aliasing,
the game's own textures and shadows, the intro, GameCube load times, the
original EXP and damage rates, and the randomizer off for new games.
A save that already has a seed keeps its settings. *Modernized* sets
widescreen, smooth motion, 4x anti-aliasing, skip intro, fast loading and the
Modernized graphics (a texture pack's 4x textures, 16x anisotropic filtering,
Soft shadows). Anything else shows as *Custom*.

**Language.** F1 > Settings > General > *Language* lists English and every language pack
found in `lang\<code>\` next to the program, each in its own language. The
choice applies at once. A pack changes the game's own text (and some
pictures); the port's menus stay English. The release comes with the German
pack, *Deutsch (Fan-Übersetzung)*: the DW4_PC project's own German
translation of the game text (`lang\de\game.tsv`), plus the German originals
of two pictures from your disc (the status labels and BITS) and the travel
dialog drawn in German. It is not Bandai's German text and needs nothing but
your USA disc. A pack without its text catalog says "(pictures only)". A
`game.tsv` of your own in `lang\de\` replaces the release's (updating the
release puts its file back; Android keeps a catalog of your own). Players with
different languages can play together. Without packs the list is greyed out.

**The official German, Spanish and Italian text.** The European PlayStation 2
release of the game (SLES-53405) has Bandai's own German, Spanish and Italian
text. If you own that disc, make an image of it (an `.iso`) and choose F1 >
Settings > General > *Import from a PS2 PAL disc...*: the game reads the
image where it is (it keeps running meanwhile; a minute at most) and adds
*Deutsch (PAL)*, *Español (PAL)* and *Italiano (PAL)* to the list. Where the
PS2 disc has no usable text (some memory card texts that describe the PS2
card, card names), *Deutsch (PAL)* shows the fan translation and the other
two show English. None of this text comes with the game: it is read from
your own disc and kept in `data\lang\` of the game folder (Android: the
app's folder), so keep those files to yourself; an update leaves them alone,
and importing again rebuilds them (when an update brings a new import map,
the Language setting says so: import once more then, or the PAL entries may
show stale or English lines). The import reads a plain `.iso`: a CHD, CSO
or `.bin` copy is named with the way to convert it. The first start's disc
picker offers the same when you pick the PS2 image (the game itself still
plays your GameCube USA disc). The import refuses the North American PS2
release (English only), a GameCube image, a damaged copy and a disc whose
text does not match the release the game knows, with a message saying which.
Details:
[L10N.md](https://github.com/Dekirai/DW4_PC/blob/main/docs/L10N.md).

### Minimap and updates

**F1 → Settings → Minimap** opens the global map controls. With the
console menu, use **Display → Minimap**. The map follows your arrow
in the upper right of the play area. Turn on **Fit whole area** to see
the full floor. Resize the map or adjust opacity in either mode.
You can zoom while following the player.

The map makes room for the game's own picture. It goes away during talks,
scenes and open windows and comes back with your HUD. Where it would cover
a boss's HP bar or the [results after a boss](#results-after-a-boss), as in a
4:3 picture, it moves below them. After a
defeat it follows the partner you are watching, or on a shared screen a
player who is still standing. Your capsule shows among the items. With
nobody left there is no map.

Use **Markers** to show party members, other online players in the area,
enemies, bosses, NPCs, save points, items, boxes, interactive objects,
exits and enemy spawners independently. The last layer starts hidden.
Turn off **Global minimap** to restore the original dungeon recorder
and its cursor. This leaves your recorder progress untouched.

**F1 → Settings → Updates** (console menu **General → Updates**) controls
the automatic check on startup. Windows applies a verified update when you
quit normally. On Android, return to the title screen to confirm installation.
For updates by hand see [Installing and updating](#installing-and-updating).

## Display and graphics

**Display** (F1 > Settings, on Android F1 > Display; `[window]` in
settings.ini):

- *Fullscreen* is borderless (also **F11**).
- *Menu size*: the size of the port's menus (this menu, the first start's
  screens, the controller pages, the notices; not the game's own pictures):
  *Automatic* (100 % on the PC) or 100 % to 300 % (`ui_scale`, a percent;
  `auto` is written only once a size was chosen).
- *Widescreen*: the 3D view fills wide windows at the original vertical field
  of view while the 2D layers stay 4:3 and full-screen fades stretch.
- *Next level in the HUD*: under each player's level in the HUD a line
  "Next LV: 21411" says how much EXP that player still needs for the next
  level ("----" at level 999), in the game's own font and the colour of
  "LV". *Online* (the default) shows it only while you play online, on every
  panel of your instance with that player's own values; *Everywhere* shows it
  offline, in couch co-op and on LAN too; *Off* never (`[hud] next_level`:
  `off`, `online`, `everywhere`). A guest who plays at a lower level than their
  own ([Playing with a stronger friend](#the-world)) has "Own LV: 300" there
  with every choice. It is only this PC's picture: members with
  different choices play together as usual. The row is greyed if the game
  font lacks a letter of the line (a damaged disc extract or a font mod).
- *Weapon preview*: beside a list with weapons a panel shows the selected one
  as a slowly turning 3D model, with its name where the panel is wide enough:
  in the Device Folder, at the Weapon Slot and in its list (also at the
  Digi-Lab), in the bank, when you sell, in the weapon shop and the junk shop,
  at the Appraisal Keeper, for a weapon upgrade and for what a loot box held.
  *Weapon* (the default) shows the weapon alone,
  *In hand* shows your Digimon with it (a weapon its form cannot hold still
  appears alone, and so do the weapons of Kuzuhamon MM), *Off* shows no
  panel. On a Core, a Board, a chip or an empty
  socket the panel is empty, and on an unidentified weapon too: what it is you
  see once it is appraised. It is only this PC's picture and changes nothing in
  the game, online either (`[hud] weapon_preview`: `alone`, `held`, `off`).
- *Charge bar in the HUD*: while you hold A for a charged attack, a small bar
  beside your portrait shows how far it is charged. It is full after one
  second: the bar turns nearly white, its frame flashes once, and it stays
  until you let go. It goes at once when you release the charge or a hit ends
  it, and a normal attack shows none. Offline every player on this PC has one;
  online and on LAN you see only your own. It is only this PC's picture
  (`[hud] charge_bar`, on by default).
- *Icons in status and shops*: Strength, Defense, Wisdom, Spirit, Speed, BITS,
  Next Level and the HP and MP maximum have a small picture before their name,
  and the sword before a weapon's name becomes a picture of its type: axe,
  hammer, blade, katana, pole weapon, dagger, gun or claw. An unidentified
  weapon keeps the sword. A name that would not fit beside its picture stays as
  it is (`[hud] stat_icons`, on by default).
- *Show my value next to an item's needs*: behind "Equip. Skill Blunt Skill
  1200" stand a small person and your own value. Grey: it is enough. Orange: it
  is not yet. "not for Agumon" in orange: your present form can never use this
  weapon. In a shop the value is that of the player who opened it. A guest who
  plays at a lower level ([Playing with a stronger friend](#the-world)) sees
  their own level or skill there, not the lowered one: that is what the item
  asks for. Nothing about the items or their rules changes (`[hud] item_needs`,
  on by default).
- *Sell price* shows the selected item's value in Bits in the Device Folder
  and bank description when there is space. Names keep the full width of the
  list. Shops keep their own prices (`[hud] item_values`, on by default).
- *Mod slots* under **Options > Screen** adds a count such as **(2)** beside
  the name of an identified weapon or board on the ground. *All* shows every
  count, including zero. Choose *3+* to see only counts of three or more in
  gold. You can still see and pick up every item. Choose *Off* to hide all
  counts. The same setting is called *Mod slots on drops* in the HUD settings
  (`[hud] drop_mod_slots`, -1 for Off, 0 for All, 1 through 5 for a minimum).
- *Results after a boss*: the panel with everybody's numbers after a dungeon
  ([Results after a boss](#results-after-a-boss); `[hud] results`, on by
  default).
- *VSync*, *Frame limit* (presented frames per second, 0 = off, which still
  holds at 360 or twice the display's rate, whichever is more; the game
  always updates 60 times a second).
- *Smooth motion*: above about 75 presents per second the picture blends
  between the last two updates: objects, skinned characters, UV scrolls, the
  camera and the shadow light. Each placement of a shared object blends on its
  own; a looping or stepped animation that jumps back or steps (and an object
  that turns or moves too far in one update) is drawn as it is in that update,
  UV scroll included, instead of being blended backwards, and the picture also
  keeps what the previous update's camera still saw at its edges. None of it
  changes the game. Online with other players in your instance it blends the
  same way since 0.2.7 (before, a group's picture stayed at the previous
  update, which felt like 30 frames per second on a fast display).
- *Anti-aliasing* (MSAA 2x / 4x / 8x) applies at the next start. If the
  driver refuses it, the window opens without it.
- *Window size*: 1280x960, 1440x1080, 1920x1440, 1280x720, 1920x1080,
  2560x1440, or drag the window; the size is remembered.

**Second screen** (F1 > Settings > HUD > *Second screen*; `[screen2]`): *Panels over
the game (Status, Online)* opens a small window over the game with tabs, as
the Android version shows them on the AYN Thor's lower screen: *Status*
(every joined player's form, level, HP, MP, EXP and Bits, and the area),
*Online* (the account's state, the world's counts, the friends online and the
running instance), *Chat* (while you play online) and *Gestures* (your wheel's
gestures as large buttons, offline too; see [Gestures](#gestures)). It is off
by default; its close button turns it off too. It only reads the running game
and changes nothing in it. `overlay` keeps it on, `tab` the last tab
(`status`, `online`, `chat`, `gestures`); both are written only while they are
not their defaults.

**MP skill progress.** Under F1 > Settings > HUD, turn on *Skill values and
chances on the Techniques page*. In the pause menu, open the MP technique
list. Each known technique shows the current rank and limit for your level.
**N** is the chance of gaining a skill point on a normal hit and **C** on a
critical hit. At the limit both chances are zero.

The **Status** tab on the lower screen or in the PC overlay shows the same
values for your own Blast, Heal and Force skills during play. When playing
with a lower-level host, a separate line shows any reduced combat rank.
Your actual progress is unchanged.

**Graphics options** (F1 > Settings > Graphics, `[graphics]`; every change
applies at once and nothing reaches the game itself, so online partners may
differ):

- *Texture quality*: Original (the game's own textures), High (a texture
  pack's 2x level) or Ultra (its 4x level, the default; without a pack both
  show the game's textures). It changes the running stage too: the pack's
  textures come in within a few frames.
- *Texture filtering*: Bilinear (the GameCube's sampling, the default),
  Trilinear (mipmaps for the game's textures: less shimmer on distant floors)
  or Anisotropic 2x to 16x (slanted surfaces stay sharp).
- *Mip LOD bias* (-2 .. 2) for mipmapped textures.
- *Sharpening*: Off, Low or High, a contrast adaptive sharpening pass over the
  game picture (not the menus).
- *Shadow quality* controls character shadows. Original uses the game's
  128 x 128 shadow map. High (4x) and Ultra (8x) increase the resolution
  to 512 x 512 and 1024 x 1024. Soft (8x) smooths the edges at Ultra
  resolution. Switch back to Ultra for crisp edges or High for a smaller map.
- *Texture memory*: 512 MiB to 4 GiB for textures; past it the least recently
  drawn ones make room.

The *Original* preset restores the GameCube's look. Applying *Modernized*
chooses Ultra textures, Anisotropic 16x and Soft shadows. Updating the game
keeps your current shadow quality. You can also select Soft on its own
under *Graphics*.

### When the graphics driver resets

Windows restarts the graphics driver when the card stops answering for about
two seconds: the screen goes black for a moment. The game then makes its
graphics again, says "The graphics driver was reset. The game goes on." and
goes on where you were. If that does not work, or if it happens twice within
five minutes, the game saves your settings, achievements and online character,
leaves the room and closes with a message. In single player, what you did
since your last save is lost.

Some drivers close the program before it can do any of this. The next start
then says "The last run did not end normally."

The game counts these resets and such ends together. After two in a row, also
within one run, the next start asks whether to start with safer graphics: a
window, VSync, 60 pictures per second, no anti-aliasing, no smooth motion and
the Original graphics. Nothing else changes, and you can set each of them back
in F1. Enter or Esc starts the game as before. A run without either starts the
count again. (Ending the game in the Task Manager counts as such an end too.)

The game cannot tell why a driver was reset: the driver's version, heat, an
overclocked or failing card, or another program can be the reason. When it
happens to you, please send a [bug report](../README.md#reporting-problems)
with:

- `saves\game.log`, or `saves\game.previous.log` when you started the game
  again since (the line `graphics` near its start names your card and driver);
- `crash\crash.log` if there is one;
- where you were and what you did.

## Fast loading

The game loads a stage the way the original does: every file comes off a
simulated GameCube disc drive in 64-sector reads, the loading thread spends
the original's time on each, the outgoing stage's teardown and the
registration of the new one take the updates they took on the GameCube, the
loading screen plays its minimum time, and the music is ready only once its
first blocks came off the disc. A stage change therefore takes 400-900 frames
(7-15 seconds) like the original.

*Loading: Fast* in the F1 menu's Settings tab (also part of the Modernized
preset; `[gameplay] loading=fast`, `--loading fast` for one run) is a
deliberate deviation from that timing: the loader runs the same states in the
same order and the scripts run as always, but no file waits for the drive,
none of the GameCube's teardown / routing / registration time is spent, the
loading screen goes as soon as the files are in, and the sound driver's disc
reads end at its next update, so the stage's music is ready a few frames after
it starts. A stage change then takes about 16 frames (a quarter of a second)
plus the stage's own fades and opening scenes, which stay as they are. Large
files are parsed one per frame, smaller ones are grouped up to 1 MiB per
frame, so no frame takes much longer than with the original timing; a Fast
stage change is over in about a third of a second of real time.

- A change applies from the next stage change on.
- The option changes the frames a session plays, so save states keep it (a
  state replays with the timing it was made with; afterwards the current
  choice applies). *Original* stays frame-identical to the original timing.
- **Online** (the server's world) every load is a fast one for everybody:
  there is nothing to set, and the choice above is for offline play. You can
  change it while you are online; it is saved and counts when you are back
  offline. A **LAN** game uses the host's choice on every machine.
- Memory card access keeps its original speed: it takes well under two
  seconds per save and the save room's messages follow it.

| Stage change (frames from the change to the stage start; 60 frames = 1 s) | Original | Fast |
| --- | --- | --- |
| Boot: logos / opening / title (`stagIS08` / `09` / `10`) | 234 / 62 / 118 | 15 / 15 / 15 |
| Boot straight to the title (skip intro) | 218 | 15 |
| Dungeon `dng101b1` (to player control) | 490 (550) | 16 (76) |
| Field `stag0101` / `stag0204` | 769 / 797 | 16 / 16 |
| Quest `dngQ1B1e` (to player control) | 575 (635) | 16 (76) |
| Boss `stagBS01` | 262 | 16 |
| Lobby `stagML11` | 516 | 15 |

## Controls

| Original | Keyboard (default, rebindable) | Gamepad (default, rebindable) |
| --- | --- | --- |
| Main stick (walk, menus) | W / A / S / D | Left stick |
| D-pad (menus, quick panel cursor, switch weapons; Down in the lobby: fast travel) | Arrow keys | D-pad |
| C-stick (quick panel cursor) | Keypad 8 / 4 / 2 / 6 | Right stick |
| A (talk, confirm, use the panel's line) | Enter, K, left click | South (Nintendo pads: the A button) |
| B (block, cancel) | Backspace, L, right click | East (Nintendo pads: the B button) |
| X (jump) | J, Space | West (Nintendo pads: the X button) |
| Y | I | North (Nintendo pads: the Y button) |
| START | Esc, Tab | Start |
| L / R (disk / technique panel) | Q / E | Left / right trigger (L also on the left shoulder) |
| Z | Z | Right shoulder |

As on the GameCube the three direction inputs are separate: the main stick
walks, the quick panels (R techniques, L disks) move their cursor with the
D-pad, C-stick or mouse wheel. Walking with a panel open never picks another
line. Menus take the main stick and the D-pad. With the default keys the
left hand walks with WASD and opens the panels with Q / E, the right hand
picks the line with the arrow keys or mouse wheel. Press Enter or click the
left mouse button to use it.

**D-pad Up** (keyboard: **B**) opens the gesture wheel while your Digimon
stands or walks and no panel or menu is open; see [Gestures](#gestures).

**Switch weapons during play.** While standing still or walking, tap
**D-pad Right** for the next weapon or **D-pad Left** for the previous one
(default keyboard **Right Arrow** and **Left Arrow**). Release other buttons
first. You can keep moving with the main stick or WASD. With a menu or
quick panel open, these directions still move the cursor. The D-pad keeps
your weapon mods in the shared pockets. If a lower-rank weapon has fewer
open pockets, the other mods stay installed and take effect again when
you switch back.

After a switch a small window over your panel shows your three Power Socket
weapons for a moment, with the one in your hand framed. The name is that of the
weapon in hand, and the five squares beside it show how many Mod pockets it
opens. A flame, crystal, bolt or dark ball in a cell is the element your
attacks get with that weapon: it comes from your weapon mods, and a weapon with
fewer pockets can lose it. Darkened weapons cannot be used by your Digimon at
the moment. If no other weapon is ready, the window says so. The game does not
wait for the window. In couch co-op every player has a window of their own;
online and on LAN you see only yours. It stays away while a keeper's sign
("This is the Weapon Shop.") stands over your panel. *Weapon window when
switching* (F1 > Settings, on Android F1 > Display; `[hud] weapon_window`) turns
it off.

**Fast travel in the lobby.** In the Terminal Area, the Central Area and the
Shop Area, tap **D-pad Down** (default keyboard **Down Arrow**) while standing
or walking, with no other button held. A window lists the places of the lobby,
one page per area: Up and Down choose, Left and Right change the area, A goes
there, B closes. Places the story has not opened yet are not listed. A place in
another area loads that area first. In couch co-op any player can open the
window and everybody travels along; it is refused while someone is in the air
or in a scene. Fast travel is not available in the Commander Room, in the
corridor of the emergency consoles or in dungeons. On LAN, only player one
can open Fast Travel, using D-pad Down. The LAN menu stays available even
if the local setting is off. Elsewhere, *Lobby fast travel* in F1 Settings
(General on Android, `[gameplay] lobby_travel`) turns it off. *Open fast
travel* beside it opens the window directly when available.

Online the window has one more page, **Players**: your party and the friends who
are in the same area of the lobby as you, up to twelve names. Press A on someone
in your own area and you stand beside them. On a party member in another area
the game asks the server and takes you there, as `/goto name` does, with the
same rules: early in the story you can't always go straight to another area, and
there are a few seconds between two tries. If the server says no, the window
shows why and stays open. A grey name can't be reached now, for example because
that player is out in a field or has a window open. Friends outside your party
are listed only in your own area.

**Bindings.** F1 > Controls edits the keyboard, mouse and controller bindings.
Click a keyboard slot, then press a key or the left, right, middle or either
side mouse button. Right-click a slot to clear it. Mouse buttons and keys share
the three slots per control. In settings.ini, `[keyboard]` holds up to three
names per control (`a=Return, K, Mouse Left`) and `[gamepad]` up to three SDL
controller inputs per control (`l=lefttrigger, leftshoulder`). The controls
are `a`, `b`, `x`, `y`, `start`, `l`, `r`, `z`, `stick_up` / `stick_down` /
`stick_left` / `stick_right` (the main stick), `dpad_up` ... `dpad_right` (the
D-pad) and `cstick_up` ... `cstick_right` (the C-stick); a controller's left
and right stick are always the main stick and the C-stick.

**Older settings files.** Files from before the separate D-pad and C-stick
(one `up` / `down` / `left` / `right` input that set the D-pad bit and walked)
are migrated when they are read and saved with the new names: the keyboard's
keys go to the main stick except the arrow keys, which become the D-pad (so
the old default `W, Up` becomes WASD walking and arrow-key D-pad); a
direction bound to arrow keys only keeps them for walking and leaves the D-pad
without keys (bind them in the F1 menu; the keypad C-stick still moves the
quick panel cursor). The controller's old inputs (default the D-pad buttons)
become the D-pad, which no longer walks, as on the GameCube. To walk with D-pad
buttons bind them to `stick_*` and take them out of `dpad_*`: a button in both
also changes the weapon, and Down opens the lobby's fast travel. A default key
that the file uses for another control is left out.

**Players.** Player 1 uses the keyboard and the first gamepad; the second to
fourth gamepads control players 2 to 4. As on the original, holding B and X
and then START for a second on player 1's controller returns to the title
(outside the logo, opening, title and ending stages). Holding B, X and START
together on any controller for more than three seconds presses the console's
reset button, as the GameCube controller does: the game reboots with the
license screen, the memory card check, the logos and the opening (memory
cards, mods and PC options stay).

## Controllers and button pictures

The game recognizes the controller in use and draws every button picture for
it, in the game's own texts (the GameCube button symbols, the word START, the
title's PRESS START) and in the port's menus and notices. The pictures follow
the last device player 1 used (keyboard or controller) from the next frame on;
in the character select every player's own lines show their own controller's
pictures. F1 > Controls > *Button prompts* can fix one family instead. Each
picture shows the button bound to that game button, so rebinding changes it.
All pictures are drawn by the program itself (no console logos).

| Controller | How it connects on Windows |
| --- | --- |
| DualSense (PS5), DualShock 4 (PS4) | USB or Bluetooth, nothing to install |
| Xbox 360, Xbox One, Xbox Series | USB, Bluetooth or the Xbox wireless adapter (XInput) |
| Switch Pro Controller | USB or Bluetooth. Read by the letters on its buttons (A is A) unless F1 > Controls > *Nintendo layout* says by position |
| Wii U Pro Controller | Bluetooth: Windows Settings > Bluetooth > Add device, press the red SYNC button, no PIN. *Wii U Pro support* (F1 > Controls) is automatic: SDL's Wii driver runs only while such a controller (057e:0330) is connected, so a Wii remote bar such as Mayflash's DolphinBar never reaches it; Wii remotes never take a player's place |
| Original GameCube controller, adapter in PC mode (Mayflash, EVORETRO) | Set the adapter's switch to PC; no driver. Every port is its own controller |
| Original GameCube controller, adapter in Wii U mode (Nintendo's WUP-028, Mayflash on Wii U) | Install the WinUSB driver on "WUP-028" with Zadig, as for Dolphin; the game finds the adapter when it is plugged in and every connected port is a controller. It lets go of the adapter while the game is in the background (Dolphin can use it then); F1 > Controls says when the driver is missing or another program holds it |
| Switch 2 Pro Controller | USB-C cable only (it does not play over Bluetooth). Nothing to install: Windows runs it with its own drivers (its HID driver for the buttons, the WinUSB driver Windows loads by itself on the part through which the game starts it). Read like the Switch Pro (by its labels unless F1 > Controls > *Nintendo layout* says by position); ZL and ZR are digital on this controller; C, GL and GR do nothing until bound in F1 > Controls. Steps below |

**Switch 2 Pro Controller, step by step.**

1. Connect the controller with a USB-C data cable (a charge-only cable shows
   nothing) and start the game, or plug it in while the game runs; it becomes
   a player's controller with the Switch 2 Pro pictures within a second or
   two, and its player lights show the player. F1 > Controls shows a line for
   it: *playing, 250 reports/s* when it works.
2. If F1 > Controls instead says what is wrong, do that:
   - *another program is using it*: Steam with its Switch controller support,
     an emulator, a controller tool or a second copy of the game holds it (the
     part through which the game starts it, or its buttons for itself): close
     that program (the game tries again every two seconds).
   - *its input device cannot be opened* or *a driver installed on it is in
     the way*: a driver was put on the controller by hand (Zadig: WinUSB or
     libusbK on one of its parts): Device Manager > View > Devices by
     connection, find the controller, uninstall that part with *Attempt to
     remove the driver for this device* ticked and plug the controller in
     again; Windows sets its own drivers up again.
   - *Windows has no driver on its interface 1*: unplug it and plug it in
     again or use another USB port (only if that does not help:
     [Zadig](https://zadig.akeo.ie), Options > List All Devices, the entry
     whose USB ID reads `057E 2069 01`, WinUSB; never the entry ending in
     `00`: that part must keep Windows' own HID driver, the game reads the
     buttons through it).
   - *it did not start*: unplug it and plug it in again, and attach the log
     to a bug report if it stays.
3. Over Bluetooth it does not play; Windows does not list it as a controller
   then, so the game may say nothing (it says *connect it with a USB cable*
   only when Windows lists it as a Bluetooth input device).

The game reads this controller itself, the way Steam does on Windows; it keeps
reading while the game is in the background (the game ignores its buttons
there, as every controller's). If Windows drops the connection for a moment
without the controller being unplugged (standby, a USB reset), the game opens
it again a second later and it plays on in the same player slot; only when
Windows no longer lists it does its pad go. Earlier builds shipped a
`libusb-1.0.dll` (and `libusb-1.0-COPYING.txt`) for this controller; nothing
uses them any more, they can be deleted.

**Logs.** `saves\controllers.log` beside the game records each start's
controllers, what Windows lists and every step of the Switch 2 Pro
Controller's start (attach it to a
[bug report](../README.md#reporting-problems) when a controller does not
work).

**GameCube controllers.** A GameCube controller plays 1:1 (its A is the game's
A, L and R count at the trigger's click, the C-stick is the C-stick) and the
game keeps its own GameCube pictures for it; F1 > Controls > *GameCube
controller* can put it on the bindings instead.

**AYN Thor.** The controller of the AYN Thor handheld (USB `2020:0111`,
"Odin Controller"; the Android version's device) gets its own pictures and is
read like the Nintendo pads (*Nintendo layout*). F1 > Controls > *AYN Thor
controller style* shows while such a controller is connected or the style is
set: *As the Thor's setting* (Standard on the PC, which cannot read the Thor's
own setting), *Standard* (the A button sends A) or *Xbox* (the bottom button
sends A).

**Menu buttons.** The menus (F1, the online screens, the on-screen keyboard)
take the controller's own buttons: A / Cross confirms, B / Circle goes back,
whatever the game's bindings (a Nintendo pad as its Nintendo layout reads it);
`menu_buttons=bindings` makes them follow the game's A and B bindings instead.

settings.ini keeps the choices in `[gamepad]`:

| Key | Values |
| --- | --- |
| `prompts` | `auto`, `dualsense`, `dualshock4`, `xbox360`, `xbox_one`, `switch_pro`, `switch2_pro`, `wiiu_pro`, `gamecube`, `thor`, `keyboard` |
| `nintendo_layout` | `label` / `position` (a file whose face buttons were rebound before keeps `position`, so those bindings play as before) |
| `gamecube_layout` | `original` / `bindings` |
| `wii_driver` | `auto` / `on` / `off` |
| `menu_buttons` | `layout` / `bindings` |
| `gc_adapter` | `true` / `false` |
| `thor_style` | `auto` / `standard` / `xbox` (the AYN Thor's controller style) |

## Play options

Open *Options > Gameplay*, *F1 > Settings > Play* on PC or *General > Play* in the console menu. Shared rules take effect when the next stage loads.
The *Original* preset keeps the original rules offline. The host chooses the
shared rules in a LAN game. Online, Fight rules are always set to *New*.
Fast menus, Security Hole services, digivolving in the lobby and the full bag
rule are also enabled for everyone. Aim help is your own choice.
Changing presets in a network game leaves your saved choices for locked
rules and loading speed alone. Frame limits below 30 fps apply offline.
In a network game such a limit is raised to 30 fps for that session.
Online, START pauses only while you are alone on the map. Neither opening
F1 nor switching windows pauses a network game.

In fast game menus, tap a direction to move one row. Hold it for half a second
to start scrolling. The cursor stops at the last row. Release and press again
to wrap to the first row. The same applies when scrolling up.

### Fighting and healing

- A charged attack deals 25% more damage. While attacking or guarding you can
  turn slowly. Move slowly while charging and keep the direction of your attack.
- *Aim help for shots* turns guns, cutters and bombs towards an enemy.
  Pistols can catch enemies farther to either side up close and aim up or down
  a slope. A target straight ahead takes priority. When a pistol shot reaches
  an enemy within 12 units of the shooter, its chance to hit is at least 90%.
  This bonus fades smoothly to zero at 30 units. Higher chances stay intact.
  Shots still need to reach the enemy. Aim help is off in the Numenume River.
- You can act sooner after a buff. Assign *Cast buffs* and *Rapid attack (hold)*
  to spare buttons or keys in Controls. Hold the latter for repeated attacks.
- With the new fight rules, L and R can open, switch and close the disk
  and technique lists while you recover. The next use keeps its original
  delay. An early press does not queue another use.
- *Easy special attacks* starts off. Turn it on, hold guard and a direction,
  then tap attack for a shield dash. Spin attacks still use the original
  circular stick motion.
- *Emergency heal* tries a disk first by default. Choose *Technique first*
  to spend MP first when a suitable healing technique is available.

### Equipment, bank and travel

- Press D-pad Down on an open Security Hole for *Sell*, *Item Bank* or *Bits*.
- Change form only in the lobby. Use the Digi-Lab or choose *Digivolve* in the
  travel window when *Digivolve in the lobby* is enabled. Online, if you turn
  off fast travel, D-pad Down opens the form list directly.
- *Gear per Digimon* is available offline and on LAN. It remembers your equipment
  just before each form change.
  Returning to that form equips pieces you still own, including pieces in the
  bank. If the bag is full, an eligible piece you just took off may go to the
  bank in exchange. A missing piece stays off. You keep a usable weapon.
  The list belongs to this device. A new device learns it as you change forms.
  Set this option before choosing your character or starting your LAN session.
- Each equipped weapon can have its own first Mod. The remaining places are shared.
- *Full bag* sends equipment picked up from the ground to the bank when the
  bag's 36 places are taken. If the bank's 96 places are also taken, the item
  stays on the ground. Leave room in the bag for purchases and quest items.
- Use Y in the bank to sort equipment or select the full amount of Bits.
  *Bank Bits on departure* puts your Bits in the bank before you leave the
  lobby and takes them back on return, up to the space available.
- Choose *Go at once* under *Area changes* to skip the question at an exit.
  Turning this on leaves a question already on screen for you to answer.
  *Digivolution film* controls the scene after changing form at the Digi-Lab.
  Online you can skip it only when you are alone in the lobby.

### Skipping the boat and train

Each shortcut unlocks separately for the story you are playing. Earn it on
Normal and use it on any difficulty, including Ultimate.

- **NumeNume River** — Reach Doom Dome by boat on Normal with all ten
  Digi-Elves rescued. On a repeat trip, skipping rescues all ten for the
  current difficulty and takes you to Doom Dome.
- **Train** — Ride all the way to the Power Plant on Normal. Skipping later
  trips takes you to the plant entrance. You still need to do the work inside.

Once you have control, hold **D-pad Down** (default keyboard **Down Arrow**)
for one second. Release early to cancel. You can also keep playing the ride
as usual. In co-op the host's story decides which shortcuts are available
and everyone on the ride must hold Down together. Timed runs disable shortcuts.

The story clock includes the skipped part of the trip. The full boat ride
takes about 3 minutes 5 seconds and the train about 3 minutes 8 seconds.
Time already spent riding counts once, including the vote.

Older saves did not record arrivals. The game recognizes the river from
all ten Normal rescues plus the first boss clear on Normal, and the train
from the completed Power Plant switches on Normal. If the evidence is
missing, finish that ride once more on Normal to unlock it.

## Camera

For one local player, F3 switches between the original camera and a third-person
view behind your Digimon. Open **F1 > Settings > Display > View** on PC or **Display > Camera**
on the controller to change the field of view, height, distance, sensitivity,
or vertical direction. Look around with the right stick. When playing on
the keyboard, move the mouse without holding a button. The pointer stays
hidden during play. F1 releases it. The view stays where you aimed it
until you turn it or middle-click to centre it behind your Digimon. Binding
middle click to a game action disables this shortcut.
You can still turn the camera with the Disk or Tech panel open.

For two players on one device, enable **Split screen for two local players**
in the camera settings. Each player controls their own third-person camera.
Scenes and vehicles use the shared view. The camera setting for solo play
stays as you left it.

## Gestures

A gesture is a movement you ask your Digimon for: it waves, dances or falls
on its face. It is a picture only. Your Digimon stands all the while, so a
gesture never protects it, moves it or changes anything in the game or in
your save.

| Gesture | Chat word | How long | Where |
| --- | --- | --- | --- |
| Victory | `/victory` | ends by itself | everywhere |
| Wave | `/wave` | ends by itself | everywhere |
| Dance | `/dance` | until you stop it | everywhere |
| Spin | `/spin` | ends by itself | everywhere |
| Shadow Box | `/shadowbox` | ends by itself | everywhere |
| Breakdance / Somersault | `/breakdance`, `/somersault` | ends by itself | everywhere |
| Fist Up | `/fistup` | ends by itself | everywhere |
| Help! | `/helpme` | until you stop it | everywhere |
| Rest | `/rest` | until you stop it | lobby |
| Dizzy | `/dizzy` | until you stop it | lobby |
| Play Dead | `/playdead` | until you stop it | lobby |
| Fight Pose | `/fightpose` | until you stop it | lobby |
| Show-off | `/showoff` | ends by itself | online, boosters and staff |
| Power Up | `/powerup` | ends by itself | online, boosters and staff |
| Big Finish | `/bigfinish` | ends by itself | online, boosters and staff |
| Royal Salute | `/salute` | ends by itself | online, staff |
| Thunder Strike | `/thunderstrike` | ends by itself | online, staff |

The sixth depends on your form: the four rookies do a Breakdance, every
digivolution a Somersault. Rest, Dizzy and Play Dead look like sleep, stun
and defeat, so they stay in the lobby, where nobody can take them for the
real thing; Fight Pose is how a Digimon stands in a field anyway. Some forms
stand in the lobby with some weapons just as they do in a field (the four
rookies with fists or a gun, for example): their Fight Pose is their guard.

**The wheel** holds eight gestures. [Discord boosters](#discord-booster-looks)
can use Show-off, Power Up and Big Finish online. Moderators and administrators
can also use these three, Royal Salute and Thunder Strike. Kuzuhamon MM
can perform the same gestures as the other forms.

- **Controller:** hold **D-pad Up**, tilt the right stick to a gesture and let
  the D-pad go, as quickly as you like. With one hand: tap D-pad Up without
  touching the stick and the wheel stays; aim with the
  stick or step round it with D-pad Left / Right, then **A** plays, **B** or
  D-pad Up closes it.
- **Keyboard:** hold **B**, move the mouse and let go. Or press B and then a
  number from **1** to **8** (1 is the top, then clockwise). While this wheel
  is open the mouse only aims; then its pointer is back where it was.

A tapped wheel closes by itself after 8 seconds. While it is open your
Digimon stands still and the game runs on. It opens while your Digimon stands
or walks and nothing else is in front (a menu, a quick panel, a talk, a
scene); a hit closes it. With several controllers on one machine every player
can open it, one at a time.

**Without the wheel:** the second screen's **Gestures** tab (the lower screen
of an AYN Thor, or the window over the game) shows the wheel's gestures as
large buttons; a tap plays one and does not pause the game. **F1 >
Gestures** (in Android's menu **Controls > Gestures** or **Online >
Gestures**) offers *Play* for each gesture. If the menu pauses the game,
close it to let the gesture start. While you play online the
[chat](#chat) takes the words from the table: `/wave` or `/gesture wave`, and
`/gesture` alone lists them. Nothing of that is sent as a chat line, so the
chat's limits do not count it and a mute does not stop it.

**What ends one.** Walking, jumping, attacking, guarding, using an item or a
technique, a hit, a talk, a scene, a panel or a menu of the game, and leaving
the stage. Choosing a gesture that stays a second time stops it, another
gesture takes over from the one before. If your Digimon does not stand within
a second of your choice, the game says "Stand still to use a gesture."

**Who sees them.** Everybody at the same screen, and online or in a LAN game
the other players where you are: in the lobby, in a field, in a dungeon. Who
joins later sees a gesture that stays, too. While others are with you, yours
starts a tenth of a second after you chose it, so that it starts for all of
you together. Online and in a LAN game you can start three at once, then one every
3 seconds ("Wait a moment"); offline there is no limit. *Show other players'
gestures* switches the others' off: their Digimon then just stand there. If
one of you blocked the other, neither sees the other's gestures; a chat mute
does not stop them.

**Your own wheel** (F1 > Gestures; `[gestures]` in settings.ini): *Place 1*
to *Place 8* are the wheel's places, clockwise from the top; a gesture that
another place has swaps the two. *Reset the wheel* puts the first eight back.
*Wheel button* is D-pad up, the left or the right stick pressed, View / Back
(it no longer opens the F1 menu then, it only closes it; F1 opens it, on
Android the Back key. On the AYN Thor this button is SELECT, which never opens
or closes the menu; the Back key does both as before) or off. *Wheel key* (on the PC) is B, another free key or off, and under *Direct
keys* each place can have a key that plays its gesture at once, without the
wheel. When a control of the game, or for a key also the chat, has the same
button or key, that one wins and the page says so.

## The START menu: loadout and discards

**Favorites.** Open **START → Folder → Device Folder**, highlight a
device and press **X**. An **F** marks it. Press X again to remove the
mark. **Y** still equips a device. You can equip and store favorites.
Remove the mark before selling, breaking, discarding, giving away,
trading or fusing one. The mark stays with the item after saving or
changing areas.

Since 0.2.3 the START menu (the status window) changes the weapons
in the Weapon Slot, which only the Digi-Lab in the Main Lobby could do
before, and disks can be thrown away. It works wherever START opens the
menu: alone, in local co-op, in LAN games and online, also in your own menu
window in an online field or dungeon, where the world runs on while you
choose. What changes which Digimon you have stays in the Digi-Lab:
digivolution (and the strongest weapon it puts on), the Digi-Elf's next
Rookie, *Select a Digimon.* for another local player, and the lab's HP and
MP refill when you leave it with a change. The menus use the game's own
texts, so they read the same in English and in the German translation
(German words in brackets below).

**Weapons.** START > Equipment > Weapon Slot (*Ausrüstung > Waffen-Slot*),
then a socket, opens the Digi-Lab's menu:

- *Equip Weapon Unit.* (*Waffeneinheit ausrüsten.*) opens the whole Device
  Folder as the Digi-Lab shows it, twelve items a page with the stats
  preview; only weapons can be chosen. A folder weapon goes into the socket.
  A weapon of one of your other sockets keeps its equipped mark and can be
  chosen too: the two sockets swap, which replaces the old *Exchange Weapon
  Unit.* order change. Greyed and not selectable: the boards, accessories
  and chips between the weapons, unidentified weapons, the socket's own
  weapon, and the weapon of socket 1 while the socket you edit is empty
  (socket 1 is never empty). A weapon your
  Digimon cannot use (its form or weapon skill) answers *This Item cannot be
  equipped.* and nothing changes.
- *Edit Slot* (*Slot bearbeiten*): the chips of socket 1's weapon, as
  before.
- *Remove Equipment* (*Ausrüstung ablegen*): sockets 2 and 3 only; the
  weapon goes back to the Device Folder.
- Equipping a weapon from outside the three sockets in socket 1 releases
  the shared chips into the Device Folder. The Mods panel shows the pockets
  of the highlighted weapon. Put it in socket 1 to edit its Mods.

**Switching between sockets.** Online and offline, equip up to three
weapons here, then tap D-pad Left or Right during play. This rotates the
usable weapons through socket 1, skipping empty sockets and weapons your
Digimon cannot use. Shared Mods stay in place, even when the weapon in
your hand cannot use them. With the new fight rules, a weapon can also
remember its own first Mod. If none of the equipped weapons has room
for a Mod anymore, the game releases it in your Device Folder, even
when full. Offline this happens immediately. Online, return to the
lobby. A character with stuck Mods from an older version recovers them
on the next offline or online load. LAN keeps the previous rules.

Armor Slot and Sub Slot work as before (boards, accessories and their
chips were always in the START menu).

**Auto Equip with Z.** In START > Folder > Device Folder, press Z (right
shoulder by default) for a preview. Press Z again to see the Mods. A applies
the whole preview. B cancels. You return to the same page and line.

- Only identified gear your character can wear from the bag is considered.
  Favorites take priority, even over a stronger item. Among the rest it
  compares weapon strength, Core defense or the Board's main stat, including
  upgrades. The first three weapons go into your sockets, strongest first
  within each group. All three can be the same type.
- Existing Mods stay where they fit. Spare Mods fill open slots on the
  active weapon and Core. Any Mod that no longer fits stays in your bag.
  Check the Mods page before confirming.
- This is a one-time action, available online, on LAN and offline. It never
  takes gear from the bank or turns on equipment sets for online characters.

**Test loadouts for admins and testers.** In an online game, close your
menus and use `/bestequip` while standing or walking. It raises all nine
Tech Skills of your active form to their current level cap and equips the
three strongest usable weapons by base strength, a high-defense Core, a
combat Board and trained Mods. Use `/bestequip bash` to choose only Bash
weapons. Shot and Crush need at least level 3.

The command reuses identical items, including Favorites, and adds missing
ones to your bag. Leave up to 17 spaces free. Previous gear stays in your
bag and your bank is untouched. If there is no room for the complete set,
your skills and equipment stay as they were. Timed runs exclude this command.

In the game chat, test accounts can use `/setxdata 500` to set their own
character's X-Data total to 500. Enter a total from 0 to 9,999. This
replaces the previous balance. Admins use `/setxdata me 500` for themselves.

**Online practice for admins and testers.**

Choose a non-Randomizer character and enter the main lobby on the difficulty
you want to test. Type the commands in game chat. Only admins and test
accounts can use these tools.

| Command | What it does |
| --- | --- |
| `/setboost str 100` | Sets the saved form's Strength bonus to 100 and reports the full shop price from zero (1,050 X-Data). |
| `/setboost str 0` | Removes the Strength bonus. The balance stays the same in both directions. |
| `/boss list` | Lists all 15 practice destinations. Each of Daemon's three phases has its own entry. |
| `/boss 15` or `/boss Daemon 3` | Starts a solo visit to Daemon's final phase at your current difficulty. |
| `/autorevive on` | In a solo stage or boss practice, refill HP on each lethal hit. Non-lethal hits still take HP. MP stays unchanged. |
| `/autorevive off` | Restore normal knockouts. Returning to the lobby or another player joining also clears auto-revive. |

Use HP, MP, STR, DEF, WIS, SPI or SPD (DEX also works) and a boost total
from 0 to 99,999. This is the bonus alone. The stat shown in combat still
uses the game's caps. Wait for a form change to save before setting boosts.
**Boosts and X-Data balance changes are saved.** No X-Data is spent or
refunded when you set a boost.

**F1 > Digimon Lexicon > Enemy stats** shows the nearest active enemy's
current HP and effective stats. Select a species, area and difficulty for
reference values. The listed EXP is the base reward for a normal fight.

Practice awards no items, EXP, skill growth, story clears or leaderboard
times. Disks you use are spent. Hold Down for two seconds to leave. Scored
runs do not allow auto-revive.

**Quick equip with Y.** In START > Folder > Device Folder the hint line
reads *Select an Item. Y Equip* (*Wähle ein Item. Y Ausrüsten*), with the
picture of your controller's Y button (keyboard I, see
[Controls](#controls)). Y on an item puts it on without the Equipment
page:

- a weapon opens the socket cursor (*Select the socket.*) with the stats of
  the weapon in hand; A on a socket equips it there (the socket's weapon
  goes back to the Device Folder; in socket 1 the chips come off and the
  weapon is in your Digimon's hand at once), B goes back;
- an armor board opens the Armor Slot, an accessory the Sub Slot; A equips
  it (the old board goes back to the folder and its chips come off), B goes
  back;
- afterwards the list is back on the same page and line;
- chips (they go into a weapon or board with Equipment > Edit Slot, as
  before), equipped items and unidentified items answer with the error
  sound; an item your Digimon cannot use yet answers *This Item cannot be
  equipped.*

A on an item still opens *Break / Sort / Give*.

**Throwing items away.** B or *No* on the way changes nothing.

- Devices: START > Folder > Device Folder (*Ordner > Geräteordner*) > an
  item > *Break* (*Zerstören*), then *Break Item?* > yes. Equipped items
  cannot be broken, as in the original.
- The ten start weapons (the practice weapons such as the Blunt Axe and the
  Slash Sword), which the original never let go, now break and sell (shop
  *Sell*, for 0 bits: their price) like any other weapon once they are not
  equipped. Your last weapon never goes: a weapon leaves the Device Folder
  only while another weapon stays there that your Digimon can equip now
  (its form and weapon skill; an equipped weapon counts), and only while
  each of your Digimon's forms keeps a weapon it can use. Each form has its
  own weapon skills, and a form you reach later starts with 1 in every
  skill, so it can wield only a start weapon or one of the four weapons
  that need skill 1 (Battle Hawk, Long Sword, Dyno Tooth, Kamikiri Maru);
  the Digi-Lab only lets a Digimon become a form that has a weapon it can
  use. So your last start weapon stays in the folder until one of those
  four weapons is there too, and the last of those four stays while no
  start weapon is left. Otherwise *Break* answers *This Item cannot be
  damaged.* and the weapon is greyed in the shop's sell list and the bank's
  deposit list.
- Disks: START > Folder > Disk Folder (*Disk-Ordner*) > a disk opens *Break
  / Sort / Give* now, as the devices do (the original had only *Sort /
  Give*, so those two moved one line down). *Break* asks *How many?* when
  you hold more than one of the disk (up raises the count, from 1 to all),
  then *Break Item?*. The B. Pack and the Key Chain cannot be broken. A disk
  whose last copy you break keeps its place in the folder, as when you use
  the last one.

**A full folder.** The Device Folder holds 36 devices and the Disk Folder
nine of each disk. When there is no room the original leaves a drop lying
without a word, and A attacks instead. The game now shows a notice at the
top right: *Device Folder is full* or *Disk Folder: 9 of this disk*, with
the way to *Break* in the START menu. It shows at most once every 30
seconds per player, only on the screen of the machine that player plays on
(with several local players it names the player), and like every port
notice it is English. The drop waits for you: alone or in local co-op the
world stands still while the START menu is open; online in a field it runs
on, and a drop can vanish meanwhile.

**The game's own help says otherwise.** The help in the Home Server's
Commander Room (stagML02) keeps the original's words, which describe the
old rules: lines mswk202835, mswk202974, mswk203002, mswk203804,
mswk203805, mswk203884, mswk203886 and mswk204232 say that a Weapon Unit
from the Device Folder can only be equipped into, or taken out of, the
Weapon Slot at the Digi-Lab, or that the START menu only changes the order
of the equipped weapons; mswk202973 sends you to the START menu's exchange
function, which is now the swap in the list above. The rest of that help
is still right.

**Playing together.** Every machine of a LAN or online game needs the same
release: an older game reads the same button presses in these
menus differently, so the LAN version (45) and the online protocol (52) went
up with it in 0.2.3, and again in 0.2.5 (54 online, LAN version 46), which
breaks and sells the start weapons; see [LAN and direct play](#lan-and-direct-play) and
[Requirements and messages](#requirements-and-messages). Save states saved
by an older release whose recorded presses walked through these menus may
replay differently; the game says so when it loads one.

## The Appraisal Keeper: weapon fusion and loot boxes

Since 0.2.6 the Appraisal Keeper opens a menu of three lines instead of his
list at once: *Appraise an Item.* (as before), *Upgrade a Weapon.* and *Buy a
Loot Box.* Both new things are additions of this port; the original game has
neither. They work alone, in local co-op (the player who talks pays and
receives), on LAN and online.

**Weapon fusion.** Five weapons with the same name and the same letter become
one weapon of the next letter: five Kamikiri Maru α become one Kamikiri Maru
β. After ε the series goes on to the next weapon of the line: five Kamikiri
Maru ε become one Kurogane Maru α. The new weapon takes the best +N and the
best Mods of the five, and an equipped weapon among them stays equipped. The
fee is half the new weapon's shop price, so a fusion never earns bits. The list
shows how many of each weapon you hold (five are needed); the next window
lists exactly which five go, and says before the question when a better +N or
Mods of one of them is lost, or when none of your Digimon can hold the new
weapon yet (then the cursor starts on *No, go back.*). Start weapons,
signature weapons, unknown items and the last weapon of a line are never
listed. Chips in a weapon are folder devices of their own and are never lost.
Every form keeps a weapon it can use, as with Break and Sell.

**Loot boxes.** A box costs **10,000 bits** and holds one thing. Bits only:
the port never sells boxes for real money, and there are no timers, no
limited boxes and no buying several at once. *Show the odds.* shows the whole
table below before you pay, and the question's cursor starts on *No.*
Before the money goes the keeper checks, whatever the box holds: 10,000 bits
in hand (the bank does not count) and a free place in the Device Folder. With
more than 8,999 X-Data the question warns that X-Data over 9,999 is lost.

What is in it (out of 100 boxes):

| Content | Chance |
| --- | --- |
| a weapon (10 lines, equally likely) | 35 |
| a Mod Chip (15 families, equally likely) | 25 |
| a Board (14 kinds, equally likely) | 20 |
| X-Data: 200 (60 of 100), 500 (30) or 1,000 (10) | 12 |
| a Core (3 lines, equally likely) | 8 |

How good it is:

| Luck | Chance | Weapon, Core | Board, chip |
| --- | --- | --- | --- |
| Normal | 60 | the base grade | the base grade |
| Good | 28 | 1 grade better | the base grade |
| Great | 10 | 2 grades better | 1 grade better |
| Super | 2 | 3 grades better | 2 grades better, at most the last one |

*Great!* and *Super!* are shown only when the grade really is higher.
Mods (weapons and Cores): none 40, one 28, two 18, three 9, four 4, five 1 of
100. +N (weapons, Cores, Boards): half of them have one, from +1 up to +100,
but never above your level. Chips have no +N.

The base grade follows the **highest level any of your Digimon's forms has**
(switching forms changes nothing): weapons the best grade the weapon shop
stocks at that level, at most grade 22 of 25 (grade 1 up to level 9, 7 at
37-41, 10 at 52-60, 14 at 78-82, 18 at 98-102, 22 from 118); Cores two grades
below the best your level can wear, at most grade 6 of 9; Boards α up to level
112 and β from 113; chips α up to level 72 and β from 73. So a Board or a chip
from a box is at most γ, and at most δ in the four RAM and Defence ROM families
(they have five grades; ε is never in a box). The odds pages 3 and 4 show the
four grades for your own character. Below level 60 the first page says that
better things come with a higher level.

**Your series.** The boxes are numbered (*Box No.*), and what box No. N holds
depends only on your character (its ID and name), N and your highest level:
the same box every time you get there. Loading an older save brings back the
bits, the folder and the number together, so the next box is the same one
again; a copy of your save on another PC goes on with the same series; every
character, and every local player, has a series of its own. Online the server
keeps the number with your character: a box opened and then lost by a crash
before the next upload is the same box when you come back. The number is
stored in three bytes of the save box that the original game never uses
([SAVES.md](SAVES.md)).

**Playing together.** Everyone needs release 0.8.0 to play together online or on LAN.
Older releases can still play offline.

## Quest groups

Accept a Digi-Elf quest in the lobby and select your difficulty. Open **Online >
Quest groups** or use chat. A leader with space can post for five minutes with
`/lfg post` and remove the listing with `/lfg close`. Use `/lfg` to see groups,
then `/lfg join NAME` to ask the leader for an invitation. Each player can use
`/lfg check` within the same minute. Run it again to see the latest replies.
A match compares quest, step and difficulty. Each player still needs to meet
the personal quest requirements.

## Combat and display

With New fight rules, a rare enemy can have one special trait or two on Ultimate.
Each trait adds 25% EXP within the combined cap. In Ultimate story boss fights
the arcs show which sides still have a guard. Break a guard during a charge
to interrupt a special attack. Pulse hits the inside of a circle, Ring hits the space between circles and Cross leaves the diagonals open.

Open **Display > HUD layout and effects** to move the HP and MP panels, map and chat,
adjust effects or enable attack warnings. Each camera keeps its own layout.

## Enemy health

A red bar above an enemy shows current and maximum HP. To hide it, open
**Pause > Options > Players > Enemy HP**. Player name tags have their own
setting. Enemy bars disappear when you open a game window.

## Buying back gear and salvaging items

At a merchant in the shop area choose **Sell > Buyback + X-Data**.
Buy back a device for the Bits you received during this visit. Closing
the merchant clears the list. Disk sales and Security Holes are excluded.

Salvaging an identified weapon, core or board destroys it permanently.
Blue gives 1 X-Data, green 2, yellow 3, orange 4 and pink 5. The full
amount must fit. Favorites and equipped gear are protected.

## The X-Data shop: raising values

The X-Data Keeper in the lobby's Central Area raises the values of your
Digimon. Since 0.3.0 the price of the next point follows only how often that
value has been raised. This rule is the port's own; it is the same alone, in
local co-op, on LAN and online, and no setting changes it, not even the
*Original* preset.

**The price.** The first points cost 1 X-Data each. For Strength, Defense,
Wisdom, Spirit and Speed every 5 boosts in the value add 1 to its price, for
HP Max and MP Max every 25. No point costs more than 400.

| Boosts in the value | Strength to Speed: +1 | +10 | +100 | HP Max, MP Max: +1 | +10 | +100 |
| --- | --- | --- | --- | --- | --- | --- |
| 0 | 1 | 15 | 1,050 | 1 | 10 | 250 |
| 50 | 11 | 115 | 2,050 | 3 | 30 | 450 |
| 100 | 21 | 215 | 3,050 | 5 | 50 | 650 |
| 250 | 51 | 515 | 6,050 | 11 | 110 | 1,250 |

A full wallet of 9,999 X-Data buys 313 points of Strength when it has no
boosts yet, or 694 points of HP Max.

**What counts.** Each value counts on its own, and so does each form: raising
Strength leaves the price of Speed alone, and a form you reach later starts at
1 X-Data. Points from Plugs you found count like bought ones. While you choose
a value, a line shows its boosts, for example "Boosts: 24. Price +1 for every
5." Everything bought in earlier releases stays and counts, and nothing is paid
back.

**Several points at once.** Choose a value with A. If you can pay for more
than one point, the game asks how many: *+1*, *+10* or the most you can pay for,
up to 100 at once, each with its full price ("+10 for 63 X-Data"). The next
window shows the X-Data you would have left, then the game asks once more before
you pay. B goes back to the list and costs nothing. Strength, Defense, Wisdom,
Spirit and Speed each reach 9,999, or 99,999 on [Ultimate](#ultimate-difficulty).
HP Max and MP Max each reach 99,999 on every difficulty.

Ability chips keep their own prices, and HP and MP are still full when you
leave. In local co-op and on LAN the player who talks to the keeper chooses,
pays and gets the points. All [LAN players](#lan-and-direct-play) need the
same game release. A save state from an
older release keeps the old prices for a while ([Saves](#saves)).

## Saves

Offline and on LAN the game saves in the save room, onto the memory card
in slot A or B, four boxes per card. The PC version keeps each card's Digimon
World 4 file in one file next to the program: `saves/savedata.dat` (slot A)
and `saves/savedata_b.dat` (slot B; the slot holds a card once that file
exists, or with `[data] card_b = inserted`). The file holds exactly the bytes
of Dolphin's `B2-GDJE-NDMWSaveData.gci`, so renaming it moves a save to
Dolphin and back. Every save first keeps the previous file as
`savedata.dat.bak`, and the new file replaces the old one only once it is
completely written. The F1 menu's Saves tab and the Settings tab show where
the save lives.

- **From an older build:** a save of an older build in `saves/GC/USA/Card A`
  (or `Card B`) is copied into `savedata.dat` (`savedata_b.dat`) once at the
  first start; the old file stays where it is (`[data] save_migrated` in
  settings.ini records it). Should the copy fail, the game says so and tries
  again at the next start; a damaged old save is not copied, and the game says
  that too (a notice at the start and the F1 Saves tab).
- **Playing on Dolphin's saves:** `[data] cards = <folder>` plays from a GCI
  folder root instead (for example Dolphin's `GC/USA` folder, so both play on
  the same save). `--card-dir` does the same for one run.
- **Importing GameCube saves** (F1, Saves tab, or `--import-save`; on
  Android F1 > Saves > *Import a GameCube save*, the file from Android's
  picker): Dolphin /
  GCMM / Swiss `.gci`, GameShark `.gcs`, MaxDrive / Action Replay `.sav`,
  memory card images `.raw` / `.gcp` (Dolphin, Nintendont, card dumps) and
  GCI folders. The preview shows each box (name, Digimon, level, Bits, story
  phase, forms); the chosen boxes go into the chosen boxes of slot A or B, or
  the whole save replaces the current one. The current save is first copied
  to `saves/backups/savedata-<date>-<time>.dat`. The game keeps no play time
  per box; the preview shows when the file was last saved (its card
  directory entry's time). Importing is off during a LAN session.
- **Command line:** `DW4_PC.exe --save-info FILE` prints the preview,
  `DW4_PC.exe --import-save FILE[:BOXES] [--import-slot A|B]` imports
  (`BOXES`: `all`, the default, `1,3` for the same boxes or `1>2,4>1` to move
  them) into the save files (or `--card-dir DIR` / `--save-file FILE`), then
  exits. `--save-file FILE` makes any run use that file for slot A
  (`<name>_b<ext>` for slot B).

More about the files: [SAVES.md](https://github.com/Dekirai/DW4_PC/blob/main/docs/SAVES.md).

<a id="kuzuhamon-maid-mode-in-your-own-saves"></a>
**Kuzuhamon MM in combat.** Stab is her weapon specialty.
Impact takes the place of Raise from level 23 and 661 Blast skill.
The five ranks require 661, 961, 1291, 1691 and 2191 Blast skill.
Other forms keep their techniques.

**Kuzuhamon MM in your own saves** (from 0.4.0). A character whose story
has finished Normal finds her at the Digi-Lab: *Digivolve*, last page. That also
holds for a save that finished Normal in an older release, and in its Hard and
Very Hard stories. The game says so once. She starts at level 1 with EXP, weapon
skills and boosts of her own.

- She belongs to the save, not to the machine. In local co-op and on LAN only the
  players whose own character has finished Normal have her, whoever hosts.
- A GameCube, Dolphin and releases through 0.3.3 do not know her. The save works
  there: the character goes on as the strongest of its original forms. Her
  progress stays in the file, and back in this version you find her at the
  Digi-Lab as you left her.
- Save, copy into another box, import, cloud backup and save states all keep her.
  Releases before 0.4.0 cannot load a save state that includes her. Once
  you finish Normal, every new state includes her even if you play another form.
- A build without her figure shows her as Agumon and says so.

**Save states.** F5 saves and F9 loads state 1. Find all four slots in
**F1 > Settings > States** on PC or under **Saves** in the controller menu.
The program keeps them in `saves/states/state<N>.dw4state`. A state
is the snapshot taken when the running stage loaded plus every controller
input since, replayed on a new engine (a few hundred steps per second of play
load in well under a second); the game is deterministic, so the loaded state
matches the saved one exactly. They work after the title screens. Save states
are off in online sessions. A state saved with another version of the game
may replay differently in this one (0.2.3 changed how the game computes its
math, so states from 0.2.1 and before can end slightly apart): the game then
says "the replay differs from the saved session" when it loads it, and the
state plays on from where the replay ended. A state made in a part of the lobby
where you pressed D-pad Down (also in a window), or into which you came by
[fast travel](#controls), needs 0.3.2 or later. Other states of 0.3.2 also load
in 0.3.0 and 0.3.1, but those lack its repairs (the last boss's mechas, status
effects, drops behind barriers), so the replay can differ there. States of 0.3.0
and 0.3.1 load here and replay as they were played.

Use 0.8.0 for new save states. A state remembers the Randomizer settings
used in that stage, including any changes you made in F1 along the way.
Loading it with F9 replays those settings even if you have since changed
the character's settings on disk.

A loaded state never changes your saves: a save you made in that stage before F5
is not written a second time, and the box keeps what you saved in it last.

A replay repeats purchases too. So a state from release 0.2.10 or older keeps
the old prices and windows of the
[X-Data shop](#the-x-data-shop-raising-values) until the next stage load, for
example when you walk into another part of the lobby. Then the new prices
apply, and what you bought stays. The same goes for that state saved again
before the next stage load. States made with 0.3.0 have the new prices from the
start.

**Cloud backup.** F1 > Saves > *Cloud backup (online account)* keeps your
local save (slot A) on your online account: log in (or use a remembered
login), look at the backup and its five kept revisions, upload the local save
with a preview of its boxes, download the latest or a kept revision into the
local save (the current file is copied to the backups folder first) or make a
kept revision the latest again. Every overwrite is asked for first. It works
only outside online sessions; your online character is separate from it.

## Ultimate difficulty

Finish **Very Hard** in your own story. A previous clear counts too. At
**Game Start**, select that character and choose **Ultimate** directly
as the fourth difficulty. This also works for a Randomizer character
who has finished Very Hard.

Ultimate starts its own story. Open the areas again and collect their keys.
Your character keeps its levels, equipment and permanent boosts. Switching
back to Very Hard restores its own progress. Online, the Ultimate story
leaderboard records eligible times for the owner of the run.

Compared with Very Hard, regular enemies have 3 times as much HP in Death
Valley and Dry Land, 3.6 times in Venom Jungle and quest dungeons, and 4.2
times in Machine Pit. Bosses use separate values. The first Goburimon has
7,200 HP and gives 1,500 EXP solo before bonuses. Bring Spirit and elemental
resistance against enemy spells. Most enemies give 2.5 to 3.5 times their
Very Hard EXP. Equipment they drop gets two rolls for its bonus and keeps
the higher one. An extra roll can raise it to yellow from level 100, orange
from level 500 or purple at level 999.

Level 113 is a useful starting point because you can equip the last tier
of regular Boards. You can start earlier if you have cleared Very Hard.
From level 114, all 17 forms gain extra Strength, Defense, Wisdom, Spirit
and Speed on Ultimate. Each form keeps its own growth rates. Levels you
already earned count, and the bonus costs no X-Data. Level sync and
timed runs suspend it.

Your five main attributes can reach **99,999** each, including gear and
buffs. Permanent boosts stay on your save when you switch back. Lower
difficulties and level limits can temporarily reduce the values you play with.
The limits on HP, MP, resistances, skills and X-Data stay the same.

At very high values, extra points give smaller gains in combat. This starts
above 9,999 Strength or Wisdom for damage, 6,000 Defense or Spirit for
protection, and 5,000 Speed for dodging physical attacks. Speed still helps
your own attacks connect. Even at maximum Speed, enemies can still hit you.

Online, level 85 lets you join an Ultimate group even before you finish
Very Hard yourself. To host one you need your own clear. Defeating Daemon
on Ultimate earns **Beyond Very Hard**. For **Flawless Zone X**, avoid
losing HP through all three parts of the fight. For **One Against Daemon**,
keep all other seats empty from entry into Zone X until Daemon falls.
Stay connected until the award appears.

## Boss Rush and the weekly challenge

In the Home Server lobby press **D-pad Down** to open Fast Travel, then Left
or Right to reach **Challenges**. Enable *Lobby fast travel* first for
local or online play. This also enables the solo retry shortcut. Randomizer
characters cannot enter timed challenges.

**Boss Rush.** Clear Normal to lead a run on the first three difficulties.
For Ultimate you need a Very Hard clear. Pick the four final bosses or
all thirteen story bosses. Daemon's three phases count as one boss.
Play alone, in local co-op, over LAN or in an online party. On LAN, player
one opens the menu. Your difficulty sets the level limit for the whole
team, including the leader. The limits are 26 on Normal, 55 on Hard, 90
on Very Hard and 125 on Ultimate. You start each arena with full HP
and MP and have eight seconds between fights to change your loadout.
For **Beat the Clock**, finish The Finals in less than ten minutes of combat.
The breaks between fights do not count. Solo and team runs qualify. Online,
the server must approve the time first.

**Weekly challenge.** Each Monday at 00:00 UTC, the server picks a dungeon
and rules for the week. The website also groups weeks by their starting
Monday into calendar quarters. Solo and party scores are separate. Each
week your best listed time earns 100 points minus one for each distinct
faster time, down to one point. The server checks recorded inputs and
split times before listing a new weekly result. Your
first approved finish each week earns your account 30,000 Bits and 100
X-Data on the character you used. Repeat the run to improve your time.
In Forbidden Shrine and Captive Dungeon one fall always ends the run.
From January 4, 2027 the extra rules rotate every Monday. The first
week blocks HP disks, healing MP Techs, HP drain and the HP refill
on level-up. Your maximum HP can still grow and MP still refills. The second ends
the run on the first fall. The third uses the dungeon's usual rules.
The fourth combines both restrictions. MP disks and cures still work.
When the board has a public time, the HUD compares your timer with
the solo or party leader at the start. The server confirms your final time.

To play either challenge on Ultimate, clear Very Hard first. Offline and
on LAN the host needs this clear. Online every participant needs it.

For the five fastest public times, open **Online > Chat > Challenge times**
in the controller menu. Choose solo or party for this week. For Boss Rush,
choose the course, difficulty and group size. The reply is private and leaves
your draft message intact. On PC or Android you can type `/weekly party`, `/weekly solo` or
`/rush all hard 2`. The last example shows All Story Bosses on Hard in pairs.
Use `finals` for The Finals, `normal`, `vh` or `ultimate` for the other difficulties and
1 to 4 for the number of players. Only listed teammates appear by name.

**Playing together.** Online, the leader chooses a solo or party start.
Open Challenges within 20 seconds to accept the invitation. Nobody can
join after departure. The clock keeps running in the in-game menu. Offline,
F1 pauses the game by default. Hold D-pad Down outside a menu for two
seconds to leave. If the leader leaves, the
attempt ends for everyone. Your own story returns when you leave. You keep
EXP and skill gains. Disks you used stay spent. There is no ordinary loot
or event bonus in a timed run.

**Checking your pace.** The Status tab on a second screen shows your
current time and your previous best on this device. A minus sign means
you beat a previous split. After a solo attempt, tap D-pad Down in the
lobby while the result is visible. Confirm *Retry solo* with A for
another attempt. A new week or a party invitation can close this shortcut.

## Randomizer, rebalancing and cheats

**Offline**, open **F1 > Cheats**. On a controller, choose *Randomizer*
on the Cheats page. On [LAN](#lan-and-direct-play) the host chooses the
settings for everyone before starting the session. [Online](#online-randomizer-characters),
you choose a mode when you create a character. Cheats and rebalancing are
unavailable online.

**Cheats** (god mode, infinite MP, one-hit defeats, refills, levels and Bits
per player) last for the session. **Rebalancing** saves your EXP and damage
rates in `[gameplay]` (`exp_rate`, `damage_dealt`, `damage_taken`). Set each
to 100 for the original rate. The range is 10 to 1,000 percent. Cheats and
rebalancing pause achievements.

### Choosing a Randomizer mode

| Mode | What changes |
| --- | --- |
| **Normal** | Original loot, enemies, starting weapons and dungeon entrances. Offline, set the seed to 0. |
| **Randomizer: Light** | Each place has its own loot. Enemies change by wave. You start with your specialty weapon, a Shot Pistol and a random third weapon. |
| **Randomizer: Full** | Everything in Light, plus shuffled dungeon entrances within each area. |
| **Randomizer: Chaos** | Full with a separate draw for every ordinary enemy. A wave can contain several families. |
| **Randomizer: Custom** | Start with Chaos online and choose six switches. Offline, edit the settings directly. |

Offline, choose **Light**, **Full** or **Chaos** to fill in the settings below. These
keep your seed if you have one and pick one if you don't. Use *New seed*
to try another layout or enter the same seed and options as a friend to
play the same layout. You can also change the options separately.

- **Loot per place** gives fields and dungeons their own selections of
  equipment. If you find a particular weapon type in a dungeon, look for
  it on the other floors too. Items stay in their strength range. The shuffle
  keeps key items, signature weapons, EXP Boards and BIT Boards in place.
- **Start weapons** gives a new character a weapon matching their specialty,
  a Shot Pistol and a random third weapon. All three are usable at the start.
  Changing this option later leaves your existing equipment alone.
- **Enemies** lets you change ordinary waves. Choose one family per
  wave (`wave`) or let the game draw each enemy separately (`each`).
  The new opponents bring their own attacks and sounds. Each keeps the
  original opponent's HP, strength, defence, EXP and drop chances. The game
  favours families from the same area and can bring in enemies from farther
  away. Bosses and scripted story fights stay in place. If a replacement
  falls off the map or never lands, it counts as defeated without a drop.
- **Loading zones** (`dungeons`) shuffles dungeon entrances within each
  area. Humid Cave and Cliff Dungeon can swap places, as can Sand Labyrinth
  and Ancient Ruins, or Mecha Nest and Electro Mine. Geko Path, Vine
  Tunnel and Vein can lead to any of the three. An entrance can keep its
  original destination, but at least one changes. There are 47 layouts.
  The exit prompt tells you where you are going. Leaving the dungeon
  takes you back to the entrance you used. Towers, quests, the fortress,
  boss stages, the lobby gate, Gate Disks and defeats keep their usual
  destinations. If your old save uses the earlier rule that moved every
  entrance, it keeps that layout.
- **Shuffle elemental weaknesses** rotates elemental resistances by enemy
  species. Try a different element with your weapon or MP Tech.
- **Extra weapon shop offers** adds a seed-based selection to the weapons
  on sale. The regular stock stays available.
- **Shuffle field links** mixes selected two-way routes in the first
  three areas with nearby dungeon routes. Follow the destination on
  the exit prompt. Locked routes keep their normal requirements.
- **Shuffle dungeon keys** moves the keys within each set that opens a
  shared gate. You can collect the entire set before that gate.

### Your offline save

When you start a Randomizer game, player 1's character keeps those
settings. You can change them for your next game without changing this save.
Loading an older character that has no Randomizer settings still gives you
the original game. A character from an older Randomizer run keeps its
original shuffle, including the old item drops.

Open **F1 > Cheats** to see which rules the current save uses. To change
them, choose the settings you want, then select **Bind the settings below
to this save**. To switch off the shuffle for this save, select **Play
this save without the randomizer**. Both choices survive a restart.

When you copy a save to a new device, take `randomizer.ini` with it. You'll
find it next to `saves/savedata.dat` or your chosen save file, or in your
GCI root with `--card-dir`. If you use `[data] cards` to play from a Dolphin
folder, the file stays in `saves/` beside the program. Each character has
its own entry. The optional `randomizer_<UNIQUE>_spoiler.txt` beside it
lists the seed, loot by place, dungeon entrances and enemy pools for the
options you chose.

On LAN, everyone plays with the host's rules for that session. Your own
offline settings and your [online characters](#online-randomizer-characters)
stay separate. Randomizer runs have their own [best times](#best-times)
and [achievement lists](#achievements).

## Results after a boss

After a dungeon's boss a panel stands for a few seconds at the top, where the
boss's HP bar was: the place, the difficulty, how long it took, and a row for
each player in the order and the colours of the HUD.

- *Damage*: the HP your hits really took from enemies, in the whole dungeon.
  Damage by poison is not counted.
- *Defeated*: the enemies whose last hit was yours.
- *Best hit*: the biggest number that flew up.

The best number of each column is gold. There is no ranking, and alone nothing
is gold. The time runs only inside the dungeon: loading, the lobby and the way
there do not count. In Barbarian Cave it is the original's own clock.

- **When.** With the figures' cheer, or as soon as you can move again. In the
  quest dungeons with a boss it waits until the message and the scene are over;
  Forbidden Shrine and Dungeon of Doom show it in the lobby. Undead Yard and
  Trader Hall have no end of this kind and no panel.
- **How long.** Six seconds after you can move again. The game goes on below
  it, and an attack does not close it. The START menu, a talk, the next stage
  or a new boss closes it at once, and so does a click or tap on it, or B while
  nobody can move yet. A server notice or an offer to go along comes first.
- **Online results.** Since 0.4.0 every player's game sends its own numbers,
  so everybody sees the same table even when you were on different floors.
  The longest time counts. If you follow the others to
  the next floor, the time you were on your way counts, too. Behind the name of
  somebody who came later stands *joined later*.
- **A dash** means a player's results are incomplete. For example, they came later, left for a
  while or were on another floor, or your game lost sync with the group and had
  to catch up. Nothing is gold while a dash stands. If nobody tells you the
  numbers from before you came, *Since you joined* stands in the difficulty's
  place, and everything counts from that moment.
- **Again.** *F1 > Achievements > Results* keeps every table until you close
  the game.
- **Off.** *Results after a boss* (F1 > Settings, on Android F1 > Display;
  `[hud] results`). It is only this device's picture and changes nothing in the
  game.

### Best times

Times under the new fight rules have a separate list. Your earlier records
remain available with the original rules.

*F1 > Achievements > Results* also lists the best times on this device, below
the last results: a line for each dungeon and difficulty, with a time for one,
two, three and four players. When you beat one, the panel after the boss says
*New best time* and how much faster you were ("-0:12.4"), and the time is gold
in the list until you close the game.

A time counts when

- you play the dungeon from its first floor to its end, and it was not begun
  before you came,
- you stay in it: a trip to the lobby or into the field ends the attempt, and
  so does a loaded save state,
- no cheats or rebalancing values are used, and no administrator helps.

The number of players is the most there were at once, also when some of them
left before the end. A tower counts together with the fight behind it (*Dome
Base* ends in *Apokarimon Space*). Runs with the [randomizer](#randomizer-rebalancing-and-cheats) have
lines of their own. The times stay in `saves/profile.dat` on this device, for
games alone, on LAN and online alike; nobody else sees them, and they count
with the achievements or the panel switched off, too.

## Achievements

There are 127 achievements in twelve groups (story, bosses, challenges,
levels, forms, techniques, collection, equipment, quests, combat, time,
together). The F1 menu's Achievements tab and the controller menu's
Achievements page list them with the date of each unlock and the progress of
the counted ones; a notice shows at the top right when one unlocks (*Unlock
notices*). When more than three unlock at the same moment, one notice names
their number, for example after an update that added some your counters already
reach. They are kept in `saves/profile.dat` next to the program (a `.bak` of
the previous file stays) and belong to this PC. Online play also counts for
your online account (see [Online play](#online-play)).

- **Online account.** Fourteen entries at the end of their groups say *Online
  account*. They cover weekly challenges, daily and weekly quests, friends, trades, following your party,
  bosses in someone else's game or in a group of four, and server events. Only
  the server can count those, so they unlock on your account and not here, and
  the totals above the list leave them out. All other 111 can be unlocked on
  this PC.
- **Hidden.** Two entries show neither their name nor their goal until you
  have them (the website keeps five late ones of the story secret too).
- **Equipment.** Signature weapons, coloured weapons, weapon fusion and loot
  boxes. "Own" means the Device Folder and the bank together, at the same
  time.
- **Levels.** The highest level of any form you have reached counts, whichever
  one you play (from 0.3.2).
- **Kuzuhamon MM** (from 0.3.2) counts like every other form where a
  number of forms, a level or a skill in any form is asked: *Halfway Evolved*,
  *Strong Foundation*, the level and the weapon skill entries. The two that ask
  for all sixteen forms (*Complete Evolution*, *Form Master*) mean the sixteen
  of the original game: she stands in for none of them and is not needed. She
  has no signature weapon, so Agumon's in her hand is no *Made for Each Other*.
- **Full Circle** asks for all 13 bosses (the nine of the dungeons and
  Apokarimon, MaloMyotismon, Lucemon and Daemon) on Hard or Very Hard without
  returning to the title. Those of the quest dungeons do not count. The game
  itself keeps such a round, too, and rewards it. Stay in one game for that:
  joining someone else's online game takes over that game's round in place of
  yours.

Rules:

- Nothing unlocks or counts while a cheat (god mode, infinite MP, one-hit
  defeats) or a rebalancing value other than 100% has been on in the running
  stage, after a save state was loaded in the running stage, while a save
  state replays, and in test runs. Fast loading does not matter.
- Randomizer runs have their own list, marked beside the unlock date.
  Signature weapons count in the new Light and Full modes. The older
  Randomizer rules still exclude signature weapon achievements.
- Every defeated boss counts, the story bosses again each time you beat them.
- The run achievements (a story clear never defeated, under 8 / 4 hours, only
  rookie forms, Very Hard alone) need a new character tracked since level 1
  that never played with a closed gate (cheats, rebalancing, a loaded state).
  Speed counts the in-game time without stage loads.
- In local co-op every player of this PC counts; online only this machine's
  player (story achievements count for everyone in the session).

## Equipment sets and appearance

Open **F1 > Gear** offline or in DW4 Online. In the Main Lobby or Digi-Lab,
save your three weapons, Core, Board and Mods to one of six slots per form.
You can compare a set before equipping it. Put every required item in your
folder first. You must still own the items. In online play, wait until you
are back in your own lobby and the previous save has finished. Equipping
a set queues an online autosave. LAN supports comparisons only.

In **Auto Equip**, drag effects up or down or use the arrow buttons. The
first effect has the highest priority. Auto Equip fills the Core before
the weapon slots and favours starred Mods within each effect. Select
**Keep installed Mods** to fill only free slots. Choose **Preview gear**,
review the changes and press **Auto Equip** to confirm. The Z shortcut in
the Device Folder keeps its usual rules.

The game remembers your priorities, sets and appearance on this device.
Each online box uses its own folder. A character without a local save path
keeps sets for this session only. Online teammates can see your chosen
designs, finishes, tints and poses. These choices do not affect damage.

## Digimon Lexicon

Find all 34 kinds for **Walking Encyclopaedia**. Open an entry to check
elemental weaknesses and resistances. For discovered drops, expand the
rates to see the underlying rolls. A final blow can use a separate table.
On the website compare your total with a friend who has a public profile.

The Lexicon fills itself while you play: every kind of enemy you meet gets an
entry, 34 in all, bosses among them. The F1 menu has it as the tab *Lexicon*,
the controller menu as a category of its own.

- **The list** shows how many you have found and how many you have defeated.
  *Order* (X on a controller) sorts it by the story, by name, by your defeats,
  or shows first what you have not found yet. A kind you never met stays
  "???" and only says in which area it lives.
- **An entry** shows the figure, turning, and the original's own words for it:
  its type, its attack and the description from the card the game shows at a
  first meeting, in your game language. A few kinds have no such card in the
  original, so their page has none. Below are your numbers: how many you
  defeated, how many of those wore a crown (it stands beside the enemy, in the
  colour of its rank), for a boss how often you won, and the day you first met
  it. Bosses you had defeated before the Lexicon came
  have the day of their achievement; where no day is known it is the day of
  the update.
- **Places and loot** shows where you have met that kind and on which
  difficulties. Select a place to see its drops. Each list opens after you
  meet the enemy there on that difficulty and see ten of its kind fall.
  The ten can be in different places and your teammates can land the last
  hit. For a boss, one win is enough.
- **Loot** groups the original drops by item type and rates them as
  *always*, *common*, *uncommon* or *rare*. *Last in wave* means only
  the last enemy in a group can drop it. The lists cover all floors and
  party sizes. Events and the Randomizer can change what you get. Ultimate
  uses the Very Hard base lists before bonuses.
- **Drop rates** lets you select a party size, then a wave list. The left
  percentage applies to a regular roll, the right to the last enemy in the
  wave. A dash means there is no such list. Each weapon grade has its own row.
- **Elements** shows your enemy's original Fire, Ice, Thunder and Dark
  resistances. Lower resistance means more damage from that element's
  techniques. A range covers multiple variants in the same place.
- Meet all 34 kinds to earn **Walking Encyclopaedia**. The online account
  and your local book count their discoveries separately.
- On a controller L1 and R1 in an entry go to the previous and the next one
  you have found. On a loot page they switch between difficulties where
  you have met that enemy. You can also tap the difficulty buttons.
- A small notice names a new kind when you meet it, never during a boss
  fight. It goes with *Unlock notices* in the settings.

What counts: your own defeats, and for a boss every win you were there for.
With cheats, a save state loaded in the running stage or rebalancing defeats
and wins do not count, as for the achievements; a kind you meet is found all
the same. Switching the achievements off changes nothing here. Defeats
from before this version are not lost, but nobody wrote down their kind, so
they stand as one number at the end of the list. In a run that mixes the
enemies up (the randomizer) no places are noted. Online your account has a
Lexicon of its own: each device shows what the account met there, and the
website has all of it together.

## Name tags

Name, level and HP / MP bars float over the players' Digimon. Open
**F1 > Settings > Players** on PC or **General** in the controller menu
to change them. The separate **Enemy HP bars and numbers** switch shows
current and maximum HP even with player names off. You can also change it in
**Pause > Options > Players > Enemy HP** or in `settings.ini`.

```ini
[hud]
overhead_labels=auto   ; auto (only with two or more players), all, off
own_label=true         ; My own name tag: also over your own Digimon, online also while alone
label_scale=100        ; percent, 50-200 (the size also follows the window height)
label_numbers=false    ; HP / MP numbers beside the bars
enemy_health=true      ; enemy HP bars with current and maximum HP
team_arrows=true       ; arrows to team mates outside the picture (online)
```

They are drawn by the PC over the game picture and change nothing in the
game. The tag sits just above the head and follows it when the head rises (a
jump, the leap of a charged attack), fades with the distance from the camera
and is hidden during stage loads, demos and cutscenes, status and shop
windows, the title and menu screens, and for a defeated player. Tags that
would overlap stack: the lower one, as a rule the nearer player's, keeps its
place, the other moves up with a thin line down to its player. A local
player's name starts with the colour of its HUD ring (red, blue, yellow,
green). When the picture hides a player (a wall or a pillar between it and the
camera) its tag turns faint, so it still shows where the player is. The text
uses Windows' Segoe UI Bold (else Arial Bold, else the menu's font).

*My own name tag* (on by default) is the switch for the tag over your own
Digimon. Online it shows also while you are alone, with the name of your
account, as the others see it, in pale yellow. Offline and on LAN *Auto* shows
tags, yours too, once two or more play. Turned off, you never see your own
tag; the other players' tags stay as they are. In couch co-op the own tag is
player 1's: the switch leaves the tags of players 2 to 4 alone. (*Other
players*, a choice of *Name tags* until 0.2.10, is now *Auto* with *My own
name tag* off; the game carries your setting over.)

Online every other player's tag shows the account name, as chat, the
Party page and the player card do (the name of the save only until the
account name has come in), coloured by how you know the player: party members
green, friends blue and staff gold. Other players can choose a colour with
a [Discord booster look](#discord-booster-looks). A purple **R** beside a
name identifies a [Randomizer character](#online-randomizer-characters).
It stays visible when you hide booster looks. These tags appear for the
players you play with in your own instance, also when you join a group that
is already playing, as well as for those of other instances in your stage.
For a moment while a player joins or leaves your group, its tag may show the
name of its save, white, until the server has confirmed who stands where.
The lines at the bottom of the screen that name another player of your group
("Watching Kim", "Waiting for Kim", "Kim stays here unless asked along",
"Kim is leaving this area - come along?") and the second screen's *Status* tab
use the same names. A guest who plays at a lower level than their own has both
in the tag, the own one in brackets: "Lv 33 (300)" ([Playing with a stronger
friend](#the-world)). Couch co-op and LAN show the names of the saves.

Online an animated *zzZ* floats over the tag of a player who has given no input
for five minutes, on the own screen and on everybody else's, until the first
input (controller, keyboard, mouse, touch or a chat line); it shows also while
that player has a window open and over your own Digimon with *My own name tag*
off, but never with *Name tags* off.

*Arrows to team mates* (on by default, online only): a member of your group who
is outside the picture gets a small mark at its edge, an arrow with the name
and an HP bar. In the lobby these are the party members in the same part of it.
One who is in the picture but so far away that the name tag has faded gets the
same mark without an arrow. The mark of a defeated member pulses and leads to
the capsule. The marks keep clear of the panels, the map, the chat and the
messages; without enough room only the arrow stays, or nothing. Size and
numbers follow the name tags' settings, and the marks also work with the name
tags off. These arrows appear only online. On LAN the original camera
keeps the group in view. The third-person camera follows your own Digimon.

## Discord Rich Presence

With the Discord desktop app running, Discord shows what you play:
`<Form> Lv <level>` (for example *WarGreymon Lv 42*), the area (*Death Valley:
Humid Cave*, names from the loading cards), the area's picture with the form's
picture on it, the difficulty as the small picture's text, and the time since
the game started; *In Menus* on the title and menu screens.

The program talks only to the Discord app on your PC, over its local pipe,
with its own small client (no SDK, no DLL, no login): it looks for the app
again every 15 seconds (a Discord started later is found), sends a change at
most every 15 seconds and says goodbye when the game ends. Without Discord, or
with the setting off, nothing happens. A Discord that hangs never holds the
game: every message to or from it must get through within 2 seconds (the
handshake's answer within 3), otherwise the connection is dropped and tried
again after 15 seconds, then 30, 60 ... up to 4 minutes while it keeps
failing (the Settings tab shows why), and quitting waits at most about a
second for it.

It is on by default. Switch it off in the Settings tab's *Discord Rich
Presence* box, or:

```ini
[discord]
enabled=false
```

Leave `client_id` (the Discord application whose name shows as "Playing
...") as the game wrote it; a value that is not a number falls back to the
default.

## Online play

The project's own server (DW4Online) runs one online world. The released game
knows the server (fixed in the build); all traffic is relayed by the server,
so nobody opens a port, and every account plays its own online characters,
up to four, which start from zero, separate from the local save.

### Getting in

The title menu has a third entry below Game Start and Option: **Online** (the
same lettering; the cursor moves to it with down from Option). It opens the
account screens over the title:

- **Log in** with *Remember me on this PC* (the login stays protected for your
  Windows account in `saves/online`; no password is stored).
- **Register:** user names have 3 to 20 letters, digits, `_` and `-`;
  passwords at least 10 characters; the e-mail address is optional and never
  shown to other players (only the server's admins can see it; password resets
  by e-mail are not offered yet; the recovery code is the way back in). The
  **recovery code** is shown once: write it down. An account can also be
  created on the server's website.
- **Forgot the password?** sets a new password with the recovery code (and
  gives you a new code).

The home screen then has:

- **Play: <form> Lv <n> (Box <n>)**: it ends an offline game (after asking),
  restarts the game online with the character you chose, at first the one you
  played last. With an empty box, first [choose a mode](#online-randomizer-characters)
  and create a Digimon. The online game leaves your local save alone.
  You start in **your own lobby, on your own story**. NPCs, shops, quest
  boards and the Digi-Lab work as in single player. Online, the Save Keeper
  explains automatic saving. The game saves when you change areas or go
  offline. After a minute of play in the same area it also checks for
  changes and saves them. An item or other character change by staff
  triggers an earlier check. Both checks wait for a safe moment with
  menus closed. In a group this includes your teammates' menus.
- **Your characters**: see [below](#your-characters).
- **Kuzuhamon MM**, a form of the online game beside the 16 of the
  original: once your account has finished the story on Normal online, you find
  her at the Digi-Lab on returning to the lobby, with every one of your
  [characters](#your-characters). She has a level, EXP, weapon skills and
  boosts of her own, each character's apart, and fights with Agumon's
  weapons. Offline she belongs to
  [each save](#kuzuhamon-maid-mode-in-your-own-saves) by its own story; a
  finished save does not bring her to your online characters, and the other
  way round neither.
- **Settings**: the visibility of the instances you start (*Public*,
  *Friends*, *Private*), camera and light mode. These settings apply at home
  and in instances you host. As a guest you play with the host's choices.
  You choose the difficulty at Game Start and the Randomizer mode when you
  create a character. Online there are no cheats or rebalancing, and every
  stage [loads fast](#fast-loading).
- **Choose a look** opens the [Discord booster](#discord-booster-looks)
  page on the website.
- **Account** (password, your characters, log out everywhere) and
  **Log out**, and "Online now: <n> players, <m> instances".

B (or Esc) goes back a screen and from the first one back to the title menu.
The screens work with a controller first (text fields open an on-screen
keyboard), the keyboard and the mouse.

#### Your characters

An account can have up to **four online characters**, one per box. Each has
its own form and level, items, bank, Bits and story. Friends, party, chat,
achievements and quests belong to the account and stay the same whichever you
play; a quest's or Discord's reward is paid once, to one of them.

*Your characters* on the home screen (also under *Account*, and on the second
screen of a handheld) lists the boxes:

- **Play** starts with that character. To change to another one, go offline
  first. You can play one character at a time, also on two devices: the one
  you start last goes on, the other game ends and keeps what it had saved.
- **New character** in an empty box opens the [mode selection](#online-randomizer-characters).
  If you stopped before your first save, choose **Start** to continue or
  **Give back** to free the box. If you give back a Randomizer box, the
  server keeps its automatically chosen seed for 24 hours. Taking the same box again during
  that time gives you the same seed.
- **History** opens your account page on the website, with the character's
  last saves.
- **Erase** takes the character with its items, bank, Bits and story out of
  its box. It asks for your password and the character's name. For **30 days**
  you can **bring it back** with its original mode and seed if its box is
  empty. After that it is gone for good.

If a server allows one character only, the page is not there and the home
screen looks as before. A server can also close the boxes above 1 for a while:
their characters stay as they are.

**The server's website** (its address is in the notes of each release on the
[Releases page](https://github.com/Dekirai/DW4_PC/releases); log in with the
same account) shows the server's news, the patch notes of every release, the
leaderboards, the online achievements, the open instances and the public
profiles (`/u/<name>`: the online character with every form and its stats,
Bits, Data, the gear and the cards). Signed in, it keeps your friends (friend
requests, the friends list with where they play, recently played with), blocked
players, your online preferences (who may whisper you, whose party invites you
get, where you play is shown to whom, the default visibility), your profile,
your sessions, the cloud save (download or delete) and the deletion of the
account. Its privacy page lists what the server stores and for how long.

On the website, open **Ultimate attributes** under **Character** on your
profile to preview the five main attributes with your last saved gear.
Under **Digivolutions**, expand a form you have reached to compare its
regular and Ultimate values without equipment. The wiki explains when
the extra growth applies.

With several characters your profile shows the one you play or played
last, with a strip that leads to the others. *Account > Online
characters* has a card for each: its history, *Erase this character* (type its
name and your password; leave the world with it first) and, for 30 days, *Bring
back* into its own place while that is empty. Friends, blocks, quests, the
Discord rewards, achievements and the leaderboard places belong to your
account, not to one character; the quests page names the character a reward
goes to. A leaderboard shows one line per player, with their best character.

**Friends in the game.** Open **Online > Friends** at the title screen or
**F1 > Online > Friends** during play. Enter the exact account name to send a
request. You can accept or decline incoming requests, cancel outgoing ones
and remove friends. While playing, select an online friend to invite them to
your party. The list refreshes every ten seconds while open. Status and
location follow each friend's privacy settings. The arrival prompt also
marks a friend's instance.

F1 > Online (on the PC and in
Android's menu, so on the Thor too) has **Open my profile** and
**Leaderboards**: they
open your profile page and the leaderboards in your browser (on the Thor its
browser app), and the line below them shows the address, should no browser
open.

Your profile's switches are on *Account > Profile and privacy*: public or
private (a private profile is never on a leaderboard, and visitors see only
that it is private), listed on the leaderboards or not, and who sees your
friends list (nobody, the default; your friends; everyone). *View as visitor*
shows the profile as others see it. The leaderboards (Level, Achievement
points, Story on Normal, Hard, Very Hard and Ultimate, Enemies defeated, Collection) list
public profiles only, staff accounts not, and are read again about once a
minute; staff can take a player off them. An account has one line on each:
Level and Collection count its best character.

**Story times.** You can earn the clear as a guest. To set a time, finish
your own story solo or as host with an eligible character tracked from the
start. Earning the achievement earlier no longer prevents a timed finish.
The game keeps an unanswered time locally and retries it when you play
online. Keep your online profile files on the device until the time is
confirmed. A clear without a measured time does not create a best time.

### Online Randomizer characters

1. On the Online home screen choose **Your characters** and **New character**
   in an empty box. If the server offers one box only, start with **Play**.
2. Choose [Normal, Light, Full, Chaos or Custom](#choosing-a-randomizer-mode).
   This choice is separate from the difficulty. With Custom you can switch
   on individual enemy draws, dungeon shuffle and the four extra options above.
3. Leave the seed empty or enter 0 for automatic selection.
   To share a layout, enter a number from 1 to 2147483647 and pick the same
   mode as your friend. Or choose **Custom** and paste a shared code in
   **Seed or code**. For example, `3-12345` plays Chaos with seed 12345.
4. Check the box number, mode and seed. Choose **Create** to confirm and make
   your Digimon. The mode and seed stay with that character. You can use
   another empty box to try a different combination.

The box shows your mode. A purple **R** by your name
tells other players that you have a Randomizer character. The mark stays
with you even while you visit a Normal host. Your existing Normal
characters can still join friends using any Randomizer mode.

**Joining a game.** The host sets the loot, enemies and dungeon entrances.
Check the *Randomizer* label in the instance list. Before joining a
Randomizer host for the first time, read the rules and choose **Join**.
The question starts on **Back** and ignores input for half a second.
Release A and B before you answer. Choose **Back** to stay where you are.
The same question can appear when you follow someone. The server remembers
your acceptance for that host's character and rules during your session, even
if you reconnect. A new login, host, character or set of rules can bring
the question back.

You keep what you find and earn in the group. Your own story stays where
you left it. A Normal host gives you the original loot, enemies and
entrances. Returning home restores your own rules. Joining a game never
rerolls your gear.

**Times and achievements.** When you or your host play a Randomizer
character, your run counts for the Randomizer lists. Each achievement
gives points once across the lists. The website's *Rules* column shows the
host's mode.
Level, skills, collection and Bits use shared boards. The
[player trade](#player-trade) on the website requires two Normal characters.

### The world

**The lobby.** Other players in the same lobby stage appear as ghost figures:
their Digimon in its current form with its weapon and name tag, walking and
standing where they really are (look only: no collision, no talks, nothing
they do changes your game; a figure in your way or inside your own Digimon
turns see-through).

**Instances.** Leaving your lobby for a field or a dungeon (the lobby gate, a
quest board, the return mat) puts you into an *instance* of that stage's area:
a running one or a new one that you host. An instance belongs to its area (a
region of the map); inside it everyone travels freely, with their own camera:
members in the same field, dungeon or boss stage play one shared stage
instance (up to four, shared enemies and drops), a member who arrives later
joins it mid-stage, and exits and the gate disc take only the members who say
yes.

**The arrival prompt.** When instances you may see run in the area, the game
asks which: while you confirm the gate's destination (or the return mat's
*Yes*) it asks the server first and shows the rows over the gate's menu: each
instance with its host, where the host is, *Here (n)* for players at the very
stage you arrive in, its story point, ping and settings, and states such as
*Loading*, *Arriving now* (its players are on their way to that stage: you join them there),
*Full* or *Story not here yet* (greyed). The cursor starts on the row the
server suggests: a friend's instance, or one with players at your arrival
stage; otherwise on **New instance**, with Left/Right choosing its visibility
(*Public*, *Friends*, *Private*; it starts on your default visibility and the
choice counts for that instance only). You set the default yourself: *Default
visibility* in the Online settings, or on the website's account page; it is
*Public* unless you change it. A chooses, X shows a row's members, B keeps
you standing at the gate (the pictures are those of your controller). If the
answer cannot come in time, the same prompt appears on the loading screen,
with B taking you back to the lobby.

A on an instance asks where to enter, in the same window ("Kim's instance -
Kim is in Ancient Ruins B2"):

- **Go to Kim** (preselected, one more A): you appear right next to the host,
  in whatever stage of the area the host is (also another field or a
  dungeon's first floor than the one you walked into), behind the host where there is room,
  else beside or in front, facing the same way, with the game's own entry
  animation. While the host is in the air (a jump, a fall), talks to someone
  or reads a recorder, or has no control (a warp, a scripted move), you wait
  up to three seconds: you appear next to the host as soon as the host stands
  again, else next to another player of that stage who stands, else at the
  entrance of the host's stage. On a moving platform or in a narrow spot you
  may appear on the host's own spot.
- **Enter at <your stage>**: you start at the entrance of the stage you walked
  into, as before (with the instance's players there, if any).
- B goes back to the list. A *Story not here yet* row can be chosen too; it
  offers only *Go to*.
- When going to the host is not possible right now, the line says why:
  *(reconnecting: waits)* and *(busy: waits)* can still be chosen and wait; *(other quest)*, *(on a later floor)*, *(too far to
  catch up)* and *(saving)* are greyed, *Enter at* still works.
- *Go to* reaches a field or a dungeon's first floor. A host on a dungeon's
  second or later floor shows *(on a later floor)*: enter at your stage and walk
  there, or use *Go along* (below).
- A friend or party member who is on a quest of the lobby's quest givers shows
  as *Plays apart (quest)* with the quest's name, and cannot be chosen: a quest
  changes its places, so you meet there only on the same quest and at the same
  point of it. Take the same quest, or report or stop yours. Without a quest you
  always meet, whatever dungeons each of you was in before.
- A host who fights a boss where *Go to* reaches: you land right next to the
  host in the running fight.
- When you walk onto a boss's floor while its fight runs, you wait outside
  the closed arena door until the fight ends, as in the original game; then
  everyone stands in the arena.
- When the host stays busy too long (a cutscene, a door) you enter at your
  stage instead ("Kim was busy; you entered at Goblin Pass.").

- Players who take the same gate within a few seconds of you can arrive
  together when visibility and the [Randomizer rules](#online-randomizer-characters)
  allow it. Taking the gate together never accepts those rules for you.
- **Private stays private.** With *Private*, whether you choose it for the
  new instance or it is your default visibility when you choose nothing (no
  prompt came, or its answer got lost), you never land in anyone else's
  instance, not even a friend's: not with players who take the gate at the
  same moment, not in one that is just starting, not in one you would
  otherwise join automatically. Only a row you choose yourself in the prompt
  takes you into another player's instance.
- **Friends means the host is your friend.** With *Friends*, whether you
  choose it or it is your default visibility, you land only in an instance
  whose host is your friend (and nobody blocked either way). The other
  players in it, and others who take the gate with you, can be strangers to
  you. When several players take a gate at the same moment, who lands with
  whom can depend on who arrives first.
- Your own group stays together: the members of your instance who play the
  same stage with you and take the same exit or gate arrive together,
  whatever the visibility.
- Without anything to choose you start a new instance with your default
  visibility and host it ("New instance (Public). View: Online menu").
- Only instances whose visibility lets you in are listed (*Public*; *Friends*
  for the host's friends; *Private* for nobody else; a moderator sees every
  instance in the prompt as their own choice, never in an automatic join).

**Go along.** When members of your instance go into a dungeon while you are in
a field, a line at the top asks "Kim went into Ancient Ruins B1. Go along?"
for 20 s; the F1 menu's button opens the *Instance* page, whose *Go along* box
sends you after them (to the floor where the first of them is, waiting while
that floor loads or plays a cutscene) or closes the question. "Going
along..." follows; B on a loading screen that waits too long takes you back to
the lobby (the host is asked "End the instance for everyone?" first).

**Removing and reporting.** On the *Instance* page every other member's row
opens a player card: **Report** with a reason (griefing, cheating, name,
other; "Report sent. Thank you.", a daily limit per player) for everyone, and
for the host (and a moderator playing) **Remove** ("Remove Kim from your
instance? They can't rejoin it for a while."): the removed player goes home on
their own story and the instance is hidden from them for a while. Moderators
read the reports.

**The instance's story is its host's.** A guest plays the host's story (its
chapter, quests and opened ways) with their own Digimon, items and Bits,
and everybody's field progress counts for the host's story. A guest above the
host's level fights at about the host's level (the next section). Going home (the
gate disc, an exit into the lobby, the game over, *Leave instance*) gives you
your own story back ("Back on your own story."); the EXP, items and Bits you
earned stay yours. Your last dungeon is as you left it, too: a boss your host
has beaten still waits in yours, and chests opened there are closed here.

**Playing with a stronger friend.** A guest above the host's level plus 10%
plays at that level until they go home or the host catches up. With a host of
level 30 that is level 33. On Hard the count starts at level 26 at least, on
Very Hard at level 55, so a low host's guests do not fall to every blow there.
Nobody is raised by it, and the host always plays with full strength. LAN and
local co-op have no such rule.

- **Only your strength in the fight changes.** Your own level, EXP, skills,
  techniques, items and X-Data boosts are not touched and are what is saved.
  EXP, skill gains, quests and achievements count for your own level as always,
  and what you pick up is yours. HP and MP keep their share: 60% stays 60%.
- **How good finds are and how many Bits a pickup gives** follow the level that
  player 1 of the stage plays at, for everybody there. Alone on a floor you are
  player 1, so there it is your lowered level.
- **Where you see it.** The arrival text names the level you play at ("You play
  at level 33 here. Your own level 300 and your items stay yours."). The HUD
  shows that level and "Own LV: 300" under it, name tags show "Lv 33 (300)", and
  a line under the START menu says it again. The menu's level, values and
  technique names are the lowered ones: a technique can have the name of a lower
  rank. "Next Level" is still the EXP to your own next level.
- **Strong items and X-Data boosts count only up to about the host's level,**
  for every guest, also for one who is not above it: the +value of weapon, Core
  and Board, Mods, X-Data boosts and the grades of Core and Board. The arrival
  text and the START menu say so when one of yours counts less. The colours of
  the equipment preview are right for the fight here; at home another weapon can
  be the stronger one.
- **The level of the Digimon form that is played counts,** for you and for the
  host. With a strong host on a fresh level 1 form the guests play at level 1.
- **Damage per hit.** A lowered guest normally deals up to 60% of an enemy's
  full HP per hit. If the host is in the same area and their regular weapon hit
  would do more to an ordinary enemy, the limit rises to that damage, up to the
  enemy's full HP. This lets a guest finish a weak enemy in one hit if their own
  attack is strong enough. Bosses keep the 60% limit. A lowered guest's Power
  Down still lowers an enemy's value by at most 40%.
- **A fall costs what it costs at the level you play at:** a fifth of that
  level's EXP step, and of your Bits only that level's share goes into the
  capsule (level 33 of 300: 11%). The rest stays in your wallet. It does not
  end "Never Fallen" either.

**The Online menu** is the F1 menu's *Online* tab (View/Back on the pad, F1 on
the keyboard; online it pauses nothing): the instance's host, its visibility
(the host changes it with A, for this instance only; the members are told),
the members with their stage, level and connection, and **Leave instance**
("Leave Kim's instance? You return to your lobby."; for the host "End the
instance for everyone?"). When the host leaves, is defeated or does not come
back within a minute after losing the connection ("Kim lost the connection.
Waiting for Kim..."), the instance ends for everyone ("Kim left. The instance
ends.") and every member goes home.
A host who comes back in time after a single drop plays on with
the group. One whose connection keeps dropping gets less time to come back
with each drop until they have played on long enough again (the countdown
shows it), and if they still hold the others up they are set apart: they play
on in a stage instance of their own, still the host, and the instance goes on.
So no host can hold the others up for long. A host whose connection drops right as
the group takes an exit gets the full minute: the others go on without
waiting. The same goes for every member whose connection keeps stalling
for a few seconds at a time: the stalls add up, and whoever holds the others
up much longer than they play along with them is set apart (and plays on
alone in that stage, meeting the others again at a stage change); a hiccup now and
then costs nothing. While the host's connection hangs, the others' game
decides when a newcomer may join. **Go offline** saves the online character
and returns to the title.

**Pausing alone.** If you are the only player in your online instance, open
the status window with **START** to pause the action as you would offline.
When another player joins your instance, the window closes by itself and a
notice tells you. F1 and chat leave the game running.

**Menus in a group.** In fields and dungeons with other players, START,
NPC talks and map recorders open on your own screen. Only you hear the menu
sounds. Others see "Kim is in the menu" or "Kim is talking" over your name
tag. Several players can open their menus at once. Enemies and timers keep
running, and your Digimon can be hit. If everyone else leaves while your
menu is open, close it and press START again to pause. Only one NPC talk runs in a stage
instance at a time, as in local co-op: while Kim talks, another member's NPC
does not answer yet. An NPC's exchange trades with the talking member's own
folders.

**You hear what you see.** Online everyone can be anywhere in the stage, so
what goes on around another member's Digimon is heard only while it is on
your own screen or close to your own Digimon: its strikes, techniques, steps
and voices, the enemies it fights, the switches it presses, the doors and
lifts they move and the map recorders it reads. A sound fades in and out as
its source comes into the picture and leaves it. Always heard: what your own
Digimon does or what happens to it (also the far door your lever opens),
whatever happens close to your Digimon (also behind the camera), what nobody
set off (an enemy's own attack or roar, a torch, a cannon, a lift) unless it
is nearer another member than you, your own windows, the music and the
ambience, shared countdowns, and the scenes everyone watches. Alone in a stage
you hear everything, as before. (Up to 0.2.5 all of it was heard across the
whole stage.) Offline and in LAN sessions, where the players stay on one
screen, nothing changes.

### Daily and weekly quests

Open **Online → Daily and weekly quests** before entering the world or
from F1 during play. The website has the same board under **Account**.
Three daily quests reset at midnight UTC. Three weekly quests reset
on Monday at midnight UTC. All forms share one set of goals per account.

The server counts the online achievement counters it accepts in each
period, usually in batches about a minute apart. A batch that crosses
midnight counts in the new period. Rewards arrive automatically. If
your wallet is full, the rest stays reserved until you have space, even
after the next reset. If you have several online characters, a reward goes
to the one you played when you reached the goal, once: the quests page of the
website names it. If you erased that character meanwhile, another one of yours
gets it.

### Player trade

Leave the world and choose **Online → Player trade** to open the website.
Both players must be friends and trade with **Normal** characters. A
Randomizer character can't use the website trade, even while visiting a
Normal host. Each side can offer one unequipped item
from the Device Folder, wallet Bits, or both. Move bank items into the
folder first. Weapons that the game does not let you give away (start
weapons, weapons for one Digimon only and the unidentified weapon) can't be
traded here either. You can cancel until both players have confirmed the same
exchange. An offer expires after 15 minutes. If a save, reward or edit
changed the inventory, check the new balance and start a fresh trade.
The server transfers both offers together and keeps their history. If you
have several online characters, choose the one that trades first. Your
friend sees only that one. A new character can trade after one hour of play,
and your own characters can't trade with each other. A game
that lost its connection while you traded can't go on with the old character:
it goes offline, and **Play** loads the new one.

### Online events

A notice in the field shows what the event changes, one line for each
topic. "Normal rates apply here now." means that the usual rates are back.
Your group switches together, including if you were already playing when the
event started.
100% is the usual amount. At 200%, enemy EXP and the value of dropped Bits
double. A Bits or X-Data pickup keeps the rate in effect when it dropped.
Gifts, shop sales and Discord rewards keep their usual amounts.

An event can also raise the rewards of daily and weekly quests. The rate
of the moment you reach a goal counts, whenever the reward arrives. The
quests page of the website shows the raised amounts and their end, and the
home page names the event that runs or comes next.

The drop multiplier increases the chance that an enemy leaves loot, up to
100%. It preserves guaranteed drops and does not add extra quest keys.

**Colours.** An event can give found weapons, found armour (Cores and
Boards) or both a colour more often. The notice names the chance of each
colour for the difficulty of your group, which is its host's; it counts for
each find, not for each enemy. A colour is a range of +values: blue +1 to
+30, green to +100, yellow to +500, orange to +999, purple +1000. A find only
gets better: a higher +value of its own stays. Colours are usually bound to
the level player 1 plays at: green needs level 30, yellow 100, orange 500 and
purple 999, and an event gives at most +(level + 1). Below the level of a colour
its chance gives nothing. A notice without the line about the level means that
every colour can drop at any level.

**Mods.** An event can add a chance of Mods to each weapon and Core found, for
example "20% chance of 2 or more Mods". Boards never have Mods, and a find
with more Mods of its own keeps them.

**Bosses.** An event can let the bosses of the story, the dungeons and the
fields drop an extra coloured weapon for each player in the stage. The weapons
lie where the boss fell. After the last boss of an area they lie at the first
chest your group opens. Lucemon leaves no chests on Very Hard, so there they
lie beside a player. They belong to nobody in particular: anyone can pick them
up, so agree on who takes which, and keep a place free in your Device Folder.
Like every drop they vanish after about 19 seconds, and the scene after a boss
counts. In the quest dungeons a message follows: confirm it soon, nobody can
move before that.

Each weapon gets the event's colour for the difficulty of your group. If
colours are bound to the level, it gets the best one up to there that the level
player 1 plays at allows. Blue needs no level, so there is always a colour. A better
+value of its own stays, as with every find. The website names the event's
colours. A stage pays once for each visit, for the first of its bosses that
falls. If the event starts after that, come back for a new visit. In Zone X
only the last fight counts.

**X-Data and party EXP.** At 200% an X-Data pickup is worth twice as much. The
picture on the ground still shows the usual amount, and a notice names what you
got. The wallet holds 9,999. Party EXP adds EXP for each further player in the
same stage: at +50% two players get one and a half times their usual share each.
The event's EXP rate and party EXP together end at 1000%.

Finds are what enemies, chests, crates and barrels leave. An event can be
limited to some of the four areas. "Normal rates apply here now." then also
appears when your group leaves them. Quest rewards count everywhere.

### Private mail

Open **Online > Friends > Preview private mail** for your eight most recent
notes. The preview closes after one minute. Use the website to write to a
friend or open a trade. An offer still needs the normal trade confirmation.
Mail expires after seven days. Removing or blocking a friend clears the
conversation. Setting whispers to nobody also blocks incoming mail.

### Discord booster looks

Link Discord under **Account > Discord & boost rewards** on the website.
Use **Check now** there or wait for the next check. If you have an active
boost on the community server when you link, you receive **200 X-Data**
once. Your game account also receives **10,000 Bits per UTC day** while
boosting. Multiple boosts or characters still count once.

Open **Account > Look** on the website or **Choose a look** on the Online
home screen. During a session open **F1 > Online > Change look**. Choose
your name symbol and colour, ground and arrival effects, profile frame,
background and favourite Digimon. The new choices include Comet, Data
Bloom, Prism and Circuit Sky.

- Choose a **Star** or **Egg** beside your name in Sand, Jade, Mint, Peach,
  Steel or Rose. Friends, party members and staff keep their usual name
  colours. **No look** hides your symbol, custom colour and lobby effects.
- With a symbol, you can have a **ring** around your Digimon's feet or a
  **trail** behind it. The floor effects and the brief arrival effect
  appear in the lobby, fields and dungeons. They work even with name tags switched off.
  Choose **Save look** on the website to apply your selections.
- You can give your public profile a frame, a background and a favourite
  Digimon even with a plain name. A private profile hides this on the website.
- Turn off **Looks of other players** under **F1 > Settings > Chat**
  on PC or **Online > Chat** in the controller menu to hide other players'
  symbols, colours and lobby effects. The purple **R** for
  [Randomizer characters](#online-randomizer-characters) stays visible.

Online, add **Show-off**, **Power Up** or **Big Finish** to your
[gesture wheel](#gestures), or type `/showoff`, `/powerup` or `/bigfinish`
in chat. They work with **No look** too. Use **Show other players' gestures**
to control whether you see other players perform them.

Active moderators and administrators can open **Account > Look** without a
boost. Each group includes two choices reserved for staff. Staff access also
includes the booster gestures and lasts while the role is active. The daily
Bits and one-time X-Data still require a boost.

For boosters, looks and extra gestures remain available for 72 hours after the last
confirmed boost. Unlinking Discord ends access immediately. Your choices
stay saved for the next boost. The 72 hours apply only to looks and
gestures.

### Chat

Online you can send text and emotes to other players. The game keeps
running while you type. Your Digimon stands still while the input line is open.

**Writing (PC keyboard).** Press **T** (the chat key, F1 > Settings > *Online
chat* > *Chat key*) to
open the input line at the left edge; the `/` on the keypad opens it with
`/` typed. **Enter** sends (an empty line just closes), **Esc** closes and
keeps what you typed for the next time. **Up** / **Down** bring back the last
20 lines you sent, **PageUp** / **PageDown** and the mouse wheel scroll the
box back, **Ctrl+V** pastes. While the line is open every key belongs to it
(F1 and F11 still work); when it closes, the game waits until you let go of
every key, so the Enter that sent a line never presses A. A line holds at most
120 characters, and only the characters the game's own font can show.

**Emotes.** With the input line open, hold **Ctrl** and press a number from
**1** to **8**. The strip below the line shows each key's face. You can also
type the code directly, for example `On my way! :cool:`. The full code counts
towards your character limit. You can edit it until you press Enter.

| Key | Code | Key | Code |
| --- | --- | --- | --- |
| Ctrl+1 | `:smile:` | Ctrl+5 | `:sad:` |
| Ctrl+2 | `:laugh:` | Ctrl+6 | `:wow:` |
| Ctrl+3 | `:wink:` | Ctrl+7 | `:angry:` |
| Ctrl+4 | `:love:` | Ctrl+8 | `:cool:` |

For a quick reply, choose a face under **Send emote** in the PC's F1 >
Online tab or the Thor's lower Chat tab. In the controller menu open
**Online > Chat > Emotes** and press A on a face. Both send it immediately
to the selected channel and keep any draft you were writing.

**Channels.** A plain line goes to the channel named in front of the input
line; **Tab** switches it (the place, Instance, your last whisper partner).

| Channel | Type | Who reads it |
| --- | --- | --- |
| Lobby | a plain line at home | everyone in the lobby |
| Room (the stage's name) | a plain line elsewhere, or `/s text` | everyone on the same stage, in any instance; in a Private instance only its members |
| Instance | `/i text` (`/i` alone makes it the line's channel) | your instance |
| Whisper | `/w name text`, `/r text` replies to the last whisper | that player (pink) |
| Global | `/g text` (also `/global`) | everyone online, wherever they are (orange, marked `(G)`); one line every 15 seconds |
| Party | `/p text` | your party's members (see **Parties** below); outside a party: "You're not in a party." |

Other lines that start with `/` are commands for the server: `/help` lists
them. In a command, **Tab** completes a player's name. `/follow` (or `/join`)
takes you to your party's leader, `/join name` to that party member, and
`/goto name` right to where that member stands (see **Follow your party**
below). `/gesture name` and the gestures' words alone (`/wave`, `/helpme`)
play one of your [gestures](#gestures); they are not sent as a line.

**Parties.** Up to four players form a party with a leader. Any member can
invite: `/invite name` in the chat, **Invite to party** on a player's card (A
on another member of your instance in F1 > Online, or on a player's line in
the chat log, see **The player card**), **Invite to party** in Friends, or
a name on the Party page. The
card's button is greyed with the
reason when the invite cannot go: the player is already in your party, your
party is full, your invite to that player is still open, or there is no
connection. The invited player sees "kim invites you to a party." at the top
of the screen with a bar over its 60 seconds; F1 (View / Back on a
controller) shows it first in **Online**, where A accepts and B declines, and
an invite nobody answers counts as declined. Blocking the player who invites
you closes that invite (for the other player it closes as if it ran out). A
player who is offline, takes party invites from
friends only (an online preference on the website), or has a block with you
or with a member of your party answers "name is not available."; there is no
other answer for these cases.

`/goto name` takes you to any member of your party who is in another area,
like following them, and puts you right where they stand; not when you are
already in the same area. In the lobby the page *Players* of the
[fast travel](#controls) window does it without typing, and it also brings you
to someone in the same area.

The **Party** page (on the PC the Party section of F1 > Online, in
Android's menu F1 > Online > Party, on the AYN Thor's lower screen the Party
header at the top of the Chat tab) shows an open invite with Accept and
Decline, the members in the order they joined with the leader marked, where
each one is ("Offline" without a connection), their level and HP, the
invites you sent that are still open, **Invite** by name and **Leave
party**. The leader can **Promote** another member who is online (greyed for
one who is offline) and **Remove** a member (in Android's menu: A on that
member's row). Party members' name tags show green, and `/p` or the Party
channel (the channel buttons, Tab) reaches the party. A leader who leaves,
or is offline for a minute, hands the party to the member who has been in it
longest. `/leave` leaves the party too. It ends when one member is left,
when every member has been offline for 10 minutes, or when the server
restarts.

**Follow your party.** When your party's leader leaves the lobby for a field
or a dungeon, you are asked "Follow kim to Dry Land: Mummy Desert?" in your own lobby:
**Follow** (A, Enter, or a click) takes you there, **Stay** (B, Backspace)
keeps you where you are. The question waits while you talk, shop or read a
menu, and answers itself with Stay after 20 seconds. You can come along later
at any time: **Join** on the Party page (it is there for every member who is
out in a field or dungeon), or `/follow` and `/join name` in the chat.
`/goto name` does the same and also puts you right where that member stands,
in the lobby too. When you can't be taken in at once, for example in a boss
fight, a line at the top says what you wait for; F1 cancels it. In your own
field you are taken there only while nobody else plays with you.

You can follow into areas your own story has not reached yet, and into an
instance that is private or for friends. You are a guest there, as in any
instance: Bits, EXP and items are yours, your own story stays as it is. The
instance still holds four players at most, and the host can still remove a
member. The question can be switched off in F1 > Settings ("Ask to follow the
party leader", in Android's menu F1 > Online); the chat then says where the
leader went.

A player who is alone in a field and has the START menu open no longer keeps
others from arriving: the menu closes when somebody joins, and START opens it
again afterwards.

**With a controller.** The chat has no controller button of its own; it is in
the F1 menu: open it (View / Select, or the Thor's Back key) and go to
**Online**: on the PC the **Chat** section of the Online tab, in Android's
menu **Online > Chat** (the log, the channel and Write show while you play
online). The page shows the chat log with the time of each line,
the channel (on the PC the channel buttons; in Android's menu Left / Right),
**Write** and the **quick phrases**. A on Write opens the chat's own
on-screen keyboard: the D-pad moves, A types, X deletes, Y switches the
capitals, START sends, B closes and keeps what you typed (on the PC a click
beside it does the same); its pages hold letters, symbols and accented letters
(only characters the game's font can show). X on Write in Android's menu, or
the **Quick phrases** entry (a button on the PC), lists 16 short lines ("Hello!",
"Thanks!", "Need help?", "Follow me", ...); A sends one into the channel. You
can change them in settings.ini (`[chat] phrase1` to `phrase16`; a phrase
like `/g Anyone around?` goes to Global).

**The player card.** A on another player's line in the chat log of the F1
menu (above; a click on the PC, a tap in the Thor's Chat tab) opens that
player's card; the box at the left edge only shows the lines and opens no
card. On the card **Whisper** makes the
channel a whisper to them, **Block** (after a question) hides each other's
chat lines everywhere, **Report** sends a report with a reason, among them
**Offensive chat**. The card of a player
in your instance (F1 > Online, their row) has Whisper and Block too.

**Blocks, reports and limits.** `/block name` does the same as the card's
Block (the website's friends page has the same list): neither of you sees
the other's lines in any channel, whispers and party invites included, and
the blocked player is never told. `/unblock name` lifts it. A whisper that
cannot arrive (the player is offline, the name is unknown, one of you blocks
the other, or the player takes whispers only from friends or from nobody, an
online preference on the website) always answers the same "name is not
available.". `/report name` (or the card's Report with **Offensive chat**)
lets the staff read that player's lines of the half hour before. Five lines
can go at once, then one every 2 seconds ("You're sending too fast."), the
same line at most twice in 30 seconds ("Please don't repeat yourself.");
many refused lines within a minute mute you for 5 minutes. The server may
show some words as dashes or refuse a line with them ("This word isn't
allowed.").

**Staff.** Staff names show gold. A moderator or admin can mute a player:
"You're muted for 10 more minutes." comes at once and at every login, and
every line is refused with the time left, except whispers to staff (to ask
about the mute) and commands. A staff warning is a gold line only you see.
Notices (below) come from the server's admins.

**On the AYN Thor.** The lower screen has a **Chat** tab ("Chat (3)" counts
the new lines): the whole log (it never fades), the channel buttons, the
quick phrases as buttons and a Write field; a tap on it opens Android's
keyboard. While you type there your Digimon stands still, as with the
chat line on the PC. With the box set to **Auto** (the Thor's default) the box on the
upper screen then shows new lines only briefly. Without the lower screen
(switched off, video out) the chat works as on the PC: F1 > Online > Chat
with the pad, or a Bluetooth keyboard with T.

**The box.** New lines show in the box at the left edge, above the first
player's status panel (on a widescreen window it starts in the dark bar beside
the picture). Each line stays 10 seconds and then fades; while you type or
scroll the whole box shows, with up to 12 rows. Colours: Lobby and Room white,
Instance light blue, Whisper pink, Global orange, the server's own lines grey,
notices and warnings gold; names of staff show gold, friends blue. During
movies and story scenes the box hides; the lines still come in. A whisper or
party line you did not see (the box off, or it came during a scene and faded
before the box was back) gets a small "2 new" marker at the box for 10
seconds; opening the input line with **T** clears it (the line is in the box,
PageUp scrolls back to older ones).

**Notices.** A notice from the server's admins shows big across the screen,
above your Digimon, over everything (also over F1), for a few seconds, and
stays in the box as a gold line; several show one after the other.

**Settings** (on the PC F1 > Settings > *Chat*, in Android's menu
F1 > Online > Chat; `[chat]` in settings.ini): the box on,
auto (on, but brief while the Thor's lower screen shows the Chat tab),
whispers and party only, or off; the line time (5 to 30 seconds or always);
timestamps; name colours; [Looks of other players](#discord-booster-looks);
hiding during scenes; the join and leave lines;
Global chat on or off (off hides Global lines on this machine and refuses
`/g`); the text size; on the PC the chat key. If the chat key is also bound
to a control on the keyboard, online it opens the chat instead (F1 shows a
note).

The server keeps chat lines for 30 days, whispers included.

### Staff

A server's staff are its moderators and admins (an admin sets the role on
the server's website). In the game they show with a gold *Staff* tag while
they play in an instance, and their chat names are gold.

**When staff change your character** (from release 0.2.6). The server holds
your online character; staff can change it on the server's website or with a
command. While you are in the world, what the running game can take (BITS,
X-Data, HP and MP, a level, a reached form, skills and boosts, a device given
or taken away, a disk count, a card) changes at once on every machine of your
instance, and a grey line in the chat says what changed ("Staff changed your
character: BITS 45,000 ..."); anything else (the name, the current form, the
equipment, the story) comes at your next *Play* ("... More at your next
Play."). Your saves meanwhile keep what you gain: nothing is lost and no save
is refused. When staff want you to load a change now, the game leaves the
world with "Staff changed your character. Press Play to load it."; press
*Play*. A save your game could not send before a crash, made on an older
version of your character than the server's, is kept in the `backups` folder
of your online card and the server's character loads; the game tells you.
"A moderator ended this instance." means staff closed the instance you were
in; you go home.

**Monsters from an admin.** Admins can call ordinary enemies and selected
guest bosses into fields and dungeons. You may meet enemies from other
areas. A group can face one guest boss at a time. Summoned enemies leave
when the stage's own boss appears. They give EXP and skill points, but
drop no items, Bits or X-Data. They don't count for achievements, quests
or leaderboards.

Moderators and admins get their guide from the server's team; `/help` in the
chat lists the commands your role may use.

### Connection, logs and achievements

While you play online, a small box in the lower left corner (in the upper
left corner while the HUD shows the Next LV or Own LV lines, below a quest's
timer and name where the window has no room beside the picture) shows the ping
(the network's round trip to the server) and, while others share your stage,
the input delay: every member's input waits this many 60 Hz ticks so that all
machines run the same frames, about the ping plus 25-40 ms (3 ticks, 50 ms, at
20 ms of ping; 4 ticks, 67 ms, at 25-30 ms with a 60 Hz display). It is green,
yellow or red by how the link holds up; F1 > Settings can hide it, F1 > Online
shows the details.

**Direct connection (experimental, off by default).** Only turn this on
if you agree to share your IP address with the host or, as host, with
guests who also opt in. In the Online settings next to Rollback, turn on
**Direct connection** and restart the game. Both ends must opt in.
The game can then use direct controller input for prediction. The server
still confirms each step and manages saves. With the network indicator on,
**Direct** means a peer answered and **Relay** means the server path is
in use. You can turn the option off during play. Leave it off on untrusted
networks or when playing with people you do not wish to share your IP with.

**Rollback (experimental, Windows x64 and Android).** On Windows, open
F1 > Settings > Players > Online. On Android or with a controller, open
the menu and choose **Online > Rollback (experimental)**. Fully close the
game and restart it. Returning to the title screen alone keeps the old
setting. Rollback starts off. You and your friends can choose independently.

While you share a stage online, the game can show your move before the
server sends everyone's inputs back. It assumes the other players keep
doing what they last did. When a friend changes direction, their character
may jump a little. You may briefly see a hit or hear an effect that the
server never confirms. The confirmed game decides who gets an item, how
much damage a hit does and what you keep when you save.

The indicator still shows the network delay. On a busy device the game may
predict fewer frames or return to waiting for the server. If corrections
bother you, switch Rollback off and restart. Solo play and LAN keep
their usual controls.

Every online session writes `saves/online.log` (the versions and protocols,
the input delay and why it changed, the link every ten seconds, the game's
pictures per second, vsync, the display's refresh rate and whether its window
was in front, losses and resyncs; no password or token; rotated at about 1 MB;
a second game started from the same folder writes `saves/online-2.log`):
attach that file to a [bug report](../README.md#reporting-problems) when
online play lags (F1 > Online has "Copy path" and "Open folder" for it).

Online, achievements also count for the online account (only your own player;
the story challenges only on your own story, at home or as a host; cheats,
rebalancing and save states never, randomizer runs as their own category),
shown on the server's website with their rarity. Logged in there, the
Achievements page also shows how far your counters are, and your profile the
five goals you are nearest to.

When an update adds achievements you had already earned online, the server
adds them the next time you play. The game then tells you how many, for example
"12 online achievements added for what you already did." This line can come
twice, each time with its own number: once for what the server counts (enemies,
quests, friends and so on), once for your character when it is next saved. Your
profile lists them all. They count for the achievement points like any other.

### Requirements and messages

- Every machine in a session must compute alike. The game computes the
  original's math itself (the same on every PC and on the Android version),
  so the CPU no longer matters; it checks that math once at start-up. If the
  check fails, the game says "Online play is not possible on this computer
  (on Android: this device): its math does not give the game's exact
  results, so a session with other players would part (math self-test:
  ...)" after you log in, and refuses LAN sessions the same way. Offline
  play is not affected.
- Release 0.8.0 uses client version 0.62.0 and online protocol 68.
  Everyone in the group needs the same build.
  If you see "Update required", update the game before connecting again.
  The Android version
  plays online, LAN and the cloud backup with the same rules and the same
  server as the PC; its *Remember me* keeps the login protected by the
  device's Android Keystore.
- The game asks the server which versions it accepts. "Update required: the
  server needs a newer version of the game" means: download the newest
  release. "A newer version of the game is available. This one still works
  with the server." is only a hint.
- If the initial connection stalls on Windows, leave the panel open. After
  12 seconds the game starts a second check on a new connection. If both time
  out, choose *Try again*. The check sends no account credentials.
- "The server does not answer. Check the connection and try again." and "The
  server is in maintenance." come with a *Try again* button.
- "Server restart in 60 s." in the game (then 30 s and 10 s; from 600 s on for
  a longer planned stop, which every page of the server's website announces
  too): the server stops for an update at that time. Change areas or go
  offline before then to save your latest progress. *Play*
  waits during the last minute ("The server restarts in a moment. Try again
  in a few minutes."), and when the server is back the game reconnects by
  itself. If the server came back with a newer online version, your session
  ends instead with a message that an update is needed: your character is
  kept, story progress made after the connection was lost is not. Update the
  game and press *Play* again.
- "Online play is not available in this build yet": a build made from the
  source code without the server's certificate pins (see
  [DEVELOPMENT.md](https://github.com/Dekirai/DW4_PC/blob/main/docs/DEVELOPMENT.md#release-builds-and-the-server-pins)).

### Known limits

- The instance browser (joining a friend who is not in your party, wherever
  that friend is) comes later. Until then form a party and use **Join**, or
  take the gate into the area of the friend's instance (the arrival prompt
  lists it).
- Following a party member waits while that member's floor loads, plays a
  scene or holds a boss fight, up to two minutes (15 minutes with a boss
  fight). From a field of your own you can follow only while nobody else
  plays with you there.
- Camera tours and tutorials on mats, the shaking mats and the story scenes
  still pause the whole stage instance (every member in it), as in local
  co-op; only the status window, NPC talks and the map recorders are each
  member's own so far. A map recorder's floor map shows for the member who
  read it (and for everyone who enters the floor later). It is centred on
  your own Digimon; the marker of a member who is far away lies outside the
  part of the floor it shows.
- Pits still darken every member's screen in the stage instance.
- Story progress that guests make while the host reconnects is held and kept
  only if the host comes back; an instance that ends drops what was not saved yet.
- Nothing of the online play comes back into the local save; F1 > Saves >
  Cloud backup keeps one copy of the local save on the server.
- Ghost figures appear only in the lobby stages; in the fields and dungeons
  members of other stage instances show only as name tags.

## LAN and direct play

Up to four machines play one game in lockstep on your network (TCP, the host
relays); everyone starts at the title together. A LAN game is separate from
the online world: it needs no account and no server. Online play and a LAN
game never run at the same time (go offline first; the LAN page says so).

**From the F1 menu** (PC and Android): F1 > **Online** > **LAN game** (on the
PC a header below the online screens; in Android's console menu a row at the
top of the Online page).

- **Host**: choose the *Port* (default 52040) and the *Players* (2 to 4),
  then *Host*. The page shows "Waiting for players: 1 of 2" and the
  addresses the others type ("Others join with 192.168.1.20."; with another
  port "192.168.1.20:52041"). *Cancel* stops waiting.
- **Join**: type the host's address into *Address* (its four numbers, e.g.
  `192.168.1.20`, or `192.168.1.20:52041` with the port; no machine names, and
  no leading zeros such as `192.168.001.020`; on Android the system keyboard
  opens), then *Join*. The game remembers the last address and the host's
  port in settings.ini (`[lan] address`, `[lan] port`). *Cancel* stops
  waiting; *Join* again joins anew.
- When everyone is in, every machine starts at the title together and the
  menu closes. If you are playing a game (past the title), *Host* and *Join*
  ask first: the game you are playing ends when the LAN game starts, and
  progress since your last save is lost, so save in the game first. Waiting
  for players pauses your game; *Cancel* lets it go on.
- [Kuzuhamon MM](#kuzuhamon-maid-mode-in-your-own-saves) comes along
  with the save that has her, for that player only.
- *Leave the LAN game* (it asks first) ends it for your machine: your game
  goes back to the title with your own save, which holds what you saved in
  the LAN game (players 1 and 2; players 3 and 4 play without a save of
  their own). The others play on without you.
- What the page says when it does not work: "Nobody is hosting at
  192.168.1.20:52040" (nothing listens there: check the address, the port
  and that the host waits for players), "Nobody answered at ..." (no machine
  answered within 10 seconds: check the address, that both are on the same
  network and that the host's firewall lets the game in), "... is no
  address" (a typing error), "LAN games play over IPv4 only ..." (an IPv6
  address), "Cannot host on port ..." (another program uses the port), and
  the update texts below.
- Players outside your network need the host's port forwarded to the host
  on the router (TCP); the first time a PC hosts, Windows may ask whether
  the game may use the network.

**From the command line** (PC):

```bat
DW4_PC.exe --host --players 2            rem waits for one guest on port 52040
DW4_PC.exe --join 192.168.1.20           rem or --join host:port
```

- `--port N` and `--net-delay N` (input delay in steps, default 3) adjust the
  session; the F1 page hosts with the default input delay of 3 steps.
- Every machine starts with the host's stage, cheats, rebalancing,
  [Randomizer](#randomizer-rebalancing-and-cheats) and loading choices.
  Each step waits for every player's input, so the
  simulation stays identical; guests report state fingerprints and a desync
  shows on screen. All machines need the same game release and the same game
  data, mods included ("Different game data."). A guest with an older release
  is answered "Your game is older than the host's: update it to play together
  (LAN version ..., the host's ...)." and the host's waiting line says "A
  player with an older game could not join: it needs an update"; a host of
  release 0.2.1 or earlier answers a newer guest "Another program version.",
  which the newer guest shows as "The host's game is older than yours: the
  host needs an update to play together.".
- Each machine's keyboard and first controller play its own player (host 1,
  guests 2-4).
- The host's save (slot A) and the first guest's save (as slot B) are copied
  to every machine, so both can call their Digimon at the character select;
  only the Digimon World 4 save travels, never other files of a card folder.
  When the session ends each owner gets its save back with what was saved.
  Players 3 and 4 play without a save of their own.
- Save states are off; a guest that leaves plays on released (floor switches
  that count the players no longer wait for them), a host that leaves ends the
  session for the others (they play on alone).
- The Android version (released with 0.2.3) computes the game
  as the PC does since LAN version 44, so a PC and an Android
  device share a LAN game in either direction: its F1 menu's Online > LAN
  game page hosts and joins as the PC's does.
- Release 0.8.0 uses LAN version 58.
  If the host still has 0.5.1, your game says "The host's game is older than
  yours: the host needs an update to play together (LAN version 58, the
  host's 54)."

## Content mods

A mod is a folder `mods/<id>` (next to the program, else in the working
folder) with a versioned manifest `mod.ini` and the replacement files under
`files/` at their logical paths, for example
`mods/mydesert/files/loadingusa/ldag0101.igb` for the Death Valley loading
screen or `files/stag0101.igb` for a stage package (models, collision, scripts
and databases live inside the packages):

```ini
[mod]
name=My Desert
version=1.0
author=me
description=Replaces the Death Valley loading screen
priority=10     ; higher wins when two mods replace the same file
game=GDJEB2
```

The F1 menu lists the mods and switches them on or off for the next start
(`[mods] disabled=id,...`). Online sessions only accept machines whose game
data, mods included, match.

**For mod authors:** `dw4_catalog ROOT --find TEXT` lists logical paths and
`--read PATH --out FILE` writes an original file as a template (ROOT may be
the disc image). `dw4_catalog.exe` ships next to `DW4_PC.exe` in the release
folder (and builds with the source code, see [DEVELOPMENT.md](https://github.com/Dekirai/DW4_PC/blob/main/docs/DEVELOPMENT.md)).

## Texture packs

A texture pack is a folder (F1 > Settings > Graphics > *Texture pack folder*,
default `mods/textures`, settings.ini `[mods] textures`; *Reload texture pack*
applies changes while playing, the folder read in the background while the
game runs on). `mods` is looked up next to the program first, then in the
working folder. The project ships no texture packs; *High* and *Ultra* texture
quality only change something with a pack. Two layouts work:

- **Pack format 2**: a manifest `dw4pack.tsv` lists per texture hash its files
  (BC7, BC3, BC1 or RGBA8 DDS files with their mip chains, or PNG), each
  file's scale over the original and its levels; one 4x file serves Ultra and
  High. The format, the encodings and the rules a pack builder follows are in
  [TEXTURES.md](https://github.com/Dekirai/DW4_PC/blob/main/docs/TEXTURES.md#texture-packs-format-2).
- **Loose files** (format 1): a PNG (or DDS) of any size whose name ends in
  `_<hash>.png` up to 8 folders below the folder replaces that texture (a
  folder of more than 200,000 files and folders is not read as a pack).

Pack textures load on a background thread: while a stage loads its textures
are read ahead, and until a replacement is on the GPU the game's own texture
is drawn, so no frame waits for a file. Identical textures load once and stay
in memory across stages within the *Texture memory* budget.

**Dumping textures.** With *Dump textures* in the F1 menu (or
`[mods] dump_textures=true`) every decoded texture is written once to
`mods/dump/textures` as `<name>_<width>x<height>_<hash>.png`, the name a
replacement needs. The hash of a CMPR texture is taken with its transparent
texels black (as decoded before the GX average colour was kept there), so
older packs still match.

Textures dumped or packs made from the game are game-derived: keep them on
your machine and do not share them. Tools that build a whole pack from your
own copy are described in [DEVELOPMENT.md](https://github.com/Dekirai/DW4_PC/blob/main/docs/DEVELOPMENT.md#texture-pack-tools).

## Troubleshooting

**"This disc is ..., not Digimon World 4 USA" or "not a GameCube disc image".**
Only the USA disc (`GDJEB2`, revision 0) works. See [Game data](#game-data) for
the formats the game reads and how Dolphin converts the others.

**"This is not a GameCube disc image the runtime can read" after you moved or
deleted your disc image.** The game remembers the path from the first start.
Correct `path=` under `[data]` in `settings.ini` next to the program, or delete
that line: the game then asks for the game data again. The same happens after
moving an extracted folder. With an `.rvz` the game uses the converted
`data\<name>.iso`, so do not delete that file.

**"Windows protected your PC", or an antivirus program blocks DW4_PC.exe.** The
program is not code-signed, so Windows does not know it yet. Choose *More
info* > *Run anyway*. Download the game only from the
[Releases page](https://github.com/Dekirai/DW4_PC/releases); if your antivirus
program still quarantines that file,
[report it](../README.md#reporting-problems).

**The game does not start: an error box about OpenGL or the window.** The game
needs OpenGL 3.3: install the current driver for your graphics card.

**A controller does nothing.** F1 > *Controls* lists the controllers the game
sees and says what is wrong. The steps for each controller are in
[Controllers and button pictures](#controllers-and-button-pictures).

**You have three IDs and cannot get into the Dread Note.** On every difficulty
the Shogun ID, the MRδ04 ID and the Diaboro ID alone do not open the way: show
them to Gekomon. He stands in the Mangrove Forest (Venom Jungle), in the upper
left of the map before the exit to the Venom Swamp, and lets you through after
the talk. The game reminds you with a notice when you get the third ID and when
you arrive in the lobby, in Gekogeko Land or in the forest. The Dread Note lies
behind the Venom Swamp. Its gate opens when both waves of enemies are defeated
and as many of the switches there as there are players are on at the same time.
Online, a talk in a friend's world counts for your friend's story: in your own
world, talk to him yourself.

**The switches in front of a gate do nothing.** At the Dread Note's gate they
have no power until both waves of enemies there are defeated to the last one.
If nobody is left to fight and they stay dark, look back along the way up: an
enemy you ran away from waits there, and you only see it when you come near.
The enemies you ran past count too: while many of them are still there, the
last wave cannot come. Then all four light up: the red ones wait, as many as
there are players, the green ones are on already. Stand on every red switch at
the same time, one player for each; alone there is only one. When a player
leaves in the middle of it, online or on LAN, the game turns their switch on by
itself, also at the dungeon doors with such switches.

**Online: "does not answer", "maintenance", "Update required", "cannot play
online".** See [Requirements and messages](#requirements-and-messages).

**How to reset all settings.** Close the game and delete `settings.ini` next to
the program. The next start uses the defaults and asks for the game data again;
your saves stay.

## Command line

The game needs no command line; these options are for special cases.
`DW4_PC.exe --help` lists every option. Started from a command prompt (cmd,
PowerShell), `--help` and the tools print into that window; the game itself
writes `saves\game.log` (one line in the window says so) and does not depend
on the window: the prompt does not wait for it, and closing the window or
Ctrl+C there does not end the game.

| Option | What it does |
| --- | --- |
| `--data PATH` | Use this disc image or extraction for this run (instead of `[data] path`) |
| `--convert-rvz IN.rvz OUT.iso` | Convert an RVZ image to an ISO and exit |
| `--loading original\|fast` | The loading speed for this run |
| `--stage NAME` | Start straight in a stage, for example `--stage stagml11` for the Home lobby |
| `--card-dir DIR` | Play on a GCI folder root (`Card A` / `Card B`) for this run |
| `--save-file FILE` | Use this save file for slot A (`<name>_b<ext>` for slot B) |
| `--save-info FILE` | Print the boxes of a GameCube save and exit |
| `--import-save FILE[:BOXES] [--import-slot A\|B]` | Import a GameCube save and exit (see [Saves](#saves)) |
| `--host [--players N] [--port N] [--net-delay N]` | Host a LAN session (see [LAN and direct play](#lan-and-direct-play)) |
| `--join HOST[:PORT]` | Join a LAN session |

Without arguments the game boots the logos, the title and a new game:

```bat
DW4_PC.exe                    rem boot logos, title, new game
DW4_PC.exe --stage stagml11   rem jump straight to the Home lobby
```

Developer options (test runs, scripted input, screenshots) are in
[DEVELOPMENT.md](https://github.com/Dekirai/DW4_PC/blob/main/docs/DEVELOPMENT.md#test-runs).

## settings.ini reference

The F1 menu writes all of these; editing the file by hand is only needed for
the few keys without a menu entry. Close the game before editing it.

| Section | Keys |
| --- | --- |
| `[updates]` | `automatic` (default true) |
| `[minimap]` | `enabled`, `fit`, `size` (60–160), `zoom` (50–250), `opacity` (25–100), `team`, `online`, `enemies`, `bosses`, `npcs`, `saves`, `items`, `boxes`, `objects`, `exits`, `spawners` |
| `[window]` | `width`, `height` (default 1280 x 960), `fullscreen` (borderless, also F11), `widescreen`, `vsync`, `fps_limit` (0 = off), `smooth_motion`, `msaa` (2/4/8 samples, applied at start-up), `ui_scale` (the menus' size in percent, `auto`) |
| `[audio]` | `volume` (the master volume, percent); `music` (the background music), `effects` (sound effects, voices and the ambience), `movies` (the movies' sound): percent of the master volume, 100 (the default, the original mix) is written only once changed |
| `[menu]` | `pause` (pause while the menu is open), `pause_unfocused` (pause while another window is in front; default `false`) |
| `[screen2]` | `overlay` (the second screen's panels over the game), `tab` (`status`, `online`, `chat`, `gestures`); see [Display and graphics](#display-and-graphics) |
| `[preferences]` | `skip_intro` (boot straight to the title), `language` (`en` or a language pack's code) |
| `[gameplay]` | `exp_rate`, `damage_dealt`, `damage_taken` (percent, 100 = original), `loading` (`original`, the default, or `fast`), `lobby_travel` (fast travel in the lobby, default `true`; see [Controls](#controls)) |
| `[randomizer]` | `seed` (0 = off), `drops` (loot per place), `start_weapon`, `enemies` (`off`, `each`, `wave`), `zones` (`off`, `dungeons`); see [Randomizer](#randomizer-rebalancing-and-cheats) |
| `[graphics]` | `texture_quality` (`original`, `high`, `ultra`), `texture_filter` (`bilinear`, `trilinear`, `anisotropic2` ... `anisotropic16`), `lod_bias`, `sharpening` (`off`, `low`, `high`), `shadow_quality` (`original`, `high`, `ultra`, `soft`), `texture_memory` (MiB) |
| `[hud]` | `other_looks` (show other players' [booster looks](#discord-booster-looks), default `true`), `overhead_labels` (`auto`, `all`, `off`), `own_label` (your own name tag, default `true`), `label_scale`, `label_numbers`, `enemy_health` (enemy HP bars and numbers, default `true`), `team_arrows` (arrows to team mates, online, default `true`); see [Name tags](#name-tags); `next_level` (`off`, `online`, `everywhere`), `weapon_preview` (the 3D weapon preview in the shops and the inventory: `alone`, the default, `held` or `off`), `charge_bar` (the bar of a held attack, default `true`), `weapon_window` (the weapon window after a [switch](#controls), default `true`), `stat_icons` (icons in status and shops, default `true`), `item_needs` (your value next to an item's needs, default `true`), `item_values` (sell price in descriptions, default `true`), `results` (the [results after a boss](#results-after-a-boss), default `true`); see [Display and graphics](#display-and-graphics) |
| `[discord]` | `enabled`, `client_id` |
| `[achievements]` | `enabled`, `popups` (unlock notices) |
| `[online]` | `net_indicator` (the ping box), `follow_popup` (the question when your party's leader leaves the lobby) |
| `[chat]` | `box` (`on`, `auto`: the Thor's default, `whispers`, `off`), `fade` (seconds a line shows, 5-30; 0 = always), `timestamps`, `name_colours`, `hide_in_scenes`, `system_lines` (join and leave lines), `global` (Global chat), `scale` (text size in percent, 100-200), `key` (the chat key, default `T`), `phrase1` to `phrase16` (the quick phrases; empty: the default line); see [Chat](#chat) |
| `[gestures]` | `key` (the wheel's key, default `B`; empty: off), `pad` (its controller button: `dpad_up`, the default, `left_stick`, `right_stick`, `back`; empty: off), `show_others` (other players' gestures, default `true`), `wheel` (the eight places clockwise from the top, default `1,2,3,4,5,6,7,8`: IDs 1 to 12 in the order under [Gestures](#gestures), 128 for Show-off, 129 for Power Up and 130 for Big Finish. An unknown number leaves its place empty), `key1` to `key8` (a key per place that plays its gesture at once; empty, the default: none); written once changed |
| `[lan]` | `port` (the port the LAN page hosts on, default 52040), `address` (the address it joined last); written once used |
| `[overflow]` | No longer read (Data Overflow was removed); an old `npc` line stays in the file unused |
| `[mods]` | `textures` (texture pack folder), `dump_textures`, `disabled` (mod ids) |
| `[data]` | `path` (the game data); `save` / `save_b` (the save files of memory card slots A and B, default `saves/savedata.dat` / `saves/savedata_b.dat`; relative paths are next to the program); `cards` (instead of the save files: a GCI folder root with `Card A` / `Card B`, e.g. Dolphin's `GC/USA` folder to play on its saves); `card_a` / `card_b` (what the slots hold: `none` for an empty slot, `unformatted`, `inserted`, and / or the card's blocks such as `251`; default a 2043-block card in slot A and one in slot B when its file or folder exists); `save_migrated` (set by the one-time copy of an older save) |
| `[keyboard]` | Up to three key names per control; see [Controls](#controls) |
| `[gamepad]` | Up to three controller inputs per control, plus `prompts`, `nintendo_layout`, `gamecube_layout`, `wii_driver`, `menu_buttons`, `gc_adapter`, `thor_style`; see [Controllers](#controllers-and-button-pictures) |
