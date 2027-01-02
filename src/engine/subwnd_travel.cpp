#include "subwnd_travel.hpp"
#include "dw4/engine/difficulty.hpp"
#include "dw4/engine/security_hole.hpp"
#include "dw4/engine/weekly_rules.hpp"

#include "dw4/i18n/game_text.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <string_view>

// The lobby fast travel's window (0.3.2), drawn with the pause menu's own
// parts: the title bar, the Device Folder's list frame with its page arrows
// and page numbers, and the message window. Like every window it runs in the
// simulation on the owner's pad. Its texts are the port's own (English,
// docs/L10N.md; the font has no slash).

namespace dw4::engine::subwnd {
namespace {
constexpr std::array<const char*, 12> kLines{"font000", "font001", "font002", "font003", "font004", "font005",
                                             "font006", "font007", "font008", "font009", "font010", "font011"};
constexpr const char *kList = "STWINFONT14", *kPages = "STWINFONT23", *kMessage = "STWINFONT29";
constexpr int kMessageLines = 3;
const Vec3f kListCursor{-121.0f, 128.0f, 0.0f}, kArrowLeft{-146.0f, 25.0f, 0.0f}, kArrowRight{85.0f, 25.0f, 0.0f}; // the folder's
// The button that opened the window is a direction of its cursor: no list
// before it is up (at most this many updates).
constexpr int kReleaseWait = 60;

constexpr const char* kTitle = "Fast Travel";
constexpr const char* kPlayersTitle = "Players";
constexpr const char* kHere = "You are in this part of the lobby.";
constexpr const char* kThere = "Another part of the lobby.";
constexpr const char* kTurn = "Left and right: the other parts.";
constexpr const char* kTogether = "Everybody travels along.";

std::u16string utf16(std::string_view text) { return i18n::utf8_to_utf16(text).value_or(u"?"); }

struct TravelWindow : Window {
    struct Line {
        std::string text; // UTF-8
        bool enabled = true;
        int choice = -1;
        bool operator==(const Line&) const = default;
    };
    int page{}, line{};
    int known{};            // the pages the arrows were drawn for
    int chosen = -1;        // what `selection` is once the window is gone
    bool parted{};          // it closed by itself, not from outside
    int release{};
    bool dimmed{};          // the stage's layers are off
    bool asked{};           // a pick said `wait`
    bool retry{};           // reserve this row until this window closes, even if the offer expires
    std::vector<Line> rows; // the page as drawn
    std::string message;

    int pages(Engine& engine) const { return int(travel::kParts) + 1 + (travel_players_page(engine) ? 1 : 0); }
    bool challenges() const { return page == known - 1; }
    bool players() const { return page >= int(travel::kParts) && !challenges(); }

    std::vector<Line> challenges_list(Engine& engine) const {
        std::vector<Line> list;
        const auto* sys = engine.get<GameSystem>();
        const auto& l = engine.timed_lobby();
        const bool regular = !engine.cheats().randomizer.active();
        const bool allowed = sys && regular && sys->difficulty >= 0 && sys->difficulty < int(timed::caps.size()) &&
            (is_ultimate(sys->difficulty) ? timed::ultimate_unlocked(engine) : engine.flag_on(406));
        const bool eligible = regular && (!is_ultimate(l.offer.difficulty) || timed::ultimate_unlocked(engine));
        const auto add = [&](std::string name, bool on, int row) {
            list.push_back({std::move(name), on, on ? timed::kFirstChoice + row : -1});
        };
        if (retry) list.push_back({"Retry solo", timed::solo_retry(engine) >= 0, timed::kRetrySolo});
        if (engine.online().enabled && l.notice == 1) {
            add("Accept invitation", eligible, 4);
            add("Decline", true, 5);
            return list;
        } else if (engine.online().enabled && l.notice == 2) {
            if (l.leading) add("Start now", eligible, 6);
            else list.push_back({"Waiting for leader", false, timed::kFirstChoice + 6});
            return list;
        }
        add(engine.online().enabled ? "Boss Rush solo" : "Boss Rush", allowed, 0);
        if (engine.online().enabled) add("Boss Rush party", allowed, 1);
        add(engine.online().enabled ? "All bosses solo" : "All bosses", allowed, 7);
        if (engine.online().enabled) {
            add("All bosses party", allowed, 8);
            const auto& w = l.weekly;
            const bool available = regular && w.week && w.cap && timed::weekly_unlocked(engine, w.difficulty);
            add("Weekly solo", available, 2);
            add("Weekly party", available, 3);
        }
        return list;
    }

