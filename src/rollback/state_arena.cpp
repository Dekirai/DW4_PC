// The platform-neutral part of the rollback state arena (state_arena.hpp).
#include "state_arena.hpp"

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace dw4::rollback {

void StateArena::add_external(void* address, std::size_t bytes) {
    const HostHeapScope host;
    External e{address, std::vector<std::byte>(bytes)};
    std::memcpy(e.saved.data(), address, bytes);
    externals_.push_back(std::move(e));
}

void StateArena::save_externals() {
    for (auto& e : externals_) std::memcpy(e.saved.data(), e.address, e.saved.size());
}

void StateArena::restore_externals() {
    for (auto& e : externals_) std::memcpy(e.address, e.saved.data(), e.saved.size());
}

void StateArena::check_no_scope() const {
    // (Whatever the thread allocated next would come from the emptied heap,
    // while the scope's owner still holds blocks of the old one.)
    if (current_heap() == heap_) throw std::logic_error("rollback arena: reset inside a scope of the arena");
}

void StateArena::start_over() {
    clear_dirty();
    last_.clear();
    std::fill(shadow_seen_.begin(), shadow_seen_.end(), std::uint8_t(0));
    shadow_touched_ = 0;
    highest_ = 0;
    swapped_seen_ = 0;
    save_externals();
}

std::size_t StateArena::differing_pages(std::vector<std::uint32_t>* which) {
    const HostHeapScope host;
    collect();
    constexpr std::size_t kMargin = 256;
    const std::size_t end = std::min(page_count(), highest_ + 1 + kMargin);
    std::size_t n = 0;
    for (std::size_t page = 0; page < end; ++page) {
        if (std::memcmp(base_ + page * page_, shadow_ + page * page_, page_) == 0) continue;
        if (which && which->size() < 32) which->push_back(std::uint32_t(page));
        ++n;
    }
    drop_writes();
    return n;
}

} // namespace dw4::rollback
