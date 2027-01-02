// Save state files: the stage snapshot (StageSnapshot) as bytes.
#include "dw4/engine/engine.hpp"
#include "dw4/engine/bridge_flags.hpp"
#include "dw4/engine/difficulty.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/online_membership.hpp"
#include "dw4/engine/state_archive.hpp"
#include "playable_forms.hpp"

namespace dw4 {

void serialize(engine::StateArchive& a, PadStick& v) {
    a.io(v.x);
    a.io(v.y);
}
void serialize(engine::StateArchive& a, PadMaskState& v) {
    a.io(v.held);
    a.io(v.previous);
    a.io(v.trigger);
    a.io(v.repeat);
    a.io(v.repeat_countdown);
}
void serialize(engine::StateArchive& a, PadState& v) {
    a.io(v.connected);
    a.io(v.left);
    a.io(v.right);
    a.io(v.left_directions);
    a.io(v.right_directions);
    a.io(v.buttons);
}
void serialize(engine::StateArchive& a, PadSample& v) {
    a.io(v.connected);
    a.io(v.left);
    a.io(v.right);
    a.io(v.buttons);
}
void serialize(engine::StateArchive& a, ConsoleReset& v) { v.serialize(a); }

} // namespace dw4

namespace dw4::engine {

void serialize(StateArchive& a, ItemDevice& v) {
    a.io(v.type);
    a.io(v.record);
    // Keep the original one-byte layout, including for large carries. Only
    // snapshots from 47 and their tick state / online carry use the second flag.
    std::uint8_t flags = std::uint8_t((v.flag ? 1 : 0) | (v.favorite && a.at_least(47) ? 2 : 0));
    a.io(flags);
    if (a.reading()) {
        v.flag = (flags & 1) != 0;
        v.favorite = a.at_least(47) && (flags & 2) != 0;
    }
    a.io(v.rank);
    a.io(v.value);
}
void serialize(StateArchive& a, GameSystem::Stats& v) {
    a.io(v.ready);
    a.io(v.level);
    a.io(v.species);
    a.io(v.tsuyosa);
    a.io(v.mamori);
    a.io(v.kashikosa);
    a.io(v.seishin);
    a.io(v.subayasa);
    a.io(v.meichuritsu);
    a.io(v.chimeiritsu);
    a.io(v.mahiritsu);
    a.io(v.attack_delay);
    a.io(v.attack_zokusei);
    a.io(v.resist);
    a.io(v.kaihiritsu);
    a.io(v.bougyoritsu);
    a.io(v.mahiteikou);
    a.io(v.dokuteikou);
    a.io(v.exp);
    a.io(v.next_exp);
    a.io(v.exp_rate);
    a.io(v.bit_rate);
    a.io(v.luck_rate);
    a.io(v.hp_drain);
    a.io(v.mp_drain);
    a.io(v.weapon_record);
    a.io(v.weapon_skill_no);
    a.io(v.skill);
    a.io(v.weapon_model);
    // 48 (0.3.0, the level sync): the cap the values above belong to and the
    // maxima without it; an older state has none (the maxima: PlayerSlot).
    if (a.at_least(48)) {
        a.io(v.level_cap);
        a.io(v.grade_cap);
        a.io(v.real_max_hp);
        a.io(v.real_max_mp);
        for (const int cap : {v.level_cap, v.grade_cap})
            if (cap < 0 || cap > GuestLevel::max_level) throw std::runtime_error("invalid level cap of a player");
    } else if (a.reading()) {
        v.level_cap = v.grade_cap = 0;
    }
}
void serialize(StateArchive& a, GameSystem::PlayerSlot::Disk& v) {
    a.io(v.record);
    a.io(v.count);
}
static void serialize_slot(StateArchive& a, GameSystem::PlayerSlot& v, bool online) {
    a.io(v.joined);
    a.io(v.unique);
    a.io(v.name);
    a.io(v.digimon);
    a.io(v.weapons);
    a.io(v.hp);
    a.io(v.max_hp);
    a.io(v.mp);
    a.io(v.max_mp);
    a.io(v.stats);
    a.io(v.devices);
    a.io(v.bank_devices);
    a.io(v.disks);
    a.io(v.bits);
    a.io(v.bank_bits);
    a.io(v.xdata);
    a.io(v.upcnt);
    a.io(v.updata);
    a.io(v.downdata);
    a.io(v.power_socket);
    a.io(v.power_pocket);
    a.io(v.main_slot);
    a.io(v.main_pocket);
    a.io(v.sub_slot);
    a.io(v.wazalist);
    a.io(v.base_isuse);
    // The original rows are shared with network carries and every earlier
    // snapshot. Extended layouts store the additional rows separately.
    auto original_rows = [&](auto& rows) {
        for (std::size_t i = 0; i < extra_forms::first; ++i) a.io(rows[i]);
    };
    original_rows(v.base_level);
    original_rows(v.base_exp);
    original_rows(v.base_skill);
    original_rows(v.base_upcnt);
    a.io(v.cards);
    a.io(v.base_flags);
    a.io(v.base_flag_folder);
    a.io(v.base_counters);
    // 45 (0.2.6, the loot boxes): the boxes opened; a 43 / 44 state has none.
    if (a.at_least(45)) a.io(v.boxes_opened);
    else if (a.reading()) v.boxes_opened = 0;
    // 48 (0.3.0, the level sync): the techniques without a cap; an older
    // state has no cap, so its values are the own ones.
    if (a.at_least(48)) {
        a.io(v.real_wazalist);
    } else if (a.reading()) {
        v.real_wazalist = v.wazalist;
        v.stats.real_max_hp = v.max_hp;
        v.stats.real_max_mp = v.max_mp;
    }
    if (a.at_least(49)) {
        a.io(v.hp_rest);
        a.io(v.mp_rest);
        a.io(v.stowed_bits);
        a.io(v.stow_if_redirected);
        // Layout 49 also serves offline and LAN saves. Keep the same
        // width on the wire, but never send or accept local gear choices.
        const auto gear_fields = [&](bool& enabled, gear::FormSets& sets) {
            a.io(enabled);
            for (auto& set : sets)
                for (auto& piece : set) {
                    a.io(piece.word);
                    a.io(piece.ordinal);
                }
        };
        if (online) {
            bool unused = false;
            gear::FormSets blank{};
            gear_fields(unused, blank);
            if (a.reading()) v.clear_form_sets();
        } else gear_fields(v.form_sets_on, v.form_sets);
    } else if (a.reading()) {
        v.hp_rest = v.mp_rest = 0;
        v.stowed_bits = 0;
        v.stow_if_redirected = false;
        v.clear_form_sets();
    }
}
void serialize(StateArchive& a, GameSystem::BitChip& v) {
    a.io(v.stage);
    a.io(v.position);
    a.io(v.bits);
    a.io(v.exp);
    a.io(v.digimon);
}
void serialize(StateArchive& a, Cheats& v) {
    a.io(v.god);
    a.io(v.infinite_mp);
    a.io(v.one_hit);
    a.io(v.exp_rate);
    a.io(v.damage_dealt);
    a.io(v.damage_taken);
    if (a.at_least(50)) {
        a.io(v.randomizer.seed);
        a.io(v.randomizer.rules);
        a.io(v.randomizer.options);
        if (!v.randomizer.valid()) throw std::runtime_error("unsupported randomizer in save state");
        a.io(v.fast_loading);
    } else {
        // The previous layouts repeated the same seed when loot was on.
        // Keep the old table shuffle and the exact entrance rule of the save.
        if (!a.reading() && v.randomizer.rules > randomizer::kRulesFree)
            throw std::runtime_error("cannot write new randomizer rules in an older save state");
        std::uint32_t drop_seed = v.randomizer.drops() ? v.randomizer.seed : 0;
        std::uint32_t seed = v.randomizer.seed;
        auto enemies = std::uint8_t(v.randomizer.enemies()), zones = std::uint8_t(v.randomizer.zones());
        a.io(drop_seed);
        a.io(v.fast_loading);
        a.io(seed);
        a.io(enemies);
        a.io(zones);
        if (a.reading()) {
            if ((drop_seed && seed && drop_seed != seed) || enemies > 2 || zones > 2)
                throw std::runtime_error("invalid legacy randomizer in save state");
            v.randomizer = randomizer::legacy_run(seed ? seed : drop_seed, drop_seed != 0, seed ? enemies : 0, seed ? zones : 0);
        }
    }
    // 49 (0.4.0): the play rules; an older state was played with the original's.
    if (a.at_least(49)) a.io(v.play_rules);
    else if (a.reading()) v.play_rules = 0;
}

void serialize(StateArchive& a, OnlineRules& v) {
    a.io(v.enabled);
    a.io(v.player_cameras);
    a.io(v.leash_off);
    a.io(v.scoped_scenes);
    a.io(v.near_share);
    a.io(v.present);
    a.io(v.leaving);
    a.io(v.boss_lock);
    // (OnlineRules::staff is not here: the snapshot writes it after its
    // version 45 point, the tick state after these fields; a barrier's rules
    // never hold it, a carry holds none: 026_SECURITY_carry.md.)
}
// Two independent four-player masks share the existing permissions byte.
// The low nibble remains byte-for-byte identical for original sessions.
void serialize_permissions(StateArchive& a, OnlineRules& v) {
    auto masks = std::uint8_t((v.equip_any & 15u) | (v.kuzuhamon << 4));
    a.io(masks);
    if (a.reading()) {
        v.equip_any = masks & 15u;
        v.kuzuhamon = masks >> 4;
    }
}
void serialize(StateArchive& a, BonusRates& v) {
    a.io(v.exp);
    a.io(v.bits);
    a.io(v.drop);
    if (a.at_least(48)) {
        a.io(v.xdata);
        a.io(v.color);
        a.io(v.mods);
        a.io(v.mods_min);
        a.io(v.party);
        a.io(v.boss);
        a.io(v.flags);
    } else { // 47 had one chance more: blue weapons, bound to the level
        std::uint16_t blue = v.color[0];
        a.io(blue);
        if (a.reading()) {
            v = {v.exp, v.bits, v.drop};
            v.color[0] = blue;
            v.flags = blue ? BonusRates::weapons | BonusRates::level_bound : 0;
        }
    }
    if (!v.valid()) throw std::runtime_error("invalid online bonus rates");
}
// 0.3.0 (the level sync's order; snapshot 48, tick layout 4).
void serialize(StateArchive& a, GuestLevel& v) {
    a.io(v.cap);
    a.io(v.grade);
    a.io(v.host);
    a.io(v.flags);
    if (!v.valid()) throw std::runtime_error("invalid level sync order");
}
// 0.2.6 (GM tools): the staff state (snapshot 45, tick state 45003).
void serialize(StateArchive& a, StaffOp& v) {
    a.io(v.id);
    a.io(v.slot);
    a.io(v.op);
    a.io(v.a);
    a.io(v.b);
    a.io(v.c);
    a.io(v.d);
    a.io(v.waited);
}
void serialize(StateArchive& a, StaffDone& v) {
    a.io(v.id);
    a.io(v.op);
    a.io(v.result);
    a.io(v.where);
    a.io(v.value);
}
void serialize(StateArchive& a, StaffState& v) {
    a.io(v.one_hit);
    auto hp = v.hp_switches();
    a.io(hp);
    if (a.reading()) {
        v.god = hp & 15;
        v.auto_revive = hp >> 4;
    }
    a.io(v.pending);
    a.io(v.done);
    if (a.reading()) {
        for (const auto& op : v.pending)
            if (op.slot > 3) throw std::runtime_error("staff op of a slot above 3");
        for (const auto& ring : v.done)
            if (ring.size() > kStaffRing) throw std::runtime_error("staff ring too long");
    }
}
void serialize(StateArchive& a, PersonalSession& v) {
    a.io(v.gate_stage_name);
    a.io(v.gate_stage_no);
    a.io(v.flags);
}
// Reuse version 50's reserved block, keeping every ordinary snapshot and tick
// byte identical. The older reader already rejects a non-empty extension.
void timed::archive(StateArchive& a, State& run) {
    if (!a.at_least(50)) {
        if (!a.reading() && run.phase != Phase::idle) throw std::runtime_error(kNewerState);
        if (a.reading()) run = {};
        return;
    }
    const auto fields = [](StateArchive& s, State& r) {
        std::uint8_t version = 1;
        s.io(version);
        if (version != 1) throw std::runtime_error(kNewerState);
        auto& k = r.rules;
        s.io(k.kind); s.io(k.course); s.io(k.difficulty); s.io(k.cap); s.io(k.players);
        s.io(k.id); s.io(k.week); s.io(k.seed); s.io(k.enemies);
        s.io(r.phase); s.io(r.index); s.io(r.won); s.io(r.fallen);
        s.io(r.falls); s.io(r.wait); s.io(r.ticks); s.io(r.leave);
        s.io(r.invalid); s.io(r.cleared); s.io(r.placed); s.io(r.defeats);
        if (!k.valid() || r.phase <= Phase::idle || r.phase > Phase::summary ||
            r.index >= k.visits() || r.won > k.visits() || r.defeats > 3 ||
            (k.kind == Kind::weekly && (r.index != 0 || r.won > 1)) ||
            (r.phase == Phase::rest && (!r.finals() || r.won >= k.visits())) ||
            (r.phase == Phase::fight && r.won != r.index))
            throw std::runtime_error("invalid challenge state");
        if (!k.id && r.active()) {
            auto& h = s.reading() ? r.home.emplace() : r.home.value();
            s.io(h.flags); s.io(h.counters); s.io(h.folder);
            s.io(h.capsules); s.io(h.personal); s.io(h.gate);
            s.io(h.point); s.io(h.difficulty);
            if (h.difficulty != k.difficulty) throw std::runtime_error("invalid challenge home");
        }
    };
    std::vector<std::uint8_t> bytes;
    if (!a.reading() && run.phase != Phase::idle) {
        StateArchive out(bytes);
        out.canonical_floats(true);
        fields(out, run);
    }
    auto length = std::uint32_t(bytes.size());
    a.io(length);
    if (length > 65536) throw std::runtime_error(kNewerState);
    if (a.reading()) bytes.resize(length);
    for (auto& b : bytes) a.io(b);
    if (a.reading()) {
        State incoming;
        if (length) {
            StateArchive in{std::span<const std::uint8_t>(bytes)};
            fields(in, incoming);
            if (!in.at_end()) throw std::runtime_error(kNewerState);
        }
        run = std::move(incoming);
    }
}

void serialize(StateArchive& a, DungeonState& v) {
    a.io(v.number);
    a.io(v.flags);
    a.io(v.gate_stage_name);
    a.io(v.gate_stage_no);
}

namespace {
// 46 (0.2.8, protocol 56): relay equipment permissions, D-pad weapon cycling and solo START pause.
// 47 (0.2.9, protocol 57): online bonus rates. Earlier snapshots start at the original rates.
// 48 (0.3.0, protocol 59): the event rates have X-Data, five colours, Mods, a party's EXP and the boss weapon;
// the level sync's order, and per player slot its cap, own maxima and own technique list (an older state: none, the slot's own).
// 49 (0.4.0, protocol 63): the play rules (Cheats::play_rules; an older state: 0, the original's).
// 50 (0.5.0): one versioned run and a reserved length for a timed run.
// 52: Ultimate boss and rare enemy battle state.
// 51: a borrowed enemy in an Undead Yard wave now advances the quest counters.
constexpr std::uint32_t kSnapshotVersion = 52; // 45 (release 0.2.6, int-026 step I-2, online protocol 55): the number pinned before the lanes append to it (the GM tools' staff state and applied-op ring, docs/SEAMLESS.md 6.3 "Round 026"); every field from 45 on is read only by version (serialize_snapshot), so a version 44 state still loads; the first field: the GM tools' staff state (OnlineRules::staff, a 44 state reads it empty); the loot boxes (FUSION_LOOTBOX): every player slot ends with boxes_opened (record bytes 1-3; read by the archive's version, a 44 state reads 0) and the snapshot with classic_keeper after the staff state (a 44 state reads true: its recorded presses met the Appraisal Keeper's old list, D14); 44 (round I1b's integration): the snapshot keeps ActionManager's minimum of the random WAITCHECKs (80535A60, StageSnapshot::random_wait_min), a global of the original that a stage load keeps: a restored engine (a save state, a classic join, a fallback) had 0 where the others had the stage's 120 (fix-019's S22b statehash_mismatch); appended after the personal values, so a version 43 state still loads (with 0, as it restored before); 43 (round S1 of the seamless online co-op): the GameSystem bytes keep direct_start (a direct start's players load their weapon packages at GENERATE) and text_call (TXTgetCallNo survives stage loads), which only an in-process restore had copied, so a state through a file or the network now replays like one in memory (the r51net spike's "differs from frame 2001"); the snapshot keeps the online rules of the visit and the present slots' personal session values (OnlineRules, PersonalSession: all off offline); the canonical form for hashes writes 0 for the streams' decoding position (frames_read, audio only); 42 (round 48, the first phase of the online / PC feature package joined: one plain save file per slot, GC save import, Discord Rich Presence, name tags, local achievements, the randomizer): the cheats carry the randomizer's master seed and its enemy and loading zone shuffle modes (Cheats::rand_seed / rand_enemies / rand_zones; the item drops take the master seed as their drop seed, so an old drop seed keeps its results); a generator whose wave starts again spawns from its first point again (GeneraterManager::update sets the RAM's point to 0 with its work: _genePoint lives in the beGeneraterInfoWork, round 47's 1:1 finding); the engine's observe-only port events, the achievement tracker and the name tags stay out of the snapshot and the fingerprint; 41 (round 46, motion and load model parts A and B joined): motion: an ACTION combiner state keeps the original's clock (igAnimationState speed +0x38 and base +0x40, time = ((t >> 18) * speed) << 18 + base, 801D3628); a MOTIONSET state not evaluated yet starts again at every combiner update (801CFFB4 0x801D00D0..0x801D0164: time 0 and the fade start at that update) until the traversal's evaluation (801D0C14) or the motion phase's update (802F0EB0) marks it evaluated, so a clip set while its actor is culled or before the stage's first picture starts (and its fade and WAITCHECK 'M' count) from the actor's first traversal; MOTIONSET's 'S' in field 3 freezes the combiner's first state (letter 1, 0x802F12C0) or the new clip (letter 2, 0x802F1370) at speed 0 and the motion phase gives the last state the node clock's scale again (0x802F108C), so n_leomon's KYRO01 (staggf03) and f_apocaly's ACTN05 (stagBS01) hold their first picture; WAITCHECK 'M' compares the state time unsigned (0x802F03A8); load model part A: the CRI pass of the next retrace follows the managers (Engine::update_managers, also in a restore), no stream is held for a later pass (CriStreams::Handle::hold removed), the decoder and the ARAM renderer stop at the rings' ends (80290520 / 80293E5C / 802A6DF8) and a handle keeps the samples moved before its ARAM ring's last reset (CriStreams::Handle::aram_base, in the sound state after reclaimed); load model part B: the loading thread works on each chunk as the original does with its content (Engine loader_work, the steps of igIGBFile::readFile 800528DC) on the grid of its sleeps between looks at the stream (802A9DC4), the loader's chunk statistics (chunk_extra / LoaderCost) are gone, the state 5 and start.lua updates refitted (nothing of it is in the snapshot: a restore replays the load) (replays differ); 40 (round 44, timing, logic and audio joined): NEXTSTAGE's frame is followed by the application loop's module reload (80021944 -> 8028A87C: every module's reset at its start - Engine::reset_modules, so the sound's effect, stage banks and loops end with its first field - then every info deleted) before the next update: its whole fields run no update and keep the picture, the update after it samples the world clock late by the rest of a field (StageSnapshot::clock_lateness) and asks for the descriptor at once, the reload's length growing with the stage's beDBManagerInfo objects, other memory blocks and other objects (Engine::loader_teardown_cost, fitted to 16 Dolphin reloads; the old teardown update was a field longer, so every descriptor read came a field late; StageSnapshot::loader_teardown is now the reload's length; a restore runs the module resets in begin_stage_load); a movie's frames start on time again once the codec has taken the last but one picture (a skip in the last frames: NEXTSTAGE in the next update); a transform recorder keeps the original's _m, the modelview stack top times the traversal's inverse view (801DE9C0; the pushes through 80128690 from the camera's view, the inverse 8012A92C), so MOVERL JOINT followers and their riders take the original's rounding; the model turn basis 801292D4 calls the MSL sin / cos (dw4/msl_math.hpp); Engine::step and Engine::restore run the messenger's pass before the stage loader (8028B7B0's module order: 80304C58, then 802F8A64), so the stage scripts' and the loader's sends and posts follow the pass; the CTRLITEM folders go through the messenger (GAMERAM CTRLITEM, the answer read from the current message object); a stream that a delivery of the messenger's pass or the stage loader's scripts (start.lua / first.lua) start ahead of the step's CRI server pass waits for the next field's pass (the original's ADXT / file server threads run at the retrace before the frame): its first read, PLAYING and ISREADY a field later (joined: the step runs the module reload's covered fields, then the pads, the clock, beSystem's stage change, the camera viewer, the messenger, the loader, the CRI pass, the demo and the managers; stag0203's start.lua and posted streams read on Dolphin's fields); the SNDF tick moves the command ring's messages into the MIDI ring behind the events the last tick's pass left there and drains it; a request's track pass during the drain (803C5734) plays in the same tick, the tick's own pass after the drain (803C3820) leaves its notes for the next tick (803C37A8..803C381C): the second note of 0xA9010A00 starts one AX frame later and GETSTATUS reports no voice in between; three players' camera centre divides by 3 (fdivs 0x802F2CFC / 0x802F45DC), bit capsules update only while _isOnCtrl (80309168) and run end_g_000bcaps.lua on every update without a player (0x8034ED10) (replays differ); 39: the movie's 38 joined with main's 38 (r42resid; both below): SoundManager::server_tick runs every field's CRI server pass once on the field's VI time - in a frame that updates after the stage loader's update (Engine::step, Engine::restore), in a field a movie frame covers from update_held after the open's check (the open sees the pass before it) - and update_driver keeps the SNDF's AX frames and the entries' fades; while PADINPUT is disabled the readers get the never updated fifth pad (no input, not connected; 80312138) (replays differ); 38 (movie): the movie's 37 joined with the audio's 37 (both below): the fields a movie frame covers run only the CRI server pass and the SNDF's AX frames on their retrace's VI time (the entries' fades stay with the frame's update), the movie's sound plays through the AX mix at the DSP rate from the first AX frame at or after Sofdec's unpause (803E38C4, no AUX sends); a skip or the teardown (802AF560) leaves the picture the codec took last on the screen; the beMovieInfoData search ends at the list's first empty or foreign entry (8031EE8C: nothing plays) and the beMovie update returns there too (8031EC10: no end script), and PLAY keeps the name only once the movie layer answered and the movie has its scene (0x8031F308 after LAYERCTL GETLAYERNODE, 80305A28: otherwise no skip and no end script), so a file the codec cannot open plays nothing and leaves no name (802AEC7C); the movie reader's header read ends on its own reader after a close (header_stopping; replays differ); 38 (resid): HITWALL normalizes the step direction with two fused multiply-adds (802FDA0C: dx * dx fused onto 0, dz * dz fused onto that), the wall and floor ray tests round like 801238E8 (face normal from 8012CB74's fused cross product, fused dot products, hit point fused) and CHECKWALL moves the position with fused multiply-adds (0x802FF194 / 0x802FF680, lateral ends 0x802FF23C): wall slides follow the original bit for bit, the soft reset reads the shared message object's kept first bool when SUBWND ISRUN finds no status window (80347BB4 0x80347DA4 / 0x80347E54: stag0203 keeps a model's ISCOMEND 1 and the reset waits for good on a black picture; stag0001 returns to the title); the camera path, the player input's wanted heading and the wall / floor rays compute like the Gekko (fused multiply-adds rounded once to single, frsqrte + Newton square roots, the DOL's MSL sin / cos / atan2 / asin / acos: 80128774, 8012947C / 80129134, 8012A860, 8012A92C + 8012D434 at 8034C65C, CHECKWALL's side axis through the Euler (0, pi/2, 0) matrix and its cos(acos()) push ratio, the hit distance 801F63BC, CHECKWALLFULL's turn matrix), moving collision children are tested in their vertex space (801F6050: the segment through the inverse, the hit back through the matrix), beMessenger's message objects swap at every post commit (803061BC) and delivery (80304C58) so the soft reset's unchecked bools[0] reads the object the last post or delivery left current (the port's own sends touch none), the stage loader's SOUND SEARCH / MAKEBINLIST / ISDONETRANS and DMgetCount's SUBWND ISRUN go through the messenger, the CRI servers run after the stage loader's update and before the messenger, the demo and the managers (a stream's PLAYING and SOUND ISALLREADY on the original's frame), and STAGECTL PADINPUT only changes what the pad getter 80312138 hands out (an ENABLE from the frame's demo counts for the managers after it, the pads keep their history), and a ride carries its model through 8012A92C (in place) and the paired-single 80128690 like 8030CEB0 (replays differ) (main had moved to 37 meanwhile); 37 (movie): a movie plays at 30 Hz like the original (Sofdec's open waits for the file's first ten sectors inside the MOVIE PLAY frame, every later frame waits a retrace in the codec update 802AE8B8; Engine::hold_update covers those fields), the player's start, pictures and PLAYEND follow its server passes and its stream reads the disc (CriStreams movie_*), the frames start late while Sofdec decodes (StageSnapshot::clock_lateness), so the movie, its end script and the following stage load come on the original's fields, the stage snapshot keeps the movie reader's state (a read still on the drive after the teardown); STAGECTL PADINPUT DISABLE redirects the pad readers to the never updated fifth pad (80312138) while the four slots take the controllers every frame (a press read in the frame of the ENABLE counts, a button held across it gives no trigger); the reset button's 40 ms (OSGetResetButtonState) count fields, also the covered ones (ConsoleReset); a MOVIE PLAY after the end script cleared the beMovie name is taken (replays differ); 37 (audio): a stream entry keeps the type of the sound started last (entry +32), so SOUND ONFREEZE / OFFREEZE (802F68D0) reach a restored type 4 ADX sound effect; the SNDF's track waits are whole milliseconds per tick and a pass ends after any event with a delta (803C325C / 803C49F4; a restore still starts with a free SNDF); 36: the SFP sound effects take the Cri's 48 sfp entries (802F56B0 priority eviction, freed by 802F53B8 / 8031D0F0 once the SNDF reports the sequence gone; a full pool plays nothing, play id 0) and a model of the SNDF ticked per AX frame in game time (voice records, AX voice pool); SOUND ONFREEZE / OFFREEZE (802F68D0) silence and restore running type 4 sounds; a restore starts with a free sfp pool and SNDF (their state is not kept: audio only, the play ids follow the kept Cri serial); 35: model sound cues are sound subcommands (MODELCTRL SETSOUND 8030DE1C: queued, started by the model's next subcommand pass 80310754 after the system step: a sound an action outside the model's own update cues starts a frame later, a delay of d frames d - 1 passes after an own-update start), a type 4 sound fades over 10 frames at the model's next sequence start or REMOVE (803106C0 VOLUMECTL DOWN) instead of stopping at its next action, every SFP request takes a new entry (the AUX A reverb of the same round, AXFX ReverbStd from 803BF698, renders audio only and adds no state); the opening movie's sound starts 29 and its pictures 37 fields after MOVIE PLAY (Sofdec's prep, 803E3D1C / 803E38C4), so the movie ends 37 fields later (replays differ); 34: GETBONEMATRIX answers only while the action runs (802F18A4, RAM +0x14): bone followers keep their last matrix after NDSP (replays differ); 33: ParticleCtrl effects end when the world time minus their timer's _timeBias reaches the lifetime (80312268, no ONFREEZE exception: effects started out of view stop at the next update), GETBONEMATRIX reads the last traversal's bone matrices (802F18A4: bone followers a frame behind, still while their actor is culled) (replays differ); 32: the frustum cull of the stage camera's traversal (igFrustCullTraversal 801E9AB4): actors out of view skip their combiner evaluation, recorders / LOD caches / NodeAnim clocks below a culled bound keep their values, ParticleTimer clocks advance only when visited (the lifetime test followed in 33) (replays differ); 31: script messages with a delay argument are always posted (delay 0 arrives at the next frame's messenger pass, 803061BC), a pass delivers at most the record pool's count, SUBWND programs and the soft reset pause the messenger (80304FA8) (replays differ); 30: the quick panels' cursor reads the C-stick and the D-pad (8034A24C), not the main stick, and live input keeps main stick, D-pad and C-stick apart (replays of panel use while walking differ); 29: the CRI handles keep the samples moved before the voices' switch-on (played_base) instead of a played-before count, the DSP's progress counts whole AX frames, a pause drops the ARAM ring, the loading thread's object costs are kept in milli-fields (stream refills and stage loads differ, replays differ); 28: the console reset (the controllers' B+X+START over 3 s press the reset button, beSystem 80316258 reboots, ConsoleReset) is kept with the stage snapshot, the reset button is off during memory card work (beSystem +0x5F) and STAGECTL's soft reset in the call shop's card work and after the character select's START (+0x63); GAMEDATAINIT of slot 0 (title, new game, called box of player 1; 8036CE1C) rebuilds every common variable (NINZU, DIFFICULTY, CAMERAMODE, LIGHTMODE, FLAG, FLAGFOLDER, COUNTER, BKCHIP*, GATESTAGE*) and SAVECTRL clears BKCHIPSTAGE of the players who left (0x80378F68): no bit capsule of an earlier game in a new one, replays after a title or a call-shop change differ; 27: the cheats keep the PC fast loading option (Cheats::fast_loading: a load without the simulated disc and loading-thread time, ADX reads that end at the next driver tick), a stage load latches it (replays of a fast-loading session differ); 26: GATESTAGENAME is unset (nil from SYSgetGateStageName) until SYSsetGateStage or the gate disk sets it and again after GAMEDATAINIT of slot 0 (8036CE1C), so stagML11 start.lua sets GateOff and the lobby exit powers off (replays of the lobby differ); 25: a hit script runs only while a non-player shooter still answers GETRECNO (generated), 8030E778 (replays differ); 24: SQ_ERAS keeps the queued effects and hitboxes until REMOVE (803108A0 at 0x8030DC68), so a delay-0 effect queued in the SQ_ERAS frame starts (the Bind / Sleep / Freeze / Pwr Dwn ring), SQ_ERAS / SQ_ERAS2 keep a sequence-long MUTEKI, effects queued inside the subcommand pass wait for the next one (replays differ); 23: the stage loader reads every file of a load on the simulated drive (64-sector chunks, the loading thread's work per chunk, the teardown and routing updates; the load takes 500-900 fields like the original instead of 106), Dolphin's rotational latency, the snapshot keeps the teardown length, whether the session's common files are read and the active flag the managers run on until state 0 (replays differ); 22: a Lua script error ends only its run like igLuaState::runBuffer (the VM and all stage globals stay, _ERRORMESSAGE runs first), the original 1024-slot Lua stack with "stack overflow", the math library pow tag method, the 80 % collection test before a chunk load (replays differ after a script error); ACTION sets the switch bit before the lookup and broadcasts after the first commands (replays differ); items update only in CTRL sequences (bits picked later), one name label per player and only its owner picks that item up, the label goes when SQ_EXIT or SQ_ERAS starts (replays differ); 21: Lua garbage collection with live heap accounting, scripts keep running in long stages; kind 0x400 HitLand collision follows the ACTION switch bit it shares, read at query time (a broken box loses its collision in the frame it is removed, replays differ) and is preselected by its child-0 bound moved by the translation, unrotated, X/Z only; locked effect forms take the position-lock path 0x8030CD54 (placed before their hitboxes, no rotation after the GENERATE, unlocked by the next move command), MOVERL makes the four move objects, MATisAllPlayer / MATgetPlayerNo count live players only, the bit capsule comes with the player's SQ_ERAS (replays differ); 20: GENERATE empties the motion channel list (remade bullets start at speed 0) and resets the rest of the fresh info work (HP, record, status work, subcommands, player Spiral / Slam / combo state, UPDATA / DOWNDATA, SETMETAL in dng204/205), the motion step keeps the node matrix unless an applied angle changed (rides turn the player); HitLand kind 0x400 collision takes its model's matrix at query time like 803009D0 (riders and walkers on moving models, replays differ) (replays differ); 19: the MODELCTRL command loop keeps its own list and index like 8030C3AC (a sequence started inside it inherits the old index), model subcommands and the Slam timer count the system frame step, Atck02 checks the action end after A is released (replays differ); 18: FADESET keeps the restarted fade timer's last sample, unclamped fade value (erase effects, replays differ); a DW4_CARD_RECORD form stays open (species -1) until the database is loaded; 17: memory card requests take the simulated card access time, SAVEUTILITY start / end take two updates (replays of card menus differ); box camera blend 8012C15C / 801299D8 (steering during box blends, replays differ); SOUND entries with serials, priorities, fades and output volumes, the loader read in the CRI state; the stage loader reads the final chunk of the last queued file before its load ends (replays differ); 16: ADX streams are ready after their simulated disc reads (CRI stream model with drive state), BGM fade-out stops at -21 dB (replays differ); 15: water surfaces run only in view, drop cycle restarts; GENERATE resets the turn rates; messenger index -2, object owners (replays differ); 14: two-string GENERATEs of effect and bullet kinds use the effect form (replays differ); 13: walking and turning need the held stick direction mask (analog replays differ); beResetNode keeps only the translation (stagBS04 boss routes via recorders, replays differ); 12: named RAM timers of generators, camera shake, quick panel and status, AIH homing turn and aim height (replays differ); 11: posted panel/GAMERAM effects and HUD values, quick panel line mode 2; MOTIONSET cross-fades blend the track quaternions (bone matrices during fades); named RAM timers AITIMER / ATDELAY / KEIKATIMER, CHKBULLET turns to the bullet matrix; new-game UNIQUE from the world clock (replays of a new game differ) (replays differ); 10: managers wait for the active stage, mat RAM init pass (replays differ); 9: GENERATE starts with empty sequence labels (replays differ); 8: generate point in the snapshot, no player_pos, motion end/bake/box camera timer (replays differ); 7: MOTIONSET restarts, MOVEEX rotation, player base flags; 6: effect owners, frame camera first; 5: HUD attack-delay ring; 4: first-info update order (replays differ); 3: one system generator

} // namespace

namespace {
void require_original_forms(const GameSystem::PlayerSlot& slot) {
    const auto found = slot.base_isuse.find(extra_forms::kuzuhamon);
    if (slot.stats.species >= extra_forms::first || (found != slot.base_isuse.end() && found->second))
        throw std::runtime_error("unexpected extra Digimon in original layout");
}

void serialize_extra(StateArchive& a, GameSystem::PlayerSlot& slot) {
    if (slot.stats.species >= extra_forms::count) throw std::runtime_error("unknown Digimon in save state");
    constexpr int form = extra_forms::kuzuhamon;
    a.io(slot.base_level[form]);
    a.io(slot.base_exp[form]);
    a.io(slot.base_skill[form]);
    a.io(slot.base_upcnt[form]);
}
} // namespace

// Also the tick state's system section (tick_state.cpp).
void serialize_system(StateArchive& a, GameSystem& v, bool extra, bool online) {
    a.io(v.flag_folder);
    a.io(v.bit_chips);
    for (auto& slot : v.players) serialize_slot(a, slot, online);
    a.io(v.difficulty);
    if (a.reading() && (v.difficulty < 0 || v.difficulty > kMaxDifficulty)) throw std::runtime_error(kNewerState);
    a.io(v.difficulty_max);
    a.io(v.camera_mode);
    a.io(v.light_mode);
    a.io(v.ninzu);
    a.io(v.game_started);
    a.io(v.gate_stage_name);
    a.io(v.gate_stage_no);
    a.io(v.direct_start);
    a.io(v.text_call);
    for (auto& slot : v.players) {
        if (!extra) {
            require_original_forms(slot);
            if (a.reading()) {
                constexpr int form = extra_forms::kuzuhamon;
                slot.base_level[form] = 1;
                slot.base_exp[form] = 0;
                slot.base_skill[form].fill(1);
                slot.base_upcnt[form] = {};
            }
            continue;
        }
        serialize_extra(a, slot);
    }
}

namespace {

// The oldest snapshot version a save state file may have (43: without the
// random WAITCHECK minimum, which then loads as 0); older ones are refused.
constexpr std::uint32_t kOldestLoadableSnapshot = 43;
// Distinguish the extended layout at the start, including when a stage began
// before any player selected the new form. Old clients reject this layout.
constexpr std::uint32_t kExtraFormsFlag = 0x80000000u;

void serialize_snapshot(StateArchive& a, StageSnapshot& s, SnapshotForm form = SnapshotForm::raw) {
    // (Writing: an archive set to an older version writes that layout,
    // encode_snapshot_as.)
    std::uint32_t version = !a.reading() && a.version() ? a.version() : kSnapshotVersion;
    if (!a.reading() && (s.extra_forms_enabled || s.online.kuzuhamon)) version |= kExtraFormsFlag;
    a.io(version);
    s.extra_forms_enabled = (version & kExtraFormsFlag) != 0;
    version &= ~kExtraFormsFlag;
    if (s.extra_forms_enabled && version < 48) throw std::runtime_error("unsupported extra Digimon save state");
    if (version > kSnapshotVersion || version < kOldestLoadableSnapshot) throw std::runtime_error("save state from another version");
    const std::uint32_t outer = a.version();
    a.set_version(version);
    a.io(s.stage);
    a.io(s.time);
    a.io(s.clock_lateness);
    a.io(s.frame);
    a.io(s.flags);
    a.io(s.counters);
    a.io(s.pad_input_enabled);
    a.io(s.cheats);
    timed::archive(a, s.timed_run);
    OriginalPads::States pads = s.pads.states();
    a.io(pads);
    if (a.reading()) s.pads.restore(pads);
    a.io(s.random);
    a.io(s.point_no);
    a.io(s.loader_teardown);
    a.io(s.loader_common);
    a.io(s.stage_active);
    a.io(s.console_reset);
    // The GameSystem copy.
    bool has_system = s.system != nullptr;
    a.io(has_system);
    std::shared_ptr<GameSystem> system;
    if (has_system) {
        system = a.reading() ? std::make_shared<GameSystem>() : std::make_shared<GameSystem>(*static_cast<const GameSystem*>(s.system.get()));
        serialize_system(a, *system, s.extra_forms_enabled, !a.reading() && s.online.enabled);
        if (a.reading()) s.system = system;
    }
    SoundManager::serialize_persistent(a, s.sound, form == SnapshotForm::canonical);
    a.io(s.online);
    // In a stage snapshot the mode comes after the players.
    if (a.reading() && s.online.enabled && system)
        for (auto& slot : system->players) slot.clear_form_sets();
    a.io(s.personal);
    if (version >= 44) a.io(s.random_wait_min);
    else s.random_wait_min = 0.0f;
    // Version 45 (release 0.2.6): the fields the lanes append go here, each read
    // only when version >= 45 and set to its "nothing" value otherwise, so a
    // 0.2.5 state (44) keeps loading.
    // The GM tools' staff state (OnlineRules::staff: the waiting ops, the
    // applied-op rings, the one-hit / God bits); a 44 state has none.
    if (version >= 45) a.io(s.online.staff);
    else s.online.staff = {};
    // The loot boxes (D14): whether the Appraisal Keeper still offers his old
    // list in this stage; a 43 / 44 state's recorded presses met that list.
    if (version >= 45) a.io(s.classic_keeper);
    else s.classic_keeper = true;
    // 48: the X-Data shop's old prices and windows (dw4/engine/boost_price.hpp);
    // the recorded presses of a state of 47 or older bought there. It stands
    // before the online rates, so their distance from the end stays.
    if (version >= 48) a.io(s.classic_xdata);
    else s.classic_xdata = true;
    if (version >= 46) serialize_permissions(a, s.online);
    else s.online.equip_any = s.online.kuzuhamon = 0;
    if (s.timed_run.active() && (s.cheats.randomizer.active() || s.online.enabled != bool(s.timed_run.rules.id) ||
        !s.timed_run.rules.accepts(s.stage))) throw std::runtime_error("invalid challenge snapshot");
    if (s.online.enabled) {
        const auto& run = s.cheats.randomizer;
        if (a.reading() && version >= 50 && !randomizer::online_run(run, false))
            throw std::runtime_error("invalid randomizer world in online snapshot");
        if (s.extra_forms_enabled != (s.online.kuzuhamon != 0) || (s.online.kuzuhamon & ~s.online.present) ||
            (s.system && !playable_forms::admissible(*static_cast<const GameSystem*>(s.system.get()), s.online.kuzuhamon)))
            throw std::runtime_error("inconsistent extra Digimon in online snapshot");
    } else if (s.online.kuzuhamon) throw std::runtime_error("online form permissions in offline snapshot");
    if (version >= 47) a.io(s.online.bonus);
    else s.online.bonus = {};
    if (version >= 48) a.io(s.online.guest_level);
    else s.online.guest_level = {};
    a.set_version(outer);
}
} // namespace

std::uint32_t snapshot_version() { return kSnapshotVersion; }
std::uint32_t online_layout_version() { return kSnapshotVersion; }

namespace {
// The snapshot for a writing archive (serialize_snapshot serves both
// directions): a copy.
StageSnapshot for_writing(const StageSnapshot& snapshot) {
#if defined(DW4_ROLLBACK_ARENA)
    // Without a share in the system and sound objects. A share is a count that
    // lies in the engine's state, and the host asks for the bytes between two
    // steps, where it must not write that state (docs/ROLLBACK_D1.md). The
    // caller's snapshot outlives the copy and keeps both.
    StageSnapshot copy;
    static_cast<SnapshotValues&>(copy) = snapshot;
    const std::shared_ptr<const void> nobody;
    copy.system = std::shared_ptr<const void>(nobody, snapshot.system.get());
    copy.sound = std::shared_ptr<const void>(nobody, snapshot.sound.get());
    return copy;
#else
    return snapshot;
#endif
}
} // namespace

std::vector<std::uint8_t> encode_snapshot_as(const StageSnapshot& snapshot, std::uint32_t version) {
    if (version > kSnapshotVersion || version < kOldestLoadableSnapshot) throw std::runtime_error("no such snapshot version");
    std::vector<std::uint8_t> out;
    StateArchive archive(out);
    archive.set_version(version);
    auto copy = for_writing(snapshot);
    serialize_snapshot(archive, copy);
    return out;
}

std::vector<std::uint8_t> encode_snapshot(const StageSnapshot& snapshot, SnapshotForm form) {
    std::vector<std::uint8_t> out;
    StateArchive archive(out);
    archive.canonical_floats(form == SnapshotForm::canonical);
    auto copy = for_writing(snapshot);
    serialize_snapshot(archive, copy, form);
    return out;
}

// ---- Online co-op byte layouts (online_membership.hpp).
namespace {
constexpr std::uint32_t kCarryMagic = 0x59524143;   // "CARY"
constexpr std::uint32_t kBarrierMagic = 0x52524142; // "BARR"

void serialize_carry(StateArchive& a, PlayerCarry& c, bool extended) {
    serialize_slot(a, c.slot, true);
    if (extended) serialize_extra(a, c.slot);
    else require_original_forms(c.slot);
    a.io(c.chip);
    if (!playable_forms::admissible(c.slot, extended) ||
        (c.chip.digimon == playable_forms::extra_capsule && !playable_forms::granted(c.slot)))
        throw std::runtime_error("invalid extra Digimon in player carry");
    a.io(c.personal);
    a.io(c.record);
    // (0.2.6 security round, relay-1: nothing after the record; decode_carry
    // refuses trailing bytes, so an old or forged staff part fails.)
}

bool check_header(StateArchive& a, std::uint32_t magic, const char* what, bool extended = false) {
    std::uint32_t m = magic, version = kSnapshotVersion | (extended ? kExtraFormsFlag : 0u);
    a.io(m);
    a.io(version);
    if (m != magic || (version & ~kExtraFormsFlag) != kSnapshotVersion)
        throw std::runtime_error(std::string(what) + " from another version");
    return (version & kExtraFormsFlag) != 0;
}
} // namespace

std::vector<std::uint8_t> encode_carry(const PlayerCarry& carry) {
    std::vector<std::uint8_t> out;
    StateArchive a(out);
    const bool extended = check_header(a, kCarryMagic, "player carry", playable_forms::granted(carry.slot));
    auto copy = carry;
    serialize_carry(a, copy, extended);
    return out;
}

PlayerCarry decode_carry(std::span<const std::uint8_t> bytes) {
    StateArchive a(bytes);
    const bool extended = check_header(a, kCarryMagic, "player carry");
    PlayerCarry carry;
    serialize_carry(a, carry, extended);
    if (extended != playable_forms::granted(carry.slot)) throw std::runtime_error("player carry form layout mismatch");
    if (!a.at_end()) throw std::runtime_error("player carry has trailing bytes");
    return carry;
}

std::vector<std::uint8_t> encode_barrier(const BarrierResult& barrier) {
    std::vector<std::uint8_t> out;
    StateArchive a(out);
    bool extended = false;
    for (const auto& arrival : barrier.co_arrivals) extended |= playable_forms::granted(arrival.second.slot);
    check_header(a, kBarrierMagic, "barrier", extended);
    auto b = barrier;
    a.io(b.decision);
    a.io(b.slot_map);
    std::uint32_t count = std::uint32_t(b.co_arrivals.size());
    a.io(count);
    for (auto& [slot, carry] : b.co_arrivals) {
        std::int32_t s = slot;
        a.io(s);
        serialize_carry(a, carry, extended);
    }
    a.io(b.own_slot);
    bool has_story = b.story.has_value();
    a.io(has_story);
    if (has_story) {
        a.io(b.story->flags);
        a.io(b.story->folder);
        a.io(b.story->counters);
        a.io(b.story->revision);
    }
    a.io(b.story_mode);
    a.io(b.own_dungeon);
    a.io(b.dropped.flags);
    a.io(b.dropped.folder);
    a.io(b.dropped.counters);
    a.io(b.rules);
    serialize_permissions(a, b.rules);
    a.io(b.rules.bonus);
    a.io(b.rules.guest_level);
    if (b.bridge) {
        if (b.decision != Decision::new_instance || (b.bridge & ~kBridgeMask)) throw std::runtime_error("invalid bridge flags");
        auto tagged = kBridgeTag | b.bridge;
        a.io(tagged);
    }
    return out;
}

BarrierResult decode_barrier(std::span<const std::uint8_t> bytes) {
    StateArchive a(bytes);
    const bool extended = check_header(a, kBarrierMagic, "barrier");
    BarrierResult b;
    a.io(b.decision);
    if (std::uint8_t(b.decision) > std::uint8_t(Decision::co_arrive)) throw std::runtime_error("barrier holds an unknown decision");
    a.io(b.slot_map);
    std::uint32_t count = 0;
    a.io(count);
    if (count > 4) throw std::runtime_error("barrier holds an implausible co-arrival count");
    b.co_arrivals.resize(count);
    for (auto& [slot, carry] : b.co_arrivals) {
        std::int32_t s = 0;
        a.io(s);
        slot = s;
        serialize_carry(a, carry, extended);
    }
    a.io(b.own_slot);
    bool has_story = false;
    a.io(has_story);
    if (has_story) {
        b.story.emplace();
        a.io(b.story->flags);
        a.io(b.story->folder);
        a.io(b.story->counters);
        a.io(b.story->revision);
    }
    a.io(b.story_mode);
    if (std::uint8_t(b.story_mode) > std::uint8_t(StoryMode::replace)) throw std::runtime_error("barrier holds an unknown story mode");
    a.io(b.own_dungeon);
    a.io(b.dropped.flags);
    a.io(b.dropped.folder);
    a.io(b.dropped.counters);
    a.io(b.rules);
    serialize_permissions(a, b.rules);
    a.io(b.rules.bonus);
    a.io(b.rules.guest_level);
    if (!a.at_end()) {
        std::uint32_t tagged{};
        a.io(tagged);
        b.bridge = tagged & kBridgeMask;
        if (b.decision != Decision::new_instance || (tagged & ~kBridgeMask) != kBridgeTag || !b.bridge)
            throw std::runtime_error("invalid bridge flags");
    }
    if (!a.at_end()) throw std::runtime_error("barrier has trailing bytes");
    return b;
}

StageSnapshot decode_snapshot(std::span<const std::uint8_t> bytes) {
    StateArchive archive(bytes);
    StageSnapshot snapshot;
    serialize_snapshot(archive, snapshot);
    // (Every caller hands over exactly one snapshot. Since a version reads
    // its predecessor, bytes left over mean another version's state under
    // this version number: refused, never half read; round I1b's integration.)
    if (!archive.at_end()) throw std::runtime_error("save state from another version (bytes left over)");
    return snapshot;
}

} // namespace dw4::engine
