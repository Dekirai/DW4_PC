#include "lexicon.hpp"

#include <algorithm>
#include <cstdio>
#include <iterator>

namespace dw4::game {
namespace {

constexpr const char* kSent = "sent."; // as online_achievements.cpp keeps its counters

constexpr std::array<LexiconStat, 4> kPlaceStats{LexiconStat::at_normal, LexiconStat::at_hard, LexiconStat::at_very_hard, LexiconStat::at_ultimate};
constexpr std::array<const char*, 4> kPlaceNames{"n", "h", "v", "u"};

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
    case LexiconStat::at_ultimate: head = "lex.at.", tail = ".u"; break;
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
    for (std::size_t d = 0; d < entry.places.size(); ++d) entry.places[d] = std::uint64_t(read(kPlaceStats[d]));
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

bool lexicon_start(AchievementProfile& book, std::int64_t now_unix) {
    if (book.stats.contains(std::string(kLexiconBefore))) return false;
    const auto met = [&](int kind, std::int64_t day) { book.record(lexicon_key(LexiconStat::first, kind), std::max<std::int64_t>(1, day)); };
    // The dungeons' nine bosses have a mask (its bits: kDungeonBosses of
    // achievements.cpp), the story's last four only their achievement, whose
    // day is the first win's. (ctest lexicon asks the tracker for all of them.)
    struct Boss {
        const char *key, *achievement;
        bool in_mask;
    };
    constexpr Boss kBosses[] = {{"blosso", "boss_blossomon", true},     {"mammos", "boss_mammothmon", true},    {"skulgrey", "boss_skullgreymon", true},
                                {"anomalo", "boss_anomalocarimon", true}, {"tonogeko", "boss_tonosama", true},    {"mecha4", "boss_vine_tunnel", true},
                                {"diabolo", "boss_diaboromon", true},   {"mecha5", "boss_mecha_nest", true},    {"ldknight", "story_lordknightmon", true},
                                {"apocaly", "story_apocalymon", false}, {"belvam", "story_belphemon", false},   {"luce", "story_lucemon", false},
                                {"devl3", "story_daemon", false}};
    const auto mask = std::uint64_t(book.stat("dungeon_boss_mask"));
    for (std::size_t i = 0; i < std::size(kBosses); ++i) {
        std::int64_t day = 0;
        for (const auto* list : {&book.unlocked, &book.unlocked_randomizer})
            if (const auto found = list->find(kBosses[i].achievement); found != list->end() && found->second > 0)
                day = day ? std::min(day, found->second) : found->second;
        const auto* kind = lexicon_kind_of_boss(kBosses[i].key);
        if (!kind || !(day || (kBosses[i].in_mask && mask >> i & 1))) continue;
        met(kind->id, day ? std::min(day, now_unix) : now_unix);
        book.record(lexicon_key(LexiconStat::wins, kind->id), 1);
    }
    const std::int64_t kills = std::max<std::int64_t>(0, book.stat("kills"));
    const std::int64_t numemon = std::max<std::int64_t>(0, book.stat("numemon_kills"));
    if (const auto* kind = lexicon_kind_of_model("e_nume"); kind && numemon) {
        met(kind->id, now_unix);
        book.record(lexicon_key(LexiconStat::kills, kind->id), numemon);
    }
    book.record(kLexiconBefore, std::max<std::int64_t>(0, kills - numemon));
    return true;
}

std::vector<LexiconChange> LexiconCounter::observe(const LexiconStep& step, std::span<const engine::PortEvent> events, std::span<const int> seen) {
    using Kind = engine::PortEvent::Kind;
    using Gate = AchievementGate;
    if (step.visit != visit_) {
        visit_ = step.visit;
        told_ = won_ = 0;
    }
    std::vector<LexiconChange> changes;
    if (std::find(step.local.begin(), step.local.end(), true) == step.local.end()) return changes;
    if (step.gate == Gate::replay || step.gate == Gate::test_run || step.gate == Gate::bot) return changes;
    const bool open = step.gate == Gate::open || step.gate == Gate::disabled;
    const int place = lexicon_place_of_stage(step.stage);
    const auto add = [&](LexiconStat stat, int kind, std::int64_t value) { changes.push_back({lexicon_key(stat, kind), value}); };
    const auto meet = [&](int kind) {
        if (!lexicon_kind(kind) || told_ >> kind & 1) return;
        told_ |= std::uint64_t(1) << kind;
        add(LexiconStat::first, kind, step.now_unix);
        // (Mixed enemies: the body the player saw counts, but it does not live here.)
        if (place >= 0 && !step.mixed_enemies && step.difficulty >= 0 && std::size_t(step.difficulty) < kPlaceStats.size())
            add(kPlaceStats[std::size_t(step.difficulty)], kind, std::int64_t(1) << place);
    };
    const auto win = [&](const LexiconKind& kind) {
        if (place < 0 || !(kind.boss_places >> place & 1) || won_ >> kind.id & 1) return;
        won_ |= std::uint64_t(1) << kind.id;
        meet(kind.id);
        if (open) add(LexiconStat::wins, kind.id, 1);
    };
    for (const int kind : seen) meet(kind);
    for (const auto& event : events) {
        if (event.kind == Kind::boss_defeated) {
            if (const auto* kind = lexicon_kind_of_boss(event.text); kind && !kind->win_at_defeat) win(*kind);
            continue;
        }
        if (event.kind != Kind::enemy_defeated) continue;
        bool counts = false;
        const auto* kind = lexicon_kind_of_model(event.text, &counts);
        if (!kind || !counts) continue;
        if (event.slot >= 0 && event.slot < 4 && step.local[std::size_t(event.slot)]) {
            meet(kind->id);
            if (open) add(LexiconStat::kills, kind->id, 1);
            if (open && event.extra != 0) add(LexiconStat::crowned, kind->id, 1);
        }
        if (open) add(LexiconStat::fell, kind->id, 1);
        if (kind->win_at_defeat) win(*kind);
    }
    return changes;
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
        // A helper may witness a fall before meeting the kind. Wait until
        // it is found, then publish the whole progress (also for old books).
        const auto fell = std::min<std::int64_t>(entry.fell, kLexiconFell);
        if (entry.found() && growth(LexiconStat::fell, fell)) report.fell = fell;
        // (These two are won once a stage visit: one win a batch, what piled
        // up goes out with the next ones.)
        if (kind.win_at_defeat) report.wins = std::min<std::int64_t>(report.wins, 1);
        for (std::size_t d = 0; d < entry.places.size(); ++d)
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
        if (report.fell) confirmed(LexiconStat::fell) = report.fell;
        for (std::size_t d = 0; d < report.places.size(); ++d)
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
        add("fell", report.fell);
        for (std::size_t d = 0; d < report.places.size(); ++d) add(kPlaceNames[d], std::int64_t(report.places[d]));
        add("first", report.first);
        char key[16];
        std::snprintf(key, sizeof key, "\"%02d\":{", kind);
        out += (out.empty() ? "{" : ",") + std::string(key) + fields + "}";
    }
    return out.empty() ? out : out + "}";
}

} // namespace dw4::game
