# Round DO balance (Data Overflow: economy and the run from 10:00): notes

Branch `fix-do-balance` from main a304d6c9, worktree `DW4_PC-wt/dobal`. Design: SURVIVAL.md 4.3-4.9, 6.5,
8.1-8.2, 14.2-14.3, 15.5; OVERFLOW_DIRECTOR.md. The user's complaint (17.11.2026): from about 10:00 on the run
clock a run was far too easy, and one run paid enough Sim Bits to fill three Plug Lab stats (3 x 5,500). His
file after that one run (Dorumon, 25:01.5 TIME UP, level 40, 6,342 defeats): 22,561 Sim Bits earned, four stats
bought full.

## 1. The specification of the round

### 1.1 What main does (measured before the round)

- **One real source of Sim Bits.** The run driver credits every defeat (Guardians included) with a 5 % chance of
  bits from DW4's level band of the run level (items.cpp 803B13F8): 10-55 up to level 18, 55-100 to 38, 87-195
  to 59. A run has 4,300-6,300 defeats: 13,000-23,000 Sim Bits, 71-77 % of them after 10:00. Defeat, TIME UP and
  Retire keep everything; a clear adds 500. No g_000bit drops, no crates, no BIT Board (BITRITSU always 0).
- **The run gets easier from about 10-12 minutes.** By weight: the Awakening comes at about 11:00 (6.5 planned
  14-17); phase 3's families have the smallest damage factors and come in at 20 % rising over two minutes; the
  10:00 Guardian (12,000-13,200 HP) falls in 12-48 s and halves A(t) meanwhile; Pwr Up and Brave Core beta
  stack DEF and MaxHP; Heal Lt and the level-up heal. Measured with the bots: the damage taken per minute
  *falls* after 11:00 (kite Agumon 0.22-0.31 MaxHP a minute to minute 11, then 0.11-0.13), no normal hit
  above about 10 % of MaxHP, 0.3-0.9 enemies within 15 units. Gear, buffs and evasion grow to 3-9 times the
  form's own values by then.
- Against 14.2 the run was already too easy: human median 21-22.5 minutes (target 14-18), kite Agumon and
  Guilmon cleared 20 of 20 seeds. The economy had no target and no test.

### 1.2 Economy (new)

```
run_bits  = minute_bits + sum(defeat_bits) + sum(guardian_bits) + players[0].bits (pickups, none yet)
Sim Bits  = llround(run_bits x tier_factor) + (cleared ? kClearBits x tier_factor : 0)
```

- **minute_bits** = `kMinuteBits` (40) x floor(run_seconds / 60), from `director_->run_seconds()` (the clock
  stops in level-up windows and after the end). Normal ends at 25:00: at most 1,000. Endless (O4) must cap or
  halve the minute pay (15.5).
- **defeat_bits:** every defeat rolls (Guardians and LordKnightmon included, as before): chance
  `kDefeatBitsPercent` 1 (was 5), the amount uniform in [`kDefeatBitsLow` 5, `kDefeatBitsHigh` 15), then
  x (100 + BITRITSU) / 100. No level band. Expected 0.095 bits a defeat. Still drawn from the driver's own
  splitmix64 (`bits_seed`): the run's engine is untouched.
- **guardian_bits:** `kGuardianBits` = {100, 150, 200} by stage 1 / 2 / 3 (the Guardian's `GuardianRow::phase`
  of the family in `guardians_defeated()`; an elite stand-in is listed under its Guardian's family). The
  finale pays nothing extra: the clear bonus does.
- **Clear:** `kClearBits` = 500 (as before, named). The tier factor stays 1 / 1.5 / 2.
- Defeat, TIME UP and Retire keep everything (4.9). No hidden cap: the Normal maximum is about
  1,000 + 0.095 x 7,000 + 450 + 500 = 2,615.
- The Plug Lab is unchanged: 10 steps of +5 UPCNT, step n costs 100 x n; a stat 5,500, a form 38,500, all four
  Rookies 154,000.
- Records: Banker (5,000 earned) stays and now falls in about the third run; Thousand and Caster unchanged.

Recomputed on main's kill profile (180 bot runs, main's difficulty):

