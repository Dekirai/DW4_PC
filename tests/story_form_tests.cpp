// The additional form offline and on LAN: a character has her once its own
// story has finished Normal, in its own save, and its save stays one that a
// GameCube and older versions of the port can play (docs/SAVES.md).
#include "../src/game/form_notice.hpp"
#include "dw4/card_store.hpp"
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/save_data.hpp"
#include "dw4/save_import.hpp"

#include <algorithm>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace {
using namespace dw4;
using namespace dw4::engine;
constexpr int form = extra_forms::kuzuhamon;
constexpr int story = extra_forms::normal_finished_flag;

int checks{};
void check(bool ok, const std::string& message) {
    ++checks;
    if (!ok) throw std::runtime_error(message);
}

// A trained character that is her, as the engine saves it.
save::Record hers(std::uint32_t unique = 42) {
    save::Record r;
    r.blank = false;
    r.used = true;
    r.unique = unique;
    r.digimon = std::string(extra_forms::actor);
    r.name = save::name_to_card("Kim");
    r.level = 31;
    r.hp = 900;
    r.max_hp = 1800;
    r.mp = 700;
    r.max_mp = 2100;
    r.devices.fill(-1);
    r.devices[0] = 5;
    r.devices[1] = 9 | 1 << 10; // equipped by her
    r.disks.fill(-1);
    r.bank.fill(-1);
    r.power_socket = {1, -1, -1};
    r.power_pocket.fill(-1);
    r.main_pocket.fill(-1);
    r.main_slot = r.sub_slot = -1;
    r.flags[story] = 1;
    for (auto& level : r.base_level) level = 1;
    for (auto& skills : r.base_skill) skills.fill(1);
    r.base_isuse[1] = r.base_isuse[3] = 1;
    r.base_level[1] = 12;
    r.base_level[3] = 48;
    save::ExtraForm extra;
    extra.active = true;
    extra.level = 31;
    extra.exp = 77000;
    extra.skill.fill(20);
    extra.upcnt[7] = 26;
    r.extra = extra;
    return r;
}

std::span<std::uint8_t> box_of(std::vector<std::uint8_t>& file, std::size_t copy, std::size_t box) {
    return std::span(file).subspan(save::kCopyOffsets[copy] + 8 + box * save::kRecordStride, save::kRecordStride);
}
void sign(std::vector<std::uint8_t>& file) {
    for (const auto offset : save::kCopyOffsets) {
        const auto copy = std::span(file).subspan(offset, save::kCopySize);
        const auto sum = save::checksum(copy);
        for (int i = 0; i < 4; ++i) copy[std::size_t(i)] = std::uint8_t(sum >> (24 - 8 * i));
    }
}
// What the port did up to 0.3.2: the whole box cleared, then the record.
void old_port_saves(std::vector<std::uint8_t>& file, std::size_t box, const save::Record& record) {
    const auto bytes = save::encode_box(record);
    for (std::size_t copy = 0; copy < 2; ++copy) std::copy(bytes.begin(), bytes.end(), box_of(file, copy, box).begin());
    sign(file);
}
// The original writes the record's fields and leaves the rest of the box.
void console_saves(std::vector<std::uint8_t>& file, std::size_t box, const save::Record& record) {
    const auto bytes = save::encode(record);
    for (std::size_t copy = 0; copy < 2; ++copy) std::copy(bytes.begin(), bytes.end(), box_of(file, copy, box).begin());
    sign(file);
}
std::vector<std::uint8_t> file_of(std::vector<save::Record> records) {
    std::vector<std::uint8_t> header(save::kHeaderSize, 0);
    for (std::size_t i = 0; i < 64 + 3680 + 1632; ++i) header[i] = std::uint8_t(i * 7);
    return save::write_file(header, records);
}

