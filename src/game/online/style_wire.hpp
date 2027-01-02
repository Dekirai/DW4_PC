#pragma once

#include "wire.hpp"

#include <utility>

namespace dw4::game::online::wire {

// Protocol 68. These indices affect presentation only. The receiver checks the
// form and weapon against its own picture and never accepts a path or a model.
struct Style {
    std::uint8_t form{}, tint{}, finish{}, idle{}, run{}, victory{};
    std::uint16_t weapon{}, design{}; // identified weapon row + 1, zero for none
    bool operator==(const Style&) const = default;
};

inline bool valid_style(const Style& s) {
    return s.form <= 16 && s.tint <= 4 && s.finish <= 3 && s.idle <= 2 && s.run <= 2 && s.victory <= 2 &&
           (s.form < 16 || (!s.idle && !s.run && !s.victory)) &&
           s.weapon <= 276 && s.design <= 276 && (s.weapon || (!s.design && !s.finish));
}

struct StyleMessage {
    std::uint32_t member{}, inst{}, visit{};
    Style style;
};

inline std::vector<std::uint8_t> encode_style(const StyleMessage& m, bool from_server) {
    Writer w;
    if (from_server) w.u32(m.member);
    w.u32(m.inst);
    w.u32(m.visit);
    w.u8(m.style.form);
    w.u8(m.style.tint);
    w.u8(m.style.finish);
    w.u8(m.style.idle);
    w.u8(m.style.run);
    w.u8(m.style.victory);
    w.u16(m.style.weapon);
    w.u16(m.style.design);
    return std::move(w.out);
}

inline std::optional<StyleMessage> decode_style(std::span<const std::uint8_t> data, bool from_server) {
    if (data.size() != (from_server ? 22 : 18)) return {};
    Reader r{data};
    StyleMessage m;
    if (from_server && !(m.member = r.u32())) return {};
    m.inst = r.u32();
    m.visit = r.u32();
    m.style = {r.u8(), r.u8(), r.u8(), r.u8(), r.u8(), r.u8(), r.u16(), r.u16()};
    if (!m.inst || !valid_style(m.style)) return {};
    return m;
}

} // namespace dw4::game::online::wire
