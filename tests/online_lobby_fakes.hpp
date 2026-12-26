#pragma once

// What the tests of the lobby share (tests/online_lobby_tests.cpp, online_lobby_boxes_tests.cpp): a scripted HTTP queue and the
// answers of a server that is open.
#include "online/json.hpp"
#include "online/lobby.hpp"

#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace dw4::test {
using namespace dw4::game::online;

inline int checks{};
inline void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

inline HttpResponse answer(int status, std::string body = {}) {
    HttpResponse r;
    r.status = status;
    r.body = std::move(body);
    return r;
}
inline HttpResponse problem(int status, const std::string& code, const std::string& title) {
    return answer(status, "{\"type\":\"urn:dw4online:problem:" + code + "\",\"title\":" + json::quote(title) + ",\"status\":" +
                              std::to_string(status) + ",\"code\":\"" + code + "\"}");
}

// Answers each request at once from a handler; records what was sent.
class FakeQueue final : public HttpQueue {
public:
    std::function<HttpResponse(const HttpRequest&, const std::string& token)> handler;
    std::vector<std::pair<HttpRequest, std::string>> sent;
    std::string token;
    void set_token(std::string t) override { token = std::move(t); }
    std::uint64_t submit(HttpRequest request) override {
        sent.emplace_back(request, request.authorized ? token : std::string());
        done.emplace_back(++next, handler(request, request.authorized ? token : std::string()));
        return next;
    }
    std::optional<std::pair<std::uint64_t, HttpResponse>> poll() override {
        if (done.empty()) return std::nullopt;
        auto d = done.front();
        done.pop_front();
        return d;
    }
    bool sent_path(const std::string& method, const std::string& path) const {
        for (const auto& [r, t] : sent)
            if (r.method == method && r.path == path) return true;
        return false;
    }
    std::deque<std::pair<std::uint64_t, HttpResponse>> done;
    std::uint64_t next = 0;
};

inline const char* kStatus = R"({"service":"DW4Online","api":1,"maintenance":false,"motd":"","registration":"open",
    "client":{"minimumVersion":"","currentVersion":"","minimumProtocol":0,"currentProtocol":44},
    "relay":{"host":"127.0.0.1","port":54210,"protocol":"DW4R2"}})";
} // namespace dw4::test
