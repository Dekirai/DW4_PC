// The box of the relay's WELCOME against the one that was entered (release 0.4.0): the own story's key is (member, box), so
// a session whose relay names another box ends before anything of that WELCOME counts. Against the in-process fake hub.
#include "online_fake_hub.hpp"
#include "online_run.hpp"

#include <functional>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

namespace {
using namespace dw4::game::online;
namespace w = dw4::game::online::wire;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

// One member that entered box 2.
struct World {
    fake::Hub hub;
    fake::Client client;
    double now = 0;

    explicit World(std::uint8_t relay_box) {
        hub.welcome_box = relay_box;
        client.name = "kim";
        SessionConfig config;
        config.ticket = "t";
        config.protocol = dw4::game::kOnlineProtocol;
        config.data_hash = 1;
        config.own_name = "kim";
        config.box = 2;
        config.replay_budget = 0.004;
        client.session = std::make_unique<Session>(client.engine, config);
        client.engine.take_load_snapshot();
        client.session->attach(hub.connect(1, "kim"), now);
    }
    Session& session() { return *client.session; }
    bool run(double seconds, const std::function<bool()>& done = {}) {
        for (const double end = now + seconds; now < end;) {
            now += 1.0 / 240.0;
            hub.tick(now);
            client.frame(now, 1.0 / 240.0);
            if (done && done()) return true;
        }
        return !done;
    }
    // Out of the title into a field of its own.
    void play() {
        client.input = [](const fake::Client& c) -> std::uint32_t {
            const auto at = c.engine.stage() == "stagis10" ? 30u : c.engine.stage() == "stagml11" ? 40u : ~0u;
            return c.session->tick() == at ? fake::kExitButton : 0u;
        };
        check(run(10, [&] { return client.engine.stage() == "stag0101" && session().mode() == Mode::solo; }), "in a field");
        run(0.5);
    }
    std::size_t resumes() const {
        std::size_t n = 0;
        for (const auto& line : hub.log_lines) n += line.starts_with("resume ");
        return n;
    }
};

void the_entered_box() {
    World world(2);
    world.play();
    check(!world.session().closed() && !world.session().wrong_box() && world.session().visit_owner() == std::make_pair(std::uint32_t(1), std::uint8_t(2)),
          "the own story's key has the entered box");
}

void another_box_at_the_connect() {
    World world(3);
    check(world.run(2, [&] { return world.session().closed(); }), "closed");
    check(world.session().wrong_box() && !world.session().replaced() && !world.session().wants_transport(), "for good, and not as another PC");
    check(world.session().close_reason().find("box 3 instead of box 2") != std::string::npos, world.session().close_reason());
    check(world.hub.story_frames.empty(), "no STORY");
}

// The reconnect: the relay kept the instance, or it restarted and knows nothing.
void another_box_at_a_reconnect(bool restarted) {
    World world(2);
    world.play();
    const auto stories = world.hub.story_frames.size();
    world.client.engine.story.flags[22] = 1; // (progress that has not gone up)
    world.hub.drop(1);
    world.hub.welcome_box = 1;
    world.run(0.3);
    check(world.session().wants_transport(), "the link is lost");
    if (restarted) world.hub.wid_forgotten.insert(1);
    world.session().attach(world.hub.connect(restarted ? 7 : 1, "kim"), world.now, "t2");
    check(world.run(2, [&] { return world.session().closed(); }), "closed");
    world.run(0.5);
    check(world.session().wrong_box() && world.hub.story_frames.size() == stories && world.resumes() == 0, "no RESUME, no STORY");
}
} // namespace

int main() {
    try {
        the_entered_box();
        another_box_at_the_connect();
        another_box_at_a_reconnect(false);
        another_box_at_a_reconnect(true);
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << checks << " checks passed\n";
    return 0;
}
