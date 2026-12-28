# In-game Options and the console F1 menu

Android's F1 menu in console style: the categories as large entries on the
left, a list of large rows on the right, everything reachable with the D-pad
and A / B (L1 / R1 change the category, Left / Right change a value), touch
with large targets, taps on release, drags and flings. All three views share the same settings and apply layer.

Status > Options uses the game's original folder, cursor, arrows and
message window, as Fast Travel does. The US title has three quick settings
on its second Option page. Both windows run on the original input path.
A change sends a port event. Only its local owner applies it through
`game_options_host.hpp`. The text manager expands the shared row keys
to local values only when laying out the game's own glyphs. The snapshot
and the replay keep the original keys.

The `pause_loadout` test covers the seven Status pages, two simultaneous
online windows and the fingerprints with different display languages.
The `online_title` test covers the title's second page and the return to
the camera and light values.

On Android the full menu groups Play, Audio, Names and System under General.
Display links to HUD and Minimap. On PC the Settings tab shows one category
at a time. Test runs can still select the full console menu on PC with
`DW4_MENU_STYLE=console`. The script `tools/menu/scripts/options.txt` opens
a former focus target with `DW4_MENU_PAGE=general#general.fight_rules`
and `DW4_OPEN_MENU=1` to check the navigation after regrouping.

## Files

| File | What |
|---|---|
| `src/game/menu_choices.hpp/.cpp` | The option tables both menus read (labels byte for byte), the choice / stepper arithmetic with a value settings.ini holds that no list has (`with_foreign`, `step_value`) |
| `src/game/menu_ops.hpp/.cpp` | The one apply layer: each op is the code the PC menu ran inline plus `settings_changed`; side effects (swap interval, display rate, renderer graphics, the Thor's style) through `ops::Effects` (`host_ops` gives the window's) |
| `src/game/f1_actions.hpp` | `F1Actions`: the story loop's actions and facts (preset, loading, language, save states, rebalancing, randomizer, player cheats, the Saves / Online texts, the cloud panel), built once in `run()`; the PC menu calls them where it ran the code before |
| `src/game/console_nav.hpp/.cpp` | Navigation without ImGui or SDL: focus areas, page stack and memory, button edges / repeat / latch, modals, touch gestures, the capture's clock |
| `src/game/console_menu.hpp/.cpp` | `ConsoleMenu`: update (once per pass), draw (top screen or the lower screen's panel), modals, touch |
| `src/game/console_pages.cpp` | One function per category and sub-page; the only place with visibility rules |
| `src/game/console_builder.hpp` | What the page files share: the builder a page function adds its rows with |
| `src/game/console_lexicon.cpp` | The Lexicon's pages ("The Lexicon" below); `src/game/f1_lexicon.cpp` is the PC's tab with the same content |
| `src/game/lexicon_view.hpp/.cpp`, `lexicon_texts.hpp/.cpp` | What both menus say of the Digimon Lexicon, its order, the notices' queue (no ImGui, no engine); the introduction cards from the player's disc |
| `src/game/gesture_ui.hpp/.cpp` | What the gestures' buttons show and why one does nothing now (both menus, the lower screen's tab, the wheel); `gesture_page.cpp` is the PC's tab and the lower screen's buttons ("The Gestures page" below) |
| `src/game/lan_page.hpp/.cpp` | The LAN page's model (both menus): the form, the address and port rules, the locks, the question before a running game ends, the requests game_main carries out, each phase's lines ("The LAN page" below) |
| `src/game/console_glyphs.hpp/.cpp` | The hint bar's button pictures (`console_face`), their own texture cache (`draw_prompt`), `back_toggles_menu` |
| `src/game/menu_script.hpp/.cpp`, `menu_script_parse.cpp` | The menu script and its virtual SDL gamepad |
| `tests/menu_ops_tests.cpp`, `console_nav_tests.cpp`, `console_glyph_tests.cpp`, `lan_page_tests.cpp`, `lexicon_view_tests.cpp`, `lexicon_texts_tests.cpp` | Unit tests |
| `tools/menu/` | The PC checks: `run.sh` (one menu script, the D scripts, a picture), `scripts/` (the menu scripts), `input/` (their stage input), `menu_layout_check.py` (C) |

## Activation

The style is fixed when F1 opens and stays until it closes:

- Android: the console menu, except an opening where Developer > *Classic
  menu* was chosen, or a run with `--env DW4_MENU_STYLE=classic`.
- PC: only a test run with `DW4_MENU_STYLE=console`.

`HostView::console_menu` carries it (host_event needs it). While the console
menu shows, ImGui's keyboard / gamepad navigation is off in both contexts:
the menu reads player 1's `MenuKeys` itself (`player1_menu_keys`, once per
pass) and the keys `host_event` buffers (`HostView::console_keys`).

## Categories

