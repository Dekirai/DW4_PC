#pragma once

#include "dw4/engine/gear.hpp"

#include <utility>

namespace dw4::engine::form_change {

// A form can fail to equip a weapon after a bank exchange, or fail to load
// its actor. Keep earlier notices, but do not publish new ones for an
// abandoned change (including techniques seen in an intermediate recalc).
class Notices {
public:
    explicit Notices(Engine& engine) : engine_(engine), earlier_(engine.take_port_events()) {}
    void commit() { done_ = true; }
    ~Notices() {
        auto recent = engine_.take_port_events();
        for (auto& event : earlier_) engine_.port_event(std::move(event));
        if (done_)
            for (auto& event : recent) engine_.port_event(std::move(event));
    }
private:
    Engine& engine_;
    std::vector<PortEvent> earlier_;
    bool done_{};
};

// The sale's warning follows an exact saved piece and its occurrence,
// excluding marks that belong to the folder or to a reserve weapon.
inline int worn_by(const GameSystem::PlayerSlot& p, int at) {
    const auto* d = p.device(at);
    if (!p.form_sets_on || !d) return -1;
    const auto key = gear::key(*d);
    int ordinal = 0;
    for (int i = 0; i < at; ++i)
        if (gear::key(*p.device(i)) == key) ++ordinal;
    for (int species = 0; species < extra_forms::count; ++species)
        for (const auto& saved : p.form_sets[std::size_t(species)])
            if (saved.word == key && saved.ordinal == ordinal) return species;
    return -1;
}
} // namespace dw4::engine::form_change
