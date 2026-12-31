# Timed challenges

## Playing a challenge

In the Home Server lobby press D-pad Down for Fast Travel. Turn to **Challenges** with Left or Right. Enable *Lobby fast travel* for offline and online play, including the solo retry shortcut. The details below the list explain unavailable entries. A Randomizer character cannot enter.

* **Boss Rush** runs The Finals. Fight Apokarimon, MaloMyotismon, Lucemon and Daemon in order. All three of Daemon's forms count towards his split.
* **All bosses** runs All Story Bosses. This adds nine dungeon battles in story order. The group starts at the entrance to each boss fight.
* **Weekly** uses the online server's choice of dungeon, difficulty, level limit and seed. The weekly event has its own quest items and objective. Finish the dungeon's objective to end the attempt. In Forbidden Shrine and Captive Dungeon, even a single fall ends the run. In other courses a team can continue while one player survives.

**Beat the Clock** requires a finish in The Finals in strictly less than 10 minutes of counted combat. Solo and team runs qualify. A fall does not disqualify the team. The longer All bosses course and Weekly do not count. Online the approved time determines the award for each participant.

Clear Normal to lead Boss Rush on any of the first three difficulties. Your current difficulty sets the level limit. It is 26 on Normal, 55 on Hard, 90 on Very Hard and 125 on Ultimate. The cap applies to everybody including the leader. A lower-level character stays at their own level. Each arena starts with full HP and MP. Between fights you have eight seconds to change weapons. The clock pauses during the entrance and after a victory. The clock keeps running in the in-game menu. Offline, F1 pauses the game by default.

To enter an Ultimate challenge, clear Very Hard first. Offline and on LAN the host selects the difficulty. Online every participant needs their own Very Hard clear. An Ultimate weekly challenge can set its level limit as high as 125. The other weekly difficulties allow up to 99.

Offline and LAN players start Boss Rush together. On LAN, player one opens Fast Travel. Online, choose the solo or party row. A party leader sends an invitation and can start early. In the lobby, a member opens Challenges to accept or decline. Wait for the relay to approve the group before departure. Once the group has left, nobody else can join. At a staircase all surviving members must agree to change floors.

Hold D-pad Down for two seconds outside menus to leave. Locally, player one controls the return. Online, the relay decides which players go home. After returning, the summary shows elapsed time, falls and personal best on this device. The relay determines the online result.

On the second screen, open **Status** to see your current time and the previous best on this device. On a PC you can use the second screen overlay. The newest fight comes first. Scroll down for earlier fights. Daemon's three forms have a single combined time. Each completed boss shows the difference from the previous best for that fight, including on the main screen. Minus means faster, plus means slower and two dashes mean there is no previous time.

To try a solo course again, tap D-pad Down in the lobby while the result is showing and confirm **Retry solo** with A. B closes the window. This uses Fast Travel and never invites a party. A new week, an invitation or an expired result can make the shortcut unavailable. Online, the relay must approve each new attempt.

Characters keep earned EXP and skill gains. Disks used in the run stay spent. Challenge loot, event bonuses, ordinary quest completion and story progression are disabled. Defeats in the weekly dungeons still count towards enemy and boss totals. On courses that allow revivals, a teammate can target the fallen player's temporary capsule with Raise. A fall costs no Bits or EXP. The character's own story, dungeon counters, quest items, gate and dropped capsules return with them to the lobby.

## Implementation and checks

* Ultimate uses Very Hard dungeon layouts. The active difficulty stays at 3 for enemy strength and the result. Item Road and Cursed Dungeon use the same Ultimate flag mapping as the game's scripts. The weekly test checks those flags during play and verifies restoration of the original story on return.

* The deterministic course state lives in `engine::timed::State`. The stage's own scripts handle each introduction. A dungeon boss starts through the floor's own trigger, and the final EXP callback for the required enemy ends the fight. All three Mecha Rogue 04 enemies must fall. Weekly dungeons finish through their own goal flags.
* The private return values travel with an offline save state. Online they stay on the local engine link outside other players' checkpoints. They are restored on DISSOLVE after slot remapping. The character save path uses these private values during the run, including at a barrier. Lobby offers and menu requests are local.
* The session emits marks from confirmed steps. The weekly goal's STATE goes first even on an immediate exit. See [the protocol](TIMED_RUNS_WIRE.md) for course order, weekly contexts and messages.
* Run `dw4_timed_run_tests` without arguments for the rules and archive checks. Pass the extracted game root for stage and save checks. The integration cases drive real loads with private test characters. The solo long course uses synthetic hit locations with the ordinary damage scripts. The four-player test injects defeat callbacks. Weekly cases request floor changes, supply the Shrine offering and timer, and drive the boss scripts or final mat. These checks cover the goal and return paths. They do not measure difficulty or verify an unassisted playthrough.
* `dw4_online_session_tests` exercises the client with an in-process relay. `dw4_online_wire_tests` checks the message fixtures. Include a separate end-to-end pass with two real accounts against an isolated server before release. On each account compare pre-run quest flags, inventory, dropped capsules and difficulty with the returned character after a finish, early exit and reconnect.
* `dw4_chat_window_tests` exercises the read-only Status panel at two screen widths. `dw4_timed_run_tests` also checks split timing, signed differences, the solo retry confirmation, stale weeks and party exclusions.
