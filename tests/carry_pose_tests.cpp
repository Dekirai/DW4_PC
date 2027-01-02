#include "carry_pose.hpp"

#include "dw4/engine/managers.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace {
using namespace dw4::engine;
using namespace dw4::game::carry;
int checks{};

void check(bool ok, const char* text) {
    ++checks;
    if (!ok) throw std::runtime_error(text);
}

void filters() {
    const Choice choice{Style::open, Style::close, Style::open};
    for (char family : std::string_view("DAGS")) {
        check(select(choice, "SQ_WAIT", std::string("wait") + family) == Style::open, "idle family");
        check(select(choice, "SQ_WALK", std::string("run") + family) == Style::close, "run family");
        check(select(choice, "SQ_ENJOY", std::string("dcng") + family + "02") == Style::open, "victory family");
    }
    check(select({}, "SQ_WAIT", "waitS") == Style::original, "off by default");
    for (auto seq : {"SQ_ATCK1", "SQ_JUMP", "SQ_DMG", "SQ_DEMOWAIT", "SQ_GUARD", "SQ_DEAD", "SQ_ENTR", "SQ_GESTURE"})
        check(select(choice, seq, "waitS") == Style::original, "unrelated sequence");
    check(select(choice, "SQ_WAIT", "dcngD01") == Style::original &&
          select(choice, "SQ_WALK", "waitS") == Style::original &&
          select(choice, "SQ_ENJOY", "dcngD03") == Style::original &&
          select(choice, "SQ_WAIT", "waitC") == Style::original, "mismatched and non-player clips");
}

void stage(const char* iso) {
    auto game = std::make_unique<Engine>(iso);
    auto& e = *game;
    auto& sys = *e.get<GameSystem>();
    sys.direct_start = true;
    sys.ninzu = 2;
    e.cheats().fast_loading = true;
    std::array<dw4::PadSample, 4> pads{};
    for (int i = 0; i < 2; ++i) {
        e.set_card_setting(i, {CardSetting::Mode::none});
        pads[i].connected = sys.players[i].joined = true;
        sys.players[i].digimon = i ? "p_beelzeb" : "p_vmon";
    }
    auto step = [&] {
        e.step(pads);
        if (!e.held()) e.traverse_scene();
    };
    e.request_stage("stag0101");
    for (int i = 0; i < 842; ++i) step();
    check(form(e, 0) == 1 && form(e, 1) == 8 && !form(e, 2) && !form(e, -1), "only loaded forms");
    const auto* player = e.get<ModelCtrlManager>()->player(0);
    const auto* action = e.get<ActionManager>()->find(player->info_name, 0);
    const Choice choice{Style::open, Style::close, Style::open};
    const auto verify = [&](std::string_view sequence) {
        check(player->seq_name == sequence, "expected native sequence");
        std::vector<DrawItem> draws;
        FrameCamera camera;
        Vec4f clear;
        ShadowFrame shadow;
        e.render(draws, camera, clear, &shadow);
        const auto hash = e.fingerprint();
        const auto original = draws;
        const auto casters = shadow.casters;
        const auto original_pose = action->traversed;
        check(!apply(e, draws, shadow, 0, {}), "native picture by default");
        check(!apply(e, draws, shadow, 2, choice), "absent seat");
        ActorPose adjusted;
        check(apply(e, draws, shadow, 0, choice, &adjusted), "style the displayed pose");
        const auto& skeleton = *original_pose.skeleton;
        const auto bone = [&](const char* name) {
            const auto found = std::find(skeleton.names.begin(), skeleton.names.end(), name);
            check(found != skeleton.names.end(), "expected original skeleton");
            return std::size_t(found - skeleton.names.begin());
        };
        const auto shoulder = bone("RArm01"), hand = bone("RArm04");
        const auto reach = [&](const ActorPose& pose) {
            return length(transform_point({}, pose.bone_world[hand]) - transform_point({}, pose.bone_world[shoulder]));
        };
        check(std::abs(reach(adjusted) - reach(original_pose)) < 0.0001f, "arm length");
        check(adjusted.bone_world[hand].m != original_pose.bone_world[hand].m, "hand actually moves");
        for (auto name : {"JointRoot", "chest", "LLeg03", "RLeg03"}) {
            const auto i = bone(name);
            check(adjusted.bone_world[i].m == original_pose.bone_world[i].m, "root and contacts fixed");
        }
        check(action->traversed.bone_world[hand].m == original_pose.bone_world[hand].m &&
              e.fingerprint() == hash, "simulation and live pose untouched");
        bool body{}, grip{}, shade{};
        for (std::size_t i = 0; i < draws.size(); ++i) {
            const auto& d = draws[i];
            if (d.owner == player->node) {
                if (d.palette && d.palette != original[i].palette) body = true;
                if (d.attachment && d.model.m != original[i].model.m) grip = true;
            } else check(d.palette == original[i].palette && d.model.m == original[i].model.m, "other player and scenery");
        }
        for (std::size_t i = 0; i < casters.size(); ++i)
            if (casters[i].palette != shadow.casters[i].palette) shade = true;
        check(body && grip && shade, "consistent skin, weapon and shadow");
        auto different = original;
        for (auto& draw : different) {
            if (draw.owner != player->node || !draw.palette || draw.palette->empty()) continue;
            auto modified = std::make_shared<std::vector<Mat4>>(*draw.palette);
            modified->front()(3, 0) += 123.0f;
            draw.palette = modified;
            break;
        }
        shadow.casters = casters;
        check(!apply(e, different, shadow, 0, choice), "another renderer owns this pose");
        check(std::equal(original.begin(), original.end(), different.begin(), [](const DrawItem& a, const DrawItem& b) {
            return a.model.m == b.model.m;
        }), "no partial hand movement");
    };
    verify("SQ_WAIT");
    pads[0].left.y = 1;
    for (int i = 0; i < 14; ++i) step();
    verify("SQ_WALK");
    pads[0].left.y = 0;
    for (int i = 0; i < 16; ++i) step();
    pads[0].buttons = dw4::pad_button::a;
    step();
    pads[0].buttons = 0;
    for (int i = 0; i < 8; ++i) step();
    std::vector<DrawItem> draws;
    FrameCamera camera;
    Vec4f clear;
    ShadowFrame shadow;
    e.render(draws, camera, clear, &shadow);
    check(player->seq_name.starts_with("SQ_ATCK") && !apply(e, draws, shadow, 0, choice), "no attack override");
    for (int i = 0; i < 90; ++i) step();
    Packet win;
    e.messenger().send(e, "PLAYER", player->info_name, 0, "SQ_ENJOY", win);
    for (int i = 0; i < 17; ++i) step();
    verify("SQ_ENJOY");
    e.set_replay(true);
    check(!form(e, 0), "replay gate");
    e.set_replay(false);
}

} // namespace

int main(int argc, char** argv) try {
    filters();
    if (argc > 1 && argv[1][0]) stage(argv[1]);
    std::cout << "Arm posture passed " << checks << " checks\n";
    return 0;
} catch (const std::exception& ex) {
    std::cerr << "Arm posture failed at " << checks << " (" << ex.what() << ")\n";
    return 1;
}
