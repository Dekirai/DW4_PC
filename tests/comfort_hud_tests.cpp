// Usage: dw4_comfort_hud_tests [DATA_ROOT]
#include "comfort_rig.hpp"
#include "exit_answer.hpp"
#include "hud_item_values.hpp"
#include "item_needs.hpp"
#include "hud_status_time.hpp"
#include "hud_technique.hpp"
#include "window_pads.hpp"

namespace {
using namespace comfort;
using namespace dw4::game;
using value_line::Columns;

void columns() {
    check(technique_values(18, 30, 1, 11500) == Columns{"18/30", "N 0.001%", "C 11.5%"}, "per-hit chances out of 100000");
    check(technique_values(30, 30, 0, 0) == Columns{"30/30", "N 0%", "C 0%"}, "limit reached");

    eng::FontImage font;
    font.glyphs[u'0'] = {1, 0, 0, 1, 1, 0, 0, 0.5f, 1};
    font.glyphs[u'I'] = {1, 0, 0, 1, 1, 0.5f, 0, 1, 1};
    font.glyphs[u' '].advance = 0.5f;
    value_line::Column column;
    const auto* rank = column.get(font, u"0/0");
    check(rank && rank->positions.size() == 12 && rank->positions[4].x > rank->positions[7].x &&
              rank->texcoords[8] == 0.5f, "a missing slash is a tilted stroke between the digits");
    const auto* chance = column.get(font, u"0 0%");
    check(chance && chance->positions.size() == 20 && chance->texcoords.size() == 40 && chance->indices.size() == 30 &&
              value_line::ink_width(*chance) == 3.5f, "a missing percent sign fits its two small zeroes into one digit");
    check(column.get(font, u"0 0%") == chance, "unchanged odds reuse their mesh");
    check(!column.get(font, u"?"), "unknown signs still suppress the column");
}

void drop_labels() {
    for (const int type : {0, 1}) {
        for (int rank = 0; rank <= 5; ++rank) {
            const eng::ItemDevice gear{type, 1, false, rank, 0};
            const std::u16string count{u'(', char16_t(u'0' + rank), u')'};
            for (int minimum = -1; minimum <= 5; ++minimum)
                check(drop_mod_label(gear, minimum) == (minimum >= 0 && rank >= minimum ? count : u""),
                      "the count includes the threshold itself, independent of colour");
        }
    }
    check(drop_mod_label({0, 276, false, 5}, 0).empty() && drop_mod_label({1, 31, false, 5}, 0).empty(),
          "unknown weapons and armour reveal no count");
    check(drop_mod_label({2, 1}, 0).empty() && drop_mod_label({3, 1}, 0).empty() && drop_mod_label({0, 1, false, 6}, 0).empty(),
          "no label for equipment without sockets or an invalid rank");
}

void times() {
    constexpr std::int64_t second = 1'000'000'000;
    eng::NodeTimer timer;
    eng::timer_start(timer, second, 2 * second);
    check(status_seconds(timer, second) == 2, "first second");
    // The engine samples the world clock in units of 2^18 ns.
    check(status_seconds(timer, 2 * second - 1'000'000) == 2, "round a partial second up");
    check(status_seconds(timer, 2 * second) == 1, "one second");
    check(status_seconds(timer, 2 * second, 4) == 7, "poison includes three further two-second ticks");
    check(status_seconds(timer, 3 * second) == 0 && status_seconds(timer, 5 * second) == 0, "expired");
    check(timer.saved_world == second && timer.cached_frames == 1, "reading the timer does not advance it");
}

void buttons() {
    WindowPads pads;
    Settings settings;
    settings.pad = {};
    auto bind = [&](PadKey action, SDL_GamepadButton button) {
        settings.pad[std::size_t(action)][0] = {PadInput::Kind::button, int(button)};
    };
    bind(PadKey::a, SDL_GAMEPAD_BUTTON_NORTH);
    bind(PadKey::b, SDL_GAMEPAD_BUTTON_WEST);
    bind(PadKey::r, SDL_GAMEPAD_BUTTON_EAST);
    bind(PadKey::stick_right, SDL_GAMEPAD_BUTTON_SOUTH);
    bind(PadKey::dpad_left, SDL_GAMEPAD_BUTTON_DPAD_LEFT);
    GamepadState raw;
    raw.buttons[SDL_GAMEPAD_BUTTON_EAST] = true;
    pads.open[0] = true;
    check(pads.apply(0, settings, raw).buttons == b::b, "Back replaces guard in own menu");
    check(pads.apply(1, settings, raw).buttons == b::r, "partner keeps combat bindings");
    pads.open[0] = false;
    check(!pads.apply(0, settings, raw).buttons && !pads.apply(0, settings, raw).buttons, "held Back cannot guard after closing");
    pads.apply(0, settings, {});
    check(pads.apply(0, settings, raw).buttons == b::r, "fresh press can guard again");
    pads.open[0] = true;
    check(!pads.apply(0, settings, raw).buttons, "held guard cannot close a new menu");
    raw.buttons[SDL_GAMEPAD_BUTTON_EAST] = false;
    raw.buttons[SDL_GAMEPAD_BUTTON_WEST] = true;
    raw.buttons[SDL_GAMEPAD_BUTTON_SOUTH] = true;
    raw.buttons[SDL_GAMEPAD_BUTTON_DPAD_LEFT] = true;
    const auto out = pads.apply(0, settings, raw);
    check(out.buttons == (b::a | b::left) && out.stick_directions == 0, "confirm replaces stick, D-pad unaffected");
    pads.open[0] = false;
    const auto closing = pads.apply(0, settings, raw);
    check(closing.buttons == b::left && closing.stick_directions == 0, "bound actions stay suppressed until their own release");
}

void exits() {
    eng::ExitPromptView prompt;
    check(owns_exit(prompt, 0, 0) && !owns_exit(prompt, 0, 1), "only the triggering couch player");
    prompt.active = true;
    prompt.owner = prompt.asking = 2;
    check(owns_exit(prompt, 2, -1) && !owns_exit(prompt, 1, -1), "only the online owner");
    prompt.asking = 1;
    check(!owns_exit(prompt, 1, 1) && !owns_exit(prompt, 2, 2), "never come along");
    ExitStep step;
    check(!step.buttons(300, true, true, true), "arrival mat must be left");
    step.buttons(301, false, false, false);
    check(!step.buttons(302, true, true, false), "custom or No needs manual input");
    check(!step.buttons(303, true, true, true), "do not override a manual choice");
    step = {};
    step.buttons(1, false, false, false);
    check(!step.buttons(179, true, true, true) && !step.buttons(360, true, true, true), "no delayed bounce after three seconds");
    step.buttons(361, false, false, false);
    check(step.buttons(362, true, true, true) == b::a, "press A on a fresh plain exit");
    check(!step.buttons(363, true, true, false) && !step.buttons(364, true, true, true), "stop immediately when the choice changes");
    step.buttons(365, false, false, false);
    for (int i = 0; i < 6; ++i)
        check(step.buttons(366 + i, true, true, true) == (i < 3 ? b::a : 0u), "one short press per question");
    step.buttons(372, false, false, false, false);
    check(!step.buttons(373, true, true, true, false) && !step.buttons(374, true, true, true, true),
          "switching to Go does not answer an open question");
    step.buttons(375, false, false, false, false);
    check(step.buttons(376, true, true, true, true) == b::a, "Go works on the next visit without restarting the arrival timer");
    check(!step.buttons(377, true, true, true, false) && !step.buttons(378, true, true, true, true),
          "Ask cancels any remaining A presses, also after Go is re-enabled");
}

void ground(const std::filesystem::path& data) {
    Rig rig(data, "drop_slots");
    rig.engine->flags()[4] = 1;
    if (!check(rig.enter("dng101b1"), "drop: enter the cave")) return;
    auto& engine = *rig.engine;
    auto* models = engine.get<eng::ModelCtrlManager>();
    auto at = rig.position();
    at.x += 0.5f;
    eng::Packet find;
    {
        const eng::Messenger::PortOnly scope(engine.messenger());
        engine.messenger().send(engine, "MODELCTRL", std::string_view("g_000item"), -1, "FIND_SPACE", find);
        if (!check(!find.ints.empty(), "drop: a free item model")) return;
        eng::Packet generate;
        generate.vectors.push_back(at);
        generate.ints = {25, 3};
        engine.messenger().send(engine, "MODELCTRL", std::string_view("g_000item"), find.ints[0], "GENERATE", generate);
    }
    auto* drop = models->find("g_000item", find.ints[0]);
    if (!check(drop && drop->generated && drop->item_table == 3, "drop: a generated weapon")) return;
    drop->item_device.rank = 2;
    for (int i = 0; i < 60 && drop->item_label != 0; ++i) rig.step();
    if (!check(drop->item_label == 0, "drop: player 1 can pick up the weapon")) return;
    eng::FrameCamera camera;
    eng::Vec4f clear;
    eng::ShadowFrame shadow;
    std::vector<eng::DrawItem> items, shown;
    engine.render(items, camera, clear, &shadow);
    const auto fingerprint = engine.net_fingerprint();
    const LocalSlots slots;
    DropModsHud hud;
    std::vector<HudInsert> inserts;
    hud.collect({engine, items, slots}, 0, inserts);
    if (!check(insert_after_anchors(items, inserts, shown) == 1, "drop: a single count by the visible label")) return;
    const auto& count = inserts.front();
    const auto* original = drawn_item(items, count.anchor);
    if (!check(original && count.item.geometry, "drop: the original name and added count have a visible anchor")) return;
    const auto line = engine.get<eng::TextCtlManager>()->line_of(original->geometry);
    check(line && line->layer == "ITNAMEFONT" && line->name == "font00" && count.item.geometry->positions.size() == 12,
          "drop: three glyphs beside the owner's original name");
    const auto first_colour = count.item.state.color;
    inserts.clear();
    hud.collect({engine, items, slots}, 2, inserts);
    check(inserts.size() == 1 && inserts.front().item.state.color.z < first_colour.z, "drop: minimum highlights a match in gold");
    inserts.clear();
    hud.collect({engine, items, slots}, -1, inserts);
    hud.collect({engine, items, slots}, 3, inserts);
    check(inserts.empty() && engine.net_fingerprint() == fingerprint, "drop: hidden counts leave the simulation untouched");
    const auto held = rig.player().devices.size();
    rig.press(b::a, 30);
    check(rig.player().devices.size() == held + 1 && rig.player().devices.back().rank == 2, "drop: a filtered weapon is still collectible");
    hud.collect({engine, items, slots}, 0, inserts);
    check(inserts.empty(), "drop: no stale count after pickup");
}

// Read the real list and the real font in the same picture. No window,
// controller, save or server is involved.
void bank(const std::filesystem::path& data) {
    Rig rig(data, "values");
    if (!check(rig.enter("stagml12"), "enter the lobby")) return;
    auto& engine = *rig.engine;
    auto& bank = rig.player().bank_devices;
    bank = {{0, 1, false, 2, 100}, {3, 1}, {0, 276}};
    eng::Packet packet;
    packet.ints = {0};
    packet.strings = {"BANK"};
    engine.messenger().send(engine, "SUBWND", std::nullopt, -1, "GENERATE", packet);
    rig.idle(150);
    rig.press(b::down);
    rig.press(b::a, 60);
    rig.press(b::a, 90);
    check(game_window_open(engine, 0) && !game_window_open(engine, 1), "bank input belongs to one player");
    const auto* windows = engine.get<eng::SubWindowManager>();
    const auto chosen = windows->described_device(engine, 0);
    check(chosen && chosen->pack() == bank.front().pack(), "bank exposes the selected copy with its own rank and value");
    eng::FrameCamera camera;
    eng::Vec4f clear;
    eng::ShadowFrame shadow;
    std::vector<eng::DrawItem> items, shown;
    engine.render(items, camera, clear, &shadow);
    const auto fingerprint = engine.net_fingerprint();
    const LocalSlots slots;
    ItemValuesHud hud;
    std::vector<HudInsert> inserts;
    DropModsHud drops;
    drops.collect({engine, items, slots}, 0, inserts);
    check(inserts.empty(), "the bank list gets no additional drop counts");
    ItemNeedsHud needs;
    needs.collect({engine, items, slots}, inserts);
    const auto before = inserts.size();
    hud.collect({engine, items, slots}, inserts);
    if (check(inserts.size() == before + 1, "one sell price fits alongside the native description and skill")) {
        const auto& price = inserts.back();
        const auto* original = drawn_item(items, price.anchor);
        const auto* text = engine.get<eng::TextCtlManager>();
        const auto description = original ? text->line_of(original->geometry) : std::nullopt;
        check(description && description->layer == "STWINFONT29" && description->name == "font000",
              "only the description receives a price");
        check(!price.short_caption && price.anchor_scale == 1, "keep all native glyphs at original width");
        check(insert_after_anchors(items, inserts, shown) == inserts.size(), "all inserts have a visible anchor");
        int names = 0;
        for (const auto& item : items) {
            if (!item.node || !item.geometry) continue;
            const auto line = text->line_of(item.geometry);
            if (!line || line->layer != "STWINFONT14" || !line->text || line->text->empty()) continue;
            const auto* after = drawn_item(shown, item.node);
            check(after && after->geometry == item.geometry && after->model(0, 0) == item.model(0, 0),
                  "the full name retains the native size");
            ++names;
        }
        check(names >= 3, "the native names of all three items are present");
        // Another detail already occupies this part of the last row.
        // Price collection must leave it alone, with no second price.
        hud.collect({engine, items, slots}, inserts);
        check(inserts.size() == before + 1, "no room on the final line: skip the price instead of squeezing");
    }
    check(engine.net_fingerprint() == fingerprint, "rendering the values changes no simulation state");
    rig.press(b::down, 40);
    const auto chip = windows->described_device(engine, 0);
    check(chip && chip->pack() == bank[1].pack(), "read the highlighted chip, not the previous weapon");
    rig.press(b::down, 40);
    check(!windows->described_device(engine, 0), "unidentified gear reveals no sell price");
    items.clear();
    inserts.clear();
    engine.render(items, camera, clear, &shadow);
    hud.collect({engine, items, slots}, inserts);
    check(inserts.empty(), "no stale price on an unidentified item");
}

void status_and_techniques(const std::filesystem::path& data) {
    Rig rig(data, "techniques");
    if (!check(rig.enter("stag0101"), "enter the field")) return;
    auto& engine = *rig.engine;
    const auto* actor = rig.model();
    if (!check(actor != nullptr, "a player to buff")) return;
    eng::Packet buff;
    buff.ints = {1200, 5, 5, 5, 5};
    engine.messenger().send(engine, "MODELCTRL", actor->info_name, actor->index, "SETSPEEDUP", buff);
    rig.idle(60);
    eng::FrameCamera camera;
    eng::Vec4f clear;
    eng::ShadowFrame shadow;
    std::vector<eng::DrawItem> items, shown;
    engine.render(items, camera, clear, &shadow);
    auto fingerprint = engine.net_fingerprint();
    const LocalSlots local, other = local_slots(true, false, 1);
    std::vector<HudInsert> inserts;
    StatusTimeHud time;
    time.collect({engine, items, other}, false, inserts);
    check(inserts.empty(), "the other member's timer is hidden by default");
    time.collect({engine, items, other}, true, inserts);
    check(inserts.size() == 2, "show the other member's timer and shadow when requested");
    inserts.clear();
    time.collect({engine, items, local}, false, inserts);
    check(insert_after_anchors(items, inserts, shown) == 2, "the player's own buff has a visible timer and shadow");
    check(engine.net_fingerprint() == fingerprint, "reading live timers changes no simulation state");

    // START > Skill > Techniques. Put a real technique at a four-digit
    // skill value so both chances have to fit next to its name.
    rig.press(b::start, 120);
    for (int i = 0; i < 2; ++i) rig.press(b::down, 30);
    rig.press(b::a, 90);
    auto& player = rig.player();
    const auto* db = engine.get<eng::DatabaseManager>();
    player.wazalist.clear();
    for (int row = 0; row < db->rows("pcTech"); ++row) {
        const int type = db->number("pcTech", row, "SKILL").value_or(-1);
        if (type < 6 || type > 8 || db->text("pcTech", row, "NAME").empty()) continue;
        player.wazalist.push_back(row);
        player.stats.level = 999;
        player.stats.skill[std::size_t(type)] = 1500;
        break;
    }
    if (!check(!player.wazalist.empty(), "a real technique")) return;
    for (int i = 0; i < 2; ++i) rig.press(b::down, 30);
    rig.press(b::a, 120);
    if (!check(engine.get<eng::SubWindowManager>()->techniques_player(0) == 0, "the Techniques page is open")) return;
    items.clear();
    engine.render(items, camera, clear, &shadow);
    fingerprint = engine.net_fingerprint();
    TechniqueHud technique;
    inserts.clear();
    const auto* folder = technique.collect({engine, items, local}, inserts);
    check(insert_after_anchors(items, inserts, shown) == 3, "the real techniques row shows rank and both chances");
    if (!check(folder != nullptr, "the native MP Techniques folder is available")) return;
    const auto before = shown;
    fit_technique_folder(shown, nullptr);
    for (std::size_t i = 0; i < shown.size(); ++i)
        if (shown[i].model.m != before[i].model.m) check(false, "no folder leaves the drawing alone");
    fit_technique_folder(shown, folder);
    bool wider = false;
    for (std::size_t i = 0; i < shown.size(); ++i) {
        if (shown[i].model.m == before[i].model.m) continue;
        check(shown[i].owner == folder, "only the MP Techniques artwork changes width");
        wider = true;
    }
    check(wider, "the folder has room for both rates");
    check(engine.net_fingerprint() == fingerprint, "showing the odds does not roll the dice");
}
} // namespace

int main(int argc, char** argv) {
    try {
        columns();
        drop_labels();
        times();
        buttons();
        exits();
        if (const auto data = test_data(argc, argv); !data.empty()) {
            ground(data);
            bank(data);
            status_and_techniques(data);
        }
        return finish("comfort HUD");
    } catch (const std::exception& e) {
        std::cerr << "comfort HUD: " << e.what() << '\n';
        return 1;
    }
}