    std::string rules(Engine& engine) const {
        if (rows.empty() || line < 0 || line >= int(rows.size())) return {};
        const auto& row = rows[std::size_t(line)];
        const auto& l = engine.timed_lobby();
        const auto* sys = engine.get<GameSystem>();
        if (row.choice == timed::kRetrySolo) {
            if (!row.enabled) return "Retry unavailable.";
            const auto& last = engine.timed_run().rules;
            return std::string(timed::title(last.kind, last.course)) + "\nLevel " + std::to_string(last.cap) + " at most.\nRetry solo";
        }
        if (row.choice == timed::kFirstChoice + 5) return "Stay in the lobby.";
        if (engine.cheats().randomizer.active()) return "Not with Randomizer.";
        constexpr std::array difficulties{"Normal", "Hard", "Very Hard", "Ultimate"};
        static_assert(difficulties.size() == timed::caps.size());
        if (row.choice >= timed::kFirstChoice + 4 && row.choice <= timed::kFirstChoice + 6 && l.offer.difficulty < difficulties.size())
            return std::string(timed::title(l.offer.kind, l.offer.course)) + "\n" + difficulties[l.offer.difficulty] +
                " Lv " + std::to_string(l.offer.cap) + " max\n" +
                (l.leading ? std::to_string(l.offer.players) + " ready. " : "") + std::to_string(l.offer_seconds) + " s left.";
        if (row.text.starts_with("Weekly")) {
            const auto& w = l.weekly;
            if (!w.week || !w.cap || w.difficulty >= difficulties.size()) return "No challenge this week.";
            const auto details = std::string(timed::title(w.kind, w.course)) + "\n" + difficulties[w.difficulty] +
                " Lv " + std::to_string(w.cap) + " max. " + std::to_string(l.week_minutes / 60) +
                "h " + std::to_string(l.week_minutes % 60) + "m left\n";
            if (!row.enabled) return details + "Open this difficulty first.";
            return details + timed::weekly_rules(w).label();
        }
        if (sys && !is_ultimate(sys->difficulty) && !engine.flag_on(406)) return "Finish the story once first.";
        if (!sys || !row.enabled) return "Open this difficulty first.";
        return std::string(row.choice >= timed::kFirstChoice + 7 ? "13 bosses. Lv " : "The Finals. Lv ") + std::to_string(timed::caps[sys->difficulty]) +
            " max\nEXP only. Disks are spent.\nHold Down 2 s to leave.";
    }

