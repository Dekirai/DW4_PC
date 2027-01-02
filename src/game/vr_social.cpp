#include "vr_social.hpp"

#include "map_markers.hpp"
#include "online/session.hpp"
#include "overhead_labels.hpp"
#include "vr_social_input.hpp"
#include "vr_social_pose.hpp"
#include "vr_social_voice.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

#include <SDL3/SDL.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <cmath>

namespace dw4::game {
namespace {
using social::Kind;
using engine::Vec3f;
namespace w = online::wire;
using Stream = std::unique_ptr<SDL_AudioStream, decltype(&SDL_DestroyAudioStream)>;

bool open_audio(Stream& stream, bool capture) {
    const SDL_AudioSpec spec{capture ? SDL_AUDIO_U8 : SDL_AUDIO_F32, capture ? 1 : 2, 8000};
    const auto device = capture ? SDL_AUDIO_DEVICE_DEFAULT_RECORDING : SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
    stream.reset(SDL_OpenAudioDeviceStream(device, &spec, nullptr, nullptr));
    if (stream && !SDL_ResumeAudioStreamDevice(stream.get())) stream.reset();
    return bool(stream);
}

struct Speaker {
    Stream output{nullptr, SDL_DestroyAudioStream};
    double last{}, retry{};
    void receive(std::span<const std::uint8_t> bytes, Vec3f delta, Vec3f right, double now) {
        if (bytes.size() != w::kVoiceSamples || now < retry) return;
        if (!output && !open_audio(output, false)) { retry = now + 3; return; }
        last = now;
        const auto mix = social::spatial_voice(bytes, delta, right);
        // Never allow late TCP frames to build a multi-second backlog.
        if (SDL_GetAudioStreamQueued(output.get()) > int(3 * sizeof(mix))) SDL_ClearAudioStream(output.get());
        SDL_PutAudioStreamData(output.get(), mix.data(), int(sizeof(mix)));
    }
};

struct Participant {
    std::uint32_t member{};
    social::Avatar avatar;
    bool visible{};
    social::Contact contact;
    Speaker audio;
    Kind emotion{}, pin{};
    Vec3f marker{};
    double until{}, expiry{};
    void react(Kind kind, double now) {
        emotion = kind;
        until = now + 2.4;
    }
};

Vec3f position(const engine::Mat4& mat) { return {mat(3,0), mat(3,1), mat(3,2)}; }

const char* description(Kind kind) {
    switch (kind) {
    case Kind::Here: return "Here";
    case Kind::Exit: return "Exit";
    case Kind::Target: return "Target";
    case Kind::Wave: return "Hi!";
    case Kind::Heart: return "<3";
    case Kind::Cheer: return "Yay!";
    case Kind::Victory: return "Victory!";
    case Kind::FistBump: return "Fist bump!";
    case Kind::HighFive: return "High five!";
    case Kind::Handshake: return "Handshake";
    default: return "";
    }
}
} // namespace

struct VrSocial::State {
    std::uint32_t inst{}, visit{};
    std::array<Participant,4> people{};
    social::Emotion emotion;
    MapMarkers map;
    Stream mic{nullptr, SDL_DestroyAudioStream};
    social::PushToTalk talk;
    bool left{}, right{}, key_ping{}, armed{}, talking{}, listening{}, party{};
    double time{}, last_pin{-2}, last_action{-2}, renew{}, error{};

