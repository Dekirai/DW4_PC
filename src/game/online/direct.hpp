#pragma once

#include "pad_wire.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <span>

namespace dw4::game::online {
class Transport;
namespace wire { struct Input; }

// Optional UDP hints for prediction. TCP remains the only source of confirmed
// ticks. Owned by one session and pumped on its thread, even between visits.
class DirectLink {
public:
    DirectLink();
    ~DirectLink();
    DirectLink(DirectLink&&) noexcept;
    DirectLink& operator=(DirectLink&&) noexcept;
    bool open(const Transport& tcp);
    void close();
    bool cookie(std::span<const std::uint8_t> payload);
    bool peers(std::span<const std::uint8_t> payload, std::uint32_t inst, std::uint32_t visit, int own_slot);
    void forget(std::uint8_t slots = 0x0f);
    // Steady-clock seconds and the current simulation cursor.
    void pump(double now, std::uint32_t inst, std::uint32_t visit, int own_slot, std::uint32_t tick);
    void send(const wire::Input& input);
    std::optional<WirePad> query(int slot, std::uint32_t tick) const;
    std::uint8_t active_mask() const;
    // Snapshot the current grant and collect counts since the previous call.
    // No endpoint, credential, slot, input value or identity belongs in a log.
    struct Window {
        bool cookie{};
        unsigned peers{}, sent{}, received{};
    };
    Window take_window();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace dw4::game::online