| Retire at | 1:00 | 2:00 | 3:00 | 5:00 | 7:00 | 10:00 | 15:00 | 20:00 | 25:00 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Sim Bits | 47 | 99 | 153 | 271 | 472 | 672 | 1,159 | 1,657 | 1,929 |

- At 3:00 at least 138 are earned: the first purchase (100) is safe.
- Medians: kite Agumon p0 2,323 (all clears), human Agumon p0 2,335, human Dorumon p0 1,718, human Veemon 1,526;
  with the user's profile human 1,920, kite 2,400; the maximum 2,490. The user's first run would have paid
  about 2,050 instead of 22,561.
- Share by window 0-5 / 5-10 / 10-15 / 15-20 / 20+: 14 / 20 / 24 / 24 / 19 % (was 8 / 20 / 34 / 24 / 14).
- Sim Bits per played minute (0.75 min of lobby included): Retire at 5:00 47, TIME UP 75, a clear 96: farming
  short runs does not pay.
- Pace (median of the runs that reach 20:00, 1,956): a stat 2.8 runs, a form 19.7, all four Rookies 79. After
  the difficulty fix (human median 14-18 min) an average run pays about 1,100-1,300 (4-5 runs a stat), a good
  player 1,800-2,400.

Code: `overflow_profile.hpp` (the constants and `defeat_bits(bit_rate, random)`, `minute_bits(run_seconds)`,
`guardian_bits(stage)`), `overflow_profile.cpp` (no band table; `run_sim_bits` with `kClearBits`; the profile
line `economy 2`), `overflow_driver.cpp` (`count_bits` in three parts, the summary lines `bits_sources` and
`bits_minute`, the results line `Bits N (time T, Guardians G, drops D)`). Nothing of it is in the run hash.

The profile line `economy <n>` (missing: 1; every write of this build: 2; the header version stays 1, older
builds keep the line as an unknown line). Option A (the default): nothing acts on it; an existing file keeps
its Sim Bits and Plug Lab steps. Options B (recount the Sim Bits under the new rule, Plug Lab steps back) and C
(reset the Plug Lab and the balance) only on the user's explicit wish; neither is built.

### 1.3 Difficulty from 9:00 / 10:00 (start values)

Every value is a `Tuning` field (`include/dw4/engine/overflow_director.hpp`) with a request key. With the S0
keys (section 2) a run gives main's run hash. Nothing changes before 9:00.

- **D1+D2, the late soft defence (SURVIVAL 4.8):** beta(t) = soft_beta x clamp((t - soft_from) /
  (soft_full - soft_from), 0, 1), `soft_beta` 0.5 from 9:00 rising to full at 11:00. The director sets the
  reference values every second (`OverflowRules::Damage::soft`, `soft_def`, `soft_spi`, `soft_dex`): the run
  form's own values at the run level with the Plug Lab points as UPCNT (`GameSystem::grown_stats`): M0 = DEF,
  S0 = SPI, X0 = DEX x 101 / 100. `OverflowRules::soften` returns the original stats when soft <= 0 or the
  shooter is a Guardian (the finale too), else a copy with
  `mamori' = mamori > M0 > 0 ? max(1, lround(mamori^(1-beta) x M0^beta)) : mamori`, `seishin'` alike with S0,
  and with D = subayasa x (kaihiritsu + 100) / 100: `subayasa' = D > X0 > 0 ? max(1, lround(subayasa x
  (X0 / D)^beta)) : subayasa`. A hit grows by r^beta (r = value / reference), an evasion's hit chance by
  r_s^beta. Type 2 damage, BOUGYORITSU, resistances and poison stay. For r >= 1 a softened hit is never larger
  than the bare form's. Called only in lua_host's two Overflow branches (BLPisHitCheck, BLPgetDamageValue):
  `fight::enemy_hits`, `fight::enemy_damage` and the story path are untouched, the number of draws is the same.
- **D3, enemy HP from 9:00:** `hp_factor(m)` = before x exp(0.08 x (min(m,15) - 9)+ + 0.03 x (m - 15)+)
  (`hp_extra_from` 9, `hp_extra_growth` 0.08, `hp_extra_growth_late` 0.03): 10 min 4.45 -> 4.82, 15 min
  8.30 -> 13.4, 20 min 11.6 -> 21.8. Corrupted grows with it (x 8); Guardians stay linear.
