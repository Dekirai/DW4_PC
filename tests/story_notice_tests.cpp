// The way to the Dread Note (story_notice.hpp). Three IDs in the Folder do not
// open it: Gekomon in the Mangrove Forest (stag0302) has to see them, and his
// talk sets flag 333. Without data: when the notice comes and when it does
// not. With the game data, on every difficulty: two IDs and a talk
// leave the wall, three IDs without the talk leave it too (the notice says
// what is missing), the talk takes it away for good; and online a guest can
// be the one who talks.
#include "comfort_rig.hpp"
#include "story_notice.hpp"

#include "dw4/engine/online.hpp"

using namespace comfort;
using dw4::game::StoryNotices;
using dw4::game::StoryStep;

namespace {

void rules() {
    const auto at = [](const char* stage, std::uint64_t visit, bool ids, bool passed = false, bool ready = true) {
        return StoryStep{stage, visit, ids, passed, ready};
    };
    StoryNotices notices;
    check(!notices.observe(at("stagml11", 1, false)), "without the three IDs: nothing");
    check(!notices.observe(at("dng309b4", 2, false)), "in the last dungeon: nothing yet");
    check(!notices.observe(at("dng309b4", 2, true, false, false)), "the third ID, while its window is open: it waits");
    const auto told = notices.observe(at("dng309b4", 2, true));
    check(told.has_value(), "the third ID: the notice");
    check(told && told->text.find("Gekomon") != std::string::npos && told->text.find("Mangrove Forest") != std::string::npos,
          "it names who and where");
    check(!notices.observe(at("dng309b4", 2, true)), "once");
    check(!notices.observe(at("dng309b3", 3, true)), "not in every room on the way back");
    int count = 0;
    std::uint64_t visit = 4;
    for (const char* stage : {"stagml11", "stag0301", "stag0302"}) {
        for (int i = 0; i < 100; ++i) count += notices.observe(at(stage, visit, true, false, i > 50)) ? 1 : 0;
        ++visit;
    }
    check(count == 3, "once at each arrival in the lobby, Gekogeko Land and the forest");
    check(!notices.observe(at("stag0302", 6, true, true)), "Gekomon has seen them: nothing");
    check(!notices.observe(at("stagml11", 7, true, true)), "nor later in the lobby");
    // Home again from a host's story with the own one: the three IDs, no talk.
    check(notices.observe(at("stagml11", 8, true)).has_value(), "another story in which it is missing");
    for (int run = 0; run < 3; ++run) {
        auto step = at("stagbs06", 9, false);
        step.very_hard = true;
        step.character = 100;
        step.ultimate = run == 1;
        check(!notices.observe(step), "no notice in battle");
        step.stage = "stagis20";
        step.ultimate = true;
        check(!notices.observe(step), "no notice during credits");
        step.stage = "stagml11";
        step.ready = false;
        if (run == 2) ++step.character;
        check(!notices.observe(step), "wait for control");
        step.ready = true;
        const auto unlock = notices.observe(step);
        check(unlock.has_value() == (run == 0), "the first clear in this story only");
        if (unlock) check(unlock->text == "Choose Ultimate at Game Start.", "the fourth difficulty is directly selectable");
        check(!notices.observe(step), "the unlock notice once");
    }
}

constexpr const char* kWall = "hitgekoaz03";
constexpr int kTalk = 333;

struct Forest : Rig {
    Forest(const std::filesystem::path& root, int difficulty, int joined = 1) : Rig(root, "story_notice", joined) {
        sys().difficulty = difficulty;
        engine->flags()[5] = 1; // (phase 5)
        for (int key = 0; key <= 7; ++key) sys().flag_folder[key] = 1;
    }
    bool flag(int index) {
        const auto found = engine->flags().find(index);
        return found != engine->flags().end() && found->second;
    }
    bool wall() { return engine->get<eng::HitLandManager>()->child_hit(kWall).value_or(false); }
    void place(int slot, const char* where) {
        eng::Packet packet;
        eng::parse_packet_arguments(where, packet);
        {
            const eng::Messenger::PortOnly port(engine->messenger());
            engine->messenger().send(*engine, "PLAYER", std::nullopt, slot, "MOVETRANS", packet);
        }
        idle(20);
    }
    // A member before Gekomon, looking at him, and A until his talk is over.
    bool talk(int slot = 0) {
        place(slot, "V<-564,50,-390>/V<0,270,0>");
        bool started = false;
        for (int i = 0; i < 3000; ++i) {
            const bool running = engine->demo().running();
            started = started || running;
            if (started && !running) return true;
            step(i % 40 < 3 ? b::a : 0u, false, slot);
        }
        return false;
    }
    // Player 1 runs past Gekomon towards the exit into the Venom Swamp (its
    // mat: x -660 to -640) until the exit asks: how far it comes.
    float walk() {
        place(0, "V<-540,50,-376>/V<0,270,0>");
        float west = position().x;
        for (int i = 0; i < 400 && !engine->demo().running() && !engine->pending_stage(); ++i) {
            // (The camera's heading turns the stick into the direction.)
            eng::FrameCamera camera;
            engine->get<eng::CameraManager>()->frame_camera(*engine, camera, 0);
            eng::Mat4 inverse;
            if (!eng::invert(camera.view, inverse)) break;
            const auto at = position();
            const float turn = std::atan2(-650.0f - at.x, -384.0f - at.z) - std::atan2(inverse(2, 0), inverse(2, 2));
            auto samples = pads();
            samples[0].left = {std::sin(turn), -std::cos(turn)};
            step(samples);
            west = std::min(west, position().x);
        }
        return west;
    }
    std::optional<dw4::game::StoryNotice> notice(StoryNotices& notices) {
        return notices.observe(dw4::game::story_step(*engine, engine->stage_snapshot() ? engine->stage_snapshot()->serial : 0, settled()));
    }
};

void alone(const std::filesystem::path& data, int difficulty) {
    const std::string name = std::array{"Normal", "Hard", "Very Hard", "Ultimate"}[std::size_t(difficulty)];
    Forest forest(data, difficulty);
    if (!check(forest.enter("stag0302", 4), name + ": the forest")) return;
    StoryNotices notices;
    check(forest.wall() && !forest.notice(notices), name + ": two IDs: the wall stands, no notice");
    check(forest.talk() && !forest.flag(kTalk) && forest.wall(), name + ": two IDs: Gekomon lets nobody through");
    forest.sys().flag_folder[8] = 1;
    forest.settle();
    check(forest.notice(notices).has_value(), name + ": the third ID: the notice");
    const float stopped = forest.walk();
    check(forest.wall() && !forest.flag(kTalk) && stopped > -640, name + ": three IDs alone do not open the way (x " + std::to_string(stopped) + ")");
    check(forest.enter("stag0302", 4) && forest.wall() && forest.notice(notices).has_value(), name + ": a new visit: still closed, told again");
    check(forest.talk() && forest.flag(kTalk) && !forest.wall(), name + ": the talk with three IDs opens the way");
    forest.settle();
    check(!forest.notice(notices), name + ": nothing left to say");
    const float through = forest.walk();
    check(through <= -640, name + ": through to the exit (x " + std::to_string(through) + ")");
    std::cout << "  " << name << ": west to x " << stopped << " before the talk, " << through << " after it\n";
    check(forest.enter("stag0302", 4) && !forest.wall() && !forest.notice(notices), name + ": and it stays open");
}

// An online instance of two: the guest (slot 1) talks, with the instance's IDs.
void guest(const std::filesystem::path& data) {
    Forest forest(data, 2, 2);
    forest.sys().flag_folder[8] = 1;
    eng::OnlineRules rules;
    rules.enabled = true;
    rules.present = 0b0011;
    forest.engine->set_online(rules);
    forest.engine->set_split_identity(0);
    if (!check(forest.enter("stag0302", 4), "guest: the forest")) return;
    StoryNotices notices;
    check(forest.wall() && forest.notice(notices).has_value(), "guest: closed, and the notice says why");
    check(forest.talk(1), "guest: the talk runs");
    check(forest.flag(kTalk) && !forest.wall(), "guest: it opens the way for the instance");
    forest.settle();
    check(!forest.notice(notices), "guest: nothing left to say");
}

} // namespace

int main(int argc, char** argv) {
    rules();
    if (const auto data = test_data(argc, argv); !data.empty()) {
        for (int difficulty = 0; difficulty < 4; ++difficulty) alone(data, difficulty);
        guest(data);
    } else {
        std::cout << "story_notice: no game data, the forest is skipped\n";
    }
    return finish("story_notice");
}