void boxes() {
    const auto active = hers();
    const auto box = save::encode_offline_box(active);
    // An older version of the port and the original: Dorumon, the strongest form.
    const auto old = save::decode_box(box);
    check(old && !old->extra && old->digimon == "p_dorumon" && old->level == 48 && old->base_level == active.base_level,
          "the record alone is an original character that an older version neither locks nor refuses");
    check(old->devices[1] == active.devices[1] && old->unique == active.unique, "with its things");
    const auto back = save::decode_offline_box(box);
    check(back && back->extra == active.extra && back->digimon == extra_forms::actor && back->level == 31 && back->hp == 900 &&
              back->max_mp == 2100 && back->original && back->original->digimon == "p_dorumon", "she comes back as she was");
    check(save::encode_offline_box(*back) == box, "bit for bit");

    // The original form the engine worked out, with its own weapon.
    auto worked = active;
    worked.original = save::OriginalForm{"p_vmon", 12, 100, 200, 30, 40, {0, -1, -1}, 1};
    const auto other = *save::decode_box(save::encode_offline_box(worked));
    check(other.digimon == "p_vmon" && other.level == 12 && other.max_hp == 200 && other.power_socket[0] == 0 &&
              other.devices[0] == (5 | 1 << 10) && other.devices[1] == 9, "the weapon the original form holds is the equipped one");
    const auto again = *save::decode_offline_box(save::encode_offline_box(worked));
    check(again.devices == active.devices && again.power_socket == active.power_socket && again.original == worked.original,
          "and she holds hers again");

    // Without a finished story: neither written nor read, however it got there.
    auto unfinished = active;
    unfinished.flags[story] = 0;
    const auto plain = save::encode_offline_box(unfinished);
    check(!save::has_offline_block(plain) && !save::decode_offline_box(plain)->extra, "an unfinished save holds nothing of her");
    auto forged = plain;
    std::copy(box.begin() + save::kRecordSize, box.end(), forged.begin() + save::kRecordSize);
    const auto read = save::decode_offline_box(forged);
    check(read && !read->extra && read->digimon == "p_dorumon", "a block copied into it stays unread");
    const auto online_box = save::encode_box(unfinished); // the online character's layout
    const auto from_online = save::decode_offline_box(online_box);
    check(from_online && !from_online->extra && from_online->digimon == "p_dorumon" && from_online->level == 48,
          "nor does a copy of an online box make the character her");
    // The Hard and the Very Hard pass: their own phase, the flag stays.
    for (const int phase : {87, 88, 407, 408}) {
        auto later = active;
        later.flags[86] = 0;
        later.flags[1] = 1;
        later.flags[std::size_t(phase)] = 1;
        check(save::decode_offline_box(save::encode_offline_box(later))->extra == active.extra, "in the later passes too");
    }
    // Hard alone is no finished Normal.
    auto hard = unfinished;
    hard.flags[407] = 1;
    check(!save::decode_offline_box(save::encode_offline_box(hard))->extra, "only Normal counts");

    // A damaged block never costs the save.
    auto broken = box;
    broken[save::kRecordSize + 20] ^= 1;
    check(save::decode_offline_box(broken) && !save::decode_offline_box(broken)->extra, "a damaged block is left out, the character loads");
}

