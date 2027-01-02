// Synthetic hands and wire boundaries, with no microphone, network or headset.
#include "vr_social_input.hpp"
#include "vr_social_pose.hpp"
#include "vr_social_voice.hpp"

#include <iostream>
#include <stdexcept>

namespace {
using namespace dw4::engine;
using namespace dw4::game;
using social::Kind;
namespace w = online::wire;
void check(bool ok, const char* text) { if (!ok) throw std::runtime_error(text); }

void controls() {
    const auto head = translation(0,0,0);
    std::array<VrHand,2> hands{};
    for (auto& h : hands) { h.connected = h.tracked = true; h.grip = .8f; }
    hands[0].pose = translation(-.1f,-.1f,-.12f);
    hands[1].pose = translation(.1f,0,-.55f);
    check(vr_speaking(hands,head) && vr_pointing(hands,head), "Deliberate PTT and point");
    hands[0].tracked = hands[1].tracked = false;
    check(!vr_speaking(hands,head) && !vr_pointing(hands,head), "Lost grips");
    hands[0].tracked = hands[1].tracked = true;
    hands[0].pose = hands[1].pose = translation(.1f,-.4f,-.2f);
    check(!vr_speaking(hands,head) && !vr_pointing(hands,head), "Ordinary grip still opens the game panels");
}

void poses() {
    social::Contact c;
    social::Avatar a{{0,0,0}, {0,0,1}, 30}, b{{0,0,18}, {0,0,-1}, 30};
    VrPose p{{translation(0,0,0),translation(-.2f,-.2f,-.2f),translation(.05f,0,-.54f)},7};
    check(c.step(a,p,b,p,1) == Kind::HighFive && c.step(a,p,b,p,1.1) == Kind{}, "Single high five");
    c = {};
    p.pose[2] = translation(.05f,-.4f,-.54f);
    check(c.step(a,p,b,p,2) == Kind{}, "Wait for contact motion");
    p.pose[2] = translation(.05f,-.28f,-.54f);
    check(c.step(a,p,b,p,2.4) == Kind::Handshake, "Sustained moving grip");
    c = {};
    c.step(a,p,b,p,3);
    p.pose[2] = translation(.05f,-.4f,-.15f);
    check(c.step(a,p,b,p,3.2) == Kind::FistBump, "Brief contact and release");
    p.pose[1] = p.pose[2] = translation(.1f,.2f,-.18f);
    c.step(a,p,b,p,4);
    check(c.step(a,p,b,p,4.4) == Kind::Victory, "Shared celebration");
    social::Emotion e;
    e.step(p,5);
    check(e.step(p,5.5) == Kind::Cheer && e.step(p,7) == Kind{}, "Celebration only once");
    p.pose[1] = p.pose[2] = translation(.05f,-.22f,-.24f);
    e.step(p,8);
    check(e.step(p,8.5) == Kind::Heart, "Joined hands");
}

void voice() {
    social::PushToTalk talk;
    check(!talk.update(false, true, true, true), "Default off");
    check(!talk.update(true, true, false, false), "Held key across join");
    check(!talk.update(true, false, false, false), "Neutral");
    check(talk.update(true, true, false, false), "Fresh F10");
    check(!talk.update(false, true, false, false), "Focus lost");
    check(!talk.update(true, true, false, false), "No resume until release");
    talk.update(true, false, false, false);
    check(!talk.update(true, false, true, false) && !talk.update(true, false, true, true), "Panel grip stays private");
    talk.update(true, false, false, false);
    check(talk.update(true, false, true, true), "Fresh grip at mouth");
    check(!talk.update(true, false, true, false) && !talk.update(true, false, true, true), "Moving away ends speech");
    talk.update(true,false,false,false,true);
    check(!talk.update(true,false,true,true), "Tracking restored with the grip held");
    talk.update(true,false,false,false,true);
    check(talk.update(true,true,false,false,true), "Keyboard still works without a controller");

    std::array<std::uint8_t,w::kVoiceSamples> pcm{};
    const Vec3f right{1,0,0};
    pcm.fill(128);
    check(social::spatial_voice(pcm,{},right) == social::Stereo{}, "Unsigned PCM silence");
    // Exercise every possible sample through the packet validator and mixer.
    for (std::size_t n = 0; n < pcm.size(); ++n) pcm[n] = std::uint8_t(n);
    check(w::social_valid(Kind::Talk, pcm), "One 40 ms block");
    auto l = social::spatial_voice(pcm,{-30,0,0},right);
    auto r = social::spatial_voice(pcm,{30,0,0},right);
    auto far = social::spatial_voice(pcm,{120,0,0},right);
    for (std::size_t i = 0; i < pcm.size(); ++i) {
        check(l[2*i] == r[2*i+1] && l[2*i+1] == r[2*i], "Stereo mirrors across listener");
        check(std::abs(l[2*i]) <= .65f && std::abs(l[2*i+1]) <= std::abs(l[2*i]), "Bounded volume");
        check(std::abs(far[2*i+1]) <= std::abs(r[2*i+1]), "Distance attenuation");
    }
    check(l[0] < l[1] && l[510] > l[511], "Signed polarity survives U8 conversion");
    check(social::spatial_voice(std::span(pcm).subspan(1),{},right) == social::Stereo{}, "Truncated voice stays silent");
}

void packets() {
    std::array<std::uint8_t,6> offset{0,8,0,248,0,0};
    check(w::social_valid(Kind::Exit,offset), "Both offset bounds");
    ++offset[0];
    check(!w::social_valid(Kind::Here,offset), "Out of range");
    check(!w::social_valid(Kind::Talk,{}) && !w::social_valid(Kind::Off,offset) &&
          !w::social_valid(Kind(15),{}), "Reject invalid shapes");
    std::array<std::uint8_t,w::kVoiceSamples> voice{};
    check(w::social_valid(Kind::TalkParty,voice) && !w::social_valid(Kind::Talk,std::span(voice).subspan(1)), "Exact audio block");
}
}

int main() {
    try { controls(); poses(); packets(); voice(); }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
    std::cout << "VR social tests passed\n";
}