- **D4, contact and shot knots:** `contact_at` {0.7, 1.0, 1.3, 2.5, 2.9}, `shot_at` {0.8, 0.7, 0.5, 0.5, 0.45}.
  14.3's limit: the worst bare Corrupted hit at 25:00 stays under 35 %.
- **D5, the 10:00 Guardian:** `guardian_stage_hp` {6, 15, 6} (the old key `guardian_hp=X` sets all three),
  `finale_hp` 14. `guardian_alive_share` {0.5, 0.75, 0.75, 0.5} instead of halving A(t).
- **D6, phase 3's entry:** `third_ramp_steps` 60 s, `third_intro` 0.5, `third_intro_steps` 60 s (0: the general
  values), after the pattern of the `last_*` fields.
- **D7, the Awakening from run level 30:** `awaken_level` 30 (6.5 planned 14-17 minutes; main: about 11:00).
- **D8, encirclements:** `encircle_counts` {16, 20, 24} at 7:30, 12:30, 17:30.
- Unchanged: A(t), refill, surges, Corrupted, Pwr Up and the buffs, Heal Lt, `level_heal`, the EXP curve,
  Forge, Train, the offers, `plug_points`, `keep_gap`, the finale's HP, the Plug Lab.

The tuning ladder (only these levers, in this order, each step in these notes):

1. Threat targets missed with gear (HU, HUSER, K7L, KUSER) but met at p0: `soft_beta` 0.5 -> 0.65.
2. p0 too easy: `hp_extra_growth` 0.08 -> 0.10, then the 20:00 contact knot within 14.3's limit.
3. A wall, a kill spiral or early deaths: first `hp_extra_growth` -> 0.05, then `soft_beta` -> 0.35.
4. K0A clears more than 12 of 20: `finale_hp` 14 -> 18.
5. The Awakening too rare (under 70 % of kite runs): `awaken_level` -> 28.
6. The forms spread more than 15 % (Pwr Up with MaxHP): `pwr_up_late=60,600`.
7. Damage a minute on target but the share under 50 % HP missed: Heal Lt's cooldown from 10:00 12 -> 16 s.

The economy is tuned only by the drop band (`kDefeatBitsLow` / `High`).

### 1.4 Log-only fields

Per minute line: `min_hp`, `kills_normal`, `art_only_kills`, `art_only_hits`, `hp_factor`, `misses`, `soft`,
`def_ratio`, `spd_ratio`; the summary: `awakened_at <s> <level>`, `bits_sources ...`, `bits_minute <m> <bits>`.
None is in the run hash.

### 1.5 Targets (the round's acceptance)

Configurations: H = human bot, K = kite bot; 0 = no Plug Lab (p0), U = the user's first run (Dorumon, Armor
Board + PWR Medal, no plugs), USER = a copy of the user's profile now, 7 = seven stats at 10 of 10 (p7), 7L =
p7 + Armor Board + PWR Medal; A / D / V / G = Agumon / Dorumon / Veemon / Guilmon.

- T-D1: the minute lines 1-8 as main's for every configuration and seed; no defeat before 3:00; at most 1 of 40
  H0A runs ends before 10:00; the first level-up within 18 s.
- T-D2: median damage a run minute 10:00-20:00 (in MaxHP, runs alive for the whole minute): HU / HUSER >= 0.55,
  H0D >= 0.8, K0A / K7L / KUSER >= 0.35; no relief: median(10-15) >= 0.9 x median(5-10) and median(15-20) >=
  median(10-15); share of run minutes 10-20 with min_hp under 50 %: human p0 >= 15 %, HU / HUSER >= 10 %,
  kite >= 5 %.
- T-D3: human p0 median 14:00-18:00 per form (Agumon / Veemon within 15 %, all four within 20 %); HU / HUSER
  17:00-21:30 (HU at most 4 of 20 clears, HUSER 3 of 10); kite p0 per form 20:00-24:00, at least 6 of 20 reach
  22:00, at most 12 of 20 clears, K0A at least 3; kite median at least 3:00 over the human median; K7L at most 8
  of 10 clears and median >= K0 - 0:30; KUSER at most 7 of 10 and median >= K0D; H7 median in [H0 - 0:30,
  H0 + 3:00] and <= 21:00.
