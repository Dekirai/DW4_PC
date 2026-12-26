#pragma once

// What the tests of the online achievements share (tests/online_achievements_tests.cpp, online_achievements_boxes_tests.cpp):
// a request queue that is answered when the test says so, and a room's step.
#include "online/json.hpp"
#include "online_achievements.hpp"

#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dw4::test {
using namespace dw4::game;
namespace api = dw4::game::online::achievements;
namespace json = dw4::game::online::json;
using dw4::engine::PortEvent;
using Kind = PortEvent::Kind;
using dw4::game::online::HttpRequest;
using dw4::game::online::HttpResponse;

inline int checks{};
inline void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

// Requests are answered when the test says so.
struct FakeQueue final : api::RequestQueue {
    struct Sent {
        std::uint64_t id;
        HttpRequest request;
    };
    std::vector<Sent>* sent;
    std::deque<std::pair<std::uint64_t, HttpResponse>>* answers;
    std::uint64_t next = 1;
    std::uint64_t submit(HttpRequest request) override {
        sent->push_back({next, std::move(request)});
        return next++;
    }
    std::optional<std::pair<std::uint64_t, HttpResponse>> poll() override {
        if (answers->empty()) return std::nullopt;
        auto a = std::move(answers->front());
        answers->pop_front();
        return a;
    }
};

struct Harness {
    std::vector<FakeQueue::Sent> sent;
    std::deque<std::pair<std::uint64_t, HttpResponse>> answers;
    std::unique_ptr<OnlineAchievements> sync;
    explicit Harness(OnlineAchievementConfig config = {}) {
        if (config.room_code.empty()) config.room_code = "ABC123";
        config.protocol = 44;
        config.client_version = "0.9.0";
        auto queue = std::make_unique<FakeQueue>();
        queue->sent = &sent;
        queue->answers = &answers;
        sync = std::make_unique<OnlineAchievements>(std::move(queue), config);
    }
    void reply(std::uint64_t id, int status, std::string body) { answers.push_back({id, HttpResponse{status, std::move(body), {}, false, {}}}); }
    std::vector<FakeQueue::Sent> take(std::string_view path) {
        std::vector<FakeQueue::Sent> out, keep;
        for (auto& s : sent) (s.request.path == path ? out : keep).push_back(std::move(s));
        sent = std::move(keep);
        return out;
    }
};

// A room step: this machine's player in `own`, a partner in the other slot.
inline AchievementStep room_step(int own, bool owner, int members = 2) {
    AchievementStep step;
    step.stage = "stag0101";
    step.live = true;
    step.stage_serial = 1;
    step.online = true;
    step.hosting = owner;
    step.online_players = members;
    step.shared_story = true;
    step.own_slot = own;
    step.story_owner = owner;
    for (int s = 0; s < 2; ++s) {
        auto& p = step.players[std::size_t(s)];
        p.joined = true;
        p.local = s == own;
        p.unique = 500 + std::uint32_t(s);
        p.level = 1;
        p.hp = p.max_hp = 100;
    }
    return step;
}

inline json::Value body(const FakeQueue::Sent& s) {
    const auto v = json::parse(s.request.body);
    check(v.has_value(), "a JSON body: " + s.request.body);
    return *v;
}
} // namespace dw4::test