void files() {
    auto plain = hers();
    plain = save::without_extra(plain);
    std::vector<std::uint8_t> header(save::kHeaderSize, 0xA5); // whatever the unused end holds
    auto normal = save::write_file(header, std::vector{plain});
    const auto untouched = normal;
    check(!save::settle_forms(normal) && normal == untouched, "a save without her stays byte for byte");

    auto file = file_of({hers(), plain});
    const auto fresh = file;
    check(!save::settle_forms(file) && file == fresh, "settled once is settled: an earlier save of the same character gets nothing");
    check(std::equal(file.begin(), file.begin() + 5376, file_of({}).begin()), "the banner and the icon stay");

    // 0.3.2 loads box 1 (a Dorumon there), plays on and saves.
    auto played = *save::decode_box(box_of(file, 0, 0));
    played.level = played.base_level[3] = 49;
    old_port_saves(file, 0, played);
    check(!save::read_file(file)->at(0).extra, "the older version leaves no block");
    check(save::settle_forms(file), "the header's copy brings it back");
    const auto back = save::read_file(file)->at(0);
    check(back.extra && !back.extra->active && back.extra->level == 31 && back.extra->upcnt[7] == 26 && back.level == 49 &&
              back.digimon == "p_dorumon", "her progress is kept, the form played last goes on");
    // The same into another box.
    file = fresh;
    old_port_saves(file, 2, played);
    check(save::settle_forms(file) && save::read_file(file)->at(2).extra && save::read_file(file)->at(0).extra->active, "also in another box");
    // Another character in her box inherits nothing; an unused box neither.
    file = fresh;
    auto stranger = plain;
    stranger.unique = 4711;
    old_port_saves(file, 0, stranger);
    save::settle_forms(file);
    check(!save::read_file(file)->at(0).extra, "another character gets none of it");
    old_port_saves(file, 0, plain);
    save::settle_forms(file);
    check(!save::read_file(file)->at(0).extra, "and the copy of a character that was overwritten is gone");
    auto namesake = hers();
    namesake.name = save::name_to_card("Lee"); // made in the same frame: the same UNIQUE
    file = fresh;
    old_port_saves(file, 0, save::without_extra(namesake));
    save::settle_forms(file);
    check(!save::read_file(file)->at(0).extra, "the UNIQUE of two characters made together is not enough");

    // A GameCube plays the character on and keeps the rest of the box.
    file = fresh;
    console_saves(file, 0, played);
    const auto console = save::read_file(file)->at(0);
    check(console.extra && !console.extra->active && console.extra->level == 31 && console.level == 49, "back from the console she waits at the Digi-Lab");

    // The menus' lines.
    std::vector<std::uint8_t> gci(save::kGciEntrySize, 0);
    gci.insert(gci.end(), fresh.begin(), fresh.end());
    const auto shown = save::summarize_save(gci);
    check(shown && (*shown)[0].extra && (*shown)[0].digimon == extra_forms::name && (*shown)[0].level == 31 && (*shown)[0].forms == 3 &&
              !(*shown)[1].extra, "the save pages name her");
}

struct World {
    Engine engine{MountedResources{}};
    GameSystem& sys = *engine.get<GameSystem>();
    World() { engine.set_port_events(true); }
    void join(int slot, bool finished) {
        auto& p = sys.players[std::size_t(slot)];
        p.joined = p.stats.ready = true;
        p.unique = std::uint32_t(100 + slot);
        p.base_isuse[1] = 1;
        p.digimon = "p_vmon";
        p.stats.species = 1;
        if (slot == 0) {
            if (finished) engine.flags()[story] = 1;
        } else if (finished) p.base_flags[story] = 1;
    }
    std::vector<int> travel(const char* stage) {
        (void)engine.take_port_events();
        engine.request_stage(stage);
        const auto* before = engine.stage_snapshot();
        const auto serial = before ? before->serial : 0;
        for (int i = 0; i < 60 && (!engine.stage_snapshot() || engine.stage_snapshot()->serial == serial); ++i) engine.step({});
        std::vector<int> told;
        for (const auto& e : engine.take_port_events())
            if (e.kind == PortEvent::Kind::extra_form_unlocked) told.push_back(e.slot);
        return told;
    }
    bool has(int slot) const { return engine.extra_forms_enabled(slot); }
};

void players() {
    World world;
    world.join(0, false);
    world.join(1, true);
    world.join(2, false);
    check(world.travel("stagxx01") == std::vector{1} && !world.has(0) && world.has(1) && !world.has(2),
          "couch co-op: only the player whose own story has finished");
    check(world.travel("stagxx01").empty() && world.has(1), "told once");
    const auto shared = world.engine.snapshot_bytes(SnapshotForm::raw);
    check(decode_snapshot(shared).extra_forms_enabled, "the save state holds her row");
    // Player 1's story ends in the running game (Daemon's fall): his alone.
    world.engine.flags()[story] = 1;
    check(!world.has(0) && world.travel("stagxx01") == std::vector{0} && world.has(0) && !world.has(2), "the end of the story counts from the next stage");
    world.sys.load_species(world.engine, 2, form);
    check(world.sys.players[2].stats.species == 1, "a guest without her cannot become her");
    world.sys.load_species(world.engine, 0, form);
    check(world.sys.players[0].stats.species == form && world.sys.players[0].stats.level == 1, "player 1 can");
    auto record = world.sys.make_record(world.engine, 0);
    check(record.extra && record.extra->active && record.original && record.original->digimon == "p_vmon", "her box names the original form");
    record = world.sys.make_record(world.engine, 2);
    check(!record.extra, "the guest's box holds nothing");
}

