# Repeat rides and Mod counts on drops

Local follow-up to 0.7.0. The signed build keeps its original rules.

## Story

The two permanent unlocks belong to the save that owns the story. The
Normal ride must reach the point-zero exit. In `StageCtlManager` observe
the scripted NEXTSTAGE before remapping, ignoring an already named target.

| Route | Exit | Flag | Other requirements |
| --- | --- | --- | --- |
| NumeNume River, stag0103 | stag0104, matz00 | 894 | All ten rescues, 89 through 98 |
| Train, stag0203 | stag0205, matz04 | 895 | Power Plant arrival |

Normal rescuing the last elf also sets 896. This rules out the older-save
inference if the boat sinks after that rescue. Only 894 then proves arrival.
On saves predating this change the best available evidence is the first
Normal boss clear and ten rescues (708 and 714 through 723), or the Normal
Power Plant switches (801). A Normal game can also use its active fields.
These older saves have no record of the precise order of events.

## Repeating a ride

Hold D-pad Down alone for 60 consecutive simulation ticks after gaining
control. All present players must agree. Release, opening a panel or losing
control breaks the hold. Timed runs disable it. The HUD renders a short
reminder and brings it back as soon as someone votes.

Before taking the named boat exit, the simulation sets just the missing
rescue flags in the active difficulty. Keep flag 99 untouched. The usual
story merge and stage barrier carry the change through. No extra drops,
switches, bosses or completion credit are awarded. The train goes straight
to the Power Plant entrance. Use matching clients and server (online 67,
LAN 57). The vote is in the tick checkpoint and fingerprint. Earlier
recorded steps do not have bit 32 and cannot trigger the new ride logic.

## Drop names

Match the actual ITEM label to ITNAMEFONT and draw its rolled Mod count
next to the existing text. Only identified weapons and boards qualify.
The minimum filters the number alone. It never changes pickups or inventory.
The native options, desktop HUD and console HUD share one local setting.

## Checks

- `ride_skip` uses the real cage hit script, both exits, four difficulties,
  solo and party input, a checkpoint one tick before skipping, the online
  story merge and control after entry. Test with extracted game data.
- `comfort_hud` exercises the label on a generated weapon and verifies a
  hidden count still allows pickup. `menu_ops`, `console_nav` and `i18n`
  cover the settings and text.
- For a manual session, try one rider holding early, then both. Leave
  the room and reload the story. Verify ten rescues only on the intended
  difficulties and confirm the train left the switches alone.