- T-D4: no two-minute window with more than 9 of 20 defeats of one bot and form; at most 4 of 20 defeats in
  9:00-12:00; no phase start (+-60 s) with more than 40 % of a configuration's defeats; median kills a minute
  >= 150 in minutes 12-20 (Guardian minutes left out); highest non-Guardian hit <= 35 %, 0 clamps, frames
  without control <= 5 %.
- T-D5: Guardian 2 falls after 45-150 s median, at least 18 of 20 kite runs per form and 80 % of the human runs
  that see 10:00 defeat it before 15:00; Guardian 3 after 60-180 s; the Awakening median 14:00-17:30, never
  under run level 30, in at least 70 % of the kite runs.
- T-D6: art_only_hits / art_only_kills median 1.4-2.5 in minutes 12-20; run level median 27-31 at 15:00 and
  >= 32 at 20:00.
- E1-E7 (economy): Sim Bits by outcome (death 5-10 min 200-650, 10-15 550-1,150, 15-20 950-1,700, from 20:00 or
  TIME UP 1,450-2,250, clear 1,950-2,750, no Normal run over 2,800); bits_minute 3 >= 120, 5 >= 200, 10 >= 550;
  5,500 / median of the runs reaching 20:00 in [2.4, 3.6], 38,500 / it in [17, 25], 5,500 / median of all human
  p0 runs in [3.5, 6.5]; HUSER / KUSER median 1,500-2,400; Retire at 5:00 per played minute <= 0.75 x the
  median of the runs ending after 20:00; every window 10-30 % of a full run's bits; the tier exactly x 1.5 / x 2.
- Determinism: det.sh stays 4004f056 / 396cb219; a run twice gives the same run hash and meta_bits; the S0 keys
  give main's hashes 52e34d6ed1cbaebd (kite Agumon seed 1) and c47b55c29e20d031 (kite Dorumon seed 1).

## 2. Measurement plan

All runs headless and muted (`--smoke-test 100000`, idle priority, an empty card folder of their own, profile
copies through `DW4_OVERFLOW_PROFILE`).

- S0 (structure): `soft=0 hp_extra=0 guardian_stage_hp=6,6,6 guardian_alive=0.5,0.5,0.5,0.5 third_phase=0
  awaken_level=0 encircle_counts=16,16,16 contact=0.7,1,1.3,2.2,2.4 shot=0.8,0.7,0.5,0.4,0.3` reproduces
  52e34d6ed1cbaebd and c47b55c29e20d031; so does the economy commit alone.
- S1 (screening): seeds 101-110, H0D, HU, K0A, K7L-Agumon; variants: the spec, beta 0.35 / 0.65, hp_extra
  0.05 / 0.11, main's knots.
- S2 (acceptance): the best variant on the full set (H0A seeds 1-20 and 101-120; H0D, H0V, H0G, HU 101-120;
  HUSER 101-110; K0A/D/V/G 1-20; K7L Agumon and Dorumon 101-110; KUSER 101-110; H7 Agumon and Dorumon 101-110).
- S3: the economy targets from S2's summaries. S4 (information): K0A Hard and Very Hard, 10 seeds each.

## 3. Revision 2 (the user's addition)

The user's addition of 17.11.2026: the first runs should not be a sure win; as in the genre of incremental
survival games the player should grow stronger run by run and unlock more (weapons, passives, evolutions, stages,
Digimon). Only the genre is the reference: names, items and texts stay Digimon World 4's own. This round builds no
unlock system (a separate design round plans it); it makes the balance fit one:

1. A new player (Plug Lab 0, the basic loadout) does not clear Normal reliably: the human bot's clear rate at p0
   10-30 %, while most runs reach the second half (12:30); partial upgrades raise the clear rate; a fully upgraded
   form clears most runs.
2. The economy stays one simple, tunable income table (time, Guardians, the clear, small drops) that a later
   unlock shop can price against; the Plug Lab is one sink among future ones.
3. Every run buys something or gets close.

### 3.1 What S1 showed (revision 1 on this branch)