    std::vector<Line> read(Engine& engine) const {
        std::vector<Line> out;
        if (challenges()) return challenges_list(engine);
        if (players()) {
            for (const auto& row : travel_player_lines(engine)) out.push_back({row.text, row.enabled, -1});
        } else {
            if (hole::lobby_available(engine)) out.push_back({"Digivolve", true, hole::kLobbyChoice});
            for (const auto* place : travel::open_places(engine, travel::Part(page)))
                out.push_back({place->name, true, travel::kFirstPoint + place->id});
        }
        if (out.empty()) out.push_back({" ", false, -1}); // (the cursor stands on a line)
        if (out.size() > kLines.size()) out.resize(kLines.size());
        return out;
    }
    std::string words(Engine& engine) const {
        if (challenges()) return rules(engine);
        if (players()) return travel_players_message(engine);
        const auto* sys = engine.get<GameSystem>();
        int joined = 0;
        for (int slot = 0; slot < 4 && sys; ++slot) joined += sys->players[std::size_t(slot)].joined ? 1 : 0;
        std::string out = travel::part_of(engine.stage_name()) == travel::Part(page) ? kHere : kThere;
        out += std::string("\n") + kTurn;
        if (travel::kEverybodyTravels && joined > 1) out += std::string("\n") + kTogether;
        return out;
    }
    void draw(Engine& engine) {
        textset(engine, "STWINFONT13", "font000", std::string(challenges() ? "Challenges" : players() ? kPlayersTitle : travel::part_title(travel::Part(page))));
        for (std::size_t i = 0; i < kLines.size(); ++i) {
            const bool shown = i < rows.size();
            if (shown) {
                textset(engine, kList, kLines[i], utf16(rows[i].text));
                textctl(engine, kList, kLines[i], rows[i].enabled ? "DEFAULTCOLOR" : "CANCELCOLOR");
            }
            switch_line(engine, kList, kLines[i], shown);
        }
        textset(engine, kPages, "font000", std::string(1, char('1' + page)));
        textset(engine, kPages, "font001", std::string(1, char('0' + known)));
    }
    void say(Engine& engine, bool always) {
        auto now = words(engine);
        if (!always && now == message) return;
        message = std::move(now);
        std::string_view rest = message;
        for (int i = 0; i < kMessageLines; ++i) {
            const auto end = i + 1 < kMessageLines ? rest.find('\n') : std::string_view::npos;
            const auto part = rest.substr(0, end);
            textset(engine, kMessage, kLines[std::size_t(i)], utf16(part.empty() ? " " : part));
            rest = end == std::string_view::npos ? std::string_view{} : rest.substr(end + 1);
        }
    }
    // The cursor's lines. On the players' page A always answers: a grey line
    // may turn white under it, and the page says why it is grey.
    void lines_of(Select& select) const {
        select.count = int(rows.size());
        select.enabled.clear();
        for (const auto& row : rows) select.enabled.push_back(row.enabled || players() || challenges() ? 1 : 0);
    }
    bool idle(Engine& engine, const Select& select) const {
        Packet p;
        engine.messenger().send(engine, "SELECTCTRL", select.cursor, player, "ISFO2TOP", p);
        return !p.bools.empty() && !p.bools[0];
    }
    const PadState& pad(Engine& engine) const { return engine.pads()[std::size_t(engine.pad_reader_slot(player, player))]; }

    // The status window's order: the dimmed stage, then the frames.
    void open(Engine& engine) {
        if (sub == 0) {
            for (const char* layer : {"WN01", "WN00"}) { // (the manager shows them again)
                Packet p;
                p.strings = {layer, "DISPOFF"};
                engine.messenger().send(engine, "LAYERCTL", std::nullopt, -1, "SWITCH", p);
            }
            add_child<Title00>(engine);
            set_sub(1);
        } else if (sub == 1) {
            if (model_in(engine, "i_stback", 0, "SQ_OPEN")) return;
            layers(engine, false);
            dimmed = true;
            add_child<Title02>(engine);
            const auto part = travel::part_of(engine.stage_name());
            page = part ? int(*part) : 0;
            known = pages(engine);
            retry = timed::solo_retry(engine) >= 0;
            if (retry) page = known - 1;
            open_model(engine, "i_sttitle", 0, "SQ_OPEN", "SQ_CLOSE");
            open_model(engine, "i_stfolder", 0, "SQ_AWINONOPEN", "SQ_CLOSE");
            open_model(engine, "i_stcursorleft", 0, page > 0 ? "SQ_SELECT" : "SQ_HIDE", "SQ_CLOSE", kArrowLeft);
            open_model(engine, "i_stcursorright", 0, page < known - 1 ? "SQ_SELECT" : "SQ_HIDE", "SQ_CLOSE", kArrowRight);
            const std::string blank = " ";
            text(engine, "STWINFONT12", "font000", std::string(kTitle), "LEFT");
            text(engine, "STWINFONT13", "font000", blank, "LEFT");
            for (const char* at : kLines) text(engine, kList, at, blank, "LEFT");
            for (int i = 0; i < 2; ++i) text(engine, kPages, kLines[std::size_t(i)], blank, "RIGHT");
            for (int i = 0; i < kMessageLines; ++i) text(engine, kMessage, kLines[std::size_t(i)], blank, "LEFT");
            set_sub(2);
        } else if (!model_in(engine, "i_messwn", 0, "SQ_STOPEN")) {
            if ((pad(engine).buttons.held & travel::kButton) && ++release < kReleaseWait) return;
            next_state(1);
        }
    }

