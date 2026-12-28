#pragma once

// Immutable resources outside the rollback arena (docs/ROLLBACK_D2.md): one owner on the host heap, plain references
// in the state, and a release only when an engine's confirmed state has let go. What a store holds is a pure function
// of its key (the disc's bytes), so a restore can never give a wrong one: the state goes back to an address whose
// object is still there and still the same.
//
// Main thread only, apart from holding a Pin. Every function opens the host heap itself, so an entry of the engine
// may call it.

#include "dw4/host_alloc.hpp"

#include <algorithm>
#include <compare>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <utility>

namespace dw4 {

enum class SourceKind : std::uint8_t { none, archive, override_file };

// Where the bytes come from. Two equal files are two sources.
struct SourceKey {
    SourceKind kind = SourceKind::none;
    std::uint32_t mount = 0;              // the opened disc (MountedResources::mount; one per run in the game)
    std::uint32_t archive = 0, entry = 0; // SourceKind::archive
    std::string path;                     // SourceKind::override_file: the logical path
    std::uint32_t part = 0;               // an object's reference in the file (a sound bank), else 0
    std::uint32_t use = 0;                // what one engine must keep apart (0 stage, 1 common bank)
    std::uint32_t instance = 0;           // the n-th copy that one engine names at the same time
    auto operator<=>(const SourceKey&) const = default;
};

// What the state holds: an address, no count. A restore may copy it back and forth.
template <class T> class StoreRef {
public:
    StoreRef() = default;
    explicit StoreRef(const T* value) noexcept : value_(value) {}
    const T* get() const noexcept { return value_; }
    const T* operator->() const noexcept { return value_; }
    const T& operator*() const noexcept { return *value_; }
    explicit operator bool() const noexcept { return value_ != nullptr; }
    friend bool operator==(StoreRef, StoreRef) = default;

private:
    const T* value_ = nullptr;
};
static_assert(std::is_trivially_copyable_v<StoreRef<int>>);

using StoreClient = std::uint32_t; // one engine; at most 64 at a time (a bit each)

// The stores' common half: what an engine that ends tells all of them.
class StoreBase {
public:
    StoreBase(const StoreBase&) = delete;
    StoreBase& operator=(const StoreBase&) = delete;
    virtual void leave(StoreClient client) = 0;

protected:
    StoreBase() noexcept;
    ~StoreBase();

private:
    friend class StoreMembership;
    StoreBase* next_ = nullptr;
};

// A member of Engine, the first one: made before and gone after everything that names a stored object.
class StoreMembership {
public:
    StoreMembership();  // (std::runtime_error with 64 of them alive)
    ~StoreMembership(); // leaves every store
    StoreMembership(const StoreMembership&) = delete;
    StoreMembership& operator=(const StoreMembership&) = delete;
    StoreClient client() const noexcept { return client_; }

private:
    StoreClient client_;
};

// confirmed: right after EngineHome::commit(). at_once: an engine that never restores.
enum class SweepRule : std::uint8_t { confirmed, at_once };
inline constexpr std::uint32_t kKeepUnconfirmed = 32; // commits; more than the longest prediction (15)

// A failure's text by value: a std::string or the exception itself would cross the heaps.
struct StoreError {
    char text[256] = {};
    explicit operator bool() const noexcept { return text[0] != 0; }
};

struct StoreCounts {
    std::uint64_t made = 0, found = 0, released = 0;
    std::size_t entries = 0, pinned = 0, bytes = 0; // (bytes: of a T with store_bytes(), else 0)
};

namespace detail {
void store_thread() noexcept; // asserts the main thread (the first caller's) in a build with asserts
}

template <class T> class HostStore final : public StoreBase {
public:
    using Ref = StoreRef<T>;
    using Pin = std::shared_ptr<const T>;

    HostStore() = default;
    ~HostStore() = default;

    // The entry of `key`; `make` (std::unique_ptr<T>()) runs on the host heap when there is none. What it throws ends
    // here: an empty reference and the text in `error`. Nothing is kept of a failure.
    template <class Make> Ref acquire(StoreClient client, const SourceKey& key, const Make& make, StoreError& error) {
        detail::store_thread();
        DW4_HOST_HEAP_SCOPE();
        error = {};
        auto found = entries_.find(key);
        if (found == entries_.end()) {
            std::unique_ptr<T> value;
            try {
                value = make();
                if (!value) std::snprintf(error.text, sizeof(error.text), "nothing was made");
            } catch (const std::exception& e) {
                value.reset();
                std::snprintf(error.text, sizeof(error.text), "%s", *e.what() ? e.what() : "unknown error");
            }
            if (!value) return {};
            found = insert(key, std::move(value));
        } else {
            ++counts_.found;
        }
        return take(client, found->second);
    }

    // A value made elsewhere (another thread's): kept if there is no entry yet, else dropped.
    Ref adopt(StoreClient client, const SourceKey& key, std::unique_ptr<T> value) {
        detail::store_thread();
        DW4_HOST_HEAP_SCOPE();
        auto found = entries_.find(key);
        if (found == entries_.end()) {
            if (!value) return {};
            found = insert(key, std::move(value));
        } else {
            value.reset();
            ++counts_.found;
        }
        return take(client, found->second);
    }

    Ref find(const SourceKey& key) const {
        detail::store_thread();
        const auto found = entries_.find(key);
        return found == entries_.end() ? Ref() : Ref(found->second.value.get());
    }

    // null: not of this store (a tool's own object).
    const SourceKey* source(const T* value) const {
        detail::store_thread();
        const auto found = keys_.find(value);
        return found == keys_.end() ? nullptr : &found->second->first;
    }

    // For host threads and host caches; null as above. An entry with a pin is kept and can be found again; it goes at a
    // sweep after the last pin has gone.
    Pin pin(Ref ref) const {
        detail::store_thread();
        const auto found = keys_.find(ref.get());
        return found == keys_.end() ? Pin() : found->second->second.value;
    }

    // `named(visit)` calls visit(const T*) for all the client names now; a value of no store is passed over. Returns
    // true when something was released; `before_release` runs once before the first release (EngineHome::drop).
    //
    // What the client names is confirmed. What it named at an earlier sweep and names no more goes: its state cannot go
    // back behind this sweep. What it acquired and never named (a prediction that was wrong, or one whose tick is not
    // confirmed yet) stays for kKeepUnconfirmed sweeps, at_once for none.
    template <class Named, class Before>
    bool sweep(StoreClient client, const Named& named, SweepRule rule, const Before& before_release) {
        detail::store_thread();
        DW4_HOST_HEAP_SCOPE();
        const std::uint64_t bit = std::uint64_t(1) << client;
        ++round_;
        named([this](const T* value) {
            if (const auto found = keys_.find(value); found != keys_.end()) found->second->second.seen = round_;
        });
        bool release = false;
        for (auto& [key, entry] : entries_) {
            if (entry.seen == round_) {
                entry.named |= bit;
                entry.acquired &= ~bit;
            } else {
                entry.named &= ~bit;
                if ((entry.acquired & bit) && (rule == SweepRule::at_once || ++entry.age > kKeepUnconfirmed)) entry.acquired &= ~bit;
            }
            release = release || free(entry);
        }
        if (release) {
            before_release(); // (it may let pins go, too)
            release_free();
        }
        note_open();
        return release;
    }

    void leave(StoreClient client) override {
        detail::store_thread();
        DW4_HOST_HEAP_SCOPE();
        const std::uint64_t bit = std::uint64_t(1) << client;
        for (auto& [key, entry] : entries_) {
            entry.named &= ~bit;
            entry.acquired &= ~bit;
        }
        release_free();
        note_open();
    }

    // Acquired and not confirmed, or left by everybody and still pinned: a later sweep has something to look at.
    bool unsettled(StoreClient client) const {
        detail::store_thread();
        if (!open_) return false;
        const std::uint64_t bit = std::uint64_t(1) << client;
        return std::any_of(entries_.begin(), entries_.end(), [bit](const auto& at) {
            return (at.second.acquired & bit) || (!at.second.named && !at.second.acquired);
        });
    }

    StoreCounts counts() const {
        detail::store_thread();
        StoreCounts counts = counts_;
        counts.entries = entries_.size();
        for (const auto& [key, entry] : entries_) {
            if (entry.value.use_count() > 1) ++counts.pinned;
            if constexpr (requires(const T& value) { value.store_bytes(); }) counts.bytes += entry.value->store_bytes();
        }
        return counts;
    }

private:
    struct Entry {
        Pin value;
        std::uint64_t named = 0, acquired = 0; // a bit per client
        std::uint64_t seen = 0;                // the last sweep that found it named
        std::uint32_t age = 0;                 // sweeps since the last acquire (of the clients it is acquired by)
    };
    using Entries = std::map<SourceKey, Entry, std::less<SourceKey>, HostAlloc<std::pair<const SourceKey, Entry>>>;
    using Iterator = typename Entries::iterator;

    // (The key's text is copied here, with the host heap open: the caller's may lie in the arena.)
    Iterator insert(const SourceKey& key, std::unique_ptr<T> value) {
        const T* const at = value.get();
        const Iterator made = entries_.emplace(key, Entry{Pin(std::move(value))}).first;
        keys_.emplace(at, made);
        ++counts_.made;
        return made;
    }
    Ref take(StoreClient client, Entry& entry) {
        entry.acquired |= std::uint64_t(1) << client;
        entry.age = 0;
        open_ = true;
        return Ref(entry.value.get());
    }
    // (A count of 1 is final: only the main thread makes pins, from the entry itself.)
    static bool free(const Entry& entry) { return !entry.named && !entry.acquired && entry.value.use_count() == 1; }
    void release_free() {
        for (Iterator it = entries_.begin(); it != entries_.end();) {
            if (!free(it->second)) {
                ++it;
                continue;
            }
            keys_.erase(it->second.value.get());
            it = entries_.erase(it);
            ++counts_.released;
        }
    }
    void note_open() {
        open_ = std::any_of(entries_.begin(), entries_.end(),
                            [](const auto& at) { return at.second.acquired || (!at.second.named && !at.second.acquired); });
    }

    Entries entries_;
    std::unordered_map<const T*, Iterator, std::hash<const T*>, std::equal_to<const T*>, HostAlloc<std::pair<const T* const, Iterator>>> keys_;
    StoreCounts counts_;
    std::uint64_t round_ = 0;
    bool open_ = false; // some entry is unsettled for somebody
};

} // namespace dw4
