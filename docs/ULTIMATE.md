# Ultimate

## Choosing the difficulty

At Game Start, load a character who cleared Very Hard and choose Ultimate
directly as the fourth difficulty. Standard and Randomizer characters each
use their own clear. The options use the same controller input on desktop
and handheld.

A character with either flag 408 or 81 can choose Ultimate, including one
who cleared Very Hard in an earlier release. Online the relay checks the
host's own record. A guest needs level 85 to join instead. Staff access is
decided by the relay. The arrival list names the new difficulty and explains
the level requirement.

## Story and records

Ultimate starts with its own empty story just like Hard and Very Hard.
Your character, permanent boosts, shared scenes and completed training carry
over. Each difficulty keeps its areas, keys, boss progress and story ending.
The standard story leaderboard has an Ultimate category for the owner's
eligible clear. A guest can earn the Daemon achievement without submitting
a time for somebody else's run.

The engine and relay use difficulty 3. The retail scripts, encounter lists
and reward grades still follow branch 2. The script bridge maps the storage
of this branch to unused slots in the existing 1,024 flags. Flags 820–826
store chapter progress, 827–862 store gates and related state, 863–874
hold the key copies (slot 11 stays transient), and 875 records the ending.
Flags 876–893 hold the difficulty-specific quest progress and rewards.
Shared training and character unlocks retain their original semantics.
The title selector checks the Very Hard record (408 or 81) for regular
characters. Online test accounts get access from their session role.
The shortcut leaves the clear flags untouched.
The census and its generated C++ data define the mappings. Run the story
vectors on the game and server after any change. An active Randomizer
cannot load an Ultimate snapshot.

## Encounters and drops

All percentages use the Very Hard row for that encounter. Each land includes
its final boss. All three parts of Zone X belong to Machine Pit.

| Area | Regular HP | Boss HP | Physical strength | Spell damage stat | EXP |
|---|---:|---:|---:|---:|---:|
| Death Valley | 300% | 150% | 200% | 125% | 250% |
| Dry Land | 300% | 175% | 250% | 140% | 250% |
| Venom Jungle and quest dungeons | 360% | 200% | 300% | 150% | 300% |
| Machine Pit | 420% | 250% | 350% | 175% | 350% |
| Zone X, all three parts | — | 200% | 350% | 175% | 350% |

Regular HP uses 1.2 times the regional EXP multiplier before party, rare
enemy and event bonuses. The first Goburimon goes from 2,400 HP and 600
EXP on Very Hard to 7,200 HP and 1,500 EXP on Ultimate.

Outside timed challenges, regular enemies get a bonus on direct magical
damage after mitigation. Hits up to one sixth of maximum HP gain 50%.
Above that point the bonus tapers to zero at one third of maximum HP.
Already larger hits stay unchanged. Bosses retain their own damage rules.

Power Down reduces the original strength before scaling. Spell scaling affects
damage only. The enemy's original Wisdom still determines status chances and
durations. Enemy defense, speed, resistances and the HP percentage of
proportional attacks stay as on Very Hard. Two scripts provide fixed HP
directly. The mummy in record 124 gets 8,214 HP for its 2,738 HP spawn, and
the first Daemon body in record 362 gets 53,240 HP for its 26,620 HP spawn.
Scripts carrying forward an enemy's remaining HP keep that amount.

EXP applies after the original party split. Regional, party and event rates
combine up to 1,000%. The train mecha in row 54 and Numemon in rows 636
and 637 receive the event rate alone.

Weapons, Cores and Boards dropped by enemies keep the better of two normal
bonus rolls. One extra draw gives a 6% chance of yellow, 3% orange and
0.05% purple. These bands start at +101, +501 and +1,000. The effective
level of player one plus one still limits the award. If a band is out of
reach it adds nothing. An event rolls last and can only improve the find.
Shop purchases, staff grants and loot boxes keep their existing rolls.
The difficulty leaves drop frequency, Mod slots, Bits and X-Data alone.

## Building a character

Strength, Defense, Wisdom, Spirit and Speed can each reach 99,999 on Ultimate
including equipment and temporary bonuses. HP, MP, resistances, Skill and
X-Data limits stay the same. The Data Keeper still charges for the boosts
already bought or found on this form. A negative item modifier cannot
create room to buy ineffective boosts after the underlying value caps.

Only combat applies diminishing returns to very high attributes. A stat at
or below the threshold has its full effect. For an excess of x points, the
added effect is x times the span divided by x plus the span, rounded to the
nearest integer. No character data changes. The curve rises continuously
before rounding and gives half the additional range at one span.