    void list(Engine& engine) {
        if (step == 0) { // the cursor comes (again) on `line`
            rows = read(engine);
            draw(engine);
            say(engine, true);
            auto& select = add_child<SelectE1>(engine);
            line = std::min(line, int(rows.size()) - 1);
            selection = line;
            select.position = kListCursor;
            select.initial = line;
            lines_of(select);
            mark();
            set_step(1);
            return;
        }
        // (Its yes may follow another line of the server's: `asked` stays.)
        asked = asked && travel_players_page(engine);
        if (asked && travel_players_accepted(engine)) { // the server moves the player: nothing is chosen
            set_sub(1);
            return;
        }
        if (child_done()) {
            pick(engine);
            return;
        }
        auto* select = find_child<SelectE1>();
        if (!select || selection == -1 || !idle(engine, *select)) return;
        line = selection;
        bool top = false; // the cursor starts over
        if (const int count = pages(engine); count != known) { // the players' page came or went with its list
            const bool last = challenges();
            known = count;
            if (last || page >= known) {
                page = known - 1;
                top = true;
            }
            model(engine, "i_stcursorright", 0, page < known - 1 ? "SQ_SELECT" : "SQ_HIDE");
            draw(engine);
        }
        top = top || turn_list_page(engine, page, known, false) || turn_list_page(engine, page, known, true);
        auto now = read(engine);
        // (New friends stand at the end: they join where that does not move the cursor.)
        top = top || now.size() < rows.size() || (now.size() > rows.size() && line == 0);
        if (!top) now.resize(rows.size());
        if (top || now != rows) {
            rows = std::move(now);
            draw(engine);
        }
        if (top) {
            line = 0;
            lines_of(*select);
            select->next_state(4);
        }
        say(engine, top);
    }
    // The cursor is gone: B, or A on a line.
    void pick(Engine& engine) {
        if (selection == -1) {
            set_sub(1);
            return;
        }
        line = std::clamp(selection, 0, int(rows.size()) - 1);
        if (players()) {
            const auto answer = travel_players_page(engine) ? travel_players_pick(engine, line) : TravelPick{};
            asked = asked || answer.what == TravelPick::Do::wait;
            if (answer.what == TravelPick::Do::leave) chosen = answer.choice;
            if (answer.what == TravelPick::Do::refuse) {
                Packet p;
                p.strings.emplace_back("CURSOR_NG");
                engine.messenger().send(engine, "SOUND", std::nullopt, -1, "PLAY", p);
            }
        } else if (challenges() && !rows[std::size_t(line)].enabled) {
            Packet p;
            p.strings.emplace_back("CURSOR_NG");
            engine.messenger().send(engine, "SOUND", std::nullopt, -1, "PLAY", p);
        } else chosen = rows[std::size_t(line)].choice;
        if (chosen >= 0) set_sub(1);
        else set_step(0);
    }

    // Everything but the dimmed stage closes, then that one.
    void shut_frames(Engine& engine) {
        if (step == 0) {
            tidy(engine);
            close_models(engine);
            clear_lines(engine);
            for (std::size_t i = 1; i < children.size(); ++i)
                if (children[i]->state < 2) children[i]->next_state(2);
            set_step(1);
            return;
        }
        if (model_running(engine, "i_messwn", 0)) return;
        for (const auto& frame : models)
            if (model_running(engine, frame.name, frame.index)) return;
        models.clear();
        parted = true;
        next_state(2);
    }
    void tidy(Engine& engine) {
        for (const char* at : kLines) textctl(engine, kList, at, "DEFAULTCOLOR");
        if (const auto* select = find_child<SelectE1>()) { // (still open: a close from outside or the server's yes)
            Packet p;
            engine.messenger().send(engine, "SELECTCTRL", select->cursor, player, "REMOVE", p);
        }
    }

    void update(Engine& engine) override {
        if (state == 2) {
            // Closed from outside (the Gate Disk, a move the server ordered):
            // nothing is chosen, whatever the cursor wrote last.
            if (!parted) {
                chosen = -1;
                tidy(engine);
            }
            if (dimmed) layers(engine, true);
            dimmed = false;
        }
        if (close_states(engine)) selection = running ? -1 : chosen;
        else if (state == 0) open(engine);
        else if (sub == 0) list(engine);
        else shut_frames(engine);
    }
};
} // namespace

std::unique_ptr<Window> make_travel_window() { return std::make_unique<TravelWindow>(); }

} // namespace dw4::engine::subwnd
