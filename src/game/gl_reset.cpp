#include "gl_reset.hpp"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <exception>

namespace dw4::game {

bool tells_resets(int strategy, unsigned error) {
    if (strategy == -1) return error != 0x0500; // GL_INVALID_ENUM
    return strategy == 0x8252;                  // GL_LOSE_CONTEXT_ON_RESET
}

const char* reset_cause(unsigned status) {
    switch (status) {
    case 0x8253: return "this game's commands";                      // GL_GUILTY_CONTEXT_RESET
    case 0x8254: return "another program";                           // GL_INNOCENT_CONTEXT_RESET
    default: return "an unknown cause";                              // GL_UNKNOWN_CONTEXT_RESET
    }
}

ResetGuard::Outcome ResetGuard::check(const ResetHost& host) {
    const unsigned status = host.status();
    if (status == 0) return Outcome::none;
    ++count_;
    const double seen = host.now();
    char code[16];
    std::snprintf(code, sizeof code, "0x%04x", status);
    host.log("graphics reset: the driver was reset by " + std::string(reset_cause(status)) + " (" + code + ") at " + host.where());
    const auto end = [&](std::string why) {
        reason_ = std::move(why);
        host.log("graphics reset: the game ends: " + reason_);
        return Outcome::ended;
    };
    const bool again = last_ && seen - *last_ < kQuietSeconds;
    last_ = seen;
    if (again) return end("the second reset within five minutes");
    // (The status stays until the reset is over.)
    while (host.status() != 0) {
        if (host.now() - seen >= kWaitSeconds) return end("the driver did not come back within two seconds");
        host.wait(0.05);
    }
    std::string why;
    if (!host.new_context(why)) return end("no new OpenGL context: " + why);
    // (Asked before anything is made in it: a lost context writes no answers
    // where the makers of its objects expect some.)
    if (host.status() != 0) return end("the new context was lost too");
    try {
        host.rebuild();
    } catch (const std::exception& error) {
        return end(std::string("the graphics could not be made again: ") + error.what());
    }
    if (host.status() != 0) return end("the new context was lost too, while everything was made again");
    char took[32];
    std::snprintf(took, sizeof took, "%.2f", host.now() - seen);
    host.log("graphics reset: everything was made again after " + std::string(took) + " s; the game goes on");
    return Outcome::rebuilt;
}

std::vector<ResetTest> parse_reset_tests(std::string_view list) {
    std::vector<ResetTest> tests;
    while (!list.empty()) {
        const auto comma = list.find(',');
        std::string_view item = list.substr(0, comma);
        list = comma == std::string_view::npos ? std::string_view() : list.substr(comma + 1);
        ResetTest test;
        constexpr std::string_view kStatus = "status";
        test.status_screen = item.starts_with(kStatus);
        if (test.status_screen) item.remove_prefix(kStatus.size());
        const auto [end, error] = std::from_chars(item.data(), item.data() + item.size(), test.frame);
        const std::string_view kind = item.substr(std::size_t(end - item.data()));
        if (error != std::errc() || test.frame < 0) continue;
        if (kind == ":stuck") test.kind = ResetTest::Kind::stuck;
        else if (kind == ":nocontext") test.kind = ResetTest::Kind::nocontext;
        else if (kind == ":noshader") test.kind = ResetTest::Kind::noshader;
        else if (kind == ":memory") test.kind = ResetTest::Kind::memory;
        else if (!kind.empty()) continue;
        tests.push_back(test);
    }
    std::stable_sort(tests.begin(), tests.end(), [](const ResetTest& a, const ResetTest& b) { return a.frame < b.frame; });
    return tests;
}

} // namespace dw4::game
