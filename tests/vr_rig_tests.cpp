#include "vr_rig.hpp"
#include "vr_avatar.hpp"
#include "vr_gestures.hpp"
#include "vr_head.hpp"
#include "vr_height.hpp"

#include "dw4/engine/actor.hpp"
#include "dw4/engine/extra_forms.hpp"
#include "dw4/igb_document.hpp"
#include "dw4/resources.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>

namespace {
using namespace dw4::engine;
using namespace dw4::game;

void check(bool value, const std::string& context) {
    if (!value) throw std::runtime_error(context);
}
bool finite(const Mat4& m) {
    return std::all_of(m.m.begin(), m.m.end(), [](float v) { return std::isfinite(v); });
}
bool close(Vec3f a, Vec3f b) { return length(a-b) < .001f; }
Vec3f axis(const Mat4& m, int i) { return normalize({m(i, 0), m(i, 1), m(i, 2)}); }
Vec3f origin(const Mat4& m) { return transform_point({}, m); }

VrPose tracked() {
    VrPose p;
    p.mask = 7;
    p.pose[0] = quaternion_matrix(0, .6f, 0, .8f);
    // Cancel the raw controller tilt. The two guns must point straight ahead.
    const float a = 39.4f * std::numbers::pi_v<float> / 360.f;
    auto turn = quaternion_matrix(std::sin(a), 0, 0, std::cos(a));
    p.pose[1] = turn * translation(-.35f, -.3f, -.52f);
    p.pose[2] = turn * translation(.28f, -.26f, -.51f);
    return p;
}

void exercise(const ActorPose& animation, const Mat4& actor, const std::string& name) {
    const auto& names = animation.skeleton->names;
    const auto index = [&](const char* n) {
        auto it = std::find(names.begin(), names.end(), n);
        check(it != names.end(), name + " missing " + n);
        return std::size_t(it - names.begin());
    };
    const auto head = index(std::find(names.begin(), names.end(), "Head") != names.end() ? "Head" : "Head01");
    const auto left = index("LArm04"), right = index("RArm04");
    const auto before = origin(animation.bone_world[right]);
    auto copy = animation;
    auto p = tracked();
    check(vr_rig_pose(copy, actor, p, 4), name + " pose");
    check(close(axis(copy.bone_world[head] * actor, 2), {.96f, 0, .28f}), name + " head yaw");
    check(close(axis(copy.bone_world[left] * actor, 0), {0, 0, 1}) &&
          close(axis(copy.bone_world[right] * actor, 0), {0, 0, -1}), name + " mirrored muzzles");
    check(close(origin(animation.bone_world[right]), before), name + " source unchanged");
    check(!close(origin(copy.bone_world[right]), before), name + " hand moves");
    check(copy.bone_world.front().m == animation.bone_world.front().m, name + " root unchanged");

    p.mask = 3;
    copy = animation;
    check(vr_rig_pose(copy, actor, p, 1), name + " lost right grip");
    check(close(origin(copy.bone_world[right]), before), name + " lost hand uses animation");
    check(close(axis(copy.bone_world[left] * actor, 2), {0, .8660254f, .5f}), name + " blade tilt");

    for (const Vec3f offset : {Vec3f{}, Vec3f{0, .6f, -.02f}, Vec3f{1.7f, -1.6f, 1.4f}}) {
        p = tracked();
        p.pose[0] = p.pose[0] * translation(.08f, -.05f, -.11f);
        p.pose[2] = p.pose[2] * translation(offset.x, offset.y, offset.z);
        copy = animation;
        check(vr_rig_pose(copy, actor, p, 2), name + " reach");
        for (std::size_t i = 0; i < names.size(); ++i) {
            const auto parent = animation.skeleton->parent[i];
            check(finite(copy.bone_world[i]), name + " finite " + names[i]);
            if (parent < 0) continue;
            const auto distance = [&](const ActorPose& pose) {
                return length(origin(pose.bone_world[i] * actor) - origin(pose.bone_world[parent] * actor));
            };
            check(std::abs(distance(copy) - distance(animation)) < .001f, name + " bone length " + names[i]);
        }
    }
}

void synthetic() {
    const auto pane=quaternion_matrix(0,.6f,0,.8f)*translation(8,3,-4);
    const auto mirror=vr_mirror_reflection(pane);
    check(bool(mirror), "valid mirror");
    check(!vr_mirror_reflection(scaling(1,1,0)), "invalid mirror");
    const auto hand=transform_point({2,3,7},pane);
    const auto reflected=transform_point(hand,*mirror);
    check(close(reflected,transform_point({2,3,-7},pane)), "tilted mirror depth and reach");
    check(close(transform_point(reflected,*mirror),hand), "reflection round trip");
    check(vr_head_clearance(14,8)>vr_head_clearance(8,8), "clearance follows the form");
    check(vr_head_clearance(8,16)>=.14f*16.f, "near-eye clearance at high world scale");
    check(vr_jump_height(10,11,10,0,false)==10, "second eye does not advance the jump");
    check(vr_jump_height(10,11,10,1,false)<10.2f, "jump begins gently");
    check(vr_jump_height(15,10,10,1,true)<=11.71f, "limited landing lag");
    check(vr_jump_height(10,24,10,1,true)==24, "instant change of floor");
    Skeleton s;
    s.names = {"root", "Abdomen", "chest", "Head", "ear", "LArm01", "LArm02", "LArm03", "LArm04",
               "RArm01", "RArm02", "RArm03", "RArm04"};
    s.parent = {-1, 0, 1, 2, 3, 2, 5, 6, 7, 2, 9, 10, 11};
    s.valid = true;
    s.joint_bone = {8, 4, 3, 11, 2};
    Node actor, skin, body, arm;
    actor.appearance_roots = {&skin, &arm};
    skin.kind = arm.kind = NodeKind::blend_matrix_select;
    skin.children = {&body};
    skin.blend_indices = {3, 2, 0, 1, 4};
    arm.blend_indices = {0, 3};
    body.geometries = arm.geometries = {nullptr};
    VrHeadSkin head_skin;
    head_skin.add(s, actor);
    DrawItem draw;
    draw.node = &body;
    draw.palette = std::make_shared<std::vector<Mat4>>(5);
    const auto* mask = head_skin.find(draw);
    check(mask && mask->count() == 2 && (*mask)[1] && (*mask)[3], "head and ear follow reordered palette");
    draw.node = &arm;
    check(head_skin.find(draw) && head_skin.find(draw)->none(), "only hands on second palette");
    draw.attachment = &skin;
    check(!head_skin.find(draw), "no cut on weapon sockets");
    draw.attachment = nullptr;
    draw.node = &actor;
    check(!head_skin.find(draw), "unknown mesh falls back to lens clearance");
    ActorPose pose{&s, {Mat4{}, translation(0, 4, 0), translation(0, 5, 0), translation(0, 6, 0), translation(1, 7, 0)}};
    for (const float side : {1.f, -1.f})
        for (const float x : {.8f, 2.45f, 4.25f, 5.4f}) pose.bone_world.push_back(translation(side*x, 5.6f, 0));
    exercise(pose, {}, "rookie");
    exercise(pose, scaling(.8f, .8f, .8f) * quaternion_matrix(0, .6f, 0, .8f) * translation(3, 2, 1), "actor transform");
    auto ducked = pose;
    VrPose hmd;
    hmd.mask = 1;
    hmd.pose[0] = quaternion_matrix(0, 1, 0, 0) * translation(.1f, -.3f, 0);
    check(vr_rig_pose(ducked, {}, hmd, -1), "head only");
    const auto& head = ducked.bone_world[3];
    check(origin(head).x < 0 && origin(head).y < 6 && origin(head).z > 0, "lean right and duck");
    check(axis(head, 2).z > .08f && axis(head, 2).z < .09f, "head turn limited");
    const auto original = pose.bone_world.back();
    auto p = tracked();
    p.pose[2](3, 0) = std::numeric_limits<float>::quiet_NaN();
    check(!vr_rig_pose(pose, {}, p, 4), "invalid pose");
    check(!vr_rig_pose(pose, {}, {}, 4), "tracking off");
    check(!vr_rig_pose(pose, scaling(0, 0, 0), tracked(), 4), "invalid actor matrix");
    check(original.m == pose.bone_world.back().m, "rejected poses have no effect");
}

void kuzuhamon() {
    Node owner, neighbour, socket;
    socket.name = "RArm04";
    FormImage image;
    GeometryData gun;
    gun.bounds_min.x = -2.f;
    auto palette = std::make_shared<std::vector<Mat4>>(63, scaling(72, 72, 72));
    const Mat4 world = quaternion_matrix(0, .6f, 0, .8f) * translation(20, 2, 4);
    std::vector<DrawItem> draws(4);
    for (auto& item : draws) { item.owner = &owner; item.model = world; }
    for (int i = 0; i < 3; ++i) { draws[i].palette = palette; draws[i].state.form_image = &image; }
    draws[2].owner = &neighbour;
    auto& weapon = draws[3];
    weapon.attachment = &socket;
    weapon.geometry = &gun;
    const Vec3f handle{-.07442f, .15199f, -.00125f};
    const auto grip = transform_point(handle, (*palette)[61]);
    weapon.model = scaling(.55f, .55f, .55f) * translation(grip.x, grip.y, grip.z) * world;
    auto casters = draws;
    VrHeadSkin head;
    const auto* mask = head.find(draws[0]);
    check(mask && mask->count() == 19 && mask->test(3) && mask->test(21) &&
          !mask->test(22) && !mask->test(61), "Kuzuhamon face and hair, keep sleeves and hands");
    vr_rig_extra(tracked(), &owner, 4, draws);
    vr_rig_extra(tracked(), &owner, 4, casters);
    check(draws[0].palette != palette && draws[0].palette == draws[1].palette, "one private palette per owner");
    check(draws[2].palette == palette && (*palette)[39].m == scaling(72, 72, 72).m, "shared input unchanged");
    const auto& out = *draws[0].palette;
    check(out[3].m != (*palette)[3].m && out[10].m == out[3].m, "head with hair");
    check(out[51].m == (*palette)[51].m && out[56].m == (*palette)[56].m, "legs untouched");
    check(close(transform_point(handle, out[61]*world), origin(weapon.model)), "closed fingers track grip");
    check(close(axis(weapon.model, 0), axis(world, 2)*-1.f), "gun aims in actor frame");
    check(casters[3].model.m == weapon.model.m && (*casters[0].palette)[61].m == out[61].m, "shadow matches");
    check(out[25].m != (*palette)[25].m && out[39].m != (*palette)[39].m, "both wrists");
    for (const auto& m : out) check(finite(m), "finite imported pose");
}

void pickups() {
    for (bool left : {false, true}) {
        for (int reach : {40, 65, 85}) {
            VrComfort cfg;
            cfg.reach = reach;
            cfg.left_handed = left;
            for (int scenario = 0; scenario < 6; ++scenario) {
                VrGestures gestures;
                std::array<VrHand,2> hands{};
                auto& main = hands[left ? 0 : 1];
                main.connected = true;
                int actions = 0;
                for (int i = 0; i < 80; ++i) {
                    const float lift = std::clamp((i - (scenario == 5 ? 2 : 23)) * .012f, 0.f, .29f);
                    main.tracked = !(scenario == 3 && i == 28);
                    main.pose = translation(left ? -.14f : .14f, -.67f + (scenario == 4 ? 0.f : lift), -.34f);
                    const Mat4 view = translation(0, scenario == 4 ? -lift : 0.f, 0);
                    auto event = gestures.update(hands, view, i / 90., cfg, scenario != 1, scenario != 2 || i < 28);
                    check(event.holster == -1, "pickup never changes weapons");
                    if (event.button == dw4::pad_button::a) ++actions;
                }
                check(actions == int(scenario == 0), "lift only after a pause with continuous tracking and a pickup prompt");
            }
        }
    }
}

void assets(const char* root) {
    const auto resources = dw4::MountedResources::open(root);
    int total = 0;
    for (auto name : extra_forms::original_models) {
        for (char variant : {'p', 'm', 'q'}) {
            auto path = "_common/" + std::string(1, variant) + std::string(name.substr(1)) + ".igb";
            if (variant != 'p' && !resources.catalog().find(path)) continue;
            const auto doc = dw4::read_igb_document(resources.read(path));
            ObjectView info;
            for (auto id : doc.object_list(*doc.info_list_reference)) {
                if (!id) continue;
                ObjectView entry(&doc, *id);
                if (entry.type() == "beAction2Info" && entry.name() == name) { info = entry; break; }
            }
            check(bool(info), path + " action");
            AnimationDatabase database(info.ref(8));
            SceneCache scene;
            const auto* actor = scene.node(info.list(6).front().list(13).front());
            check(actor != nullptr, path + " actor");
            VrHeadSkin head;
            head.add(database.skeleton(), *actor);
            check(std::any_of(head.meshes.begin(), head.meshes.end(),
                              [](const auto& entry) { return entry.second.any(); }), path + " head skin");
            for (const auto* clip : {"waitD", "waitS", "waitA", "waitG"}) {
                MotionState motion;
                motion.clip = clip;
                std::vector<Mat4> locals;
                check(motion_locals(database, motion, 0, locals), path + " " + clip);
                ActorPose pose;
                pose_from_locals(database.skeleton(), locals, pose);
                exercise(pose, actor->actor_matrix, path + " " + clip);
                ++total;
            }
        }
    }
    std::cout << total << " native weapon stances checked\n";
}
} // namespace

int main(int argc, char** argv) {
    try {
        synthetic();
        kuzuhamon();
        pickups();
        if (argc > 1 && *argv[1]) assets(argv[1]);
        std::cout << "VR rig tests passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "VR rig: " << e.what() << '\n';
        return 1;
    }
}