    void voice(online::Session& net, bool active, bool restricted, bool pressed) {
        if (!active || party != restricted) {
            if (listening) net.send_social(Kind::Off);
            listening = talking = false;
            mic.reset();
            for (auto& p : people) p.audio = {};
        }
        if (!active) return;
        if (!listening || time >= renew) {
            net.send_social(restricted ? Kind::ListenParty : Kind::Listen);
            listening = true;
            party = restricted;
            renew = time + 2.5;
        }
        if (!pressed) { mic.reset(); talking = false; return; }
        if (!talking) {
            talking = true;
            if (!open_audio(mic, true)) error = time + 2;
        }
        if (!mic) return;
        const int queued = SDL_GetAudioStreamAvailable(mic.get());
        if (queued > 4*w::kVoiceSamples) { SDL_ClearAudioStream(mic.get()); return; }
        if (queued < 0) { mic.reset(); error = time+2; return; }
        for (int n = 0; n < std::min(2, queued / w::kVoiceSamples); ++n) {
            std::array<std::uint8_t, w::kVoiceSamples> data{};
            if (SDL_GetAudioStreamData(mic.get(), data.data(), w::kVoiceSamples) != w::kVoiceSamples) break;
            net.send_social(party ? Kind::TalkParty : Kind::Talk, data);
        }
    }

