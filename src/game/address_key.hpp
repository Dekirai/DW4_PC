#pragma once

// An engine object's address as a key of a host cache (docs/ROLLBACK_D1.md):
// to compare and to sort, never to follow. After a restore the object may be
// gone or be another one, so a kept pointer is a trap, and the root scan of the
// detectors counts it as a leak. The key holds the address inverted: it cannot
// be used as a pointer by mistake, and the scan does not see one.

#include <compare>
#include <cstddef>
#include <cstdint>
#include <functional>

namespace dw4::game {

class AddressKey {
public:
    AddressKey() = default; // (no object: the key of nullptr)
    explicit AddressKey(const void* object) : value_(~reinterpret_cast<std::uintptr_t>(object)) {}
    bool empty() const { return value_ == ~std::uintptr_t(0); }
    std::size_t hash() const { return std::hash<std::uintptr_t>{}(value_); }
    auto operator<=>(const AddressKey&) const = default;

private:
    std::uintptr_t value_ = ~std::uintptr_t(0);
};

// The same for the test drivers' many tables of models seen (test_path.hpp,
// campaign.hpp): made from any pointer without a cast, and in the addresses'
// own order, so that a walk over a table meets the models as it always did. It
// never turns back into a pointer either: the live object is looked up again.
class AddressMark {
public:
    AddressMark(const void* object = nullptr) : key_(object) {}
    explicit operator bool() const { return !key_.empty(); }
    friend bool operator==(const AddressMark&, const AddressMark&) = default;
    friend std::strong_ordering operator<=>(const AddressMark& a, const AddressMark& b) { return b.key_ <=> a.key_; }

private:
    AddressKey key_;
};

// Empties a list that held pointers into the engine, its memory too: clear()
// keeps the buffer, whose stale pointers the root scan would still find.
template <class List> void release_list(List& list) { List().swap(list); }

} // namespace dw4::game

template <> struct std::hash<dw4::game::AddressKey> {
    std::size_t operator()(const dw4::game::AddressKey& key) const noexcept { return key.hash(); }
};