| Use | Threshold | Span | Effective at 99,999 |
|---|---:|---:|---:|
| Strength and Wisdom for outgoing damage | 9,999 | 36,000 | 35,713 |
| Defense and Spirit for incoming damage | 6,000 | 7,500 | 12,946 |
| Speed for avoiding enemy blows | 5,000 | 5,000 | 9,750 |

The evasion check uses hundredths of a percent beyond its threshold.
Existing block and evasion bonuses remain independent. Speed for the
player's own accuracy, technique timers, healing and status calculations
use their existing paths. A guest with an active level cap and a timed
challenge keep their usual limits. The lower difficulties still cap all
five values at 9,999. Returning to Ultimate restores the full investment.

## Achievements

* **Beyond Very Hard** requires defeating Daemon in the last part of Zone X.
* **Flawless Zone X** requires fighting through all three parts without
  losing HP. Healing afterwards cannot undo a hit.
* **One Against Daemon** requires playing all three parts alone. A guest
  leaving before the end does not turn a group run into a solo run.

The Ultimate Bosses counter counts the four story bosses in their own
arenas. A repeated death event in the same visit counts once.

## Reproducing the balance checks

Run dw4_ultimate_tests with the extracted game-data directory as its first
argument. Without that argument the test runs the rules checks only.
With data it loads Death Valley's first field, four regional dungeons and
six boss arenas through the engine. It checks a live wave, creates
synthetic WarGreymon builds, applies real weapon and Core rows, recalculates
stats, checks card encoding and level sync, and compares real EXP and
status calculations.

Each result uses 512 samples with a fixed seed and the game's own hit,
critical, damage and variance functions. The ordinary build uses 70% of
the Skill limit, a light Slash weapon, Brave Core and no Mods. The geared
build uses the Skill limit, heavy Slash, three distinct weapon Mods and
bonuses of half the level. Both use the highest allowed grade in the
selected lines. The game's equipment checks validate every layout.
Each build trains one weapon Skill and the Skill for the attack Tech in
rows 25 through 29. Other Skills start at one. Separate stress tests at
level 200 use permanent boosts to target 10,001, 50,000 or 99,999 in all
five stats, solely to exercise the numerical limits.

The results estimate contacts per health bar from mean damage. Swings
include misses. The incoming attacks are standardized physical and magic
table rows near power 130 for comparison across enemies. A value below
one contact warns of possible one-hit defeats. These measurements do not
include movement, boss invulnerability periods, combos, healing or AI
choice of attacks. A shot is one projectile. One use of a Tech may hit
more than once. Charged contacts are measured separately with the online
fight rules enabled. These figures cannot predict clear times.

### Results with extracted data

For Tyrannomon's fire attack (70020), the test holds fire resistance at
2,290 for comparison. Mean damage over 512 samples was 4,081 at 400
Spirit, 1,813 at 900 and 741 at 2,200, with both 20,000 and 30,000 HP.
With zero resistance and 20,000 HP those figures were 8,235, 5,186 and
2,245. These are controlled examples. Actual equipment changes the result.

The live GENE-14 wave produced a Numemon with 7,308 current and maximum HP. For
the field comparison the test picks the strongest ordinary Goburimon
from the field's generators. The four dungeon examples use enemy rows
21, 123, 222 and 313. Daemon I uses the HP given by its script.

The first two contact columns compare the same light Slash build on Very
Hard and Ultimate. The next one uses the geared build on Ultimate. The
last two columns show how many landed attacks the light Slash build
withstands on Ultimate, based on the mean damage of enemy attack rows 3
and 31. Both have power 130. The actual choice of attack can differ.

