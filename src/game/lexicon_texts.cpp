#include "lexicon_texts.hpp"

#include "lexicon_data.hpp"
#include "lexicon_loot.hpp"
#include "lexicon_view.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/igb_view.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/randomizer.hpp"
#include "dw4/engine/randomizer_options.hpp"
#include "dw4/engine/ultimate_combat.hpp"
#include "dw4/i18n/game_text.hpp"
#include "dw4/igb_document.hpp"
#include "dw4/resources.hpp"

#include <algorithm>
#include <condition_variable>
#include <cstdio>
#include <exception>
#include <limits>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <sys/resource.h>
#endif

namespace dw4::game {
namespace {

std::string string_name(int number) { return "mswk" + std::to_string(number); }

std::u16string utf16_text(std::span<const std::uint8_t> bytes) {
    std::u16string text;
    for (std::size_t i = 0; i + 1 < bytes.size(); i += 2) {
        const auto c = char16_t(bytes[i] | bytes[i + 1] << 8);
        if (!c) break;
        text.push_back(c);
    }
    return text;
}

} // namespace

std::optional<LexiconCard> read_lexicon_card(const MountedResources& resources, int id) {
    const auto* kind = lexicon_kind(id);
    if (!kind || !kind->text.stage) return std::nullopt;
    const auto document = read_igb_document(resources.read(std::string(kind->text.stage) + "/separate/usa_pack.igb"));
    const std::pair<std::string, std::u16string LexiconCard::*> wanted[] = {{string_name(kind->text.type), &LexiconCard::type},
                                                                            {string_name(kind->text.attack), &LexiconCard::attack},
                                                                            {string_name(kind->text.description), &LexiconCard::description}};
    LexiconCard card;
    for (const auto& object : document.objects) {
        const engine::ObjectView info(&document, object.reference_index);
        if (info.type() != "beFontInfo") continue;
        for (const auto& string : info.list(7)) {
            if (!string) continue;
            const auto name = string.str(2);
            for (const auto& [key, member] : wanted)
                if (name == key && (card.*member).empty()) card.*member = utf16_text(string.memory(3));
        }
    }
    if (card.type.empty() && card.attack.empty() && card.description.empty()) return std::nullopt;
    return card;
}

std::string lexicon_plain(std::u16string_view text) {
    std::u16string out;
    for (const char16_t c : text) {
        switch (c) {
        case u'\r': break;
        case u'\u3042': out += u'/'; break; // (the cells the game keeps them in)
        case u'\u3044': out += u';'; break;
        case u'\u2018': case u'\u2019': case u'\u201a': out += u'\''; break;
        case u'\u201c': case u'\u201d': case u'\u201e': out += u'"'; break;
        case u'\u2010': case u'\u2011': case u'\u2013': case u'\u2014': out += u'-'; break;
        case u'\u2026': out += u"..."; break;
        case u'\n':
            while (!out.empty() && out.back() == u' ') out.pop_back();
            out += c;
            break;
        default: out += c;
        }
    }
    while (!out.empty() && (out.back() == u' ' || out.back() == u'\n')) out.pop_back();
    return i18n::utf16_to_utf8(out);
}

LexiconText lexicon_text(const LexiconCard& card, const i18n::GameTextCatalog* catalog, int id) {
    const auto* kind = lexicon_kind(id);
    const auto shown = [&](const std::u16string& english, int number) {
        if (!kind || !catalog || english.empty()) return lexicon_plain(english);
        const auto resolved = catalog->resolve(english, std::string(kind->text.stage) + "/" + string_name(number));
        return lexicon_plain(resolved ? resolved->text : english);
    };
    LexiconText text;
    text.type = shown(card.type, kind ? kind->text.type : 0);
    text.attack = shown(card.attack, kind ? kind->text.attack : 0);
    text.description = shown(card.description, kind ? kind->text.description : 0);
    return text;
}

// Unlike the three drop lists, the enemy IDs differ between the N/H/V
// packs. Keep stage and row together (different floors can share a place).
std::vector<LexiconEnemyRow> read_lexicon_enemies(const MountedResources& resources, int place, int difficulty) {
    std::vector<LexiconEnemyRow> rows;
    if (place < 0 || place >= kLexiconPlaces || difficulty < 0 || difficulty > engine::kMaxDifficulty) return rows;
    constexpr std::array suffix = {"/separate/generatorn.igb", "/separate/generatorh.igb", "/separate/generatorv.igb"};
    for (const auto& file : resources.catalog().resources) {
        const std::string_view path(file.logical_path);
        if (!file.location || !path.ends_with(suffix[std::size_t(engine::content_difficulty(difficulty))])) continue;
        const auto stage = path.substr(0, path.find('/'));
        if (lexicon_place_of_stage(stage) != place) continue;
        const auto document = read_igb_document(resources.read(path));
        for (const auto& object : document.objects) {
            const engine::ObjectView info(&document, object.reference_index);
            if (info.type() != "beGeneraterInfo") continue;
            for (const auto& data : info.list(7)) {
                if (!data || data.i32(7) < 0) continue;
                const LexiconEnemyRow row{std::string(stage), data.i32(7)};
                if (std::find(rows.begin(), rows.end(), row) == rows.end()) rows.push_back(row);
            }
        }
    }
    return rows;
}

// One worker reads the cards asked for, each once; the words are chosen on
// the caller's side, so a changed language shows at once.
struct LexiconTexts::Impl {
    std::mutex mutex;
    std::condition_variable wake;
    std::unique_ptr<const MountedResources> resources; // set once, before the first kind is wanted
    enum class Read { card, loot, enemies };
    struct Request { int id; Read type; int difficulty = 0; };
    std::vector<Request> wanted;
    std::map<int, std::optional<LexiconCard>> read; // (nullopt: on its way, unreadable or none)
    std::map<int, std::optional<LexiconLoot>> drops;
    std::map<std::pair<int, int>, std::optional<std::vector<LexiconEnemyRow>>> enemies;
    bool stop{};
    std::thread thread;
    LexiconText shown;

