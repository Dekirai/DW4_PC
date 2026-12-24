// The console F1 menu's Digimon Lexicon (docs/CONSOLE_MENU.md 5): the list
// and an entry. (The PC's F1 menu has the same as a tab, f1_lexicon.cpp;
// both show lexicon_view.hpp's words.)
#include "console_builder.hpp"

#include "lexicon_data.hpp"
#include "lexicon_texts.hpp"
#include "lexicon_view.hpp"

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
    b.section("Places");
    for (const auto& place : entry.places) {
        Row& r = b.add(RowKind::entry, "lexicon.place." + std::to_string(place.id), place.name);
        r.note = place.region;
        r.right = place.difficulties;
        r.right_value = true;
        r.no_ok = true;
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
    if (sub.empty()) list_page(b, book);
    else if (sub.rfind("kind.", 0) == 0) kind_page(b, book, std::atoi(sub.c_str() + 5));
    else b.page.valid = false;
}

std::string lexicon_title(const std::string& sub) {
    const auto* kind = sub.rfind("kind.", 0) == 0 ? lexicon_kind(std::atoi(sub.c_str() + 5)) : nullptr;
    return kind ? kind->name : "Lexicon";
}

} // namespace dw4::game::console