Saves, General, Display, Graphics, Controls, Cheats, Achievements, Lexicon,
Online, and Developer (only with `DW4_MENU_DEVELOPER=1`). Left out on Android: the
PC's window functions (fullscreen, window size), Discord, the keyboard
bindings, Wii U Pro support, the GameCube adapter, Dump textures, Open
folder, the F5 / F9 texts, and *Import a GameCube
save* (`load_import` reads with `std::ifstream`; the `content://` URI of
Android's file dialog is not readable that way yet). Developer > *Classic
menu* shows the PC's F1 menu for one opening.

| Category | Rows |
|---|---|
| Saves | 4 save states as cells *Save* / *Load*. Saving refused for every slot (the title, before the first stage) shows its reason once above the slots and locks only the *Save* cells; *Load* works there too (locked only online or on an empty slot). An occupied slot's Save and every Load ask first; a load shows the card "Loading state N..." for a pass (the replay holds the game's thread for seconds), then runs and closes F1. Saves opens on the state slot used last. *Where the save lives ›* (Android: the cards in the player's words; the files, the store's choice and the Dolphin note folded under *Technical details*), *Cloud backup ›* (locked with "Cloud backup is not available in this build." only in a build without an HTTPS transport (`online::cloud_refusal`, `online::https_transport()`: Android's app has one since det51-transport, docs/ANDROID.md "The online transport"; nothing is sent then, its pages are not reachable); account (a plain field: no suggestions, autocorrection or capitals), password on the system keyboard, *Remember me* (where the build can keep a login, `online::tokens_remembered()`: DPAPI on Windows, the Android Keystore on Android), *Log in*; logged in: *Refresh*, the latest backup, *Download into my save* (confirm), *Earlier revisions ›* with *Download* / *Make latest* (confirm), *Upload this save* (confirm), *Log out*, *Forget this login* (confirm; only where logins are kept); a request's answer also as a notice), *Import a GameCube save ›* (`save_import_page.hpp`: *Choose a file...* opens the system's picker, on Android the documents UI with every file, its `content://` URI read through `SDL_IOFromFile`; the file's container, detail and save time, one row per box with *Leave out* / *Into box 1..4* (the used boxes into the same boxes at first), *Into the save of* slot A / B, *Import the chosen boxes* and *Replace the whole save* (both confirm with *Cancel* focused; locked during a LAN game, the first also while no box is chosen or two go into the same box); the result as a line on the page; the PC's import code, `import_save`). With the PC's rules "Files: <the state folder>" stands here; Android has it under General > Files |
| General | Language, Import from a PS2 PAL disc... (docs/L10N_PS2.md 8: the progress or the last outcome under it; Cancel while it reads), Preset (Original / Modernized after a confirm; Custom only shown, both arrows lit from it), About the presets, Loading, the *Play* rows of `kPlayRows` (0.4.0, `play_options.hpp`: Fight rules, Game menus, Services at Security Holes, Aim help for shots, Digivolution film, Area changes, Gear per Digimon (offline and LAN only), Full bag, Bank Bits on departure, Digivolve in the lobby, Easy special attacks, Emergency heal. Shared rules show their fixed values online and the host’s choices on LAN), Master volume, Music, Effects and voices, Movies (the sound groups' volumes, `[audio] music` / `effects` / `movies`), Name tags (Auto / All players / Off), My own name tag (`[hud] own_label`; locked with "Name tags are off." while they are), Name tag size, HP / MP numbers, Arrows to team mates (`[hud] team_arrows`), Lobby fast travel (`[gameplay] lobby_travel`), Open fast travel (closes F1 and opens the window for player 1; grey with its reason while it can't: a LAN game, outside the lobby, the Commander Room, switched off, an open window, a scene or a busy player, the consoles' corridor), Pause while the menu is open, Pause in the background (both platforms, `[menu] pause_unfocused`: on by default on Android, off on the PC), Skip intro, *Mods ›*, *Files ›* (paths wider than a line broken after a `/` or `\`) |
| Display | Menu size, Widescreen, Next level in the HUD (Off / Online / Everywhere; locked when the game font lacks a letter of the line), Weapon preview (Off / Weapon / In hand; `[hud] weapon_preview`), Charge bar in the HUD (`[hud] charge_bar`), Weapon window when switching (`[hud] weapon_window`), Icons in status and shops (`[hud] stat_icons`), Show my value next to an item's needs (`[hud] item_needs`), Sell price in item descriptions (`[hud] item_values`), status and technique details (`status_time`, `status_time_others`, `technique_values`), Results after a boss (`[hud] results`), Frame limit (Off / 30 / 60 / 120 fps), Smooth motion, Anti-aliasing (Android, after a change: "Applies after you close and reopen the app."), Lower screen (Automatic / Off), the second screen's state, Panels over the game, *Advanced ›* (VSync, *Performance ›*: the frame times as a line graph, taken at 2 Hz) |
| Graphics | Texture quality, the pack's state, *Pack warnings ›*, Texture filtering, Sharpening, Shadow quality, Texture memory, *Advanced ›* (Mip LOD bias, Texture pack folder (Android: where packs go, as a line; no path field), Reload texture pack) |
| Controls | The players' controllers, Button prompts with a preview (each GameCube control with its picture: "L {L2}"), AYN Thor controller style (as on the PC: with a Thor's pad or a chosen style), Nintendo layout, Menu buttons (the menus' Confirm / Back pictures below), GameCube controller (with a GameCube pad), *Buttons / Main stick / D-pad / C-stick ›* (three slots per input: A or a tap captures, X ({DEL}) or a long press clears), *Gestures ›* ("The Gestures page" below), Default controller layout (confirm) |
| Cheats | God mode, Infinite MP, One-hit defeats (this session), EXP / damage rates (steppers 10 .. 1000 %), *Randomizer ›* (the current save or host's rules, offline save choices, Light and Full presets, Seed on the number keyboard, New seed, Loot per place, Start weapons, Enemies, Loading zones), *Player N ›* (refill, levels, bits) |
| Achievements | Achievements, Unlock notices, the count and play time, *About achievements*, *Results ›* (`console_results.cpp`: the results after a boss since the program started, newest first; a row opens its table, whose columns the page draws itself through `Row::side`; below them the best times on this device, `best_times.hpp`, an entry each, so that the cursor goes down the list), one link per category (entries with the date or the progress; hidden ones without their name, those only the online account can unlock dimmed at the end) |
| Lexicon | The kinds of enemies met: the list with its order, an entry per kind ("The Lexicon" below) |
| Online | Network indicator; *Ask to follow the party leader* (0.2.10); *Gestures ›* (the same page as under Controls); offline *LAN game ›* (its page, "The LAN page" below); while a LAN game waits or runs (from the page or `--host` / `--join`) the LAN page itself (*Cancel*, *Leave the LAN game* with its question); else the PC's account and world screens of the lobby, one screen at a time ("The Online page" below): in a build without an HTTPS transport (the `dw4_det` test program) only the online gate's text "Online play is not available in this build (it has no HTTPS transport)." (`kNoTransportRefusal`) and "Offline play is not affected."; *Connection ›* while a world session runs |

### Randomizer settings

Use **Cheats > Randomizer** before starting an offline game. *Randomizer:
Light* and *Randomizer: Full* keep the current seed, or generate one when
it is 0. *New seed* draws another. Enter 0 to turn the Randomizer off for
new games. The [player guide](PLAYER_GUIDE.md#choosing-a-randomizer-mode)
lists what each setting changes.

Changing the settings for new games leaves the current save alone. To
change that save too, use *Bind the settings below to this save* or
*Play this save without the randomizer*. The console menu asks for
confirmation and starts on *Cancel*. The offline controls are locked
during LAN and online play. LAN uses the host's settings. Online, choose
the character's mode when creating it in an empty box.

## The Lexicon

Release 0.3.2: the Digimon Lexicon (`lexicon.hpp` has the book and its
rules) as a category of its own, on the top screen, the lower screen and as
the PC's F1 tab *Lexicon*. Both menus show `lexicon_view.hpp`'s words.

- **The list** (`lexicon`): "6 of 34 found - 1,064 defeated" with the button
  *Order: Story* at the right end; X is the button on every row. The four
  orders (Story, Name, Most defeated, Not found yet) go round, each starts at
  its top, both menus keep one order while the program runs. A row a kind:
  the picture, the name, the first place met "and 3 more places", the
  defeats, a boss's wins. A kind nobody met says "???", its area and "Not
  found"; it takes the cursor, so the list is as long as it will ever be, and
  nothing opens there. The gate's reason stands under the head while nothing
  counts; "N earlier defeats were not counted by kind." at the end.
- **An entry** (`lexicon/kind.NN`): the turning figure, the name, the type,
  the description and the attack of the original's introduction card, the
  defeats, those with a crown (once there was one), a boss's wins, the first
  meeting; then the places met with their difficulties, and how many are
  still unknown, never which. Mecha Rogue 04 and 05 are a boss in one place
  and an ordinary enemy elsewhere: they show both numbers. Eight kinds have
  no card on the disc and show none.
- **L1 / R1 in an entry** are the previous and the next found one in the
  list's order, round its ends (`Page::step`, `NavCore::page_steps`); the
  sidebar keeps them as the category. B goes back to the list, on the row of
  the entry shown last. For a finger the entry ends with *Previous* and
  *Next*.
- **The card** comes from the player's own disc (`<stage>/separate/
  usa_pack.igb`), read once a kind on a worker when an entry opens, in the
  display language through the same catalog as the story's text
  (`GameTextCatalog::resolve`), as one paragraph: the game breaks its lines
  for a narrow box.
- **The pictures** are asked for only while a row shows and only for kinds
  that were met (`Row::picture`); until one is there the tile shows the
  name's first letter, for a kind nobody met "?".
- **The notice** at a first meeting ("Lexicon", "Goburimon", 4 seconds) comes
  with the other notices, one at a time, off with *Unlock notices*, and never
  in a boss fight: what was met then waits until the boss fell or another
  stage loads (`LexiconNotices`).

The layout of an entry follows the list's width: from 480 units everything
stands beside the figure; narrower (the lower screen) the values go below
both; under 300 units (an upright phone) the figure stands above all. Where
the first place would not show below the figure the figure takes the cursor
first, else the page would open scrolled down.

## The Online page

Since round det51 (protocol 51: Android plays online and LAN with PCs) the
Online page shows the same screens as the PC's F1 Online tab
(`online_ui.cpp` `draw_online_screens`): the same model
(`online::OnlineLobby`, its screen and its calls), the same form fields and
requests (`OnlineUiState`: game_main carries out the go-along choice, the
player card's *Remove* and *Report*, the host's visibility, *Leave
instance* and *Play*'s close for both menus; `F1Actions::online_lobby`,
`online_ui`, `room_live`). One page shows the lobby's current screen; a new
screen puts the focus on its first row (the PC puts the controller's cursor
there); B goes back a screen as on the PC (not while a request runs; the
recovery code waits for *I saved it*; the first screen's B is the
sidebar's). The PC's items and the page's rows:

| PC F1 Online | Console Online page |
|---|---|
| The banner: the gate's text (connecting, unreachable with *Try again*, maintenance, *Update required*, not set up), "A newer version ...", the machine's refusal ("Online play is not possible on this computer / device: ...", shown as it is) | the same lines (info rows; *Try again* a row); a refusal of the device itself first and alone (`online_refusal_first`) |
| Welcome: the text, *Log in*, *Register* (closed: its note), *Forgot the password?* | the text, three rows (Register locked with "Registration is closed on this server.") |
| Log in: user name, password, *Remember me on this PC*, *Log in*, *Back* | text rows (the system keyboard: a plain field for the name, a password field), *Remember me* where the build keeps a login protected (`online::tokens_remembered`: DPAPI on the PC, the Android Keystore), *Log in*; Back is B |
| Register: name, password twice, e-mail, *Remember me*, the rules' note, *Register* | the same rows |
| The recovery code: the code, *Copy*, the warning, *I saved it* | the same (the code as a line; *Copy*; B waits for *I saved it*) |
| Forgot the password: name, code, new password twice, *Set the new password* | the same rows |
| Account: name, e-mail, since, the login's memory, the online character (character, played, clears, difficulty), *Change password*, *Reset online character*, *Log out*, *Log out everywhere* | the same lines and rows (locked with the PC's reasons: "Go offline first.", "Go offline to log out.") |
| Where the server offers several boxes, *Your characters* appears on Home beside *Play* and on Account in place of *Reset online character* | The same rows, with *Your characters* directly below *Play* on Home |
| *Your characters* shows *R Light* or *R Full* for Randomizer characters and the contents of each box ("Agumon Lv 34", name, play time, last played), *Play* / *History (website)* / *Erase*; not started yet: *Start* / *Give back*; empty: *New character*; below *Erased*: what can come back, until when, *Bring back* | one row per box, `online.box.<n>`; the page opens on the box *Play* starts. A opens the box's choices as a dialog (*Play*, *History*, *Erase*, *Cancel*; the red one never has the focus; a closed box has no *Play* or *Start*, says so and starts on *Cancel*); a row per erased character, locked with the reason ("Box 2 is taken: ...") |
| *New character* in an empty box, including the first one, opens *Normal*, *Randomizer: Light*, *Randomizer: Full* and *Back* | The same choices with a description below each. *Normal* has focus first. |
| Confirm the box and mode with *Back* or *Create*. The mode stays with that character. | *Back* has focus first. *Create* reserves the box. A reserved box offers *Start* and *Give back* on the character list. |
| Erase: what goes and what stays, the password, the character's name typed, *Keep it*, *Erase* | the same rows (`online.erase.*`); **the focus is on *Keep it***, B leads back, OK on a keyboard goes to the next row and never erases |
| Bring back: the character, until when, the password, *Bring back* | the same rows (`online.bring_back.*`) |
| Change password, Reset online character (password, *Reset*) | the same rows (*Reset* red) |
| Home: "Logged in as", *Play: <form> Lv n (Box n)*, *Settings*, *Account*, *Log out*, *Open my profile*, *Leaderboards* (0.2.6: the website's `/u/{name}` and `/leaderboards` in the system browser, `online/website.hpp`; the line under them names the address, also when no browser opened), "Online now", the text | the same rows (Play locked with the lobby's reason); *Open my profile* and *Leaderboards* also on the Playing screen under "You" (F1) |
| Online settings for a new instance cover visibility, camera and light. A note explains the host's Randomizer rules. | The same choices, note and *Save* button |
| *Choose a look (website)* on Home. During play, boosters see their current look under *You* and can choose *Change on the website*. | *Choose a look* on Home and the current *Look* row during play both open the website. *Online > Chat > Looks of other players* hides other players' colours, symbols and lobby effects when switched off. Their purple R stays visible. |
| "Start online?" with *Start online* / *Cancel*; Starting | the same rows (B cancels) |
| Playing: round I1b's *Go along* box (an offer's row: A goes along; the own waiting row: A cancels; greyed with its reason; B: that offer's notices off and the menu closes) | the box first, one row per offer (its state on the right, the hint "Go along" / "Cancel"; B "Close" does what the PC's B does) |
| ... the box's focus: F1 or View within a notice's first half second: the cursor below the box; later: on the newest offer's row; while the own request waits: on its row | the same rows take the focus (`focus_go`, `focus_below_go`: the Host row in an instance, the *You're at home* row at home, where A does nothing; also below 0.2.6's party invite; a new screen never puts the focus on the invite) |
| Instance: host, visibility (the host's A cycles it; from the status window's "{MENU} change" focused), the members (name, stage, Lv, status), *Leave instance* (its question) | Host, Visibility (the host's choice; focused from the status line), one row per member (stage and Lv below, the status on the right), *Leave instance* (a question: the host's "End the instance for everyone?") |
| The player card (A on another member's row): *Report* with Griefing / Cheating / Name / Other, *Remove* (host, staff) with its question, *Close* | A on a member's row opens its card page (`online/card.<member>`): *Report ›* (the four reasons, `online/card.<member>/report`) and *Remove* (its question); B closes; a sent report or removal goes back to the member's row; the page goes when the member leaves |
| 0.2.6: the player card's and the chat card's *Invite to party*, greyed with the reason (already in your party, your party is full, your invite to that player still open, no connection) | the card page's *Invite to party* row, locked with the same reason (`online/card.<member>`, the chat card `online/chat/card`) |
| 0.2.6: the *Party invite* box at the top (A accepts, B or *Decline* declines; the menu closes); the *Party* section above *Chat*: the members (the leader marked, where, Lv, HP; the leader's *Promote*, greyed for an offline member, and *Remove* with its question), the invites sent that are open, *Invite* by name, *Leave party* (its question) | the same box; *Party ›* on the Online page (`online/party`): the open invite (its *Accept* and *Decline* cells; B goes back there), one row per member, the leader's A opens `online/party/m.<member>` (*Promote*, locked "That player is offline.", *Remove* with its question), the invites sent, *Player's name* and *Invite*, *Leave party* (a question) |
| 0.2.10: *Join* on every party member who is out in a field or dungeon, greyed with the reason (you're already there, others play in your instance, ...), *Cancel* while your request for that member runs; the running request's line with *Cancel* at the top of the Online tab | A on that member's row opens `online/party/m.<member>` for everyone, its first row *Join* (the menu closes) or *Cancel*, below it the leader's *Promote* and *Remove*; the running request's row at the top of the Online page (A: *Cancel*) |
| You: the character's save state and the story (in a game), else the character's summary; "Online now" | the same lines |
| *Play* (back to the game), *Go offline* (its question); B + X + START's "Go offline?" with *Go offline* / *Stay* | *Play*, *Go offline* (the same question as a confirm); B + X + START's question as a line with *Go offline* (focused) and *Stay* |
| The arrival prompt marks Randomizer hosts in the instance list. | The same prompt appears over the game on both platforms. Use the local controller. |
| Before joining a Randomizer host, read the host's rules and choose *Back* or *Join*. The question can also appear when following a player. | In the Online menu only the two answers are active. *Back* has focus each time. Left and Right select, A chooses, B goes back. Held buttons and touches from before the question cannot accept it. The answers unlock after half a second. |
| A direct session, its lobby, a command line world without the screens, *Connection* | as before |

A UI test run's script (`--online-ui`, `online_ui_script.hpp`) drives the
console page too: its `key` names reach the console as the keyboard's keys
(`console_key_of`: arrows, Enter for A, Escape for B, Delete for X), `card
NAME` opens that member's card page, `fill` fills the same fields.

## The LAN page

Round det51's stage 7: a LAN game (`netplay.hpp`, docs/PLAYER_GUIDE.md "LAN
and direct play") starts from both F1 menus, not only from `--host` /
`--join`. One model (`lan::LanPage`, `lan_page.hpp`), two presentations:
the PC's F1 Online tab (a *LAN game* header below the online screens, open
with `DW4_MENU_EXPAND`, opened and scrolled to with `DW4_MENU_SECTION=LAN`;
`online_ui.cpp` `draw_lan_page`) and the console menu's Online > *LAN game ›*
(`console_pages.cpp` `online_lan`). game_main fills `lan::Facts` every pass
and carries out the page's requests (one place for both menus).

| Phase | Lines | Rows (console) / items (PC) |
|---|---|---|
| Idle | what a LAN game is; a lock as a warning ("Go offline first: online play and a LAN game do not run at the same time.", the machine's math self-test refusal), else while a game runs "Your game is running: save in the game first. It ends when the LAN game starts." | Host: *Port* (number keyboard, 1024 to 65535), *Players* (2 to 4), *Host*, the router note; Join: *Address* (a plain field: no suggestions, no capitals; an IPv4 address or `address:port`, no host names: their lookup could stop the game), *Join*; the saves note. The last error in red under the button that met it (the console: the row's extra line, where the focus goes back) |
| Hosting | "Waiting for players: n of m" (the lobby's line, with a refused older game's note), "Others join with ADDRESS[:PORT]." (`local_addresses()`: the adapters that are up, those with a gateway first; a test run's loopback host 127.0.0.1), the router note | *Cancel* (the focus moves there) |
| Joining | "Connecting to ADDRESS:PORT...", "Connected to ...; waiting for the host's answer...", "Joined as player n; waiting for the host to start..." | *Cancel* |
| Playing | "Playing a LAN game as player n of m (input delay 3 steps).", a desync, who plays on alone after a leave; players 3 and 4: no save of their own | *Leave the LAN game* (red; "Leave the LAN game?" with *Leave* in red / *Stay* focused) |

- *Host* and *Join* ask first while an offline game runs past the title
  ("Host a LAN game?" / "Join a LAN game?": the game ends when the session
  starts, progress since the last save is lost): the console's dialog with
  *Cancel* focused, the PC's question in place with *Cancel* focused too (its
  buttons have their own ids: the form's *Host* had the focus a frame
  before, so a second A ended the game until stage 8). On the title and in
  the boot they do not ask. Waiting pauses the game (as before), and no save
  state loads then; the session's start makes a fresh engine at the title
  with the session's card copies and closes F1. On both menus a new phase
  moves the controller's focus to its button (*Cancel*, *Leave the LAN game*;
  back from a wait to *Join* or *Host*).
- *Leave* ends the session for this machine and goes back to the title with
  the own cards (the own save written back first when the session changed
  it), as after an online session, and closes F1: the session's game is not
  the machine's own (its pad would steer player 1, an in-game save would
  write the session's players into the own slots A and B). The others play
  on without it.
- A guest that cancels after the host took it frees its slot: the next
  guest plays it from step 1 (`netplay.cpp` before stage 8: the slot counted
  as gone from step 1 on every machine, and the session parted at once).
- The online screens over the title close while a LAN game waits or runs,
  and their *Play* starts nothing then ("Leave the LAN game first: ...").
- Errors are the players' texts (`netplay.cpp`): "Nobody is hosting at A:P:
  check the address and the port, and that the host waits for players."
  (refused), "Nobody answered at A:P: ..." (the connect runs without
  blocking the game, 10 s), "Cannot host on port P: another program may use
  it. Choose another port.", the parser's ""TEXT" is no address: ..." (also
  a host name, a leading zero), "LAN games play over IPv4 only: ..." and
  "The port is a number from 1024 to 65535.", and the hello's update texts
  ("Rejected: ..."). (`--join NAME` on the command line still looks a name
  up: "Cannot find "NAME" on the network: ...".)
- settings.ini `[lan] port` / `address` (written once used) fill the form;
  a test run reads no settings.ini.
- A test run hosts on loopback only (no firewall prompt, no other machine;
  an adb tunnel reaches it), counts its `--smoke-test` frames from the
  session's start (every machine plays the same steps, whenever its menu
  started it) and ends there exactly; game_main logs every change of the
  page as a `lan: ...` line (`lan: hosting on port P: Waiting for players: 1
  of 2`, `lan: joining: ...`, `lan: playing as player n of m`, `lan: error:
  ...`, `lan: idle`, `lan: left the LAN game: back to the title with your own
  save`), which the menu script's `waitlog MS TEXT` waits for. Nothing typed
  is logged: the joined address shows as `<address>` (`lan: joining:
  Connecting to <address>:61047...`, `lan: error: "<address>" is no
  address: ...`).
  `DW4_MENU_HOST=port` / `DW4_MENU_JOIN=port` press the page's Host / Join
  at frame 100.

## Controls

| Input | Sidebar | List | Picker | Confirm | Text sheet | Capture |
|---|---|---|---|---|---|---|
| Up / Down | category | row (sections and plain infos skipped; wraps only on a fresh press) | entry | - | - | bound |
| Left | - | value - / cell -; other rows: to the sidebar | - | button left | - | bound |
| Right | to the list | value + / cell +; a link opens | - | button right | - | bound |
| A | to the list | the row's action | choose | answer (250 ms after it opened, after a release) | Done | bound |
| B | close F1 | up a page; at a root: the sidebar | cancel | cancel | cancel | bound |
| X | - | a binding's slot cleared; the Lexicon's next order | - | - | - | bound |
| Y held | - | the top screen shows the game instead of the menu (a look at a Graphics / Display change; "{Y} Look" on their value rows) | - | - | - | bound |
| L1 / R1 | category (wraps) | category (its root, its remembered row); in a Lexicon entry the previous / next one | - | - | - | bound |
| L2 / R2 | - | a page of rows (menu_buttons=layout) | a page | - | - | bound |
| Start | close F1 | close F1 | choose | - | Done | bound |
| Back key | close F1 | close F1 | close F1 | close F1 | the keyboard first, then F1 | the capture only |

Directions repeat after 350 ms, then every 80 ms; a stepper held 1.5 s steps
five at a time. Buttons held when F1, a modal or a page opens (or a capture
ends) count only after they were let go. In touch mode the first direction,
A or X only shows the cursor. Keyboard: arrows, Enter / Space (A), Escape /
Backspace (B), PageUp / PageDown (L1 / R1), Home / End, Delete (X); the
system's key repeat is no press (held arrows repeat as the D-pad does).

The sidebar scrolls to the chosen category (changed by a button, the menu
opened, a new menu size), with a scroll bar when its entries do not fit (a
large menu size, a tenth category). Its entries are 39 to 52 units high: nine
of them fit the AYN Thor's upper screen (357 units).

Touch: the hint bar keeps its room in touch mode too (its right side
dimmed), so nothing moves when a tap follows a button; a tap counts when the
finger lets go on the target it went down on (as it was then); a drag or a
fling starts anywhere in a column (also on a section title, an info line or
empty space); a choice's value zone is as wide as its widest option, so its
arrows stay under the finger while it steps. A press counts only on the
console's own window (the lower screen: its panel), and the panels' window
over the game is not drawn over a console menu on the same screen.

The menu opens where it was last (category, page stack, row; only in
memory); the first opening in a process shows the sidebar on Saves. Every
close by the console menu, and every close of a console menu by Back, the
touch button or F1, latches the game's pad (`pad_latch`).

On the AYN Thor on Android the Back key opens and closes F1, and SELECT
stays a game button (`back_toggles_menu`: false only for Android and the
Thor's family); `{MENU}` shows the Back key there (`Face::back_key`, a
stand-in picture until the owner confirms the Thor's printing). Other pads
and the PC are unchanged.

## The Gestures page

`gestures_page` in `console_pages.cpp`, from Controls (`controls/gestures`)
and from Online (`online/gestures`); the links and the page show while
`F1Actions::gestures` is set. The PC's F1 > Gestures (`gesture_page.cpp`)
has the same through the same ops, plus the direct keys.

| Row | What |
|---|---|
| `gestures.play.<code>` | One per gesture (the code is the rookies' chat word, so `gestures.play.breakdance` also for a digivolution's Somersault). A asks for it (`GestureUi::play`; game_main carries it out), or stops one that plays and stays (`GestureButton::stops`; not while it gets up already); the state stands on the right. Locked with `GestureButton::grey` ("Only in the lobby", "Wait a moment", "Only while you play"). While the open menu pauses the game (`F1Actions::game_paused`) it also closes the menu, and the row says so: the figure cannot come to stand in a paused game |
| `gestures.place.1` to `.8` | The wheel's places. A lists twelve standard gestures and, while playing online, the three [booster gestures](PLAYER_GUIDE.md#discord-booster-looks). Choosing a gesture already on the wheel swaps the two places. Left and Right cycle through unused gestures. |
| `gestures.reset` | *Reset the wheel* (confirm): the places only |
| `gestures.pad`, `gestures.key` | The wheel's button and key (the key not under Android's rules). The text under the row names the game control that has the same one and wins (for the button only while player 1's controller plays through the bindings) |
| `gestures.show_others` | *Show other players' gestures* |

While playing online, *Show-off*, *Power Up* and *Big Finish* require
Discord booster access, even if a place on the wheel already holds one of
them. The *No look* choice leaves these gestures available to boosters.
Kuzuhamon Maid Mode has no gestures. The *Show other players' gestures*
switch works independently of *Looks of other players*.

## The lower screen

The tabs are Status, Online, Chat (while a world session runs), Gestures
(while `Screen2Status::gestures` is set) and Menu. A tap on a Gestures button
only sets `GestureUi::play`: no menu opens and nothing pauses.

`Screen2Menu::own_chrome`: the Menu panel shows only the console menu (its
own header with *Close menu*, no panel scrollbar or drag; on a sub-page the
header shows only the page's title, shortened with "...", without the
chip). *Show it here* (the menu is open on the top screen) is a full-width
button at least 48 u high there. Moved between the screens, the menu brings
the focus row into view on the new one. Navigation is off
in the lower context; the menu takes the pad itself. The lower screen draws
every pass while the menu animates (a drag or fling, the capture's bar, a
press, a lock reason's blink, the Performance page), else every other pass
as before.

## Text input

A text, password or number row opens the text sheet (`##console_text`, an
ImGui window without NoNav) with one field; `SetKeyboardFocusHere` makes it
active in its first frame (logged as `menu: edit <row> active (frame 2)`),
so ImGui's SDL backend starts SDL's text input: Android's system keyboard
(a password field's without suggestions as before; a number field's with
`SDL_TEXTINPUT_TYPE_NUMBER`; a plain field's (`Row::plain`: the cloud
account, a path) without suggestions, autocorrection or capitals:
`set_plain_text_field`, Android's `TYPE_TEXT_VARIATION_VISIBLE_PASSWORD`
with `TYPE_TEXT_FLAG_NO_SUGGESTIONS`: Gboard ignores the flag alone). Done,
Enter, A or Start take the text; Cancel, B or Escape keep the old value.
After Done the focus goes to the row's next one (the password's: *Log in*).
Nothing typed is logged.

## Test switches (test runs; Android: `--env` with files/dw4args.allow)

| Switch | Effect |
|---|---|
| `DW4_MENU_EXPAND=1` | the PC F1 menu's headers and tree nodes open |
| `DW4_MENU_STILL=1` | the PC F1 menu's live values fixed |
| `DW4_MENU_SCROLL=page:<n>` or `<px>` | the PC F1 window scrolled there ("menu-scroll: page n of m") |
| `DW4_MENU_STYLE=console\|classic` | the style |
| `DW4_MENU_PLATFORM=android` | Android's rules on the PC (the Back key, Select, the CLOSE picture, the lower screen's rows; a fake display 4) |
| `DW4_MENU_PAGE=<cat>[/<page>...][#<row>]` | the first page and row |
| `DW4_MENU_DIALOG=picker:<row>\|confirm:<row>\|text:<row>\|capture:<row>\|keys:<row>` | a modal for a picture (`keys`: the chat's on-screen keyboard of Online > Chat's Write, CH4) |
| `DW4_MENU_INPUT=pad\|touch` | the input mode |
| `DW4_MENU_PAD=thor\|xbox_one\|xbox360\|ps5\|ps4\|switch_pro\|generic` | the virtual pad (also without a script) |
| `DW4_MENU_LOWER=1` | the PC window stands for the lower screen's Menu panel; with `DW4_SCREEN2_TAB=status\|online\|...` it shows the lower screen's panels while the menu is closed, and their buttons open it (0.5.0) |
| `DW4_MENU_DEVELOPER=1` | the Developer category |
| `DW4_MENU_TRACE=1` | `menu: focus ...`, `menu: scroll <page> <u>` (where the list settled), `menu: touch down` / `up ...`, `menu: game pad after close: ...` |
| `DW4_MENU_LAYOUT_LOG=1` | `menu-layout:` rows, `menu-hit:` touch targets, `menu-hint:` the hint bar, `menu-overflow:` a text higher than its row (none may come) |
| `--menu-script FILE`, `DW4_MENU_SCRIPT=FILE` | the menu script (menu_script.hpp); on the PC only with `--smoke-test`; the run must draw (`--screenshot FILE`: a smoke run without it draws nothing and never builds the menu, on Android too); `waitlog MS TEXT` waits for a log line (the LAN page's), `expect nolog TEXT` checks that none came, `cstick RX RY [hold N \| stay]` tilts the right stick (the gesture wheel's aim) |
| `DW4_PROFILE=FILE` | the made-up profile whose Lexicon the pages show (`tools/menu/input/lexicon_profile.txt`, `lexicon_profile_late.txt`; only read as long as `DW4_ACHIEVEMENTS` is not set) |
| `DW4_MENU_SECTION=kind.NN` | the PC F1 *Lexicon* tab's entry of that kind (with `DW4_MENU_TAB=Lexicon`) |
| `DW4_MENU_SECTION=best` | the PC F1 *Achievements* tab's best times in view (with `DW4_MENU_TAB=Achievements DW4_MENU_EXPAND=1`) |
| `DW4_MENU_SECTION=LAN` | the PC F1 Online tab's *LAN game* header open and in view (with `DW4_MENU_TAB=Online`) |

Log lines: `menu: <Category> > <Row> = <Value>`, `menu: <Category> > <Row>:
<action>[ (confirmed)]`, `menu: page <path>`, `menu: dialog <kind> '<title>' ->
<answer>`, `menu: capture ...`, `menu: edit <row> start|active|commit|cancel`,
`lan: ...` (the LAN page's phase and errors, both menus).

## Checks

The PC checks run hidden, at low priority, each run with its own card
folder: `tools/menu/run.sh` (the menu scripts in `tools/menu/scripts`, the
stage input in `tools/menu/input`; `DW4_DATA` names the game data) and
`tools/menu/menu_layout_check.py`.

- P0, the PC F1 menu unchanged: hidden pictures of its 8 tabs (7 since Data
  Overflow's Gameplay tab was removed) plus Settings
  at Graphics and at Second screen, at 100 % 1280x960 with Xbox prompts and
  at 231 % 1920x1080 with the Thor's (20 pictures), identical to the base
  outside a noise mask (the live frame time graph's box). Taken at K0, K1,
  K5a (against feat-android-cux 6d6f6ef8), at the merged head (against
  feat-android-cux 8cfe65da) and at the review fixes (against
  feat-android-cux 336e6d8a, whose code is 8cfe65da's); not after every
  commit.
- P1, the PC F1 menu complete: the same tabs with `DW4_MENU_EXPAND`,
  `DW4_MENU_STILL` and `DW4_MENU_SCROLL=page:0..m` (50 pictures), bytewise
  identical to the K0 hooks' baseline: at K1, K5a, the merged head and the
  review fixes.
- Unit tests (ctest), `det.sh` twice (the determinism reference) and the
  save state suite at the merged head and at the review fixes.
- D, the menu scripts (`run.sh d`): d1 every root page's rows by the pad,
  settings checked in settings.ini's form; d2 the keyboard keys, Back /
  Select, the capture (A, analog and digital L2 / R2, Select bindable;
  cancelled by Back, by the deadline, by touch; cleared by X and a long
  press); d3 save / load states with their confirms, the text sheet
  (account, password, a number with its range); d4 / d5 touch (categories,
  toggles, arrows, a picker, a drag, a fling, Close; a slot captured and
  cleared by touch); d6 the lower screen's panel by touch and pad; d7 the
  review's fixes in a game (Save refused once on the title while Load is
  not, Saves' home row, the load's card, Load on the title after a soft
  reset, Back while a capture waits for its button, Y's look); d8 touch
  after a button (the first tap counts), a value zone that stays put, a drag
  that starts on a section title, the Language row's label of the release's
  German pack (with its game.tsv from 0.2.2, published first with 0.2.3: no
  "(pictures only)"; run it
  beside the committed `lang/de` with all three files, `language.ini`,
  `textures.tsv` and `game.tsv`); d9 the Lexicon by the pad and the keyboard
  (the four orders, a kind nobody met stays shut, an entry, L1 / R1, the way
  back); d10 the same by touch (the order's button, a row, *Previous* and
  *Next*); d11 the Lexicon on the lower screen.
- R1, the results after a boss (`tools/menu/scripts/r1_results.txt` with
  `DW4_MENU_PAGE=achievements DW4_RESULTS_PREVIEW=four`, a development build):
  the list, each invented result's table by the pad, the best times below it,
  and the way back; again
  with `DW4_MENU_LOWER=1 DW4_WINDOW=1240x1080 DW4_MENU_LAYOUT_LOG=1`, whose log
  `menu_layout_check.py` reads (long names wrap there).
- I1, the GC save import (`tools/menu/scripts/i1_import.txt` with
  `DW4_MENU_IMPORT=FILE`, the synthetic save of `dw4_save_import_page_tests
  --write-sample FILE`; never the picker, which would open a window): the page
  from Saves, the boxes, a clash refused, Cancel, then the import into slot A
  (the save and its backup in the run's card folder). The picker itself and a
  `content://` URI: I2 (`tools/menu/scripts/i2_import_picker.txt`) on the
  Android emulator, whose driver picks the file in the documents UI while the
  script waits (docs/ANDROID.md "The comfort round").
- G1, the gesture wheel in a running game (`tools/menu/scripts/g1_wheel.txt`,
  the menu closed): held, aimed by the right stick and let go; tapped, stepped
  by the D-pad, played by A and closed by B; held and let go without an aim
  (nothing plays); a gesture that stays ends when its player walks. The run's
  log has the wheel's and the gestures' lines (docs/DEVELOPMENT.md,
  `DW4_GESTURE`).
- The Online page against a loopback test server (the UI scripts
  `console_screens`, `console_card` and `console_goalong` of the server's
  project, DW4_MENU_STYLE=console with Android's rules): the screens by the
  console's keys (log in, home,
  Settings and Account and back, Play, the playing screen, Go offline and
  its question), the player card (Report and a reason, Remove and its
  question), Go along by View and by the menu with one A.
- The LAN page: `tools/menu/scripts/l1_lan_host.txt` (the Back key, Online,
  LAN game, the port 61046 typed, Host, the wait, the session) and
  `l2_lan_join.txt` (the address typed, a port where nobody hosts and its
  error under Join, then 127.0.0.1:61046) as a pair of test runs, on the PC
  with Android's rules and on a device; both runs end with the same final
  fingerprint. `l3_lan_running.txt` (a game runs in stag0101: *Host* asks,
  Enter keeps *Cancel*, then Left and *Host*) and `l4_lan_leave.txt` (joins,
  600 steps, *Leave the LAN game*: Enter keeps *Stay*, then Left and *Leave*:
  the title) as a second pair. The PC's F1 Online tab: a UI script drives
  the page through ImGui with the controller's keys (the UI script's
  `lan-form`, `lan-address` and `lan-focus` fill the form and put the focus,
  `key pad-a` presses): a plays in stag0101 and hosts for three players (the
  question, A on its focused *Cancel*, then Left and *Host*), b opens the
  online screens over the title (its join closes them), tries a malformed
  address and an empty port, edits the address on the on-screen keyboard
  while the online screens are drawn too (one X deletes one character),
  joins, cancels once taken as player 2 and joins again, c joins as player 3
  and leaves (*Stay* focused, then *Leave*); a and b end with the same final
  fingerprint.
- C: pictures of every category and sub-page in pad and touch mode, every
  modal, the lower screen, 100 % / 300 % and Xbox prompts, the Developer
  category, with the layout check of the touch targets.
- On the emulator (`dw4thor33`, headless, its second display 1240x1080 at
  369 dpi): `e1_top` (the virtual Thor pad; Select does nothing, Back
  closes and opens, the captures of L2 and the Thor's digital R2, Back
  cancels a capture, the account (a plain field) and the password on the
  system keyboard) and `e2_lower` (the lower screen by its touch queue and
  the pad) without a failed expect; the lower screen at rest with the
  console menu open there (no virtual pad, `DW4_FRAME_STATS`): 30 of its
  turns a second, none drawn or swapped. The AYN Thor (the owner's files backed up and
  restored byte for byte): `t4_fixes` (the virtual Thor pad, the top and
  the lower screen) without a failed expect; real taps by adb: the first tap
  after a button counts, the language's arrows stay under the finger, a
  drag from a section title scrolls, *Show it here*, the move and a drag on
  the lower screen, Back closes; Gboard on the account field (top and lower
  screen): input type 0xa0091, no suggestions, no capitals, "uxtest" stays
  "uxtest".

Not covered: the logged-in part of the cloud backup page (no cloud server
for test runs: the request flow is the panel's own, the page only calls
it); the layout rule "no text leaves its row" (no automatic check; paths
are broken after their separators).

## Open

- `CloudView`-style unit tests of the cloud page's flow (spec K2) are not
  written; the PC's panel was left as it was (`view()` / `request_*` beside
  `draw()`).
- *Log in as <name>* (a remembered login): not on Android, which keeps no
  login; on the PC an empty password uses the remembered one, as the
  classic panel does.
- The PC tabs and the console menu still have their own copies of a few
  texts (the Saves summary, the Online connection lines, the Online page's
  screen texts: the PC's `draw_online_screens` and `console_pages.cpp`'s
  `lobby_*` say the same, the names are shared through `online_ui.hpp`); the predicates
  (whether F1 pauses, whether the cloud backup is available, the
  randomizer's bond) are shared.
- The Back key's picture (`Face::back_key`) stays a stand-in until the
  owner confirms the Thor's printing.
