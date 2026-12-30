# Timed challenges on DW4R2, protocol 65

These frames use the standard type byte and little-endian u32 payload length. Fields below are in wire order and integers are unsigned little-endian. The sample frames in `data/online/timed_runs.json` include their headers.

## RUN_OP (game to relay, 0x23)

| Field | Type | Values |
|---|---|---|
| op | u8 | 0 query, 1 start solo, 2 invite party, 3 accept, 4 decline, 5 leave, 6 start now |
| kind | u8 | 1 Boss Rush, 2 weekly |
| id | u32 | 0 for query or Finals start, 2 for All Story Bosses, Monday YYYYMMDD in UTC for weekly start, run ID for replies |

A query asks for this week's rules. Only the leader starts a party run. An invitation lasts 20 seconds. At the deadline the leader and the members who accepted depart together. Nonparticipants stay home.

## RUN_MARK (game to relay, 0x24)

| Field | Type | Values |
|---|---|---|
| run | u32 | ID from RUN_STATE |
| inst, visit, tick | u32 each | Confirmed tick of this visit |
| index | u8 | Zero-based arena, 0 to 5 for The Finals, 0 to 14 for All Story Bosses, always 0 for weekly |
| phase | u8 | 1 control, 2 victory, 3 failed, 4 invalid |
| falls | u16 | Group falls so far |
| hash | u64 | Deterministic state fingerprint on that tick |

Each participant sends marks on confirmed steps only, before leaving the visit. A mark reports a step, never a duration. Control marks identify the first controllable step of a boss fight. A victory mark ends that fight or identifies the weekly goal. A failure ends an unfinished run. An invalidation excludes the result.

Each weekly floor has its own visit and load-end STATE. Dungeons 1, 3 and 4 begin with a fresh quest context of twice the dungeon number. On the final floor the STATE for the goal tick must identify the completed quest (initial context plus one), matching the victory mark on that tick. Item Road and Cursed Dungeon use personal story flags, so their context stays zero. They still send an explicit STATE at the goal immediately before the victory mark. A visit outside the chosen route does not count.

## RUN_STATE (relay to game, 0xA6)

| Field | Type | Values |
|---|---|---|
| state | u8 | 0 weekly info, 1 invite, 2 waiting, 3 go, 4 cancelled, 5 finished, 6 refused |
| kind | u8 | 1 Boss Rush, 2 weekly |
| run | u32 | Run ID, 0 for information |
| week | u32 | Monday YYYYMMDD UTC, 0 for Boss Rush |
| course | u8 | 1 Finals, 2 All Story Bosses, weekly dungeon 1, 3, 4, 7 or 8 |
| difficulty | u8 | 0 Normal, 1 Hard, 2 Very Hard, 3 Ultimate |
| cap | u8 | Boss Rush uses 26, 55, 90 or 125 respectively. Weekly maximum is 99, or 125 for Ultimate. |
| seed, enemySeed | u32 each | Run seed and enemy shuffle seed, 0 disables the shuffle |
| players | u8 | Participants |
| milliseconds | u32 | Time remaining for information and invitations, elapsed time for results |
| text | str | u8 length then at most 180 printable ASCII bytes |

Wait for **go** before leaving the lobby. Keep the player's own story, quest values and capsules outside the shared simulation. Submit the first normal BARRIER with the clean challenge context. The Finals visits stagbs01 through stagbs06. Every participant follows the same course. At the end restore the personal values when returning to the lobby, including on cancellation. Ordinary BARRIER and STORY frames keep their layout.

Both Boss Rush courses use context 0. All Story Bosses visits dng101b2, dng102b3, stagbs01, dng204b2, dng205b3, stagbs02, dng307b2, dng308b3, dng309b4, stagbs03, dng411b3, dng412b4, stagbs04, stagbs05 and stagbs06. Daemon's three visits have separate marks and count as one boss in the result.

Ultimate uses the same stage suffix as Very Hard (`v`) with difficulty 3 on the wire. Each online participant must have cleared Very Hard before entering an Ultimate challenge.

| Weekly course | Stages in order (e/h/v by difficulty) | Entry context | Goal context |
|---|---|---|---|
| 1 Barbarian Cave | dngq1b1e, dngq1b2e | 2 | 3 |
| 3 Forbidden Shrine | dngq3b1e, dngq3b2e, dngq3b1e | 6 | 7 |
| 4 Captive Dungeon | dngq4b1[e/h/v], dngq4b2[e/h/v] | 8 | 9 |
| 7 Item Road | dngq7b1e, dngq7b2e | 0 | 0 |
| 8 Cursed Dungeon | dngq8b1e, dngq8b2e, dngq8b3[e/h/v] | 0 | 0 |