void records() {
    World world;
    auto& p = world.sys.players[1];
    p.joined = true;
    auto record = save::without_extra(hers());
    auto events = [&] {
        int n = 0;
        for (const auto& e : world.engine.take_port_events()) n += e.kind == PortEvent::Kind::extra_form_unlocked;
        return n;
    };
    // A save that finished Normal before the update.
    world.sys.apply_record(world.engine, 1, record, false);
    check(world.has(1) && !world.has(0) && events() == 1 && p.base_level[form] == 1 && p.stats.species != form, "an old finished save has her at the load");
    const auto saved = *save::decode_offline_box(save::encode_offline_box(world.sys.make_record(world.engine, 1)));
    check(saved.extra && !saved.extra->active, "the save remembers it");
    world.sys.apply_record(world.engine, 1, saved, false);
    check(world.has(1) && events() == 0, "so the notice does not come again");
    world.sys.apply_record(world.engine, 1, hers(), false);
    check(p.stats.species == form && p.base_level[form] == 31, "her record loads as her");
    // Edited: she as the form in use, no finished story.
    auto edited = hers();
    edited.flags[story] = 0;
    world.sys.apply_record(world.engine, 1, edited, false);
    check(!world.has(1) && events() == 0 && p.stats.species != form && p.digimon == "p_dorumon" && p.stats.level == 48 && p.base_level[form] == 1,
          "an edited record is the original character");
}

void states() {
    std::vector<std::uint8_t> normal, finished;
    std::uint64_t print = 0;
    {
        World world;
        world.join(0, false);
        world.travel("stagxx01");
        normal = world.engine.snapshot_bytes(SnapshotForm::raw);
        world.engine.flags()[story] = 1;
        world.travel("stagxx01");
        world.sys.load_species(world.engine, 0, form);
        world.travel("stagxx01");
        finished = world.engine.snapshot_bytes(SnapshotForm::raw);
        for (int i = 0; i < 30; ++i) world.engine.step({});
        print = world.engine.fingerprint();
    }
    check(!decode_snapshot(normal).extra_forms_enabled, "a state without her has the layout it always had");
    {
        World world;
        world.engine.restore(decode_snapshot(finished));
        for (int i = 0; i < 30; ++i) world.engine.step({});
        check(world.has(0) && world.sys.players[0].stats.species == form && world.engine.fingerprint() == print, "a save state replays to the same step");
    }
    { // The species byte alone, and with a row beside it, but no story.
        for (const bool row : {false, true}) {
            auto state = decode_snapshot(finished);
            state.flags.erase(story);
            auto system = std::make_shared<GameSystem>(*static_cast<const GameSystem*>(state.system.get()));
            if (!row) system->players[0].base_isuse.erase(form);
            state.system = system;
            World world;
            world.engine.restore(state);
            check(!world.has(0) && world.sys.players[0].stats.species == 1 && world.sys.players[0].digimon == "p_vmon", "an edited state makes nobody her");
            check(world.travel("stagxx01").empty() && !world.has(0), "not at the next stage either");
        }
    }
    { // A state of an older version, its story finished: from the next stage on.
        auto state = decode_snapshot(normal);
        state.flags[story] = 1;
        World world;
        world.engine.restore(state);
        check(!world.has(0), "its recorded presses meet the Digi-Lab they knew");
        check(world.travel("stagxx01") == std::vector{0} && world.has(0), "she comes with the next stage");
    }
}