- The flat Plug Lab (+5 UPCNT a step) does almost nothing late: human Dorumon with all seven stats full (38,500 Sim
  Bits) ended at 15:06 instead of 13:43 (0 clears); kite Agumon cleared as often with as without it. Revision 1's
  targets "the Plug Lab helps, it does not decide" (T-D3's H7 <= H0 + 3:00, K7L <= 8 of 10) contradict the
  addition and are dropped, as is T-D6's Art hits a kill (measured 1.07-1.25: the Art kills with a surplus).
- The economy of 8f6a43fd met its windows (death 10-15 min 985, 15-20 1,496, from 20:00 or TIME UP 1,675, clear
  2,233, the most 2,399, human p0 median 1,022) and stays.
- Weak forms died at 10-12 minutes while Guardian 2 lived (Anomalocarimon 33,017 HP: six hits = 0.89 MaxHP in
  40 s at the 30 % clamp); human Dorumon hit a wall at 12-14 minutes without a Guardian (beta rose to 0.5 by 11:00);
  kite Agumon p0 still cleared 9 of 10.

### 3.2 The Plug Lab in percent (SURVIVAL 8.2)

- MaxHP, MaxMP, Def., Wisdom, Spirit, Speed: each step gives `kPlugLabStatPercent` (5) % of the form's own value
  at the current run level (`GameSystem::grown_stats(engine, species, level, {})`: the level row x GROW + INI,
  without UPCNT); full +50 %. Given as UPCNT at the run's start and again at every level-up (the HP and MP grow by
  the delta of their maxima).