    void mark(engine::Engine& engine, online::Session& net, Participant& me, Vec3f forward) {
        if (time - last_pin < .8) return;
        last_pin = time;
        const auto origin = me.avatar.feet;
        forward.y = 0;
        forward = engine::length(forward) < .02f ? me.avatar.forward : engine::normalize(forward);
        me.pin = Kind::Here;
        auto point = forward * 60.f;
        std::vector<MapMarker> markers;
        map.collect(engine, net.own_slot(), {}, markers);
        float best = 1.f;
        for (const auto& m : markers) {
            if (m.kind != MapKind::Enemy && m.kind != MapKind::Boss && m.kind != MapKind::Exit) continue;
            const Vec3f offset{m.x - origin.x, 0, m.z - origin.z};
            const float distance = engine::length(offset);
            if (!(distance > .01f && distance <= 250.f)) continue;
            const float cosine = engine::dot(offset, forward) / distance;
            const float score = (1.f - cosine) * 10.f + distance / 1000.f;
            if (!(cosine > .94f && score < best)) continue;
            best = score;
            me.pin = m.kind == MapKind::Exit ? Kind::Exit : Kind::Target;
            point = offset;
        }
        me.marker = origin + point;
        me.expiry = time + 5;
        w::Writer payload;
        for (float v : {point.x, point.y, point.z}) payload.i16(std::int16_t(std::lround(v * 8.f)));
        net.send_social(me.pin, payload.out);
    }
};

VrSocial::VrSocial() = default;
VrSocial::~VrSocial() = default;
void VrSocial::suspend() {
    if (!state_) return;
    state_->mic.reset();
    state_->talk = {};
    state_->talking = false;
    state_->error = 0;
    state_->renew = 0;
    for (auto& p : state_->people) p.audio = {};
    // Keep consent state long enough for the next update to send Off.
    // Turning off voice must never reset pin/gesture edge detection.
}

void VrSocial::update(engine::Engine& engine, online::Session* session, const engine::FrameCamera& camera,
                      bool voice_chat, bool voice_party, bool allowed, double now,
                      const std::array<VrHand,2>* hands, const engine::Mat4* head, const VrPose* pose) {
    if (!session || !session->social_ready() || session->own_slot() < 0 || session->own_slot() > 3) {
        if (session) session->take_social();
        state_.reset();
        return;
    }
    auto& net = *session;
    if (!state_ || state_->inst != net.inst() || state_->visit != net.visit()) {
        state_ = std::make_unique<State>();
        state_->inst = net.inst();
        state_->visit = net.visit();
    }
    auto& s = *state_;
    s.time = now;
    const auto* models = engine.get<engine::ModelCtrlManager>();
    const auto* sys = engine.get<engine::GameSystem>();
    bool audience_changed = false;
    for (int slot = 0; slot < 4; ++slot) {
        auto& p = s.people[slot];
        const auto id = net.slot_member(slot).value_or(0);
        if (p.member != id) { p = {}; p.member = id; audience_changed = true; }
        if (p.audio.output && now - p.audio.last > 1) p.audio = {};
        const auto* ram = models ? models->player(slot) : nullptr;
        p.visible = id && ram && ram->node && ram->hp > 0;
        if (!p.visible) { p.contact = {}; continue; }
        const auto& m = ram->node->matrix;
        p.avatar.feet = position(m);
        const Vec3f dir{m(2,0), 0, m(2,2)};
        p.avatar.forward = engine::length(dir) > .001f ? engine::normalize(dir) : Vec3f{0,0,1};
        if (sys) {
            const auto& pl = sys->players[slot];
            p.avatar.height = form_label_height(label_species(ram->info_name, pl.digimon, pl.stats.ready ? pl.stats.species : -1));
        }
    }
    auto& me = s.people[net.own_slot()];
    Vec3f right{camera.view(0,0), camera.view(1,0), camera.view(2,0)};
    Vec3f forward{-camera.view(0,2), -camera.view(1,2), -camera.view(2,2)};
    if (pose && (pose->mask & 1)) {
        const auto facing = me.avatar.forward;
        const auto dir = vr_flat_forward(pose->pose[0]);
        forward = facing * -dir.z + Vec3f{-facing.z,0,facing.x} * dir.x;
        right = {-forward.z,0,forward.x};
    }
    // Virtual Desktop can leave the monitor unfocused. OpenVR focus gates
    // the hands in the caller, while keys always belong to the focused game.
    const auto* keyboard = SDL_GetKeyboardFocus() ? SDL_GetKeyboardState(nullptr) : nullptr;
    const bool key_talk = keyboard && keyboard[SDL_SCANCODE_F10];
    const bool key_ping = keyboard && keyboard[SDL_SCANCODE_F4];
    const bool vr = hands && head;
    const bool left = vr && (*hands)[0].connected && (*hands)[0].grip > (s.left ? .45f : .6f);
    const bool grip = vr && (*hands)[1].connected && (*hands)[1].grip > (s.right ? .45f : .6f);
    const bool active = allowed && me.visible && (keyboard || (vr && pose && (pose->mask & 1)));
    if (!active) s.armed = false;
    if (active && !left && !grip && !key_talk && !key_ping) s.armed = true;
    const auto in_party = [&](std::uint32_t id) {
        const auto& rows = net.party().rows;
        return net.in_party() && std::any_of(rows.begin(), rows.end(), [id](const auto& row) {
            return row.member == id && (row.flags & w::PartyRow::connected) && !(row.flags & w::PartyRow::you);
        });
    };
    const bool audience = !voice_party || std::any_of(s.people.begin(), s.people.end(), [&](const Participant& p) {
        return p.visible && in_party(p.member);
    });
    const bool listen = active && voice_chat && audience;
    if (voice_party && listen)
        for (auto& p : s.people) if (p.audio.output && !in_party(p.member)) p.audio = {};
    const bool lost_hand = vr && (!(*hands)[0].connected || !(*hands)[0].tracked);
    const bool talk = s.talk.update(listen && !audience_changed && (!s.listening || s.party == voice_party),
                                    key_talk, left, left && vr_speaking(*hands, *head), lost_hand);
    s.voice(net, listen, voice_party, talk);
    if (s.armed && key_ping && !s.key_ping) s.mark(engine, net, me, forward);
    if (s.armed && grip && !s.right && vr_pointing(*hands, *head)) {
        const auto d = vr_hand_offset((*hands)[1], *head);
        if (d) s.mark(engine, net, me, forward*d->z + right*d->x);
    }
    s.left = left;
    s.right = grip;
    s.key_ping = key_ping;
    for (const auto& event : net.take_social()) {
        if (event.inst != s.inst || event.visit != s.visit || now - event.received > .5) continue;
        for (auto& p : s.people) {
            if (p.member != event.member || !p.visible || &p == &me) continue;
            if (event.kind >= Kind::Talk) {
                if (s.listening && (!s.party || in_party(p.member)) && now - event.received < .2)
                    p.audio.receive(event.body, p.avatar.feet - me.avatar.feet, right, now);
            } else if (event.kind <= Kind::Exit) {
                w::Reader r{event.body};
                p.marker = p.avatar.feet + Vec3f{r.i16()*.125f, r.i16()*.125f, r.i16()*.125f};
                p.pin = event.kind;
                p.expiry = now + 5;
            } else p.react(event.kind, now);
        }
    }
    if (!active || !pose || !(pose->mask & 1)) {
        s.emotion = {};
        for (auto& p : s.people) p.contact = {};
        return;
    }
    auto action = s.emotion.step(*pose, now);
    for (auto& p : s.people) {
        if (&p == &me || !p.visible) continue;
        const auto other = net.vr_pose(p.member, now);
        if (!other) { p.contact = {}; continue; }
        const auto pair = p.contact.step(me.avatar, *pose, p.avatar, *other, now);
        if (pair != Kind{}) { action = pair; p.react(pair, now); }
    }
    if (action != Kind{} && (now - s.last_action > 1 || action >= Kind::HighFive)) {
        s.last_action = now;
        me.react(action, now);
        net.send_social(action);
    }
}

void VrSocial::draw(ImDrawList& list, const engine::FrameCamera& eye, float x, float y, float width,
                    float height, float widen) const {
    if (!state_ || width < 1 || height < 1 || !list._Data || !list._Data->Font) return;
    const auto& s = *state_;
    LabelView view;
    view.camera = eye;
    view.wide_width = width;
    view.window_height = view.wide_height = height;
    view.widen = widen;
    const float h = std::clamp(.023f*height, 13.f, 54.f);
    auto* font = list._Data->Font;
    const auto badge = [&](float cx, float cy, const char* text, ImU32 color, bool pin) {
        const float radius = std::min(width*.45f, .5f*font->CalcTextSizeA(h, width, 0, text).x + h*.52f);
        cx = x + std::clamp(cx, radius, width - radius);
        cy = y + cy;
        const ImVec2 a{cx-radius, cy-h*.75f}, b{cx+radius, cy+h*.75f};
        list.AddRectFilled(a,b, IM_COL32(8,15,38,235), h*.65f);
        list.AddRect(a,b,color,h*.65f);
        list.AddText(font,h,{a.x+h*.52f,cy-h*.5f},color,text);
        if (pin) list.AddTriangleFilled({cx-.28f*h,b.y},{cx+.28f*h,b.y},{cx,b.y+.52f*h},color);
    };
    list.PushClipRect({x,y},{x+width,y+height},true);
    for (const auto& p : s.people) {
        if (p.expiry > s.time) {
            const auto pt = project_label(p.marker + Vec3f{0,20,0}, view, .0f);
            const auto color = p.pin == Kind::Target ? IM_COL32(255,131,105,255) :
                               p.pin == Kind::Exit ? IM_COL32(105,255,164,255) : IM_COL32(86,228,255,255);
            if (pt) badge(pt->x, pt->y-h, description(p.pin), color, true);
            else {
                // A teammate behind the viewer still gets a turn cue.
                const float side = engine::transform_point(p.marker, eye.view).x;
                badge(side < 0 ? 0.f : width, .48f * height, description(p.pin), color, false);
            }
        }
        if (!p.visible) continue;
        const bool voice = p.audio.output && s.time - p.audio.last < .22;
        if (!voice && p.until <= s.time) continue;
        const auto pt = project_label(p.avatar.feet + Vec3f{0,p.avatar.height + 5,0}, view);
        if (pt) badge(pt->x, pt->y - 3*h, voice ? "Voice" : description(p.emotion),
                      voice ? IM_COL32(104,255,156,255) : IM_COL32(255,218,122,255), false);
    }
    if (s.mic || s.error > s.time)
        badge(width*.5f, height*.30f, !s.mic ? "Mic unavailable" : s.party ? "Talking - Party" : "Talking - Group",
              s.mic ? IM_COL32(104,255,156,255) : IM_COL32(255,131,105,255), false);
    list.PopClipRect();
}

} // namespace dw4::game