// Two machines of a LAN game build their engines from the same cards.
void lan() {
    const auto host = save::encode_offline_box(save::without_extra(hers(1)));
    const auto guest = save::encode_offline_box(hers(2));
    std::array<std::uint64_t, 2> prints{};
    std::array<std::vector<std::uint8_t>, 2> states;
    for (std::size_t machine = 0; machine < 2; ++machine) {
        World world;
        for (int slot = 0; slot < 2; ++slot) {
            world.sys.players[std::size_t(slot)].joined = true;
            auto record = *save::decode_offline_box(slot == 0 ? host : guest);
            if (slot == 0) record.flags[story] = 0;
            world.sys.apply_record(world.engine, slot, record, slot == 0);
        }
        world.travel("stagxx01");
        for (int i = 0; i < 60; ++i) world.engine.step({});
        check(!world.has(0) && world.has(1) && world.sys.players[1].stats.species == form && world.sys.players[1].stats.level == 31,
              "the guest plays her, the host does not have her");
        prints[machine] = world.engine.fingerprint();
        states[machine] = world.engine.snapshot_bytes(SnapshotForm::raw);
    }
    check(prints[0] == prints[1] && states[0] == states[1], "both machines compute the same");
}

void notice() {
    dw4::game::FormNotices notices;
    PortEvent event{PortEvent::Kind::extra_form_unlocked, 1, 77, 0, {}};
    std::map<int, std::uint32_t> playing{{1, 77}}; // slot, UNIQUE: who has the form
    const auto has_form = [&](int slot, std::uint32_t unique) { return playing.contains(slot) && playing[slot] == unique; };
    notices.observe(event, false);
    check(!notices.take(true, false, has_form), "another machine's player");
    notices.observe(event, true);
    notices.observe(event, true); // (called, back out, called again)
    check(!notices.take(false, true, has_form), "waits for a stage and control");
    // Backed out at the title, and another character or nobody plays in the slot.
    dw4::game::FormNotices other;
    for (const std::map<int, std::uint32_t>& now : {std::map<int, std::uint32_t>{{1, 78}}, {{0, 77}}, {}}) {
        playing = now;
        other.observe(event, true);
        check(!other.take(true, true, has_form), "only the character that has her is told");
    }
    playing = {{1, 77}};
    check(!other.take(true, true, has_form), "and the old notice is gone");
    other.observe(event, true);
    check(other.take(true, false, has_form) == 5, "a solo notice when that character is really played");
    const auto told = notices.take(true, true, has_form);
    const auto text = notices.text(told);
    check(told == 2 && text.starts_with("Player 2 ") && text.find("Digi-Lab") != std::string::npos, "names the player and the place");
    for (std::uint8_t page = 0; page <= 5; ++page) {
        const auto bits = notices.step_bits(page);
        check(!(bits & 47) && notices.step_page(std::uint8_t(bits | 47)) == page, "save replay keeps the dialog and all other step bits");
    }
    World world;
    dw4::game::FormNotices::show(world.engine, told);
    check(world.engine.demo().running() == 1 && !world.engine.demo().has_port(), "one native dialog that can be saved");
    const auto& records = world.engine.demo().works().front()->records;
    const auto has = [&](std::string_view category, std::string_view command, std::string_view argument) {
        return std::any_of(records.begin(), records.end(), [&](const DemoRecord& r) {
            return r.category == category && r.command == command && r.argument && *r.argument == argument;
        });
    };
    check(has("MODELCTRL", "GENERATE", "SQ_OPEN") && has("TEXTCTL", "TEXTSET", "TALKFONT01/font00/" + text) &&
          std::any_of(records.begin(), records.end(), [](const DemoRecord& r) {
              return r.name == "i_messky" && r.command == "ISEND" && r.type == 1;
          }) && records.back().command == "ONCTRL", "the game window waits for a confirm and returns control");
    notices.observe(event, true);
    check(!notices.take(true, true, has_form), "once a session");
}
} // namespace

int main() {
    try {
        boxes();
        files();
        players();
        records();
        states();
        lan();
        notice();
        std::cout << "story form: " << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "story form check " << checks << " failed: " << e.what() << '\n';
        return 1;
    }
}
