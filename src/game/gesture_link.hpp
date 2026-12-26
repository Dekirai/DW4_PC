#pragma once

// The gestures between this machine's Gestures and the other machines': the
// online session (docs/SEAMLESS.md 12.2) or a LAN game. The game's loop does
// for every step, in this order:
//
//   engine.step(pads);
//   gesture_news_in(gestures, session);     what the members told
//   gestures.after_step(engine, tick, now); the step's look at the figures
//   gesture_news_out(gestures, session);    what the own player started or ended
//   session.after_step(now);
//
// before the session's after_step, so a message goes out with the visit its
// step belongs to. Drawing only: nothing of it reaches the engine.
#include "gestures.hpp"
#include "netplay.hpp"
#include "online/session.hpp"

#include <cstdint>

namespace dw4::game {

// GesturePlace::lead.
inline int gesture_lead(const online::Session& session) { return session.gestures_shared() ? kGestureLead : 0; }
inline int gesture_lead(const NetSession& net) { return net.others_here() ? kGestureLead : 0; }

inline void gesture_news_in(Gestures& gestures, online::Session& session) {
    for (const auto& message : session.take_gestures()) gestures.apply_remote(message);
}
inline void gesture_news_out(Gestures& gestures, online::Session& session) {
    for (const auto& message : gestures.take_outgoing())
        if (message.slot == session.own_slot()) session.send_gesture(message.op, message.id, std::uint32_t(message.tick));
}

inline void gesture_news_in(Gestures& gestures, NetSession& net) {
    for (const auto& message : net.take_gestures()) gestures.apply_remote(message);
}
inline void gesture_news_out(Gestures& gestures, NetSession& net) {
    for (const auto& message : gestures.take_outgoing())
        if (message.slot == net.local_slot()) net.send_gesture(message.op, message.id, message.tick);
}

} // namespace dw4::game
