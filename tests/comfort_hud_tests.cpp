// Usage: dw4_comfort_hud_tests [DATA_ROOT]
#include "comfort_rig.hpp"
#include "exit_answer.hpp"
#include "hud_item_values.hpp"
#include "hud_status_time.hpp"
#include "hud_technique.hpp"
#include "window_pads.hpp"

namespace {
using namespace comfort;
using namespace dw4::game;
using value_line::Columns;

void columns() {
    check(item_values({0, 1, false, 3, 5}, 3280, false) == Columns{"M3", "+5", "3280B"}, "weapon columns and sell price");
    check(item_values({1, 2, false, 1, 17}, 123, true) == Columns{"M1", "+17", ""}, "native sale price once");
    check(item_values({2, 1, false, 0, 23}, 100, false) == Columns{"", "+23", "100B"}, "board has no Mods");
    check(item_values({3, 1, true, 2, 0}, 15, false) == Columns{"", "", "15B"}, "chip socket marker is not a Mod");
    constexpr int unknown[] = {276, 31, 44, 185};
    for (int type = 0; type < 4; ++type)
        check(item_values({type, unknown[type], false, 5, 800}, 23600, false) == Columns{}, "unidentified device stays unknown");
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
    const auto rows = windows->shown_devices(engine, 0);
    check(rows.size() == bank.size() && rows.front().item.pack() == bank.front().pack(), "bank exposes only its displayed page");

    eng::FrameCamera camera;
    eng::Vec4f clear;
    eng::ShadowFrame shadow;
    std::vector<eng::DrawItem> items, shown;
    engine.render(items, camera, clear, &shadow);
    const auto fingerprint = engine.net_fingerprint();
    const LocalSlots slots;
    ItemValuesHud hud;
    std::vector<HudInsert> inserts;
    hud.collect({engine, items, slots}, inserts);
    check(inserts.size() == 4, "real bank: three weapon columns and chip price only");
    for (const auto& insert : inserts)
        check(insert.anchor_scale >= value_line::min_caption && insert.anchor_scale <= 1, "readable original name width");
    check(insert_after_anchors(items, inserts, shown) == inserts.size(), "all value lines on the visible rows");
    const auto* font = engine.get<eng::TextCtlManager>()->font("MINIMUM");
    if (check(font && !inserts.empty(), "the bank font and first row are present")) {
        const auto* original = drawn_item(items, inserts.front().anchor);
        if (!check(original != nullptr, "first row belongs to the bank")) return;
        auto name = *original;
        GameTextLine long_name;
        name.geometry = &long_name.get(*font, u"Very long weapon description 23");
        name.model = eng::scaling(1, 1, 1);
        value_line::Cache cache;
        inserts.clear();
        value_line::append(name, *font, {"M5", "+999", "48200B"}, {1.4f, 2.4f, 3.4f}, 1.68f, false, cache, 99, inserts);
        if (!check(inserts.size() == 3 && inserts.front().short_caption, "abbreviate a long name instead of dropping the columns")) return;
        check(insert_after_anchors({name}, inserts, shown) == 3 && shown.size() == 4, "copy the shortened row and all columns");
        const auto* short_name = shown.front().geometry;
        check(short_name != name.geometry && short_name->positions.size() < name.geometry->positions.size(),
              "only the picture is shortened");
        check(std::equal(short_name->texcoords.end() - 16, short_name->texcoords.end(), name.geometry->texcoords.end() - 16),
              "the identifying suffix remains");
        float edge = 0;
        for (const auto& item : shown) {
            float left = 1.68f, right = 0;
            for (const auto& p : item.geometry->positions) {
                const float x = eng::transform_point(p, item.model).x;
                left = std::min(left, x);
                right = std::max(right, x);
            }
            const float floor = &item == &shown.front() ? value_line::min_caption : value_line::min_value;
            check(item.model(0, 0) >= floor - 0.0001f, "each text part keeps its minimum width");
            check(left >= edge - 0.0001f && right <= 1.68f, "the columns do not overlap one another or the next field");
            edge = right;
        }
    }
    check(engine.net_fingerprint() == fingerprint, "rendering the values changes no simulation state");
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
        times();
        buttons();
        exits();
        if (const auto data = test_data(argc, argv); !data.empty()) {
            bank(data);
            status_and_techniques(data);
        }
        return finish("comfort HUD");
    } catch (const std::exception& e) {
        std::cerr << "comfort HUD: " << e.what() << '\n';
        return 1;
    }
}
