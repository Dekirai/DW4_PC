#include "lexicon_texts.hpp"

#include "lexicon_data.hpp"
#include "lexicon_loot.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/igb_view.hpp"
#include "dw4/i18n/game_text.hpp"
#include "dw4/igb_document.hpp"
#include "dw4/resources.hpp"

#include <algorithm>
#include <condition_variable>
#include <cstdio>
#include <exception>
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

// One worker reads the cards asked for, each once; the words are chosen on
// the caller's side, so a changed language shows at once.
struct LexiconTexts::Impl {
    std::mutex mutex;
    std::condition_variable wake;
    std::unique_ptr<const MountedResources> resources; // set once, before the first kind is wanted
    struct Request { int id; bool loot; };
    std::vector<Request> wanted;
    std::map<int, std::optional<LexiconCard>> read; // (nullopt: on its way, unreadable or none)
    std::map<int, std::optional<LexiconLoot>> drops;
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
            const auto [id, loot] = wanted.back(); // (what is looked at now first)
            wanted.pop_back();
            lock.unlock();
            if (loot) {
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
    impl_->queue(engine, {id, false});
    return nullptr;
}

const LexiconLoot* LexiconTexts::loot(const engine::Engine& engine, int place) {
    if (place < 0 || place >= kLexiconPlaces) return nullptr;
    if (!impl_) impl_ = std::make_unique<Impl>();
    std::lock_guard lock(impl_->mutex);
    const auto [it, added] = impl_->drops.try_emplace(place);
    if (added) impl_->queue(engine, {place, true});
    return it->second ? &*it->second : nullptr;
}

} // namespace dw4::game
