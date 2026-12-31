# Story bosses and rare enemies in 0.7.0

These are port rules. The starting point is the 0.6.1 game (847097af).
The game keeps the original story scripts, entrances, boss gates, loot tables,
quest counters and endings. The changes live in the native game and work
with the player's original assets.

## Ultimate story fights

In the boss rooms of the Ultimate campaign, look for two blue arcs at the
enemy's feet. Each is a separate breakable guard plate. Move to that side
of the enemy and attack. With enemy HP bars enabled the gold line shows
the current phase, remaining plates (L/R) and weak element. You can play
through the encounter with any weapon.

* Each plate can absorb 4% of maximum HP for one player, up to 7% for four.
  The party size when the boss appears determines that capacity. The plate
  absorbs half the damage on that side until it breaks. The part that goes
  past a plate still reaches the enemy.
* The indicated element adds 25% damage, with only a quarter absorbed.
  This bonus cannot turn a miss or an immune hit into damage. The element
  changes with the attack pattern and at two thirds and one third of HP.
* The first additional attack charges after the boss takes damage. During
  the last 72 active frames a floor outline shows the area. Breaking a
  plate in that interval interrupts the charge. **Pulse** hits inside the
  circle. **Ring** hits between its two circles. **Cross** leaves the
  diagonals open. Guard or get out of the marked area.
* The initial pattern depends on the arena. The sequence reverses during
  phase two. Later phases and larger groups shorten the interval. Even in
  the last phase with four players the delay between attacks is at least
  165 active frames. The hit takes 6%, 8% or 10% of maximum HP by phase.
  A boss that becomes invulnerable suspends the countdown.

The plates and floor markings are projected combat indicators. They do
not replace the boss mesh. This applies to the Ultimate story arenas in
`timed::story`, with Daemon's second form on its combat body, f_devl22.
Timed runs, including Boss Rush and the weekly challenge, retain their
existing rules for comparable times. The special attacks, explosions and
reflections leave at least 1 HP. Original attacks can still finish the fight.

## Rare enemies

With **New** fight rules (always on in online play), ordinary eligible
enemies have one trait on Normal, Hard or Very Hard and two different
traits on Ultimate. The rates are 1 in 32, 24, 16 and 12 respectively.
They pay 25% extra EXP per trait, subject to the existing combined 10x cap.
Enable enemy HP bars to see their names.

| Label | Effect |
|---|---|
| Vampire | Recovers a quarter of HP actually taken by its hits, at least one per hit, up to a total of 20% of its own maximum HP. |
| Blast | Leaves an orange circle on defeat. Leave or guard within 48 active frames to avoid losing 7% of maximum HP. |
| Shield | A breakable shield absorbs half of each hit, up to one sixth of maximum HP overall. |
| Caller | Brings in a temporary Echo of its family with one third of its HP. Defeat the caller to dismiss the Echo. |
| Berserk | At one third HP, walking speed increases by 25% and waits between AI decisions shorten by 25%. |
| Mirror | Once a second a pistol shot or damaging technique deals half damage and returns 3% of the attacker's maximum HP. Melee attacks pass through. |

Original crowns have their own rules. A crowned database row, an enemy
made by staff, a vehicle encounter on the train or a scripted boss is
excluded from the ordinary trait pool. Callers occur only in selected
families outside quest stages and never on borrowed models. They check
for a collision-tested spot and spare model capacity, leaving at least
one free slot for the regular waves. They retry if there is no room.
An Echo lasts at most 720 active frames. It has no generator, drop,
kill credit, skill gain or EXP. An ordinary kill is still handled once
by its original script, including Undead Yard in a Randomizer world.

## Integration and checks

The roll samples a copy of the game's generator, then mixes the stage,
model, index and simulation frame. It never advances the game's RNG.
Trait state, both plates, charge and cooldown clocks, Echo links and
delayed blasts belong to the simulation. The model manager clears them
on replacement or stage teardown and includes them in tick checkpoints.
The common fingerprint covers the same state for LAN and online play.
There is no character-save extension. Enemy HP bars and attack warning
preferences are local. The floor markings remain visible with either
option off during play.

Build `dw4_battle_variant_tests` and run `ctest -R "^battle_variant$"`.
The portable checks cover all trait pairs and frequencies, the healing
cap, shield depletion, phase boundaries, pattern coverage and interruptions.
With DW4_TEST_DATA, the field test uses the game and its hit script in
Goblin Pass, checks a delayed explosion across a restored checkpoint
and checks a Caller's Echo. The second pass disables combat observations
and compares the final net fingerprint. The arena test starts the Blossomon stage
and exercises the three phases and the Very Hard boundary. Also run the
existing Ultimate, online spawn, timed runs and tick-state suites.

For a visual check with an isolated card directory, set
`DW4_GOD=1`, `DW4_LEVEL=90`, `DW4_DIFFICULTY=3`, `DW4_PLAY_RULES=1`.
Use an ASCII input file containing `100 SEEK 3900 f_apocaly`. With
`--stage stagbs01 --loading fast --input input.txt --smoke-test 3300`
the Windows check showed the guard arcs and a first cross near frame
3240. Timing can vary. Repeat with `stagbs05` and `f_devl22` for the
second Daemon form. Its head can be outside the camera and its body
should still carry the phase and weakness below the native boss gauge.
These checks use invincibility and only cover presentation. They do
not measure difficulty or replace full campaign and party runs.
