// Usage: dw4_directed_attack_tests [DATA_ROOT]. No headset or window required.
#include "comfort_rig.hpp"
#include "dw4/engine/fight_rules.hpp"
#include "dw4/engine/play_rule.hpp"
#include "dw4/engine/strike.hpp"

#include <limits>

namespace {
using namespace comfort;
using namespace dw4::engine;
using dw4::PadStick;

void wire_elevation() {
    const auto wire = [](float axis) { return std::round(axis * 74.f) / 74.f; };
    bool stable = true;
    for (int degree = 0; degree < 360; ++degree) {
        const float yaw = float(degree) * std::numbers::pi_v<float> / 180.f;
        const PadStick heading{std::sin(yaw), std::cos(yaw)};
        const PadStick legacy{wire(heading.x), wire(heading.y)};
        stable &= strike::valid(legacy) && !strike::pitch(legacy);
        for (int level = -15; level <= 15; ++level) {
            const auto v = strike::hand_aim(heading, float(level) * strike::increment);
            const PadStick remote{wire(v.x), wire(v.y)};
            const float expected = float(std::clamp(level, -9, 9)) * strike::increment;
            stable &= remote == v && strike::valid(remote) && strike::pitch(remote) == expected &&
                      remote.x * heading.x + remote.y * heading.y > .4f &&
                      std::abs(remote.x * heading.y - remote.y * heading.x) < .01f;
        }
    }
    check(stable, "all elevations, clamps and legacy headings survive the 74-step wire format");
}

void channels() {
    auto game = std::make_unique<Engine>(dw4::MountedResources{});
    game->set_pad_input_enabled(true);
    std::array<dw4::PadSample, 4> inputs{};
    inputs[0] = {true, {-1, 0}, {.6f, .8f}, b::directed | b::a};
    inputs[1] = {false, {}, {1, 0}, b::directed};
    inputs[2] = {true, {}, {0, 1}, b::directed};
    inputs[3] = {true, {}, {0, -1}, 0};
    game->step(inputs);
    check(game->strike_vector(0) == inputs[0].right && game->strike_vector(2) == inputs[2].right,
          "each connected pad supplies its own X/Z bearing");
    check(game->strike_vector(1) == PadStick{} && game->strike_vector(3) == PadStick{} &&
          game->strike_vector(-1) == PadStick{} && game->strike_vector(4) == PadStick{},
          "disconnected, ordinary and invalid slots have no bearing");
    const auto& p = game->player_pad(0);
    check(p.left == inputs[0].left && p.buttons.held == b::a, "left stick and attack survive unchanged");
    check(p.right == PadStick{} && !p.right_directions.held, "bearing cannot move a quick panel");
    check(game->player_pad(3).right == inputs[3].right, "ordinary C-stick is still available");
    for (auto v : {PadStick{}, PadStick{.8f,0}, PadStick{1,1},
                   PadStick{std::numeric_limits<float>::quiet_NaN(),0},
                   PadStick{0,std::numeric_limits<float>::infinity()}}) {
        inputs[0].right = v;
        game->step(inputs);
        check(game->strike_vector(0) == PadStick{} && game->player_pad(0).right == PadStick{},
              "invalid direction neither turns nor reaches the panel");
    }
    inputs[0].right = {1,0};
    game->step(inputs);
    inputs[0].buttons = 0;
    game->step(inputs);
    check(game->strike_vector(0) == PadStick{} && game->player_pad(0).right == inputs[0].right,
          "first ordinary tick withdraws the bearing");
}

bool faces(const ModelCtrlManager::ModelRam& ram, PadStick bearing) {
    if (!ram.node) return false;
    const auto& m = ram.node->matrix;
    const float d = std::hypot(m(2,0), m(2,2));
    return d > .001f && std::abs(m(2,0)/d - bearing.x) < .002f && std::abs(m(2,2)/d - bearing.y) < .002f;
}

// Choose the most opposed cardinal stick direction in this stage camera.
PadStick backpedal(Engine& engine, PadStick bearing) {
    PadStick result{};
    float worst = 0;
    for (auto stick : {PadStick{1,0}, PadStick{0,1}, PadStick{-1,0}, PadStick{0,-1}}) {
        const float yaw = fight::stick_heading(engine, 0, stick);
        const float dot = bearing.x * std::sin(yaw) + bearing.y * std::cos(yaw);
        if (dot < worst) { result = stick; worst = dot; }
    }
    check(worst < -.69f, "the movement stick really points behind the shot");
    return result;
}

void combat(const std::filesystem::path& data, bool gun, int elevation = 0, std::vector<int>* damage = nullptr) {
    Rig rig(data, gun ? "directed_pistol" : "directed_charge");
    auto& engine = *rig.engine;
    engine.cheats().play_rules = play_rule::kFightRules;
    auto& player = rig.player();
    player.digimon = "p_dorumon";
    if (!check(rig.enter("stagml12"), "load equipment tables")) return;
    player.devices = {{0, gun ? 275 : 267, true}}; // Shot Pistol or Slash Sword
    player.power_socket = {0, -1, -1};
    rig.sys().prepare_player(engine, 0);
    rig.keep_prints = true;
    if (!check(rig.enter("stag0102") && rig.model(), "load player and real weapon actions")) return;
    const auto& actor = *rig.model();
    if (!check(actor.on_ground && actor.labels.contains("SQ_ATCK1"), "armed and grounded")) return;

    const PadStick aim = gun ? PadStick{1,0} : PadStick{0,-1};
    auto input = rig.pads(b::directed | b::a);
    input[0].left = backpedal(engine, aim);
    const float pitch = float(elevation) * strike::increment;
    input[0].right = elevation ? strike::hand_aim(aim, pitch) : aim;
    rig.step(input);
    check(actor.seq_name == "SQ_ATCK1" && faces(actor, aim), "attack takes the right stick's world bearing");
    check(std::abs(actor.node->matrix(2, 1)) < .001f, "an elevated aim leaves the shooter upright");
    check(engine.player_pad(0).left == input[0].left, "attack did not replace movement");

    if (gun) {
        // Release immediately. Until the delayed projectile appears, VR
        // samples can change with the headset, but the shot was committed.
        input[0].buttons = b::directed;
        input[0].right = {0,1};
        int launched = 0;
        const auto* models = engine.get<ModelCtrlManager>();
        for (int tick = 1; tick <= 20 && (!launched || tick <= launched + 2); ++tick) {
            rig.step(input);
            int count = 0;
            for (const auto& shot : models->rams()) {
                if (!shot->generated || shot->owner_index != 0 || shot->category != "PBULLET" ||
                    shot->info_name != "x_100gunv01" || shot->seq_name != "SQ_ATCK01") continue;
                check(++count == 1, "paired muzzle produces one projectile");
                if (!launched) launched = tick;
                check(faces(*shot, aim), "delayed Shot Pistol follows the original aim while backpedalling");
                if (shot->node)
                    check(std::abs(shot->node->matrix(2, 1) - std::sin(pitch)) < .001f,
                          "shot keeps the firing hand elevation through flight");
                if (damage) for (const auto& box : shot->hitboxes) damage->push_back(box.kind);
            }
        }
        check(launched >= 9 && launched <= 12, "delayed projectile reached GENERATE");
    } else {
        input[0].left = {};
        for (int tick = 0; tick < 180 && actor.wait_name != "Atck03"; ++tick) rig.step(input);
        if (!check(actor.wait_name == "Atck03", "charge reaches its release wait")) return;
        const auto start = rig.position();
        input[0].left = backpedal(engine, aim);
        input[0].right = {-1,0};
        for (int tick = 0; tick < 8; ++tick) rig.step(input);
        check(faces(actor, aim), "looking around while charging preserves the initial facing");
        const auto motion = rig.position() - start;
        check(motion.x*aim.x + motion.z*aim.y < -.2f, "charging still allows independent backward movement");
        input[0].buttons = b::directed;
        rig.step(input);
        check(faces(actor, input[0].right), "charge release takes the new world bearing");
        for (int i = 0; i < 10 && actor.seq_name != "SQ_ATCKTM"; ++i) rig.step(input);
        check(actor.seq_name == "SQ_ATCKTM" && faces(actor, input[0].right), "heavy swing starts toward release aim");
    }
    rig.idle(8);
    const auto steps = rig.log;
    const auto snapshot = *engine.stage_snapshot();
    check(rig.replay_differences(snapshot, steps, rig.load_drawn) == 0, "every directed tick replays identically");
}
} // namespace

int main(int argc, char** argv) {
    try {
        channels();
        wire_elevation();
        const auto data = test_data(argc, argv);
        if (!data.empty() && std::filesystem::exists(data)) {
            std::vector<int> flat, up, down;
            combat(data, true, 0, &flat);
            combat(data, true, 6, &up);
            combat(data, true, -6, &down);
            check(!flat.empty() && flat == up && flat == down, "identical pistol damage types and hitbox counts");
            combat(data, false);
        } else std::cout << "directed_attack: no game data, live combat checks skipped\n";
    } catch (const std::exception& e) { check(false, e.what()); }
    return finish("directed_attack");
}