- Strength: each step gives `kPlugLabDamagePercent` (4) % on all damage dealt (`OverflowRules::Damage::lab_factor`
  in `OverflowRules::dealt`: Arts, techniques, other hits, Guardians and the finale too); full +40 %. (The form's
  own STR is only 10-20 % of the late STR, the weapon's TSUYOSA dominates: +50 % on it would be about +5 % damage.)
- Prices, steps, the file format and the request key `plug_lab=` (5 x steps by UPCNT index) stay; the steps are
  points / `kPlugLabPoints`. The late soft defence counts the Plug Lab's values in its references: bought DEF,
  SPI and Speed count fully. Without Plug Lab steps nothing changes (no extra call, the same run hash).
- The Plug Lab screen's line for the stat under the cursor: "+N % now, +M % for P Sim Bits" (Strength: "+N %
  damage now, ..."; full: "+N % (full)").

### 3.3 Start values 2 (against ed94975e)

| Field (key) | ed94975e | new | why |
| --- | --- | --- | --- |
| `soft_beta` (`soft=`) | 0.5 | 0.4 | Dorumon's wall at 12-14 min |
| `soft_full` (`soft_full=SECONDS`, new key) | 11:00 | 14:00 | beta rises steadily 9:00-14:00 (10:00 0.08, 12:00 0.24, 14:00 0.40) |
| `guardian_stage_hp` | {6, 15, 6} | {6, 10, 6} | Anomalocarimon 22,011 instead of 33,017; falls after 40-120 s |
| `guardian_alive_share` | {0.5, 0.75, 0.75, 0.5} | {0.5, 0.65, 0.65, 0.5} | fewer enemies beside Guardians 2 and 3 |
| `stage_guardian_clamp` (`guardian_stage_clamp=`, new) | 0.30 | 0.20 (stages 1-3; the finale keeps 0.30) | Guardian 2 killed weak forms with 4-6 hits |
| `awaken_level` | 30 | 28 | the Awakening at about 14:00, reachable for a new player |
| `finale_hp` | 14 | 16 | p0 clear 10-30 %; Strength's +40 % makes up for upgraded forms |

The S0 keys (main's run hash): `soft=0 hp_extra=0 guardian_stage_hp=6,6,6 guardian_alive=0.5,0.5,0.5,0.5
third_phase=0 awaken_level=0 encircle_counts=16,16,16 contact=0.7,1,1.3,2.2,2.4 shot=0.8,0.7,0.5,0.4,0.3
guardian_stage_clamp=0.3 finale_hp=14`.

The ladder (only these levers, in this order, each step measured here):

1. Weak forms die at 10-12 min while Guardian 2 lives: `guardian_stage_hp[1]` 10 -> 8, then
   `stage_guardian_clamp` 0.20 -> 0.15.
2. A wall at 12-14 min without a Guardian: `soft_full` 14:00 -> 15:00, then `soft_beta` 0.4 -> 0.35.
3. The new player's clear outside 10-30 %: over 30 % `finale_hp` 16 -> 18; under 10 % with A2 met -> 14.
4. A kite Agumon cell over 50 % or form medians more than 6:00 apart: `pwr_up_late=60,600`.
5. Threat (C1/C3) missed with A met: `soft_beta` -> 0.5, then `hp_extra_growth` 0.08 -> 0.10, then the 20:00
   contact knot within 14.3's limit.
6. The climb (B) missed: too weak (H7 under 60 %) `kPlugLabStatPercent` 5 -> 6 and `kPlugLabDamagePercent` 4 -> 5;
   too strong (H1 >= 50 % or H3 >= 85 %) 5 -> 4 and 4 -> 3.
7. The Awakening too rare: `awaken_level` 28 -> 27, never under 26.
8. Last resort, one form still missing A3 after 1-7: a per-form taken-damage factor `form_taken` (SURVIVAL 4.8).

The economy's levers: first the drop band (`kDefeatBitsLow` / `High`); `kMinuteBits` in steps of 5 only when D5
misses by more than 20 %.

### 3.4 Targets of revision 2 (replacing 1.5)

Normal, stagbs02, `--smoke-test 100000 --mute`, each run with its own card folder and profile copy; offers:
human -> newcomer, kite -> priority. Configurations: H0 human p0 empty loadout (A D V G, seeds 101-120); H0L human
p0 with the start gear Armor Board + PWR Medal (A D V G, 101-120); H1 human MaxHP / Str / Def 5 of 10 (4,500
Sim Bits; A D V G, 101-110); H3 human the three full (16,500); H7 human all seven full (38,500); H7L H7 + start gear
(A D); K0 kite p0 (A D V G, seeds 1-20); K0L kite p0 + start gear (D, 101-110); K7L kite all seven + start gear
(A D V G, 101-110); HUSER / KUSER with a copy of the user's profile (D, 101-110). NP ("new player") = H0 + H0L,
160 runs.

- A (new player): A1 NP clear rate 10-30 % pooled, every cell (form x loadout) <= 50 %, H0L <= 40 %; A2 NP reach
  5:00 >= 95 %, 10:00 >= 85 %, 12:30 >= 65 %, 15:00 >= 45 %, 20:00 20-60 %; A3 per form (40 runs) median end
  13:30-21:30, 12:30 reached >= 55 %, form medians at most 6:00 apart; A4 no defeat before 3:00 anywhere, at most 2
  of 160 NP runs end before 9:00, the first level-up within 18 s, p0 minute lines 1-8 as main's; A5 per cell at
  most 9 of 20 defeats in a two-minute window, at most 25 % of the NP defeats in 10:00-12:00, at most 40 % of a
  cell's defeats within 60 s of 5:00 / 10:00 / 15:00 / 20:00.
- B (the climb): B1 clear rate H1 >= H0, H3 >= H0 + 20 points, H7 >= H3; B2 H7 >= 60 % pooled, every form >= 40 %,
  H7L >= 75 %; B3 per form the H3 median end >= H0 + 2:00 or H3 >= 50 % clears; B4 K0 pooled 20-55 % (every form
  <= 70 %), K0L <= 60 %, K7L pooled >= 85 %, every form >= 70 %.
- C (from 10:00 not easy): C1 median damage a run minute 10-20 in MaxHP: H0 >= 0.8, H0L >= 0.6, K0 >= 0.35, K0L
  >= 0.4, H7 >= 0.35, HUSER >= 0.35; C2 per p0 configuration median(10-15) >= 0.9 x median(5-10) and median(15-20)
  >= median(10-15); C3 run minutes 10-20 under 50 % HP: H0 and H0L >= 15 %, K0 >= 8 %, H7 >= 5 %; C4 Guardian 2
  falls after 40-120 s median, its hits at most 20 % MaxHP, >= 75 % of the NP runs alive at 10:00 defeat it,
  Guardian 3 after 60-180 s; C5 the Awakening median 13:00-16:30, never under level 28, in >= 80 % of the kite runs
  and >= 50 % of the NP runs reaching 15:00; C6 the highest non-Guardian hit <= 35 %, 0 clamps, frames without
  control <= 5 %, median kills a minute >= 150 in minutes 12-20 (Guardian minutes left out).
- D (economy): D1 Sim Bits by outcome (median, windows of >= 5 runs): death 5-10 min 200-650, 10-15 550-1,150,
  15-20 950-1,700, from 20:00 or TIME UP 1,450-2,250, clear 1,950-2,750; no Normal run over 2,900; D2 bits_minute
  3 >= 120, 5 >= 200, 10 >= 550; D3 NP median >= 1,000, >= 90 % of the NP runs >= 600; D4 5,500 / NP median in
  [3.5, 6.0] runs; D5 the career model (buy the cheapest open step of MaxHP, Def., Strength until full, then of
  Spirit, Speed, Wisdom, MaxMP; income and clear rate per run linear in the invested Sim Bits between the pooled
  medians of H0 (0), H1 (4,500), H3 (16,500), H7 (38,500)): 16,500 invested after 9-16 runs, 38,500 after
  18-32, the expected clear rate in run 10 >= 20 %, in run 20 >= 45 %, Banker in run 3-6, every run buys at least
  one step; D6 a Retire at 5:00 pays per played minute (+0.75 min of lobby) at most 0.75 x the median of the runs
  ending after 20:00, every five-minute window 10-30 % of a full run; D7 the tier exactly x 1.5 / x 2.
- E (determinism): det.sh 4004f056 / 396cb219 after every commit touching src/engine; a run twice gives the same
  run hash and meta_bits (p0 and Plug Lab); the S0 keys give 52e34d6ed1cbaebd (kite Agumon seed 1) and
  c47b55c29e20d031 (kite Dorumon seed 1); the Plug Lab commit alone keeps every p0 run hash (K0A seed 1, H0D seed
  101).
- F: ctest all green.

Superseded targets of revision 1: T-D3's H7 / K7L / KUSER caps and T-D6's Art hits a kill.

### 3.5 The user's decisions (the default is built)

1. Plug Lab steps already bought (the user's Dorumon: MaxHP, MaxMP, Str, Def 10 each): A, everything stays, no
   migration (with the new rule his Dorumon is clearly stronger than a new one). B (a one-time recount from
   `economy 1`, steps back to 0, a backup `overflow.dat.economy1`) and C (he renames the file) only on his wish.
2. The Plug Lab's strength: +5 % of the stat a step, Strength +4 % damage.
3. The pace: a stat in about 4-5 new-player runs, a form in about 22-25 runs.
4. The start gear Armor Board + PWR Medal stays free from run 1 (H0L counts as a new player).
5. Forms may differ within A3 (Veemon the hardest); a per-form factor only as the last ladder step.
6. Fully upgraded, Normal is easy (K7L >= 85 %); Hard and Very Hard are the challenge after it (O4).

### 3.6 Structure checks (M0)

- The Plug Lab commit (fd0b3197) against ed94975e (an exported build of it), defaults: kite Agumon seed 1
  c5a49886641b30fc both, human Dorumon seed 101 78060968fdc29feb both (E4). The same Plug Lab run twice (human
  Dorumon seed 101, seven stats full): 490a917d2f528df5 both (E2); it lived to 21:06 (revision 1's flat Plug Lab:
  15:06).
- Start values 2 (d8ef8f99): the S0 keys give 52e34d6ed1cbaebd (kite Agumon seed 1) and c47b55c29e20d031 (kite
  Dorumon seed 1) (E3); human Dorumon seed 101 twice 6aa006f8f3c1cc88 with 1,068 Sim Bits, human Veemon seed 101
  with seven stats full twice e2518e026f84ff02 (cleared) with 2,319 (E2).
- det.sh twice 4004f056 / 396cb219 on both commits (E1).
- ctest: the overflow suites green on both commits (the gear test's Guardian keys now follow Tuning; it expected
  6,6,6 on ed94975e and failed there).
- The Plug Lab line of the lobby: the game font has no percent sign (T9 failed on "+5 %"), so it shows factors.
