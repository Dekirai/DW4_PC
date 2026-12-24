#include "lexicon.hpp"

#include <algorithm>
#include <cstdio>

namespace dw4::game {
namespace {

constexpr const char* kSent = "sent."; // as online_achievements.cpp keeps its counters

constexpr std::array<LexiconStat, 3> kPlaceStats{LexiconStat::at_normal, LexiconStat::at_hard, LexiconStat::at_very_hard};
constexpr std::array<const char*, 3> kPlaceNames{"n", "h", "v"};

std::int64_t sent(const AchievementProfile& book, const std::string& key) { return book.stat(kSent + key); }

} // namespace

std::string lexicon_key(LexiconStat stat, int kind) {
    const char *head = "", *tail = "";
    switch (stat) {
    case LexiconStat::kills: head = "lex.kills."; break;
    case LexiconStat::crowned: head = "lex.crowned."; break;
    case LexiconStat::wins: head = "lex.wins."; break;
    case LexiconStat::fell: head = "lex.fell."; break;
    case LexiconStat::first: head = "lex.first."; break;
    case LexiconStat::at_normal: head = "lex.at.", tail = ".n"; break;
    case LexiconStat::at_hard: head = "lex.at.", tail = ".h"; break;
    case LexiconStat::at_very_hard: head = "lex.at.", tail = ".v"; break;
    }
    char key[32];
    std::snprintf(key, sizeof key, "%s%02d%s", head, kind, tail);
    return key;
}

LexiconEntry lexicon_entry(const AchievementProfile& book, int kind) {
    const auto read = [&](LexiconStat stat) { return std::max<std::int64_t>(0, book.stat(lexicon_key(stat, kind))); };
    LexiconEntry entry;
    if (!lexicon_kind(kind)) return entry;
    entry.kills = read(LexiconStat::kills);
    entry.crowned = read(LexiconStat::crowned);
    entry.wins = read(LexiconStat::wins);
    entry.fell = read(LexiconStat::fell);
    entry.first = read(LexiconStat::first);
    for (std::size_t d = 0; d < 3; ++d) entry.places[d] = std::uint64_t(read(kPlaceStats[d]));
    return entry;
}

LexiconTotals lexicon_totals(const AchievementProfile& book) {
    LexiconTotals totals;
    for (const auto& kind : lexicon_kinds()) {
        const auto entry = lexicon_entry(book, kind.id);
        totals.found += entry.found() ? 1 : 0;
        totals.kills += entry.kills;
    }
    totals.before = std::max<std::int64_t>(0, book.stat(kLexiconBefore));
    return totals;
}

std::vector<int> lexicon_order(const AchievementProfile& book, LexiconOrder order) {
    std::vector<int> ids;
    std::array<bool, kLexiconKinds + 1> found{};
    std::array<std::int64_t, kLexiconKinds + 1> fallen{};
    for (const auto& kind : lexicon_kinds()) {
        const auto entry = lexicon_entry(book, kind.id);
        ids.push_back(kind.id);
        found[std::size_t(kind.id)] = entry.found();
        fallen[std::size_t(kind.id)] = std::max(entry.kills, entry.wins);
    }
    const auto at = [](int id) { return std::size_t(id); };
    if (order == LexiconOrder::name)
        std::stable_sort(ids.begin(), ids.end(), [&](int a, int b) {
            if (found[at(a)] != found[at(b)]) return found[at(a)];
            return found[at(a)] && std::string_view(lexicon_kind(a)->name) < lexicon_kind(b)->name;
        });
    else if (order == LexiconOrder::most_defeated)
        std::stable_sort(ids.begin(), ids.end(), [&](int a, int b) {
            if (found[at(a)] != found[at(b)]) return found[at(a)];
            return found[at(a)] && fallen[at(a)] > fallen[at(b)];
        });
    else if (order == LexiconOrder::not_found)
        std::stable_partition(ids.begin(), ids.end(), [&](int id) { return !found[at(id)]; });
    return ids;
}

const char* lexicon_order_name(LexiconOrder order) {
    switch (order) {
    case LexiconOrder::story: return "Story";
    case LexiconOrder::name: return "Name";
    case LexiconOrder::most_defeated: return "Most defeated";
    case LexiconOrder::not_found: return "Not found yet";
    }
    return "";
}

std::vector<int> lexicon_apply(AchievementProfile& book, std::span<const LexiconChange> changes) {
    std::vector<int> met;
    for (const auto& change : changes) {
        const bool fresh = change.key.starts_with("lex.first.") && book.stat(change.key) == 0;
        if (!book.record(change.key, change.value) || !fresh) continue;
        for (const auto& kind : lexicon_kinds())
            if (change.key == lexicon_key(LexiconStat::first, kind.id)) met.push_back(kind.id);
    }
    return met;
}

// (Lane "count": the dungeon bosses' mask, the Numemon counter, lex.before.)
bool lexicon_start(AchievementProfile&, std::int64_t) { return false; }

// (Lane "count".)
std::vector<LexiconChange> LexiconCounter::observe(const LexiconStep& step, std::span<const engine::PortEvent>, std::span<const int>) {
    if (step.visit != visit_) {
        visit_ = step.visit;
        won_.clear();
    }
    return {};
}

std::map<int, LexiconReport> lexicon_report(const AchievementProfile& book) {
    std::map<int, LexiconReport> out;
    for (const auto& kind : lexicon_kinds()) {
        const auto entry = lexicon_entry(book, kind.id);
        const auto growth = [&](LexiconStat stat, std::int64_t value) {
            return std::max<std::int64_t>(0, value - sent(book, lexicon_key(stat, kind.id)));
        };
        LexiconReport report;
        report.kills = growth(LexiconStat::kills, entry.kills);
        report.crowned = growth(LexiconStat::crowned, entry.crowned);
        report.wins = growth(LexiconStat::wins, entry.wins);
        for (std::size_t d = 0; d < 3; ++d)
            if (std::int64_t(entry.places[d]) != sent(book, lexicon_key(kPlaceStats[d], kind.id))) report.places[d] = entry.places[d];
        if (entry.first != sent(book, lexicon_key(LexiconStat::first, kind.id))) report.first = entry.first;
        if (!report.empty()) out[kind.id] = report;
    }
    return out;
}

void lexicon_confirm(AchievementProfile& book, const std::map<int, LexiconReport>& reports) {
    for (const auto& [kind, report] : reports) {
        const auto confirmed = [&](LexiconStat stat) -> std::int64_t& { return book.stats[kSent + lexicon_key(stat, kind)]; };
        // (What the book gained while the report was on its way goes out with the next one.)
        if (report.kills) confirmed(LexiconStat::kills) += report.kills;
        if (report.crowned) confirmed(LexiconStat::crowned) += report.crowned;
        if (report.wins) confirmed(LexiconStat::wins) += report.wins;
        for (std::size_t d = 0; d < 3; ++d)
            if (report.places[d]) confirmed(kPlaceStats[d]) = std::int64_t(report.places[d]);
        if (report.first) confirmed(LexiconStat::first) = report.first;
    }
}

std::string lexicon_report_json(const std::map<int, LexiconReport>& reports) {
    std::string out;
    for (const auto& [kind, report] : reports) {
        if (report.empty()) continue;
        std::string fields;
        const auto add = [&](const char* name, std::int64_t value) {
            if (value) fields += (fields.empty() ? "\"" : ",\"") + std::string(name) + "\":" + std::to_string(value);
        };
        add("kills", report.kills);
        add("crowned", report.crowned);
        add("wins", report.wins);
        for (std::size_t d = 0; d < 3; ++d) add(kPlaceNames[d], std::int64_t(report.places[d]));
        add("first", report.first);
        char key[16];
        std::snprintf(key, sizeof key, "\"%02d\":{", kind);
        out += (out.empty() ? "{" : ",") + std::string(key) + fields + "}";
    }
    return out.empty() ? out : out + "}";
}

} // namespace dw4::game
