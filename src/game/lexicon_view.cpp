#include "lexicon_view.hpp"

#include "achievement_view.hpp"

#include <algorithm>
#include <bit>
#include <ctime>

namespace dw4::game {
namespace {

// A kind that is nothing but a boss: it is won, not counted by its last hit.
bool only_boss(const LexiconKind& kind) { return kind.boss_places && kind.boss_places == kind.places; }

std::string more_places(int count, const char* tail) {
    return std::to_string(count) + (count == 1 ? " more place" : " more places") + tail;
}

std::string first_letter(const char* name) { return std::string(name, 1); }

} // namespace

LexiconList lexicon_list(const AchievementProfile& book, LexiconOrder order) {
    LexiconList list;
    const auto totals = lexicon_totals(book);
    list.found = std::to_string(totals.found) + " of " + std::to_string(kLexiconKinds) + " found";
    list.defeated = grouped_number(totals.kills) + " defeated";
    if (totals.before == 1) list.before = "1 earlier defeat was not counted by kind.";
    else if (totals.before > 1) list.before = grouped_number(totals.before) + " earlier defeats were not counted by kind.";
    for (const int id : lexicon_order(book, order)) {
        const auto& kind = *lexicon_kind(id);
        const auto entry = lexicon_entry(book, id);
        LexiconRow row;
        row.kind = id;
        row.found = entry.found();
        if (!row.found) {
            row.name = "???";
            row.place = std::string("Somewhere in ") + lexicon_area_name(kind.area);
            row.count = "Not found";
            row.tile = "?";
            list.rows.push_back(std::move(row));
            continue;
        }
        row.name = kind.name;
        row.tile = first_letter(kind.name);
        // (No place yet: a shuffled run notes none, nor do the start values.)
        const auto met = entry.met_places();
        const int count = std::popcount(met);
        row.place = count == 0 ? lexicon_area_name(kind.area) : lexicon_places()[std::size_t(std::countr_zero(met))].name;
        if (count > 1) row.place += " and " + more_places(count - 1, "");
        const bool boss = only_boss(kind);
        row.count = grouped_number(boss ? entry.wins : entry.kills);
        row.unit = boss ? "won" : "defeated";
        list.rows.push_back(std::move(row));
    }
    return list;
}

LexiconOrder& lexicon_page_order() {
    static LexiconOrder order = LexiconOrder::story;
    return order;
}

LexiconOrder lexicon_next_order(LexiconOrder order) {
    switch (order) {
    case LexiconOrder::story: return LexiconOrder::name;
    case LexiconOrder::name: return LexiconOrder::most_defeated;
    case LexiconOrder::most_defeated: return LexiconOrder::not_found;
    case LexiconOrder::not_found: break;
    }
    return LexiconOrder::story;
}

std::string lexicon_order_text(LexiconOrder order) { return std::string("Order: ") + lexicon_order_name(order); }

int LexiconMetPlace::step(int difficulty, int direction) const {
    for (int i = 0; i < 4; ++i) {
        difficulty = (difficulty + direction + 4) % 4;
        if (seen[std::size_t(difficulty)]) return difficulty;
    }
    return -1;
}

LexiconPage lexicon_entry_page(const AchievementProfile& book, int id, LexiconOrder order) {
    LexiconPage page;
    const auto* kind = lexicon_kind(id);
    if (!kind) return page;
    const auto entry = lexicon_entry(book, id);
    if (!entry.found()) return page;
    page.found = true;
    page.name = kind->name;
    page.tile = first_letter(kind->name);
    using Look = LexiconFact::Look;
    if (!only_boss(*kind)) page.facts.push_back({"Defeated by you", grouped_number(entry.kills), Look::count});
    // (Only once there was one: not every kind has crowned ones.)
    if (entry.crowned > 0) page.facts.push_back({"With a crown", grouped_number(entry.crowned), Look::crown});
    if (only_boss(*kind) || entry.wins > 0) page.facts.push_back({"Won", grouped_number(entry.wins), Look::count});
    page.facts.push_back({"First met", lexicon_date(entry.first), Look::plain});
    const auto met = entry.met_places() & kind->places;
    for (const auto& place : lexicon_places()) {
        if (!(met >> place.id & 1)) continue;
        LexiconMetPlace line;
        line.id = place.id;
        line.name = place.name;
        line.region = place.region;
        line.chests = id == 9 || id == 18 || id == 27 || id == 34;
        if (kind->boss_places >> place.id & 1) {
            if (!entry.wins) line.locked = "Win the fight to reveal the loot.";
        } else if (const auto n = kLexiconFell - std::max(entry.fell, entry.kills); n > 0) {
            line.locked = std::to_string(n) + " more must fall before its loot is known.";
        }
        for (std::size_t d = 0; d < entry.places.size(); ++d) {
            line.seen[d] = entry.places[d] >> place.id & 1;
            if (line.seen[d]) line.difficulties += (line.difficulties.empty() ? "" : ", ") + std::string(kLexiconDifficulties[d]);
        }
        page.places.push_back(std::move(line));
    }
    if (const int missing = std::popcount(kind->places & ~met)) page.unknown = more_places(missing, " unknown");
    std::vector<int> found;
    for (const int other : lexicon_order(book, order))
        if (lexicon_entry(book, other).found()) found.push_back(other);
    if (found.size() > 1) {
        const auto at = std::size_t(std::find(found.begin(), found.end(), id) - found.begin());
        page.previous = found[(at + found.size() - 1) % found.size()];
        page.next = found[(at + 1) % found.size()];
    }
    return page;
}

std::string lexicon_date(std::int64_t unix_seconds) {
    const std::time_t when = std::time_t(unix_seconds);
    std::tm local{};
#ifdef _WIN32
    if (localtime_s(&local, &when) != 0) return {};
#else
    if (!localtime_r(&when, &local)) return {};
#endif
    static constexpr const char* months[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    return std::to_string(local.tm_mday) + " " + months[std::clamp(local.tm_mon, 0, 11)] + " " + std::to_string(local.tm_year + 1900);
}

std::string one_paragraph(std::string_view text) {
    std::string out;
    for (const char c : text) {
        const bool gap = c == '\n' || c == '\r' || c == ' ';
        if (!gap) out += c;
        else if (!out.empty() && out.back() != ' ') out += ' ';
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

void LexiconNotices::met(std::span<const int> kinds, std::string_view stage, std::uint64_t visit) {
    const int place = lexicon_place_of_stage(stage);
    for (const int id : kinds) {
        const auto* kind = lexicon_kind(id);
        if (!kind) continue;
        kinds_.push_back(id);
        if (place < 0 || !(kind->boss_places >> place & 1)) continue;
        boss_ = id;
        fight_ = visit;
    }
}

int LexiconNotices::step(double now, std::string_view stage, std::uint64_t visit, std::span<const engine::PortEvent> events, bool boss_bar, bool on) {
    using Kind = engine::PortEvent::Kind;
    if (boss_ && fight_ != visit) {
        const auto& kind = *lexicon_kind(boss_);
        const int place = lexicon_place_of_stage(stage);
        if (place >= 0 && kind.places == std::uint64_t(1) << place) fight_ = visit;
        else boss_ = 0;
    }
    for (const auto& event : events) {
        if (event.kind == Kind::boss_defeated) boss_ = 0;
        if (event.kind != Kind::enemy_defeated) continue;
        // (A boss without a death script: its own fall is all there is.)
        const auto* kind = lexicon_kind_of_model(event.text);
        if (kind && kind->win_at_defeat) boss_ = 0;
    }
    if (!on) kinds_.clear();
    if (kinds_.empty() || boss_ || boss_bar || now < until_) return 0;
    const int kind = kinds_.front();
    kinds_.pop_front();
    until_ = now + kSeconds;
    return kind;
}

} // namespace dw4::game