| Enemy or dungeon | Level | Ultimate HP | VH contacts | Ultimate contacts | Geared contacts | Physical hits taken | Spells taken |
|---|---:|---:|---:|---:|---:|---:|---:|
| Goburimon | 85 | 7,200 | 30 | 89 | 47 | 4.6 | 3.5 |
| Death Valley | 100 | 7,755 | 30 | 89 | 42 | 7.6 | 4.2 |
| Dry Land | 120 | 9,861 | 31 | 94 | 39 | 9.0 | 5.0 |
| Venom Jungle | 150 | 13,568 | 31 | 112 | 60 | 10.8 | 6.1 |
| Machine Pit | 160 | 16,161 | 32 | 136 | 62 | 8.5 | 5.0 |
| Apokarimon | 85 | 17,083 | 168 | 252 | 148 | 3.7 | 4.0 |
| Apokarimon | 160 | 17,083 | 103 | 154 | 84 | 16.5 | 13.0 |
| MaloMyotismon | 160 | 24,311 | 123 | 216 | 113 | 12.4 | 10.6 |
| Lucemon | 160 | 33,432 | 155 | 310 | 169 | 9.2 | 9.0 |
| Daemon I | 200 | 53,240 | 225 | 450 | 251 | 10.3 | 9.2 |
| Daemon II | 200 | 44,486 | 191 | 382 | 216 | 9.8 | 9.2 |
| Daemon III | 200 | 54,752 | 235 | 470 | 269 | 9.4 | 9.1 |
| Daemon III | 300 | 54,752 | 185 | 370 | 238 | 12.5 | 13.4 |
| Daemon III | 500 | 54,752 | 155 | 310 | 197 | 18.2 | 22.2 |
| Daemon III | 999 | 54,752 | 109 | 218 | 135 | 27.2 | 41.7 |

### Starting at level 85

These are attempts including misses. Close shots use a distance of 10,
inside the 90% accuracy floor. At 35% and 70% of the Skill limit the weapon
and Core have no additional bonuses. The middle example at 55% uses a +10
weapon, a +10 Core, a Fire PWR Medal and an Assault RAM. It represents
moderate equipment, with no X-Data investment. The Tech column counts
damage contacts of the strongest learned attack with the melee build.
The last column counts uses from a full MP bar, with no recovery.

| Enemy | Skill % | Melee | Charged | Ranged | Close | Tech contacts | MP cost | Uses |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Goburimon | 35 | 242 | 193 | 193 | 144 | 83 | 96 | 118 |
| Goburimon | 55 | 124 | 99 | 104 | 91 | 59 | 216 | 52 |
| Goburimon | 70 | 109 | 87 | 87 | 83 | 48 | 384 | 29 |
| Apokarimon | 35 | 804 | 641 | 630 | 415 | 291 | 96 | 118 |
| Apokarimon | 55 | 456 | 360 | 378 | 279 | 208 | 216 | 52 |
| Apokarimon | 70 | 350 | 279 | 286 | 241 | 167 | 384 | 29 |

The starter pistol with one Skill point takes about 300 close shots for
Goburimon and 896 for Apokarimon. This suggests upgrading before joining.
At 55% Skill, all 17 forms take about 116–151 melee attempts for Goburimon
and 424–553 for Apokarimon. Apokarimon's reference attack takes about
2.7–4.3 physical contacts or 2.6–5.8 magic contacts to defeat them. No
single physical contact in those samples emptied a full HP bar.

Element choice matters on both difficulties. Guilmon's Dark and Gallantmon
Crimson Mode's Fire do very little direct damage to Apokarimon. At level
200 with 55% Skill, Beelzemon and Imperialdramon PM do no direct Tech damage
to Daemon III with the attacks learned in these builds, even on Very Hard.
The test excludes damage over time. Switch to a weapon against strong
resistance. Ultimate preserves the existing elemental matchups.

### Individual investments at level 999

These measurements change one attribute at a time in the geared build
against Daemon III. The first purchase costs 9,954 X-Data for 313 points.
Each other column starts from the same original build. The last column
shows the total X-Data needed for that one attribute to reach 99,999,
including the equipped bonuses.

| Attribute | Original | +313 | At 10,001 | At 99,999 | Total cost to 99,999 |
|---|---:|---:|---:|---:|---:|
| Strength | 135.1 | 131.8 | 102.6 | 40.1 | 37,203,400 |
| Defense | 29.8 | 31.4 | 44.6 | 67.0 | 37,301,000 |
| Wisdom | 209.6 | 203.4 | 119.7 | 48.1 | 38,575,400 |
| Spirit | 41.7 | 48.5 | 187.9 | 283.1 | 38,836,600 |
| Speed | 97 | 89 | 45 | 36 | 38,113,000 |

Strength measures weapon attempts to defeat Daemon and Wisdom measures
Tech contacts. Defense and Spirit measure how many physical hits and
spells the character takes. Speed counts how many of 512 physical attacks
connect. At maximum Speed, the reference physical attack has a 5.94% to
8.51% hit chance across these eleven encounters before temporary evasion
effects. The cost of reaching a maximum makes it a stress case for these
builds. Ordinary play should be judged at the unboosted and +313 values.
