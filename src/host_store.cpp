// The stores' common half: who is a client, and which stores there are (dw4/host_store.hpp). Compiled with the
// engine: the core library knows no arena, so the heap scopes would do nothing there.
#include "dw4/host_store.hpp"

#include <cassert>
#include <stdexcept>
#if !defined(NDEBUG)
#include <thread>
#endif

namespace dw4 {

namespace {
// (Constant initialized: a store may be made before any other static of the program.)
constinit StoreBase* g_stores = nullptr;
constinit std::uint64_t g_clients = 0;
} // namespace

namespace detail {
void store_thread() noexcept {
#if !defined(NDEBUG)
    static const std::thread::id main = std::this_thread::get_id();
    assert(main == std::this_thread::get_id() && "a host store used by another thread than the engine's");
#endif
}
} // namespace detail

StoreBase::StoreBase() noexcept : next_(g_stores) { g_stores = this; }

StoreBase::~StoreBase() {
    for (StoreBase** at = &g_stores; *at; at = &(*at)->next_)
        if (*at == this) {
            *at = next_;
            break;
        }
}

StoreMembership::StoreMembership() : client_(0) {
    while (client_ < 64 && (g_clients >> client_ & 1u)) ++client_;
    if (client_ == 64) throw std::runtime_error("more than 64 engines at a time");
    g_clients |= std::uint64_t(1) << client_;
}

StoreMembership::~StoreMembership() {
    for (StoreBase* store = g_stores; store; store = store->next_) store->leave(client_);
    g_clients &= ~(std::uint64_t(1) << client_);
}

} // namespace dw4
