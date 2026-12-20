# Round DO balance (Data Overflow: economy and the run from 10:00): notes

Branch `fix-do-balance` from main a304d6c9, worktree `DW4_PC-wt/dobal`. Design: SURVIVAL.md 4.3-4.9, 6.5,
8.1-8.2, 14.2-14.3, 15.5; OVERFLOW_DIRECTOR.md. The user's complaint (17.11.2026): from about 10:00 on the run
clock a run was far too easy, and one run paid enough Sim Bits to fill three Plug Lab stats (3 x 5,500): a
Dorumon TIME UP earned 22,561 Sim Bits, four stats were bought full with them.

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
guardian_stage_clamp=0.3 finale_hp=14` (from start values 3 on also `finale_clamp=0.3 finale_damage=0.4
finale_half=120`, from start values 4 `pwr_up_late=0,600 family_damage=e_diabolo:0.45`; 3.7).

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

1. Plug Lab steps already bought (the user's Dorumon: four stats full): A, everything stays, no
   migration (with the new rule the user's Dorumon is clearly stronger than a new one). B (a one-time recount from
   `economy 1`, steps back to 0, a backup `overflow.dat.economy1`) and C (the user renames the file) only on the user's wish.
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

### 3.7 Tuning (M1 and the ladder)

Every measurement: Normal, the Violet Ring, `--smoke-test 100000 --mute`, idle priority, the evaluation of 3.4's
targets from the run summaries (an evaluation script outside the repository; "NP" = H0 + H0L). A defeat now also
logs the living Guardian's HP (`guardian_event ... hp_left H of M`, summary only), so the finale shows how far a
run got.

**M1 on d8ef8f99 (start values 2; 90 runs: H0 A/D/V/G and H0L D/G seeds 101-110, H7 D/V, K0 V seeds 1-10).**
10 of 17 targets. Met: A2, A4, C1, C3, C6, D1-D4, D6. Missed:

- A1: NP cleared 3 of 60 (5 %). The finale was a wall for everyone: of the runs reaching 20:00 a new player
  cleared 7-17 %, a form with all seven stats full 15 %; the median defeat came 80-130 s after 20:00, a third of
  them by LordKnightmon itself (its hits at the 30 % clamp: four of them), the rest by the full crowd beside it
  (the half crowd held only two minutes).
- A3: Veemon's median end 12:46 (four of ten defeats at 11:26-11:59 while Guardian 2 lived), Agumon's 21:20.
- A5 / B4 / C5: the kite Veemon died at 15:17-15:52 in six of ten runs, five while Diaboromon lived (15-35 s
  after its entry, the 20 % clamp: five hits), never cleared, awakened once.
- C2: H0's median damage 15-20 (0.95) under 10-15 (0.99).

**The ladder (3.3).**

| Step | Keys | Runs | Result |
| --- | --- | --- | --- |
| 1a | `guardian_stage_hp=6,8,6` | H0 V, K0 V seeds 101-110 / 1-10 | Veemon's human median 12:46 -> 13:44, Guardian 2 falls after 78 s; kite Veemon 15:23 -> 15:57, still Diaboromon's: kept |
| 3 | + `finale_hp=14` | H0, H0L, H7 A/D/V/G, 2-3 seeds | NP 0 of 19 clears, H7 4 of 8: LordKnightmon's HP alone does not open the finale |
| 2a | + `soft_full=900` | H0, H0L A/D/V/G, 1-2 seeds | Guilmon's defeats at 11:16-14:52 without a Guardian (the 12-14 minute wall) move later; kept |
| 2b | + `soft=0.35` | as 2a | C1 H0 0.79 (under 0.8): beta stays 0.4 |
| 6 | `lab_stat=6 lab_damage=5` (H7) | prepared, not measured | the climb did not need it (below) |

**Beyond the ladder: the finale.** None of the ladder's levers reaches the finale's lethality (step 3 only
shortens it). Two variants on top of steps 1a, 1b (`guardian_stage_clamp=0.15`), 2a and 3, 55 runs each (H0L and
H7 A/D/V/G seeds 101-105, H0 A/V, K0 V seeds 1-5; identical until 20:00):

| Variant | Keys | Of the runs reaching 20:00 cleared | LordKnightmon falls after | killed by it |
| --- | --- | --- | --- | --- |
| f1 | `finale_hp=14 finale_damage=0.25 finale_clamp=0.2 finale_half=300` | H0L 25 %, H7 75 % (A 80, D 60, V 60, G 100) | 109-182 s | 0 |
| f2 | `finale_hp=12 finale_damage=0.15 finale_clamp=0.15 finale_half=300` | H0L 40 %, H7 75 % | 136-151 s | 1 |

f1 is the milder change and leaves room for the climb: start values 3 (004ce6f8) take it, with Guardian 2 x 8,
the phase Guardians' clamp 15 %, beta full at 15:00 and the drop band 4-9 (5-14 paid a new player's median of
1,660-1,730 once the finale could be won: 5,500 in 3.2-3.3 runs, D4 wants 3.5-6). New keys: `finale_clamp=`,
`finale_damage=`, `finale_half=SECONDS`, `form_taken=FORM:F` (8, the last lever), and `family_damage=` reaches
the Guardians. The S0 keys gain `finale_clamp=0.3 finale_damage=0.4 finale_half=120`.

**M2 on start values 3 (004ce6f8), stopped after 146 runs** (the NP and K0 cells, seeds 101-113 / 1-13; the S0
keys gave 52e34d6ed1cbaebd and c47b55c29e20d031, E3): NP cleared 19 of 98 (19 %), reached 20:00 58 %, the median
damage 10-20 H0 0.93 / H0L 0.75 / K0 0.63 MaxHP a minute, Guardian 2 fell after 58 s (96 % of the runs alive at
10:00), the Awakening at 13:36 (kite 38 of 45), Sim Bits by outcome 954 / 1,324 / 1,540 / 2,094, the NP median
1,520 (5,500 in 3.62 runs). What it left:

- Agumon too strong for a new player: 13 of 24 cleared, its median end 22:12 (A3: at most 21:30). Ladder step 4
  (`pwr_up_late=60,600`, 30 runs beside it, identical until 10:00): the same seeds 101-106 cleared 7 of 12 without
  it and 3 of 12 with it (Pwr Up is almost only Agumon's: 82-86 casts a run, Guilmon 0-31, the others none).
- The kite forms far apart in the finale: Agumon and Guilmon cleared 21 of 22 (LordKnightmon falls after 166-190
  s), Dorumon and Veemon none (Dorumon reaches 20:00 in 91 % and dies with 59 % of LordKnightmon's HP left;
  Veemon fell to Diaboromon 14-41 s after its entry at 15:00 in 5 of 12 runs, the 15 % clamp too).
- D2: one run (human Veemon seed 101) reached 10:00 with 504 Sim Bits: Mammothmon lived from 5:00 to 10:00.
- A4: 3 NP runs of 98 ended before 9:00 (4:53, 6:05, 7:35); nothing before 9:00 differs from main (minute lines
  1-8 as main's), so this is the bot's early game on main.

Start values 4 (9b9206b7): ladder step 4 and Diaboromon's damage factor 0.45 -> 0.30 (the kite Veemon's 15:00
wall; A5). The S0 keys gain `pwr_up_late=0,600 family_damage=e_diabolo:0.45`.

### 3.8 M2 on start values 4 (9b9206b7): the acceptance

452 runs, the whole set of 3.4 (seeds 101-120 / 1-20 for NP and K0, 101-110 for the rest) plus the S0 keys;
Normal, the Violet Ring. Per configuration (median end, clears / TIME UP / defeats, 12:30 and 20:00 reached, the
median damage taken a run minute 10-20 in MaxHP, run minutes 10-20 under 50 % HP, Sim Bits median):

| Config | A | D | V | G |
| --- | --- | --- | --- | --- |
| H0 (20 each) | 20:12, 1/0/19, 85 % / 60 %, 0.91, 1,474 | 15:49, 0/0/20, 95 % / 5 %, 1.01, 1,133 | 13:39, 1/0/19, 60 % / 5 %, 1.16, 930 | 16:40, 1/0/19, 85 % / 25 %, 1.07, 1,104 |
| H0L (20 each) | 21:52, 8/0/12, 95 % / 95 %, 0.62, 1,616 | 22:02, 0/0/20, 100 % / 75 %, 0.71, 1,570 | 20:29, 0/0/20, 95 % / 55 %, 0.83, 1,478 | 21:19, 7/0/13, 95 % / 85 %, 0.84, 1,561 |
| H1 (10 each) | 22:13, 4/0/6 | 21:30, 0/0/10 | 19:54, 1/0/9 | 20:28, 3/0/7 |
| H3 | 22:54, 6/0/4 | 23:23, 2/1/7 | 21:27, 1/0/9 | 22:02, 7/0/3 |
| H7 | 22:58, 8/0/2, 0.44 | 23:56, 8/0/2, 0.49 | 22:24, 4/0/6, 0.68 | 21:54, 8/0/2, 0.63 |
| H7L | 21:52, 10/0/0 | 23:49, 10/0/0 | | |
| K0 (20 each) | 23:12, 17/0/3, 0.40 | 21:45, 0/3/17, 0.71 | 16:28, 0/0/20, 1.08 | 22:13, 13/0/7, 0.67 |
| K0L | | 24:45, 5/3/2, 0.47 | | |
| K7L | 21:45, 10/0/0 | 23:30, 9/1/0 | 22:57, 10/0/0 | 21:29, 10/0/0 |
| HUSER / KUSER | | 23:13, 6/0/4, 0.35 / 23:42, 10/0/0 | | |

The finale (runs reaching 20:00): NP 18 of 81 cleared, H7 28 of 40, K7L 39 of 40; LordKnightmon fell after
125-205 s (median by configuration); a defeat in it came 40-160 s after 20:00 and left it 50-80 % of its HP.

| Target | Measured | |
| --- | --- | --- |
| A1 | NP 18 of 160 (11 %); cells H0 A/D/V/G 1/0/1/1 of 20, H0L A/D/V/G 8/0/0/7 of 20 (at most 40 %); H0L 19 % | met |
| A2 | 5:00 99 %, 10:00 96 %, 12:30 89 %, 15:00 76 %, 20:00 51 % | met |
| A3 | medians A 21:00, D 18:32, V 18:46, G 20:25 (spread 2:28); 12:30 reached 78-98 % | met |
| A4 | no defeat before 3:00; the first level-up at most 16.8 s; minute lines 1-8 as main's (11 of 11 S0 pairs); NP runs ending before 9:00: 7 of 160 (limit 2) | missed (see below) |
| A5 | 10:00-12:00 8 % of the NP defeats; the most in a two-minute window 11 per 20 (H0L V, the finale's first minutes); within 60 s of a phase start up to 55 % (H0 D: 14:06-15:15) | missed |
| B1 | H0 4 %, H1 20 %, H3 40 %, H7 70 % | met |
| B2 | H7 70 % (A 80, D 80, V 40, G 80); H7L 100 % | met |
| B3 | H3 against H0: A +2:42 (60 % clears), D +7:34, V +7:48, G +5:22 (70 %) | met |
| B4 | K0 38 % (A 85 %, D 0, V 0, G 65 %); K0L 50 %; K7L 98 % (each form 90-100 %) | missed (kite Agumon) |
| C1 | H0 1.02, H0L 0.75, K0 0.68, K0L 0.47, H7 0.55, HUSER 0.35 (main: 0.22-0.92) | met |
| C2 | 5-10 / 10-15 / 15-20: H0 0.54 / 0.97 / 1.08, H0L 0.32 / 0.67 / 0.87, K0 0.56 / 0.62 / 0.76, K0L 0.61 / 0.42 / 0.55 | missed (K0L) |
| C3 | H0 48 %, H0L 17 %, K0 15 %, H7 5 % | met |
| C4 | Guardian 2 falls after 60 s (NP median), its hits at most 15.1 %, 141 of 153 NP runs alive at 10:00 (92 %) defeat it; Guardian 3 after 111 s | met |
| C5 | median 13:13, never under level 28, kite 119 of 130, NP reaching 15:00 119 of 121 | met |
| C6 | no control 3.0 %, 241 kills a minute 12-20; highest non-Guardian hit 35.0 %: one clamp in 452 runs | missed (one hit) |
| D1 | death 5-10 282 (6 runs), 10-15 868, 15-20 1,370, from 20:00 / TIME UP 1,551, clear 2,140; the most 2,295 | met |
| D2 | minute 3 >= 120, minute 5 >= 200; minute 10 under 550 in 5 of 443 runs, 4 of them with Guardian 1 alive at 10:00 (the lowest otherwise 513) | missed (5 runs) |
| D3 | NP median 1,467, 96 % of the NP runs >= 600 | met |
| D4 | 5,500 / 1,467 = 3.75 runs | met |
| D5 | (0, 1,060, 4 %) (4,500, 1,528, 20 %) (16,500, 1,651, 40 %) (38,500, 2,112, 70 %): 16,500 after 12 runs, 38,500 after 24, run 10 34 %, run 20 57 %, Banker in run 5, every run buys | met |
| D6 | a Retire at 5:00 43 a played minute against 86 (ratio 0.50); the windows 12 / 18 / 21 / 21 / 28 % | met |
| D7 | the tier exactly x 1.5 / x 2 (overflow_profile tests) | met |
| E1 | det.sh twice 4004f056 / 396cb219 on 004ce6f8 and 9b9206b7 | met |
| E2 | human Dorumon 101 twice 375c21330964ac74 / 1,176; human Veemon 101 with seven stats twice 3f624ebd3f002982 / 2,178 | met |
| E3 | the S0 keys: 52e34d6ed1cbaebd and c47b55c29e20d031 (on both start values) | met |
| E4 | 3.6 | met |
| F | ctest 81 of 81 (presence and switch2, wall-clock tests, failed under the measurement's load and passed on the idle machine); overflow_balance green | met |

What is missed and why:

- **A4** (7 of 160 NP runs end before 9:00; the limit is 2): those runs end at 4:53-8:11, where nothing differs
  from main (the minute lines are main's). Only the early game could change it, which guideline 1 keeps.
- **A5**: two clusters. The finale's first two minutes (runs that reach 20:00 but cannot kill LordKnightmon die
  there; H0L V 11 of 20 in one window) and the 15:00 step for the weak human forms (Dorumon, Veemon: beta full,
  Guardian 3, phase 4's families). A softer start of the finale (part of the crowd leaving when LordKnightmon
  comes) or a later `soft_full` are the next levers; both make the finale easier for everyone (A1's cells, B4).
- **B4**: the forms are far apart in the kite finale: Agumon 85 % and Guilmon 65 % clear, Dorumon and Veemon
  never (Dorumon leaves LordKnightmon 61 % of its HP, Veemon dies before 20:00). Pwr Up's late cooldown halved
  Agumon's newcomer clears but not its kite clears. Only a per-form lever (`form_taken`, the ladder's last
  step) separates them, and it would take the new player's clears (A1 at 11 %, carried by Agumon and Guilmon)
  down with it.
- **C2** (K0L only: 0.61 / 0.42 / 0.55): the kite Dorumon with the start gear takes less from 10:00 to 15:00
  while Guardian 2 holds the crowd at 0.65 (it needs 64-140 s for it); K0 and the human configurations rise.
- **C6**: one hit in 452 runs, kite Agumon seed 13 at 19:05, a Corrupted Mechanorimon for 1,066 of 2,979 HP
  (35.8 %, clamped to 35 %); the two other runs with a hit over 30 % are kite Agumon at 19-20 minutes too
  (seeds 5 and 19, 31 % and 32 %); every other run stayed under 24 %, and start values 3's kite Agumon runs
  (13, without Pwr Up's late cooldown) under 13 %. Pwr Up every 60 s leaves kite Agumon without its DEF buff
  for seconds at a time just before the finale (round O1b lane E saw the same with 120 s). Candidates: Pwr Up
  every 45 s from 10:00, or the 20:00 contact knot 2.6 (both move A1, B4 and C3, which sit at their edges, so
  they need a new M2).
- **D2**: a run whose Guardian 1 still lives at 10:00 has 400 + its drops; no drop band within D4 lifts it to
  550 (with 5-14 it would be about 545).

Not measured: M4 (Hard and Very Hard, information for O4).

The user's file (a copy; HUSER / KUSER): it loads as it is (option A), keeps its Plug Lab rows (four stats full:
+50 % each, Strength x 1.4 damage), its records and totals; a run adds its Sim Bits to the balance and to
earned_total (both grew by the run's 2,209) and writes `economy 2` with a `.bak` beside it. The user's Dorumon cleared 6 of
10 human runs and 10 of 10 kite runs, the damage taken 10-20 0.35 (human) and 0.23 (kite) MaxHP a minute.

## 4. The review of revision 2 (18.11.2026)

A review of c28e0c59 (its own bot runs on seeds 121-130 and a per-form reading of M2) found eleven points. Each
was checked against the code and the run summaries; all eleven hold. What was done:

| # | Finding | Verdict | Fix |
| --- | --- | --- | --- |
| 1 | The user's own file under option A: its four full stats are +50 % MaxHP / MaxMP / Def. and x 1.4 damage under the percent rule; HUSER 6 of 10 clears, KUSER 10 of 10 (main: TIME UP), the damage taken 10-20 0.35 / 0.23: the complaint stays for the user | holds | Gekomon asks an economy 1 file once (option B as the player's choice, 4.2); the default still changes nothing without the user's answer |
| 2 | Every write said `economy 2`: the marker option B needs vanished at the first run or purchase, a later build's 3 was lowered | holds | a write keeps the file's own number; a new profile is 2 |
| 3 | A fully upgraded Veemon clears too rarely (M2 4 of 10, the review 0 of 6; it dies in the finale with LordKnightmon at 28-76 % of its HP) | holds | the forms' late factors (4.3) |
| 4 | A1 and D5 only pooled: Dorumon (the user's form) and Veemon as new players clear 0-1 of 40, the career model per form gives Dorumon 14 % / 57 % and Veemon 10 % / 23 % in runs 10 / 20 (target 20 % / 45 %) | holds | the forms' late factors (4.3); the evaluation prints the clears and the career per form |
| 5 | The human Guilmon on seeds 121-130 weaker than in M2 (median end 13:19, a wall at 11-15 minutes) | holds as scatter | measured again in 4.4 (seeds 101-112) |
| 6 | The BIT Board's +10 % paid nothing: int(a x 110 / 100) of 4-9 is a, and the minutes and Guardians never had it | holds | `BitTally`: BITRITSU on the minutes, the drops and the Guardians, in hundredths |
| 7 | Mammothmon (62 % of the runs' first Guardian) lives 123 s median, up to 387 s, and moves the 10:00 Guardian; D2's runs under 550 at 10:00 | holds | not changed: the 5:00 Guardian is main's (guideline 1); D2 stays a documented miss |
| 8 | Very Hard pays x 2 for only x 1.4 damage (4.3's HP and spawn factors are not built); `--overflow-run` without `--smoke-test` took every balance key and tier into `saves/overflow.dat` | holds | practice runs (`practice_key`): only a run the lobby could start counts in the player's file; the tiers' factors are O4's (SURVIVAL 15.5) |
| 9 | "Nothing changes before 9:00" was not true: the 15 % clamp reached the 5:00 Guardian; the Awakening's level 28 could delay one before 9:00 | holds | the 5:00 Guardian keeps main's 30 % (`first_guardian_clamp`); the Awakening is documented (no main run awakened before 9:49) |
| 10 | Revision 2 built finale levers beyond the ladder (`finale_damage` 0.25, `finale_clamp` 0.20, `finale_half` 300 s, Diaboromon 0.30, `family_damage=` on Guardians, `form_taken=`) without the user's approval; they ease the finale for everyone | holds | kept (without them the finale was a wall: M1, 3.7) and listed for the user's approval with this round's own new lever (4.3) |
| 11 | The Normal maximum given three ways (SURVIVAL 2,400, overflow_profile.hpp 2,550, the model 2,405, measured 2,295) | holds | one statement: about 2,300 measured, the model's 2,405 |

### 4.1 Structure (8a9bca21)

- `OverflowProfile::serialize` writes the profile's own `economy` (tests: an old file is written back as 1, a new
  one as 2, a 3 stays 3).
- `BitTally` (overflow_profile.hpp): the driver credits time, Guardians and drops with the player's BITRITSU of the
  moment, x (100 + BITRITSU) in hundredths; the summary's `bits_sources` line gains `bitritsu` (the board's part).
  Without the board every sum is the old one (the same run hash and `meta_bits` for every bot configuration).
- `practice_key` / `MetaStore::record_run(..., practice)`: a run with a bot, a balance key, `plug_lab=`, a tier
  other than Normal, an unopened loadout or form is a practice run when the store is the player's own file (no
  `DW4_OVERFLOW_PROFILE`): the results say "Practice run (KEY): not saved.", nothing is kept.
- `Tuning::first_guardian_clamp` 0.30 (key `guardian_first_clamp=`): the 5:00 Guardian's clamp, main's.
- The forms' late factors: `RunConfig::form_taken` from `Tuning::form_taken_from` (9:00) on, `RunConfig::form_finale`
  on the form's hits on the finale's Guardian (`OverflowRules::Damage::guardian_dealt`). Keys `form_taken=`,
  `form_finale=` replace the maps (`none`: empty). The S0 keys gain `form_finale=none form_taken=none`.

### 4.2 The recount as the player's choice (a3b935af)

Option A stays the default in the sense that nothing changes without the player: an economy 1 file with anything
earned is asked once, after Gekomon's talk (two pages, "Recount the Plug Lab" / "Keep my steps", B asks again at
the next talk). A recount sets every Plug Lab step to 0 and the balance and earned_total to what the file's totals
pay in economy 2 (40 a full minute of total seconds, 0.065 a defeat, the Guardians by stage, 500 a clear), keeps
records, totals, bests and loadouts, and first copies the file to `overflow.dat.economy1`. Either answer writes
`economy 2`. A copy of a real economy-1 profile (four stats full, 40 steps) recounts to 1,864 Sim Bits.

### 4.3 The forms' late factors (8a9bca21, Veemon's step)

The review's findings 3 and 4 are about the finale: from 15:00 on LordKnightmon lost 0.47-0.71 % of its HP a second
to Agumon and 0.53-0.78 % to Guilmon, but 0.26-0.39 % to Dorumon and 0.20-0.41 % to Veemon (their arcs aim at the
nearest target or the densest group, the crowd around it). The last ladder step (`form_taken`) plus a factor on a
form's hits on the finale's Guardian (`form_finale`, this round's own lever, listed for the user's approval with the
other finale levers of finding 10) close that gap. 8a9bca21 built Agumon x 0.85, Dorumon x 1.6, Veemon x 0.85 taken
from 9:00 and x 1.6 on the finale. Measured on it (tag a1, human seeds 101-106, kite seeds 1-6, Normal):

| Config | Agumon | Dorumon | Veemon | Guilmon |
| --- | --- | --- | --- | --- |
| H0 | | | 0/6 (median 16:30) | 0/6 (16:35) |
| H0L | 2/6 | 1/6 | 0/6 | |
| H1 / H3 / H7 | H7 1/2 | H1 0/2, H3 1/3 | H3 0/2, H7 4/6 | |
| K0 | 3/6 | 1/6 | 0/6 | |
| K0L | | 10/10 (M2: 5/10) | | |

Veemon stayed out of reach, so its step was screened on the same seeds (each a key set on the same build):

| Veemon taken / finale | H0 | H0L | H1 | H3 | H7 | K0 |
| --- | --- | --- | --- | --- | --- | --- |
| 0.85 / 1.6 from 9:00 (8a9bca21) | 0/6 | 0/6 | | 0/2 | 4/6 | 0/6 |
| **0.80 / 1.8 from 9:00 (chosen)** | 0/9 (median 15:22-18:57) | 6/12 | 3/6 | 4/8 | 3/3 | 0/3 |
| 0.75 / 2.0 from 9:00 | | 4/6 | 1/3 | 3/4 | | 1/2 |
| 0.75 / 2.0 from 20:00 (`form_taken_from=1200`, cut at 18 of 27 runs) | | 5/11 | 3/4 | 1/3 | | |

0.80 / 1.8 from 9:00 is the default now: the newcomer with the start gear sits at A1's cell limit (50 %), three full
stats clear half the runs (B3), all seven every run of the sample. 0.75 / 2.0 put the newcomer cell over A1's 50 %;
the factors from 20:00 alone do nothing for the human Veemon without the start gear, which dies before 20:00 (H0
median 15-19 minutes), and kept H3 at 1 of 3. The key `form_taken_from=SECONDS` (default 9:00) stays for measurements.
Without the forms' factors (`form_finale=none form_taken=none`, the S0 key set) the run is the one before.

Open from these batches (the round's "left"): the kite Dorumon with the start gear (K0L) clears 10 of 10 with x 1.6 on
the finale (B4 wants <= 60 %); a taken factor in the finale instead of the damage factor was prepared (batch d8) and
not run. The human Veemon without the start gear (H0) still clears none.

### 4.4 The closing checks (19.11.2026, on 6548a7ea)

The fix stage was cut twice (the user's PC lagged under 30 parallel bot runs, then a reboot); it closes with the
checks below and a small confirmation sample instead of a second M2. Limits from then on: at most three game
processes at idle priority, builds at -j4.

- Release (with the tests) and the dev build (`DW4_ONLINE_DEV`) build; ctest 81 of 81.
- det.sh twice: 4004f056 / 396cb219 (both runs of each).
- E2: the same run twice, the same run hash and `meta_bits`: p0 (human Veemon seed 131: 9d7beafdf0dd5756, 379) and
  all seven stats (H7 Veemon seed 101: 16573b7d33dad3e7, 2,098). E3: the S0 key set gives 52e34d6ed1cbaebd (K0A
  seed 1) and c47b55c29e20d031 (K0D seed 1) on the same binary.
- The meta file: a copy of a real economy-1 profile (no economy line, four stats full) and one human Dorumon run
  with its loadout (seed 131): cleared at 21:51, 2,158 Sim Bits added to the balance and to earned_total,
  `economy 1` kept (Gekomon still asks for the recount), the steps kept, the old file as `.bak` beside it. The run's
  damage 10-20 0.31 MaxHP a minute, no minute under 50 % HP: under option A the complaint stays for this file; the
  recount (4.2) is the player's way back.
- The confirmation sample: 20 newcomer runs on fresh seeds (H0 131-132 and H0L 131-133 for each form; 16.5 minutes
  at three processes). Small: one run is 5 points of a form's rate.

| Form | H0 ends | H0L ends | NP clears | NP median end |
| --- | --- | --- | --- | --- |
| Agumon | 17:28, 19:10 | 20:22, 20:43, 21:41 | 0/5 | 20:22 |
| Dorumon | 14:53, 20:35 | 20:09, 21:08, 23:31 C | 1/5 | 20:35 |
| Guilmon | 12:40, 13:25 | 20:59, 21:26, 22:19 | 0/5 | 20:59 |
| Veemon | 6:10, 21:57 | 22:02, 22:27 C, 22:34 | 1/5 | 22:02 |

  NP 2 of 20 clears (10 %, A1's lower edge); reached 5:00 20, 10:00 19, 12:30 19, 15:00 16, 20:00 14 of 20 (A2's
  20:00 share wants 20-60 %: 70 %); one run ended before 9:00 (the human Veemon at 6:10, main's early game, A4). All
  12 deaths after 20:00 came with LordKnightmon alive (3-93 % of its HP left). C1: H0 0.78 MaxHP a minute
  10-20 (target 0.8), H0L 0.62 (0.6); C3: H0 33 % of the minutes under 50 % HP, H0L 9 % (target 15 %). Sim Bits:
  NP median 1,514, 19 of 20 runs >= 600, 5,500 / 1,514 = 3.6 runs (D3, D4 met).
- The human Guilmon without the start gear (finding 5): seeds 101-106 (8a9bca21, the same for Guilmon) ended 12:48,
  13:02, 14:06, 19:05, 20:07, 20:21, seeds 131-132 12:40 and 13:25: 5 of 8 between 12:40 and 14:06 with no Guardian
  alive. The wall the review saw holds for this cell (A5's two-minute window); with the start gear Guilmon reaches
  20:00 in 3 of 3. Left open (the round's "left").

### 4.5 The per-form follow-up (20.11.2026)

The user's decisions for this stage: the eased finale stays (LordKnightmon's damage factor, its 20 % clamp, the half
crowd); every Rookie may have its own factors, in one table, so that the four have similar chances as a new player;
a new player clears Normal in 10-30 % of the first runs (pooled); nothing before 9:00 changes; the Sim Bits stay (a
new player's run about 1,500). Limits: at most three game processes at idle priority, about 45 minutes of bot runs.
Two batches: a screening on the build of 6548a7ea with keys (32 runs, 21 minutes of wall-clock time at three
processes, 59.8 minutes of process time summed over the runs), then the confirmation on the new build (34 runs, 17
minutes; 49.5). Small samples: one run is 17-33 points of a cell's rate. (The review of this section: 4.6.)

**Screening (6548a7ea + keys; the same seeds as before).**

| Form | Variant (keys) | Cell, seeds | Before (6548a7ea) | Variant |
| --- | --- | --- | --- | --- |
| Dorumon | x 1.3 on the finale (`form_finale=...,p_dorumon:1.3`) | K0L 101-104 | 4 of 4 cleared (22:43-23:45) | 4 of 4 cleared (23:00-24:15) |
| | | H0L 103, 133 (the two newcomer clears) | cleared 22:52, 23:31 | 103 cleared 24:08, 133 defeated 23:32 (LordKnightmon 16 % left) |
| | batch d8: x 0.75 taken from 20:00, x 1 on the finale | K0L 101-104 | as above | 0 of 4: TIME UP 4 of 4, LordKnightmon 2-28 % left |
| | | H0L 103, 133 | as above | TIME UP both (11 %, 23 % left) |
| Guilmon | x 0.85 taken from 9:00 (`form_taken=p_vmon:0.8,p_girumon:0.85`) | H0 101-106, 131-132 | 0 of 8; 12:40, 12:48, 13:02, 13:25, 14:06, 19:05, 20:07, 20:21 (median 13:45; 5 of 8 at 12:40-14:06, no Guardian alive) | 0 of 8; 12:18, 13:50, 14:25, 17:10, 20:06, 20:23, 21:56, 22:09 (median 18:38; 1 of 8 at 12:40-14:06; 20:00 reached 4 of 8, was 2) |
| | | H0L 131-133 | 0 of 3 (LordKnightmon 11-67 % left) | 3 of 3 cleared (20:59, 22:49, 23:32) |
| Veemon | x 0.75 taken from 9:00, x 1.6 on the finale | H0 101-105 | 0 of 5; 12:02, 15:02, 18:28, 18:57, 19:39 | 0 of 5; 17:54-19:38 (all five in one two-minute window, none reached 20:00) |
| | | H0L 101-104 | 3 of 4 | 3 of 4 |

What it showed:

- Dorumon: the kite bot lives through the finale either way, so only its damage decides. x 1.3 is no cut (4 of 4);
  x 1 with the taken factor is too much of one (0 of 4, and the newcomer's two clears became TIME UP: with less
  damage taken the human bot lived through the five minutes too, LordKnightmon falling too slowly). Between the two
  (LordKnightmon lost 72-98 % in the 300 s at x 1 and fell after 180-255 s at x 1.3): x 0.75 taken in the finale and
  x 1.2 on its hits. The intent: a run that lives through the finale then clears by its damage, the skilled bot no
  more surely than the newcomer (not shown by the samples: K0L 2 of 4 on seeds 101-104 against H0L 2 of 3 on
  141-143, intervals 15-85 % and 21-94 %). This needs the taken factor from the finale's entry for Dorumon only
  while Veemon's starts at 9:00: a new map `RunConfig::form_finale_taken` (key `form_finale_taken=FORM:F,...`), in
  place of `form_taken` while the finale's Guardian is in (since 4.6 for every form: the columns stand alone).
- Guilmon: without gear it took 1.0-1.3 of its MaxHP a minute from 9:00 (def_ratio 1.35; Agumon 0.4-0.6 at 2.2,
  Guilmon with the start gear 0.3-0.6 at 4.4-5.0). x 0.85 dissolves the 12:40-14:06 cluster, but the same factor in
  the finale made the start gear's runs sure clears: so x 0.85 until the finale and x 1 in it (`form_finale_taken`
  Guilmon 1). Until 20:00 the new default is the screening's run (the runs ending before 20:00 are the same).
- Veemon: x 0.75 / x 1.6 lifts the early ends but moves them into one window (17:54-19:38: the 17:30 encirclement and
  phase 4) and clears nothing more. Its newcomer cell without gear is in line with the other forms' (below), its
  start-gear cell the highest: Veemon stays at 0.80 / 1.8.

The table (`RunConfig`, overflow_director.hpp, with the measured numbers in its comment; SURVIVAL 4.8):

| Form | `form_taken` (from 9:00) | `form_finale_taken` (from the finale's entry, in its place) | `form_finale` |
| --- | --- | --- | --- |
| Agumon | 1 | 1 | 0.85 |
| Dorumon | 1 | 0.75 (new) | 1.2 (was 1.6) |
| Veemon | 0.80 | 0.80 (since 4.6 an entry; before, `form_taken`'s carried over) | 1.8 |
| Guilmon | 0.85 (new) | 1 (new) | 1 |

Nothing changes before 9:00 (no factor starts earlier); Agumon and Veemon run as before. The S0 keys gain
`form_finale_taken=none`.

**The checks (on the new build).**

- Release (with the tests) and the dev build (`DW4_ONLINE_DEV`) build at -j4; ctest 81 of 81 (the finale test checks
  `form_finale_taken` in place of `form_taken`).
- det.sh twice: 4004f056 / 396cb219 (both runs of each).
- E2, the same run twice: p0 (human Guilmon seed 141): 96d71cc7ec30eed9, 905 Sim Bits both; all seven stats (H7
  Dorumon seed 101): b8932caf76e2ac2d, 1,718 both (TIME UP, LordKnightmon 9 % left; M2 at x 1 cleared this seed at
  24:31 on 9b9206b7). E3: the S0 keys (now with `form_finale_taken=none`) give 52e34d6ed1cbaebd (K0A seed 1) and
  c47b55c29e20d031 (K0D seed 1).
- The meta file: a copy of a real economy-1 profile (four stats full) and one human Dorumon run with its loadout
  (seed 131): cleared at 22:36, 2,206 Sim Bits added to the balance and to earned_total, `economy 1` kept, the steps
  and records kept, the old file as `.bak` beside it.
- The kite Dorumon with the start gear (K0L seeds 101-104): 2 of 4 cleared (24:33, 24:51), 2 TIME UP (LordKnightmon
  2 % and 15 % left); before 4 of 4 on these seeds and 10 of 10 on 101-110 (B4: at most 60 %).

**The confirmation sample**: newcomer runs on fresh seeds, the same for every form (H0 and H0L seeds 141-143, six
runs a form, 24 in all; Normal, the Violet Ring).

| Form | H0 ends | H0L ends | Clears | Median end |
| --- | --- | --- | --- | --- |
| Agumon | 6:47, 11:49, 21:35 | 20:26, 21:35, 22:19 C | 1/6 | 21:00 |
| Dorumon | 19:18, 19:25, 19:48 | 18:25, 23:22 C, 23:25 C | 2/6 | 19:37 |
| Veemon | 6:09, 13:37, 14:20 | 21:35, 21:45 C, 22:17 C | 2/6 | 17:58 |
| Guilmon | 13:13, 20:06, 20:41 | 20:17, 22:06, 22:57 C | 1/6 | 20:29 |

Pooled 6 of 24 (25 %, Wilson 95 % 12-45 %): A1's pooled range, but not its cells: H0L 6 of 12 (50 %, the limit is
40 %), Dorumon's and Veemon's H0L 2 of 3 each (a cell's limit is 50 %); eval_do3.py marks A1 missed (and C3: H0L
14 % of the minutes under 50 % HP against 15 %). A1 on all equal runs: 4.6. 4.4's 2 of 20 ran on other seeds
(131-133); the two samples do not differ significantly (Fisher's exact test p = 0.26), and two of the four more
clears came from forms whose factors did not change (Agumon H0L 0/3 -> 1/3, Veemon 1/3 -> 2/3): seed scatter of the
size of the difference, so the samples show no effect of the change on the pooled rate. Every clear came with the
start gear; no run without it cleared (as before: the H0 cells of all four forms clear 0-5 %, M2 1/0/1/1 of 20). Two
runs ended before 9:00 (Agumon 6:47, Veemon 6:09, both while Mammothmon, the 5:00 Guardian, lived: main's early
game, A4). The human Dorumon's three ends without gear at 19:18-19:48 are its old runs (no Dorumon factor before the
finale; M2's 20 ended at 11:19-23:05). Sim Bits: median 1,506, 22 of 24 runs >= 600 (the two before 9:00: 269, 300);
every run reaching 10:00 had >= 595 there.

Per form, the runs on each build (newcomer runs; "before" = the runs on 6548a7ea and its equals: 8a9bca21's a1 runs
for Agumon, Dorumon and Guilmon, the v4 key runs for Veemon, 4.4's sample; other seeds than "after", so the columns
are no measurement of the change's effect, 4.6):

| Form | Before: H0 | Before: H0L | Before: other | After: H0 | After: H0L | After: other |
| --- | --- | --- | --- | --- | --- | --- |
| Agumon | 0/2 (M2: 1/20) | 2/9 | | 0/3 | 1/3 | (unchanged) |
| Dorumon | 0/2 (M2: 0/20) | 2/9 | K0L 10/10 | 0/3 | 2/3 | K0L 2/4 (2 TIME UP) |
| Veemon | 0/11 (median 15:42) | 7/15 | | 0/3 | 2/3 | (unchanged) |
| Guilmon | 0/8 (5 of 8 at 12:40-14:06, median 13:45) | 0/3 (M2: 7/20) | | 1/8 + 0/3 (1 of 8 at 12:40-14:06, median 18:38; 4.6) | 1/3 | |

(Guilmon's "after" H0 was first given as 0/8 from the screening's key, with x 0.85 in the finale too; its four runs
that reached 20:00 ran again on the final values in 4.6: 1/8, seed 104 cleared.)

Left open: the forms' kite, H1-H7 and K7L cells after the change are not measured (one H7 Dorumon run: TIME UP with
9 % left; Guilmon's K0 was 13 of 20 in M2 against a limit of 14 and now takes less until 20:00; 4.6 lists them); a
sample of six newcomer runs a form cannot tell 17 % from 33 %, so "similar" holds within this sample's resolution
only; the human Dorumon without gear still dies before the finale's damage matters (its ends cluster before 20:00 in
this sample).

### 4.6 The review of the per-form follow-up (20.11.2026, on cc800f07)

A review of 4.5 found ten points. Each was checked against the code, the run summaries and the statistics; all ten
hold. No factor changed, so no new balance sample: the code change keeps every default run (the hashes below), and
the bot runs of this step are those checks plus Guilmon's four screening runs on the final values.

| # | Finding | Fix |
| --- | --- | --- |
| 1 | The confirmation checked A1 only pooled; its cell limits (H0L at most 40 %, each form x loadout cell at most 50 %) were not applied, though eval_do3.py printed A1 missed (H0L 6 of 12, Dorumon's and Veemon's H0L 2 of 3) | A1 on every newcomer run equal to the defaults (below): pooled met, the H0L limit missed by its estimate, Veemon's cell at the limit, Dorumon's unresolved; no factor moved on three runs a cell, left for the user |
| 2 | "2 of 20 before, 6 of 24 after" read as the change's effect: other seeds, Fisher p = 0.26, two of the four more clears from forms whose factors did not change | 4.5 and the docs say what the samples show, with intervals; no before / after effect is claimed |
| 3 | The table changes every run of a form; Guilmon's K0 (M2 13 of 20 against 14), Dorumon's H7 / K7L, Guilmon's C1 / C3 are not measured, and the report left out the H7 run's TIME UP | the open cells below, with their last values and the direction; named in the report |
| 4 | `form_finale_taken=none` was not "all 1": an empty map fell back to `form_taken` in the finale (Veemon x 0.80, Guilmon x 0.85 there) | the columns stand alone (below) |
| 5 | Guilmon's "after" 0 of 8 and median 18:38 came from the screening's key, with x 0.85 in the finale too | its four runs that reached 20:00 ran again on the final values (below) |
| 6 | OVERFLOW_DIRECTOR 14 and SURVIVAL 8.2 gave M2's newcomer rates (about one in ten; with the start gear 19 %) as the current ones next to 4.5's | both name M2 as before the forms' factors and give the estimate below; SURVIVAL 14.2 too |
| 7 | The tests checked only a form named in both maps | director test (2b): the default table for the four forms before 9:00, from 9:00 and in the finale, every form named a Rookie, each column alone |
| 8 | "a skilled one no more surely than a new one" stood as a result (K0L 2 of 4 on seeds 101-104 against H0L 2 of 3 on 141-143) | said as the intent, with the intervals |
| 9 | 13:44 for 13:45 (the mean of 13:25 and 14:06); the bot time (38 minutes of wall-clock time, 109 of summed process time); the Sim Bits median 1,506, not 1,510 | corrected; both times given |
| 10 | 4.4 / 4.5 repeated the user's file (balance, earned total, which stats are full) in a public repository | "a copy of a real economy-1 profile (four stats full)", no balances (3.5, 3.8, 4.2, SURVIVAL 8.5 too); the round's reason (one run paid 22,561) stays |

**The three columns (finding 4).** `OverflowDirector::form_taken_factor` (static): before the finale `form_taken`
from `form_taken_from` on, from the finale's entry `form_finale_taken` for every form; a form not named in a column
takes x 1 there. The default `form_finale_taken` now names Veemon (0.80) and Dorumon (0.75); Agumon and Guilmon take
x 1 in the finale by absence. So `form_taken=none` is x 1 from 9:00 until 20:00, `form_finale_taken=none` x 1 in the
finale, `form_finale=none` x 1 on LordKnightmon's hits, and the table in SURVIVAL 4.8 is the three maps as they
are. A key set that wants a form's `form_taken` in the finale too names it in both keys (4.3's "from 20:00" rows
and the d8 screening ran before this change; on today's build they would need `form_finale_taken` as well).

Every default run is the same run on the new build: the newcomer runs with the start gear of Veemon, Guilmon and
Dorumon on seed 141 (all three reach the finale: Veemon's x 0.80 there now an entry, Guilmon's x 1 by absence,
Dorumon's x 0.75) gave 4.5's hashes 82c95e2a48a41cb2, 7fa48ddcebc545ed and a1b85543f109f58c, the S0 keys (all three
columns `none`) 52e34d6ed1cbaebd and c47b55c29e20d031.

**Guilmon's screening runs on the final values (finding 5).** The four of seeds 101-106 / 131-132 that reached 20:00
under the screening's key (x 0.85 in the finale too) ran again on the new build (x 1 in the finale): seed 102
defeated at 20:06 (was 20:06), 103 at 21:58 (22:09), 105 at 20:21 (20:23), and 104 cleared at 21:19 (defeated at
21:56 with x 0.85): more damage taken in the finale and still a clear (the run diverges from 20:00 on). With the four
that ended before 20:00 (the same on both): 1 of 8 cleared, median end 18:38, 1 of 8 at 12:40-14:06, 4 of 8 reached
20:00. 4.5's "0 of 8" had been derived from the screening, not measured, and was wrong.

**A1 on every equal run (finding 1).** A seed set counts when every run of it ran on values equal to the final
defaults: Agumon's are unchanged since 8a9bca21 (a1 runs), Veemon's 0.80 / 1.8 since the v4 keys (6548a7ea's
default), Dorumon's and Guilmon's only on the final values; a set from an older build counts only when all its runs
ended before the change (none for Dorumon; Guilmon's screening seeds with the rerun). No set is cut by its outcome.
`build/do/pool_np.py`; Wilson 95 % intervals:

| Cell | Clears | Wilson 95 % | Seeds |
| --- | --- | --- | --- |
| H0L Agumon | 3/12 (25 %) | 9-53 % | 101-106 (a1), 131-133 (4.4), 141-143 (4.5) |
| H0L Dorumon | 2/3 (67 %) | 21-94 % | 141-143 |
| H0L Veemon | 9/18 (50 %) | 29-71 % | 101-112 (v4 keys), 131-133, 141-143 |
| H0L Guilmon | 1/3 (33 %) | 6-79 % | 141-143 |
| H0 Agumon | 0/5 | 0-43 % | 131-132, 141-143 |
| H0 Dorumon | 0/3 | 0-56 % | 141-143 |
| H0 Veemon | 0/14 | 0-22 % | 101-109 (v4 keys), 131-132, 141-143 |
| H0 Guilmon | 1/11 (9 %) | 2-38 % | 101-106, 131-132 (the screening; 102-105 again), 141-143 |
| H0L / H0 pooled | 15/36 (42 %) / 1/33 (3 %) | 27-58 % / 1-15 % | |

- A1 pooled: about 23 % with the eight cells weighted alike (3.4's design, 20 runs a cell), met.
- H0L at most 40 %: 15 of 36 (42 %, 27-58 %), over the limit by its estimate, not resolved by the sample.
- Each cell at most 50 %: Veemon's H0L 9 of 18 at the limit; Dorumon's 2 of 3 over it on three runs (21-94 %),
  not resolved; the H0 cells 0-9 % (one clear in 33 runs: Guilmon seed 104).
- Per form (H0 and H0L alike): Agumon 12 %, Dorumon 33 %, Veemon 25 %, Guilmon 21 %. "Similar" holds within these
  samples' resolution only (one H0L run of Dorumon or Guilmon is 17 points of its form's rate).

What a real newcomer meets: the start gear is free from run 1 (3.5, decision 4), so one who equips it plays H0L and
clears about four runs in ten by this estimate, one who does not almost never; the pooled 10-30 % is the mean of the
two. Not changed here: the levers that would take H0L under 40 % (Veemon's x 1.8 or Dorumon's x 1.2 on the finale,
or their finale taken factors) move B2 / B3 for those forms (Veemon's full stats cleared too rarely in the review of
revision 2) and need about twelve H0L runs a form to tell 30 % from 50 %: the user's decision.

**The cells the table changes without a measurement (finding 3).** The factors hold for every run of a form, not only
the newcomer's; after the change only H0 / H0L (seeds 141-143) and the kite Dorumon with the start gear (K0L 101-104)
were measured. Open, with the last values and the direction:

- Guilmon K0 (B4: each form at most 70 %): M2 13 of 20 at x 1 throughout. 6 of its 7 defeats came in the finale
  (22:40-23:57), where Guilmon still takes x 1, one at 11:30; x 0.85 from 9:00 to 20:00 brings it into the finale
  with more HP left, so 14 or more of 20 is possible.
- Dorumon H7 (B2: each form at least 40 %) and K7L (B4: each form at least 70 %): their last measurement is M2 at x 1
  / x 1 (8 of 10; 9 of 10 and one TIME UP); x 1.6 (8a9bca21) was never measured on them. Against M2 Dorumon's finale
  is easier now (x 0.75 taken, x 1.2 on its hits), but it is close to the clock: the one H7 run on the final values
  (seed 101, E2) ended TIME UP with LordKnightmon 9 % left (M2 cleared this seed at 24:31), and the kite Dorumon
  with the start gear hit the clock in 2 of 4 runs (2 % and 15 % left). Against the x 1.6 of 4.3-4.5 these cells
  lose a quarter of their finale damage; how many more runs end in TIME UP is not measured.
- C1 / C3 (from 10:00 not easy, the user's complaint): Guilmon takes 15 % less from 9:00 to 20:00 in every
  configuration. M2's Guilmon values times 0.85 (an estimate; the run is not linear): C1 H0 1.07 -> about 0.91,
  H0L 0.84 -> 0.71, K0 0.67 -> 0.57, H7 0.63 -> 0.54, all above their limits; C3 for H7 was at its 5 % limit in M2
  (Guilmon 5 %) and may fall under it. Measured on the newcomer sample (141-143, all forms): C1 met (H0 0.97, H0L
  0.78), C3 for H0L 14 % against 15 % (already under it on 4.4's sample before the change), C2 missed as in M2.
- Agumon and Veemon: no change.

**The checks (on the new build).** Release with the tests and the dev build (`DW4_ONLINE_DEV`) build at -j4; ctest 81
of 81 (the director test with (2b)); det.sh twice: 4004f056 / 396cb219 (both runs of each); the hashes above. Bot time
of this step: 9 runs, 5 minutes of wall-clock time at three processes (15 minutes of process time). The whole
follow-up (4.5 and 4.6): 75 runs, 43 minutes of wall-clock time, 124 minutes of process time summed over the runs
(the stage's "about 45 minutes" held as wall-clock time, not as process time).

**Left for the user.** (1) A1's start-gear cell: keep about four in ten with the free start gear (the pooled 10-30 %
is met), or first measure H0L for Dorumon and Guilmon on twelve more seeds each (about 13 minutes at three processes)
and then lower Veemon's or Dorumon's finale factor. (2) The open cells above: Guilmon K0 seeds 1-20 and Dorumon H7 /
K7L 101-110 (40 runs, about 30 minutes at three processes).
