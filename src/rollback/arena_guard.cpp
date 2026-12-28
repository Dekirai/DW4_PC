// The detectors' debug mode (arena_guard.hpp): the probe's checks
// (tests/rollback_probe.cpp, ArenaRun), driven by the engine's entries and the
// calls of the engine's home instead of the probe's own scopes.
#include "arena_guard.hpp"
#include "arena_heap.hpp"
#include "escape_scan.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <sys/mman.h>
#endif

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace dw4::rollback {

namespace {

// ArenaHeap's poison (arena_heap.hpp).
constexpr int kPoisonByte = 0xDD;
// An arena block's header, in front of its payload.
constexpr std::size_t kBlockHeader = 16;

std::string_view trimmed(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) text.remove_suffix(1);
    return text;
}

const char* kind_name(EntryKind kind) {
    switch (kind) {
    case EntryKind::step: return "step";
    case EntryKind::write: return "write";
    case EntryKind::picture: return "picture";
    case EntryKind::sound: return "sound";
    }
    return "?";
}

std::string hex_bytes(const std::byte* bytes, std::size_t n) {
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string text;
    for (std::size_t i = 0; i < n; ++i) {
        if (i) text += ' ';
        text += kDigits[std::to_integer<unsigned>(bytes[i]) >> 4];
        text += kDigits[std::to_integer<unsigned>(bytes[i]) & 15];
    }
    return text;
}

// The arena's pages as the last entry left them. Memory of its own and no block
// of the process heap: it is full of the arena's own pointers, which the root
// scan would take for the host's. Pages nobody copies cost nothing.
class PageCopy {
public:
    explicit PageCopy(std::size_t bytes) : bytes_(bytes) {
#ifdef _WIN32
        at_ = static_cast<std::byte*>(VirtualAlloc(nullptr, bytes_, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
#else
        void* p = mmap(nullptr, bytes_, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        at_ = p == MAP_FAILED ? nullptr : static_cast<std::byte*>(p);
#endif
    }
    ~PageCopy() {
        if (!at_) return;
#ifdef _WIN32
        VirtualFree(at_, 0, MEM_RELEASE);
#else
        munmap(at_, bytes_);
#endif
    }
    PageCopy(const PageCopy&) = delete;
    PageCopy& operator=(const PageCopy&) = delete;
    std::byte* data() const { return at_; } // (nullptr: no memory for it)

private:
    std::byte* at_ = nullptr;
    std::size_t bytes_;
};

} // namespace

// ---------------------------------------------------------------- the modes

GuardModes GuardModes::parse(std::string_view text, std::string* error) {
    GuardModes modes;
    const auto refuse = [&](std::string_view word, const char* why) {
        if (error) *error = "\"" + std::string(word) + "\" " + why;
        return GuardModes{};
    };
    if (error) error->clear();
    while (!text.empty()) {
        const auto comma = text.find(',');
        const std::string_view word = trimmed(text.substr(0, comma));
        text = comma == std::string_view::npos ? std::string_view() : text.substr(comma + 1);
        if (word.empty()) continue;
        if (word == "all") modes.writes = modes.frees = modes.statics = modes.roots = modes.shadow = modes.poison = modes.confirmed = modes.pictures = true;
        else if (word == "writes") modes.writes = true;
        else if (word == "frees") modes.frees = true;
        else if (word == "statics") modes.statics = true;
        else if (word == "roots") modes.roots = true;
        else if (word == "shadow") modes.shadow = true;
        else if (word == "poison") modes.poison = true;
        else if (word == "confirmed") modes.confirmed = true;
        else if (word == "pictures") modes.pictures = true;
        else if (word == "stop") modes.stop = true;
        else if (word.substr(0, 6) == "roots:") {
            const auto number = word.substr(6);
            std::uint32_t every = 0;
            const auto [end, code] = std::from_chars(number.data(), number.data() + number.size(), every);
            if (code != std::errc() || end != number.data() + number.size() || every == 0) return refuse(word, "needs a number of commits from 1");
            modes.roots = true;
            modes.roots_every = every;
        } else {
            return refuse(word, "is no mode (writes, frees, statics, roots[:N], shadow, poison, confirmed, pictures, stop, all)");
        }
    }
    return modes;
}

GuardModes GuardModes::from_environment() {
    const char* text = std::getenv("DW4_ROLLBACK_GUARD");
    if (!text) return {};
    std::string error;
    const GuardModes modes = parse(text, &error);
    if (!error.empty()) std::fprintf(stderr, "rollback guard: DW4_ROLLBACK_GUARD: %s; no detector runs\n", error.c_str());
    return modes;
}

// ---------------------------------------------------------------- the state

struct ArenaGuard::State {
    // What a report is about: its lines are limited for each.
    enum Kind { writes, frees, statics, roots, shadow, poison, confirmation, pictures, kinds };

    // An entry as the reports name it.
    struct Entry {
        const char* what = "the engine's start";
        EntryKind kind = EntryKind::step;
        std::uint64_t number = 0;
    };
    // (Offsets from the arena's base: no address of the arena stands in the
    // guard's own memory, where the root scan would find it.)
    struct Named {
        std::string name;
        std::size_t begin = 0, bytes = 0;
    };

    State(StateArena& a, const GuardModes& m) : arena(a), modes(m) {
        hooks.user = this;
        hooks.opened = [](void* user, const char* what, EntryKind kind) noexcept { static_cast<State*>(user)->opened(what, kind); };
        hooks.closed = [](void* user, const char*, EntryKind) noexcept { static_cast<State*>(user)->closed(); };
    }

    StateArena& arena;
    GuardModes modes;
    GuardCounts counts;
    EntryHooks hooks;
    std::function<void()> drop;
    std::function<void(std::string_view)> sink;
    std::vector<Named> ranges;
    bool running = false, is_confirmed = true;
    std::thread::id thread;
    bool other_thread = false; // (said once)

    Entry current, last;               // the open entry; the last closed one
    std::uint64_t frees_at_open = 0;   // escape::foreign_frees
    int epoch_at_open = 0;             // escape::static_epoch
    std::unique_ptr<PageCopy> copy;    // (writes, pictures)
    std::vector<std::uint32_t> undone; // the pages a restore puts back
    std::vector<std::uint64_t> stacks; // the foreign frees' stacks: how often each was seen
    std::set<std::pair<std::uintptr_t, std::size_t>> known; // roots: (the holder's address, the target's offset)
    std::uint32_t commits_since_scan = 0;
    std::vector<std::uint32_t> last_differing;
    std::string last_fault;
    int printed[kinds] = {};

    // -------------------------------------------------------- the report

    void line(const std::string& text) {
        const std::string whole = "rollback guard: " + text;
        if (sink) sink(whole);
        else std::fprintf(stderr, "%s\n", whole.c_str());
    }
    // Whether this kind still prints.
    bool prints(Kind kind) {
        if (printed[kind] >= kReports) return false;
        if (++printed[kind] == kReports) line("the next report is the last of its kind; further ones are only counted");
        return true;
    }
    void found() {
        if (!modes.stop) return;
        line("stopped at the first finding (DW4_ROLLBACK_GUARD=stop); " + totals());
        std::fflush(stderr);
        std::abort();
    }
    std::string totals() const {
        std::string text = "entries " + std::to_string(counts.entries) + ", commits " + std::to_string(counts.commits) + ", restores " +
                           std::to_string(counts.restores) + ", root scans " + std::to_string(counts.scans) + ", findings " +
                           std::to_string(counts.findings());
        std::string parts;
        const auto part = [&](const char* name, std::uint64_t n) {
            if (n) parts += (parts.empty() ? "" : ", ") + std::string(name) + " " + std::to_string(n);
        };
        part("pages written by the host", counts.host_writes);
        part("host blocks freed in an entry", counts.foreign_frees);
        part("statics in the arena", counts.statics);
        part("pointers into the arena", counts.roots);
        part("pages unlike the shadow", counts.shadow_pages);
        part("heap faults", counts.heap_faults);
        part("writes at a predicted state", counts.unconfirmed);
        part("pages written by a picture", counts.picture_pages);
        return parts.empty() ? text : text + " (" + parts + ")";
    }
    static std::string name(const Entry& entry) {
        if (!entry.number) return entry.what;
        return "entry " + std::to_string(entry.number) + " " + entry.what + "() [" + kind_name(entry.kind) + "]";
    }

    // The arena's block that holds the offset: (offset, bytes, used) of its
    // payload; false: none (the heap's header, beyond the top).
    struct Block {
        std::size_t payload = 0, bytes = 0;
        bool used = false;
    };
    bool block_of(std::size_t offset, Block& out) const {
        const std::uintptr_t base = arena.heap()->base_address(), at = base + offset;
        bool hit = false;
        arena.heap()->each_block([&](std::uintptr_t begin, std::uintptr_t end, bool used, std::uintptr_t payload) {
            if (at < begin) return false;
            if (at >= end) return true;
            out = {std::size_t(payload - base), std::size_t(end - payload), used};
            hit = true;
            return false;
        });
        return hit;
    }
    const Named* range_of(std::size_t offset) const {
        for (const Named& range : ranges)
            if (offset >= range.begin && offset - range.begin < range.bytes) return &range;
        return nullptr;
    }
    // Where an offset of the arena lies, in words.
    std::string place(std::size_t offset) const {
        const ArenaHeap& heap = *arena.heap();
        if (const Named* range = range_of(offset))
            return range->name + " +" + std::to_string(offset - range->begin) + " of " + std::to_string(range->bytes) + " bytes";
        if (heap.base_address() + offset < heap.first_address()) return "the heap's own fields +" + std::to_string(offset);
        Block block;
        if (!block_of(offset, block)) return "above the heap's top";
        std::string text = offset < block.payload ? "the header" : "+" + std::to_string(offset - block.payload);
        text += " of a " + std::string(block.used ? "" : "FREE ") + "block of " + std::to_string(block.bytes) + " bytes at " + std::to_string(block.payload);
        // The class by the block's vtable. (Read only where the block's header
        // has touched the page: Windows takes the first look at a page nobody
        // has used for a write.)
        const std::size_t page = arena.page_size();
        if (block.used && block.bytes >= sizeof(void*) && (block.payload + sizeof(void*) - 1) / page == (block.payload - kBlockHeader) / page)
            if (const std::string type = escape::class_name(arena.base() + block.payload); !type.empty()) text += " (" + type + ")";
        return text;
    }

    // -------------------------------------------------------- host writes

    void keep(std::uint32_t page) {
        const std::size_t at = std::size_t(page) * arena.page_size();
        std::memcpy(copy->data() + at, arena.base() + at, arena.page_size());
    }
    // The page's first bytes that differ from the copy, and where they lie.
    std::string difference(std::uint32_t page) const {
        const std::size_t size = arena.page_size(), start = std::size_t(page) * size;
        if (!copy) return place(start);
        const std::byte *now = arena.base() + start, *was = copy->data() + start;
        std::size_t first = 0, n = 0;
        while (first < size && now[first] == was[first]) ++first;
        if (first == size) return place(start) + ", no byte changed";
        for (std::size_t i = first; i < size; ++i) n += now[i] != was[i];
        std::size_t run = 1;
        while (run < 16 && first + run < size && now[first + run] != was[first + run]) ++run;
        return place(start + first) + ", was " + hex_bytes(was + first, run) + ", is " + hex_bytes(now + first, run) + " (" + std::to_string(n) +
               (n == 1 ? " byte of the page differs)" : " bytes of the page differ)");
    }
    // Between two entries: whatever was written since the last one closed, the
    // host wrote. collect() puts the pages into the epoch's set as well, so a
    // restore or commit treats them like any other.
    void check_writes(const std::string& next) {
        if (!arena.collect()) return;
        const auto& pages = arena.last_collected();
        counts.host_writes += pages.size();
        for (const auto page : pages) {
            if (prints(writes))
                line("host write into page " + std::to_string(page) + ": " + difference(page) + "; after " + name(last) + ", before " + next);
            if (copy) keep(page);
        }
        found();
    }
    // What the picture that has just closed has written.
    void check_picture() {
        if (!arena.collect()) return;
        const auto& pages = arena.last_collected();
        counts.picture_pages += pages.size();
        for (const auto page : pages) {
            if (prints(pictures)) line("a picture wrote page " + std::to_string(page) + ": " + difference(page) + "; " + name(current));
            if (copy) keep(page);
        }
        found();
    }
    void take_entry_pages() {
        arena.collect();
        if (!copy) return;
        for (const auto page : arena.last_collected()) keep(page);
    }

    // -------------------------------------------------------- what escapes

    escape::RootScan scanner() const {
        escape::RootScan scan(*arena.heap());
        const auto [own, bytes] = arena.own_addresses();
        if (own) scan.skip(own, bytes);
        // (The guard itself: it keeps no pointer, but the unused bytes beside a
        // small field hold whatever was there.)
        scan.skip(this, sizeof(*this));
        return scan;
    }
    // Whether the pointer is news: not into an object that stays, and not seen before.
    bool news(const escape::Root& root) { return !range_of(root.target) && known.insert({root.at, root.target}).second; }
    std::string describe(const escape::Root& root) const {
        return escape::describe(root.from, root.to, root.offset, root.block_size) + ", " + place(root.target);
    }

    // The holder's neighbours in its block, 8 bytes each: the pointer stands in brackets.
    static std::string words_around(const escape::Root& root) {
        const std::uintptr_t end = root.block + root.block_size / 8 * 8, first = std::max(root.block, root.at - 5 * 8);
        std::string text;
        for (std::uintptr_t at = first; at < end && at < root.at + 6 * 8; at += 8) {
            char word[24];
            std::snprintf(word, sizeof(word), at == root.at ? "[%llx] " : "%llx ", static_cast<unsigned long long>(*reinterpret_cast<const std::uint64_t*>(at)));
            text += word;
        }
        return text;
    }

    void scan_roots(bool stock) {
        // (The names' tables lie in the heap the scan reads.)
        escape::names_done();
        if (drop) drop();
        escape::RootScan scan = scanner();
        const auto found_roots = scan.run(true);
        ++counts.scans;
        commits_since_scan = 0;
        bool any = false;
        for (const auto& root : found_roots) {
            if (!news(root) || stock) continue;
            any = true;
            ++counts.roots;
            if (!prints(roots)) continue;
            line("a pointer into the arena after commit " + std::to_string(counts.commits) + ": " + describe(root));
            const auto made = escape::host_block_stack(root.block);
            if (!made.empty()) line("  the block was made by:");
            for (const void* frame : made) line("    " + escape::describe(frame));
            if (root.block) line("  the block's words around it: " + words_around(root));
        }
        if (scan.overflow()) line(std::to_string(scan.overflow()) + " more pointers into the arena than a scan can list");
        if (any) found();
    }

    // The statics built in the entry that has just closed. One that took its
    // memory from the host leaves no pointer into the arena.
    void check_statics(int epoch) {
        const auto guards = escape::statics_built_since(epoch);
        escape::names_done();
        escape::RootScan scan = scanner();
        std::vector<escape::Root> fresh;
        for (const auto& root : scan.run(false))
            if (news(root)) fresh.push_back(root);
        if (fresh.empty()) return;
        // (A container's pointers lie next to each other: one static.)
        constexpr std::uintptr_t kNear = 64;
        std::vector<const escape::Root*> objects;
        std::uintptr_t before = 0;
        for (const auto& root : fresh) {
            if (objects.empty() || root.at - before > kNear) objects.push_back(&root);
            before = root.at;
        }
        counts.statics += objects.size();
        if (prints(statics)) {
            line(std::to_string(guards.size()) + (guards.size() == 1 ? " static" : " statics") + " built inside " + name(current) +
                 ", and new pointers into the arena:");
            for (const auto* root : objects) line("  " + describe(*root));
            for (const void* guard : guards) line("  built: " + escape::symbol(guard));
        }
        found();
    }

    void check_frees(std::uint64_t freed) {
        counts.foreign_frees += freed;
        // A stack seen before is only counted; so many frees in every step would hide the others.
        const auto all = escape::foreign_free_stacks();
        std::uint64_t explained = 0;
        std::vector<std::size_t> fresh;
        for (std::size_t i = 0; i < all.size(); ++i) {
            if (i >= stacks.size()) {
                stacks.push_back(0);
                fresh.push_back(i);
            }
            explained += all[i].count - stacks[i];
            stacks[i] = all[i].count;
        }
        if ((!fresh.empty() || explained < freed) && prints(frees)) {
            line(std::to_string(freed) + (freed == 1 ? " host block" : " host blocks") + " freed inside " + name(current) +
                 (fresh.empty() ? "" : ", by:"));
            for (const std::size_t i : fresh)
                for (unsigned f = 0; f < all[i].depth; ++f) line((f ? "    " : "  ") + escape::describe(all[i].frames[f]));
        }
        found();
    }

    // -------------------------------------------------------- the region

    void check_shadow(const std::string& after) {
        std::vector<std::uint32_t> pages;
        const std::size_t n = arena.differing_pages(&pages);
        if (!n) {
            last_differing.clear();
            return;
        }
        counts.shadow_pages += n;
        // (A page the tracking has missed differs from now on: said once.)
        if (pages != last_differing && prints(shadow)) {
            line(std::to_string(n) + (n == 1 ? " page differs" : " pages differ") + " from the shadow after " + after + ":");
            for (std::size_t i = 0; i < pages.size() && i < 4; ++i) line("  page " + std::to_string(pages[i]) + ": " + difference(pages[i]));
        }
        last_differing = std::move(pages);
        found();
    }

    void start_poison() {
        ArenaHeap& heap = *arena.heap();
        if (heap.poison()) return;
        // What was freed before keeps its old bytes, which validate() would take
        // for a write into a freed block.
        heap.each_block([](std::uintptr_t, std::uintptr_t end, bool used, std::uintptr_t payload) {
            // (Behind the free list's link.)
            if (!used) std::memset(reinterpret_cast<void*>(payload + sizeof(void*)), kPoisonByte, end - payload - sizeof(void*));
            return true;
        });
        heap.set_poison(true);
    }
    void check_heap() {
        char why[256] = {};
        if (arena.heap()->validate(why, sizeof(why))) {
            last_fault.clear();
            return;
        }
        ++counts.heap_faults;
        if (last_fault != why) {
            last_fault = why;
            if (prints(poison)) line("the arena's heap at commit " + std::to_string(counts.commits) + ": " + last_fault + "; the last one was " + name(last));
        }
        found();
    }

    // -------------------------------------------------------- the entries

    bool on_its_thread() {
        if (std::this_thread::get_id() == thread) return true;
        // (Nothing here is made for two threads; that one enters the engine at
        // all is the fault.)
        if (!other_thread) {
            other_thread = true;
            std::fputs("rollback guard: another thread opened an entry of the engine\n", stderr);
        }
        return false;
    }
    void opened(const char* what, EntryKind kind) noexcept {
        if (!on_its_thread()) return;
        current = {what, kind, ++counts.entries};
        if (modes.writes) check_writes(name(current));
        else if (modes.pictures && kind == EntryKind::picture) take_entry_pages(); // (what came before is not the picture's)
        if (modes.confirmed && !is_confirmed && kind == EntryKind::write) {
            ++counts.unconfirmed;
            if (prints(confirmation)) line("a write at a predicted state, which the next restore undoes: " + name(current) + " after " + name(last));
            found();
        }
        // (Last: nothing the checks above did belongs to the entry.)
        frees_at_open = escape::foreign_frees();
        epoch_at_open = escape::static_epoch();
    }
    void closed() noexcept {
        if (std::this_thread::get_id() != thread) return;
        const std::uint64_t freed = escape::foreign_frees() - frees_at_open;
        const bool built = escape::static_epoch() != epoch_at_open;
        if (modes.pictures && current.kind == EntryKind::picture) check_picture();
        else if (modes.writes) take_entry_pages();
        if (modes.frees && freed) check_frees(freed);
        if (modes.statics && built) check_statics(epoch_at_open);
        last = current;
        if (modes.roots || modes.statics) escape::wipe_dead_stack();
    }
};

// ---------------------------------------------------------------- the guard

ArenaGuard::ArenaGuard(StateArena& arena, const GuardModes& modes) {
    const HostHeapScope host;
    state_ = std::make_unique<State>(arena, modes);
    State& s = *state_;
    if (!escape::supported() && (s.modes.roots || s.modes.statics)) {
        s.line("the scans for roots and statics do not exist on this platform; those modes are off");
        s.modes.roots = s.modes.statics = false;
    }
    // From here on, not only while an engine runs: a block freed with the old
    // engine's pointers in it may be handed out again after the new one's start.
    if (s.modes.roots || s.modes.statics) escape::follow_host_blocks(true);
}

ArenaGuard::~ArenaGuard() {
    const HostHeapScope host;
    if (state_->running) set_entry_hooks(nullptr);
    if (state_->modes.roots || state_->modes.statics) escape::follow_host_blocks(false);
    escape::names_done();
}

const GuardModes& ArenaGuard::modes() const { return state_->modes; }

void ArenaGuard::name_range(std::string_view name, const void* at, std::size_t bytes) {
    const HostHeapScope host;
    const std::size_t begin = std::size_t(static_cast<const std::byte*>(at) - state_->arena.base());
    for (auto& range : state_->ranges)
        if (range.name == name) {
            range.begin = begin;
            range.bytes = bytes;
            return;
        }
    state_->ranges.push_back({std::string(name), begin, bytes});
}

void ArenaGuard::set_drop(std::function<void()> drop) { state_->drop = std::move(drop); }
void ArenaGuard::set_sink(std::function<void(std::string_view)> sink) { state_->sink = std::move(sink); }

void ArenaGuard::started() {
    const HostHeapScope host;
    State& s = *state_;
    s.thread = std::this_thread::get_id();
    s.running = true;
    s.is_confirmed = true;
    s.last = s.current = {};
    s.last_differing.clear();
    s.last_fault.clear();
    // (These are writes of the guard's own: before the baseline.)
    if (s.modes.poison) s.start_poison();
    if (s.modes.writes || s.modes.pictures) {
        s.arena.collect();
        s.copy = std::make_unique<PageCopy>(s.arena.size());
        if (s.copy->data()) {
            const std::size_t used = (std::size_t(s.arena.heap()->peak_bytes()) + s.arena.page_size() - 1) / s.arena.page_size();
            for (std::size_t page = 0; page < used; ++page) s.keep(std::uint32_t(page));
            // (Reading a page nobody has used yet counts as a write to it.)
            s.arena.collect();
        } else {
            s.copy.reset();
            s.line("no memory for the copy of the pages: writes are reported without their values");
        }
    }
    s.stacks.clear();
    for (const auto& stack : escape::foreign_free_stacks()) s.stacks.push_back(stack.count);
    s.known.clear();
    s.commits_since_scan = 0;
    if (s.modes.roots) s.scan_roots(true);
    else if (s.modes.statics)
        for (const auto& root : s.scanner().run(false)) (void)s.news(root);
    set_entry_hooks(&s.hooks);
}

void ArenaGuard::stopping() {
    const HostHeapScope host;
    State& s = *state_;
    if (!s.running) return;
    if (s.modes.writes) s.check_writes("the engine's end");
    set_entry_hooks(nullptr);
    s.running = false;
    s.is_confirmed = true;
    s.copy.reset();
    s.known.clear();
    escape::names_done();
}

void ArenaGuard::before_commit() {
    const HostHeapScope host;
    State& s = *state_;
    if (!s.running || !(s.modes.writes || s.modes.pictures)) return;
    if (s.modes.writes) s.check_writes("the commit");
    else s.take_entry_pages();
    // (A backend that does not see the second write to a page: the copies of
    // what the epoch wrote are taken anew while its pages are still known.)
    if (s.copy && !s.arena.collect_resets())
        for (const auto page : s.arena.dirty_list()) s.keep(page);
}

void ArenaGuard::after_commit() {
    const HostHeapScope host;
    State& s = *state_;
    if (!s.running) return;
    ++s.counts.commits;
    s.is_confirmed = true;
    if (s.modes.shadow) s.check_shadow("commit " + std::to_string(s.counts.commits));
    if (s.modes.poison) s.check_heap();
    if (s.modes.roots && ++s.commits_since_scan >= s.modes.roots_every) s.scan_roots(false);
}

void ArenaGuard::before_restore() {
    const HostHeapScope host;
    State& s = *state_;
    if (!s.running || !(s.modes.writes || s.modes.pictures)) return;
    if (s.modes.writes) s.check_writes("the restore");
    else s.take_entry_pages();
    s.undone = s.arena.dirty_list();
}

void ArenaGuard::after_restore() {
    const HostHeapScope host;
    State& s = *state_;
    if (!s.running) return;
    ++s.counts.restores;
    s.is_confirmed = true;
    if (s.copy)
        for (const auto page : s.undone) s.keep(page);
    s.undone.clear();
    if (s.modes.shadow) s.check_shadow("restore " + std::to_string(s.counts.restores));
    // (Back to a commit from before the mode was on.)
    if (s.modes.poison) {
        s.start_poison();
        if (s.copy) s.take_entry_pages();
    }
}

void ArenaGuard::set_confirmed(bool confirmed) { state_->is_confirmed = confirmed; }

void ArenaGuard::clear_dead_stack() noexcept {
    if (state_->modes.roots || state_->modes.statics) escape::wipe_dead_stack();
}

const GuardCounts& ArenaGuard::counts() const { return state_->counts; }

std::string ArenaGuard::summary() const {
    const HostHeapScope host;
    return state_->totals();
}

} // namespace dw4::rollback
