// The console F1 menu's Digimon Lexicon (docs/CONSOLE_MENU.md 5): the list
// and an entry. (The PC's F1 menu has the same as a tab, f1_lexicon.cpp;
// both show lexicon_view.hpp's words.)
#include "console_builder.hpp"

#include "lexicon_data.hpp"
#include "lexicon_loot.hpp"
#include "lexicon_texts.hpp"
#include "lexicon_view.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/randomizer_options.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace dw4::game::console {
namespace {

std::string entry_page(int kind) {
    char id[16];
    std::snprintf(id, sizeof id, "kind.%02d", kind);
    return id;
}
std::string entry_row(int kind) { return "lexicon." + entry_page(kind); }

bool can_inspect(const F1Actions& actions) {
    return actions.lexicon_inspect && actions.lexicon_inspect() && actions.engine && actions.lexicon_texts;
}

void stats_link(Builder& b, int kind) {
    if (can_inspect(b.a))
        b.link("lexicon.inspect", "Enemy stats", "inspect." + std::to_string(kind)).from_top = true;
}

void stats_page(Builder& b, int kind) {
    // Bookmarks can outlive an authenticated world, including a change
    // of account. Recheck even if the player opened the page previously.
    if (!can_inspect(b.a)) {
        b.page.valid = false;
        return;
    }
    static LexiconEnemyChoice choice;
    if (b.st.nav.focus_id.empty()) {
        choice = {};
        choice.choose_kind(kind);
    }
    const auto page = b.a.lexicon_texts().inspect(b.a.engine(), choice);
    b.choice("lexicon.enemy", "Enemy", page.kinds, choice.kind, [](int i) { choice.choose_kind(i); });
    if (!page.places.empty()) {
        b.choice("lexicon.area", "Place", page.places, choice.place, [](int i) { choice.choose_place(i); });
        b.choice("lexicon.grade", "Difficulty", {kLexiconDifficulties.begin(), kLexiconDifficulties.end()}, choice.difficulty,
                 [](int i) { choice.choose_difficulty(i); });
        if (!page.rows.empty())
            b.choice("lexicon.record", "Record", page.rows, choice.row, [](int i) { choice.row = i; });
    }
    if (!page.title.empty()) b.section(page.title);
    for (const auto& [label, value] : page.values) {
        auto& row = b.add(RowKind::entry, "lexicon.stat." + label, label);
        row.no_ok = row.right_value = true;
        row.right = value;
    }
    if (!page.note.empty()) b.info(page.note);
}

std::string loot_id(int kind, int place, int d) {
    return "loot." + std::to_string(kind) + "." + std::to_string(place) + "." + std::to_string(d);
}

void loot_page(Builder& b, const AchievementProfile& book, int kind, int id, int d) {
    // Validate every frame: a bookmarked page can reopen in a different
    // account's book, or after leaving an online game.
    const auto entry = lexicon_entry_page(book, kind, lexicon_page_order());
    const auto place = std::find_if(entry.places.begin(), entry.places.end(), [id](const auto& p) { return p.id == id; });
    if (place == entry.places.end() || !place->locked.empty() || d < 0 || d > 3 || !place->seen[std::size_t(d)]) {
        b.page.valid = false;
        return;
    }
    b.section(entry.name + " - " + place->name);
    auto& buttons = b.add(RowKind::cells, "lexicon.difficulty", kLexiconDifficulties[std::size_t(d)]);
    // NavCore remembers a cell by row id across pages. Start on this
    // list's difficulty, then leave the cursor free to move until A.
    if (b.st.nav.focus_id.empty()) b.st.nav.cells[buttons.id] = d;
    const auto show = [&st = b.st, kind, id](int next) {
        st.nav.cells["lexicon.difficulty"] = next;
        st.nav.replace_page(loot_id(kind, id, next));
        st.reveal = true;
    };
    constexpr std::array labels = {"N", "H", "VH", "U"};
    for (int i = 0; i < 4; ++i) {
        auto& cell = buttons.cells.emplace_back();
        cell.label = labels[std::size_t(i)];
        if (!place->seen[std::size_t(i)])
            cell.locked = std::string("Meet it here on ") + kLexiconDifficulties[std::size_t(i)] + " first.";
        else cell.run = [show, i] { show(i); };
    }
    if (const int next = place->step(d, 1); next != d)
        b.page.step = [show, prev = place->step(d, -1), next](int dir) { show(dir < 0 ? prev : next); };
    const auto* loot = b.a.lexicon_texts && b.a.engine ? b.a.lexicon_texts().loot(b.a.engine(), id) : nullptr;
    if (!loot || loot->failed) {
        b.info(loot ? "Could not read the loot lists." : "Reading the loot lists...");
        return;
    }
    const auto& run = b.a.engine().cheats().randomizer;
    if (const auto it = loot->elements.find(kind); it != loot->elements.end()) {
        const auto& values = it->second;
        b.section("Elements");
        b.info((run.options & engine::randomizer::option::weak_points) ? kLexiconShuffled : kLexiconResists);
        for (std::size_t i = 0; i < values.names.size(); ++i) {
            auto& row = b.add(RowKind::entry, "lexicon.element." + std::to_string(i), values.names[i]);
            row.no_ok = row.right_value = true;
            row.right = values.resistance(i);
        }
        b.info("Least resistance: " + values.weakest());
    }
    const auto& summary = loot->for_kind(kind, d);
    if (summary.empty()) {
        b.info(place->chests ? kLexiconChests : kLexiconNoDrops);
        return;
    }
    b.section("Loot");
    b.info(run.drops() ? kLexiconMixedDrops : kLexiconBaseDrops);
    static int party = 0, table = 0;
    b.choice("lexicon.party", "Drop rates", {"Overview", "1 player", "2 players", "3 players", "4 players"}, party,
             [](int next) { party = next; table = 0; });
    const auto& variants = loot->variants(kind, d, party);
    if (party && variants.empty()) {
        b.info(kLexiconNoDrops);
        return;
    }
    if (party) {
        table = std::clamp(table, 0, int(variants.size()) - 1);
        std::vector<std::string> lists;
        for (std::size_t i = 0; i < variants.size(); ++i) lists.push_back(variants[i].label(i));
        b.choice("lexicon.wave", "Wave", std::move(lists), table, [](int next) { table = next; });
        b.info(kLexiconRolls);
    }
    const auto& rows = party ? variants[std::size_t(table)].items : summary;
    if (rows.empty()) b.info(kLexiconNoDrops);
    std::string group;
    int number = 0;
    for (const auto& item : rows) {
        if (item.group != group) b.section(group = item.group);
        Row& r = b.add(RowKind::entry, "lexicon.item." + std::to_string(++number), item.menu_name());
        r.no_ok = r.right_value = true;
        r.right = party ? item.odds() : item.band;
        if (!party && item.last) r.note = "Last in wave";
    }
}

// ---- The list: the head with the order's button, a row a kind. X is the
// button on every row. A kind nobody met has a row like the others, so the
// list is as long as it will ever be, but nothing opens there.
void list_page(Builder& b, const AchievementProfile& book) {
    const auto order = lexicon_page_order();
    const auto list = lexicon_list(book, order);
    const auto next_order = [&st = b.st, order] {
        lexicon_page_order() = lexicon_next_order(order);
        menu_log("menu: Lexicon > " + lexicon_order_text(lexicon_page_order()));
        // (The new order from its top.)
        st.nav.focus_id.clear();
        st.nav.focus = -1;
        st.nav.scroll = 0;
        st.reveal = true;
    };
    Row& head = b.info(list.found, InfoTone::normal);
    head.note = " - " + list.defeated;
    head.button = lexicon_order_text(order);
    head.button_run = next_order;
    if (b.a.lexicon_notes) b.infos_of(b.a.lexicon_notes());
    stats_link(b, 0);
    for (const auto& line : list.rows) {
        Row& r = b.add(line.found ? RowKind::link : RowKind::entry, entry_row(line.kind), line.name);
        r.desc = line.place;
        r.right = line.count;
        r.unit = line.unit;
        r.right_value = line.found;
        r.tile = line.tile;
        r.unknown = r.no_ok = !line.found;
        r.second_run = next_order;
        r.second_hint = "Order";
        if (!line.found) continue;
        r.target = entry_page(line.kind);
        r.from_top = true;
        r.picture = [pictures = b.a.lexicon_pictures, kind = line.kind](int, int) {
            return pictures ? pictures->small(kind) : std::nullopt;
        };
    }
    if (!list.before.empty()) b.info(list.before);
}

// ---- An entry: the figure with the card and the numbers, then the places.
void kind_page(Builder& b, const AchievementProfile& book, int kind) {
    const auto entry = lexicon_entry_page(book, kind, lexicon_page_order());
    if (!entry.found) {
        b.page.valid = false;
        return;
    }
    // (B comes back to the row of the entry shown last.)
    b.st.nav.memo("lexicon").row = entry_row(kind);
    if (entry.next) {
        b.page.step = [&st = b.st, previous = entry.previous, next = entry.next](int dir) {
            st.nav.replace_page(entry_page(dir < 0 ? previous : next));
            st.reveal = true;
            menu_log("menu: page " + st.nav.path());
        };
    }
    Row& card = b.add(RowKind::portrait, "lexicon.card", entry.name);
    card.tile = entry.tile;
    card.picture = [pictures = b.a.lexicon_pictures, kind](int width, int height) {
        return pictures ? pictures->large(kind, width, height) : std::nullopt;
    };
    if (b.a.lexicon_texts && b.a.engine)
        if (const auto* text = b.a.lexicon_texts().of(b.a.engine(), kind)) {
            card.value = one_paragraph(text->type);
            card.desc = one_paragraph(text->description);
            if (!text->attack.empty()) card.facts.push_back({"Attack", one_paragraph(text->attack), LexiconFact::Look::plain});
        }
    card.facts.insert(card.facts.end(), entry.facts.begin(), entry.facts.end());
    // Where the first place does not show beside the figure (an upright
    // phone, a low window) the figure takes the focus first, else the page
    // would open below it.
    const Layout& layout = b.st.layout[b.st.last_place];
    card.focus_portrait = entry.places.empty() || (layout.valid && (layout.width < 300 || layout.view < 330));
    card.no_ok = true;
    stats_link(b, kind);
    b.section("Places and loot");
    for (const auto& place : entry.places) {
        Row& r = b.add(RowKind::link, "lexicon.place." + std::to_string(place.id), place.name);
        r.note = place.region;
        r.desc = place.difficulties;
        r.locked = place.locked;
        r.target = loot_id(kind, place.id, place.step(-1, 1));
        r.from_top = true;
    }
    if (!entry.unknown.empty()) b.info(entry.unknown);
    if (entry.next) {
        // (L1 / R1 for a finger.)
        Row& r = b.add(RowKind::cells, "lexicon.step", "Other entries");
        r.cells.resize(2);
        r.cells[0].label = "Previous";
        r.cells[0].run = [step = b.page.step] { step(-1); };
        r.cells[1].label = "Next";
        r.cells[1].run = [step = b.page.step] { step(1); };
    }
}

} // namespace

void lexicon_page(Builder& b, const std::string& sub) {
    if (!b.a.lexicon_book) {
        b.info("The Lexicon is not here in this run.");
        return;
    }
    const auto& book = b.a.lexicon_book();
    int kind{}, place{}, difficulty{};
    if (sub.empty()) list_page(b, book);
    else if (sub.rfind("inspect.", 0) == 0) stats_page(b, std::atoi(sub.c_str() + 8));
    else if (sub.rfind("kind.", 0) == 0) kind_page(b, book, std::atoi(sub.c_str() + 5));
    else if (std::sscanf(sub.c_str(), "loot.%2d.%2d.%1d", &kind, &place, &difficulty) == 3)
        loot_page(b, book, kind, place, difficulty);
    else b.page.valid = false;
}

std::string lexicon_title(const std::string& sub) {
    if (sub.rfind("inspect.", 0) == 0) return "Enemy stats";
    if (sub.rfind("loot.", 0) == 0) return "Loot";
    const auto* kind = sub.rfind("kind.", 0) == 0 ? lexicon_kind(std::atoi(sub.c_str() + 5)) : nullptr;
    return kind ? kind->name : "Lexicon";
}

} // namespace dw4::game::console