    ~Impl() {
        {
            std::lock_guard lock(mutex);
            stop = true;
        }
        wake.notify_all();
        if (thread.joinable()) thread.join();
    }
    void queue(const engine::Engine& engine, Request request) {
        if (!resources) resources = std::make_unique<const MountedResources>(engine.resources());
        wanted.push_back(request);
        if (!thread.joinable()) thread = std::thread([this] { run(); });
        wake.notify_all();
    }
    void run() {
        // (Below the game's own threads, as the weapon preview's worker.)
#ifdef _WIN32
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#else
        (void)setpriority(PRIO_PROCESS, 0, 5); // (0: this thread alone, on Linux and Android)
#endif
        std::unique_ptr<LexiconLootSource> source;
        std::unique_lock lock(mutex);
        for (;;) {
            wake.wait(lock, [this] { return stop || !wanted.empty(); });
            if (stop) return;
            const auto [id, type, difficulty] = wanted.back(); // (what is looked at now first)
            wanted.pop_back();
            lock.unlock();
            if (type == Read::enemies) {
                std::vector<LexiconEnemyRow> rows;
                try {
                    rows = read_lexicon_enemies(*resources, id, difficulty);
                } catch (const std::exception& error) {
                    std::fprintf(stderr, "lexicon: enemies at place %d: %s\n", id, error.what());
                }
                lock.lock();
                enemies[{id, difficulty}] = std::move(rows);
                continue;
            }
            if (type == Read::loot) {
                LexiconLoot result;
                try {
                    if (!source) source = std::make_unique<LexiconLootSource>(*resources);
                    result = source->read(*resources, id);
                } catch (const std::exception& error) {
                    std::fprintf(stderr, "lexicon: loot at place %d: %s\n", id, error.what());
                    result.failed = true;
                }
                lock.lock();
                drops[id] = std::move(result);
                continue;
            }
            std::optional<LexiconCard> card;
            try {
                card = read_lexicon_card(*resources, id);
            } catch (const std::exception& error) {
                std::fprintf(stderr, "lexicon: the card of kind %d: %s\n", id, error.what());
            }
            lock.lock();
            read[id] = std::move(card);
        }
    }
};

LexiconTexts::LexiconTexts() = default;
LexiconTexts::~LexiconTexts() = default;

const LexiconText* LexiconTexts::of(const engine::Engine& engine, int id) {
    const auto* kind = lexicon_kind(id);
    if (!kind || !kind->text.stage) return nullptr;
    if (!impl_) impl_ = std::make_unique<Impl>();
    std::lock_guard lock(impl_->mutex);
    if (const auto it = impl_->read.find(id); it != impl_->read.end()) {
        if (!it->second) return nullptr;
        impl_->shown = lexicon_text(*it->second, engine.display_text(), id);
        return &impl_->shown;
    }
    impl_->read.try_emplace(id);
    impl_->queue(engine, {id, Impl::Read::card});
    return nullptr;
}

const LexiconLoot* LexiconTexts::loot(const engine::Engine& engine, int place) {
    if (place < 0 || place >= kLexiconPlaces) return nullptr;
    if (!impl_) impl_ = std::make_unique<Impl>();
    std::lock_guard lock(impl_->mutex);
    const auto [it, added] = impl_->drops.try_emplace(place);
    if (added) impl_->queue(engine, {place, Impl::Read::loot});
    return it->second ? &*it->second : nullptr;
}

namespace {
using Enemy = engine::ModelCtrlManager::ModelRam;

// Include command-spawned enemies for testers, but never a dead, hidden
// or duplicate body. Do not retain pointers across frames or stage loads.
const Enemy* nearest_enemy(const engine::Engine& engine) {
    const auto* models = engine.get<engine::ModelCtrlManager>();
    const auto* self = models ? models->player(engine.view_slot()) : nullptr;
    if (!self || !self->node) return nullptr;
    const auto* actions = engine.get<engine::ActionManager>();
    const Enemy* best{};
    float distance = std::numeric_limits<float>::max();
    for (const auto& m : models->rams()) {
        if (!m->generated || !m->node || m->category != "ENEMY" || m->record < 0 || m->hp <= 0 ||
            m->battle.has(engine::battle::echo) || m->seq_name == "SQ_DEAD" || m->seq_name == "SQ_DDMG" ||
            m->seq_name == "SQ_HIDE" || m->seq_name == "SQ_SILENT" || m->seq_name == "SQ_ERAS" || m->seq_name == "SQ_ERAS2" ||
            !lexicon_kind_of_model(m->info_name) || (actions && !actions->drawn(m->node))) continue;
        float squared = 0;
        for (int j = 0; j < 3; ++j) {
            const float delta = m->node->matrix(3, j) - self->node->matrix(3, j);
            squared += delta * delta;
        }
        if (squared < distance) {
            distance = squared;
            best = m.get();
        }
    }
    return best;
}
} // namespace

LexiconEnemyPage LexiconTexts::inspect(const engine::Engine& engine, LexiconEnemyChoice& choice) {
    LexiconEnemyPage page;
    page.kinds.push_back("Nearest enemy");
    for (const auto& kind : lexicon_kinds()) page.kinds.push_back(kind.name);
    const auto* db = engine.get<engine::DatabaseManager>();
    const auto* sys = engine.get<engine::GameSystem>();
    if (engine.loading() || !sys || !db || !db->has_column("enemy", "HPMAX")) {
        page.note = "Enemy data is available in a loaded area.";
        return page;
    }
    const int current = std::clamp(sys->difficulty, 0, engine::kMaxDifficulty);
    if (choice.difficulty < 0 || choice.difficulty > engine::kMaxDifficulty) choice.choose_difficulty(current);
    const auto* kind = lexicon_kind(choice.kind);
    const Enemy* live = nullptr;
    LexiconEnemyRow selected;
    int difficulty = current;
    if (!kind) {
        choice.choose_kind(0);
        live = nearest_enemy(engine);
        if (!live) {
            page.note = "No active enemy nearby. Choose a Digimon to compare its base stats.";
            return page;
        }
        kind = lexicon_kind_of_model(live->info_name);
        selected = {engine.stage_name(), live->record};
    } else {
        difficulty = choice.difficulty;
        std::vector<int> places;
        for (const auto& place : lexicon_places()) {
            if (!(kind->places >> place.id & 1)) continue;
            places.push_back(place.id);
            page.places.push_back(place.name);
        }
        if (places.empty()) return page;
        if (std::size_t(choice.place) >= places.size()) choice.choose_place(0);
        const auto place = places[std::size_t(choice.place)];
        const int pack = engine::content_difficulty(difficulty);
        if (!impl_) impl_ = std::make_unique<Impl>();
        std::vector<LexiconEnemyRow> rows;
        {
            std::lock_guard lock(impl_->mutex);
            const auto [it, added] = impl_->enemies.try_emplace(std::pair{place, pack});
            if (added) impl_->queue(engine, {place, Impl::Read::enemies, pack});
            if (!it->second) {
                page.note = "Reading enemy stats...";
                return page;
            }
            rows = *it->second;
        }
        const auto names = db->texts("enemy", "MODEL");
        std::erase_if(rows, [&](const auto& r) {
            return std::size_t(r.record) >= names.size() || lexicon_kind_of_model(names[std::size_t(r.record)]) != kind;
        });
        if (rows.empty()) {
            page.note = "No generator record here. Use Nearest enemy during the fight.";
            return page;
        }
        for (const auto& row : rows)
            page.rows.push_back(row.stage + " #" + std::to_string(row.record));
        if (std::size_t(choice.row) >= rows.size()) choice.row = 0;
        selected = rows[std::size_t(choice.row)];
    }
    const int row = selected.record;
    const auto model = db->text("enemy", row, "MODEL");
    const auto factors = engine::ultimate::encounter(difficulty, selected.stage, model, row);
    const auto value = [&](const char* key, int scale = 100, int down = 0) {
        const auto v = db->number("enemy", row, key);
        return v ? std::to_string(engine::enemy_value(*v - down, scale)) : std::string("-");
    };
    const auto down = [&](int i) { return live && live->status ? live->status->down[std::size_t(i)] : 0; };
    page.title = std::string(kind->name) + " - " + kLexiconDifficulties[std::size_t(difficulty)];
    auto& facts = page.values;
    if (live) {
        facts.emplace_back("Live record", selected.stage + " #" + std::to_string(row));
        facts.emplace_back("HP", std::to_string(live->hp) + " / " + std::to_string(live->max_hp));
    } else facts.emplace_back("Max HP", value("HPMAX", factors.hp));
    facts.emplace_back("Strength", value("TSUYOSA", factors.strength, down(4)));
    facts.emplace_back("Defense", value("MAMORI", 100, down(5)));
    facts.emplace_back("Wisdom", value("KASHIKOSA", factors.wisdom));
    facts.emplace_back("Spirit", value("SEISHIN"));
    facts.emplace_back("Dexterity", value("SUBAYASA"));
    facts.emplace_back("Base EXP", value("EXP", engine::enemy_exp_rate(factors, row, 100)));
    constexpr std::array keys = {"RES_FIRE", "RES_ICE", "RES_THUNDER", "RES_DARK"};
    const auto& run = engine.cheats().randomizer;
    for (int element = 0; element < 4; ++element) {
        const int source = live && (run.options & engine::randomizer::option::weak_points)
                               ? engine::randomizer::resistance_element(run.seed, row, element) : element;
        const auto resistance = db->number("enemy", row, keys[std::size_t(source)]);
        const auto i = std::size_t(element);
        LexiconElements values;
        if (resistance) values.low[i] = values.high[i] = *resistance;
        facts.emplace_back(std::string(LexiconElements::names[i]) + " resistance", resistance ? values.resistance(i) : "-");
    }
    page.note = live ? "Nearest active enemy. EXP before party and bonus modifiers."
                     : "Base records before scripts, variants and Randomizer. EXP before party and bonus modifiers.";
    return page;
}

} // namespace dw4::game
