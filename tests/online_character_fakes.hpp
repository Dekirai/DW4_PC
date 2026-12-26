#pragma once

// What the tests of the online character share (tests/online_character_tests.cpp, online_character_boxes_tests.cpp): a small
// record, the server's answers and a scripted HTTP worker.
#include "online/character.hpp"
#include "online/json.hpp"

#include "dw4/save_data.hpp"

#include <chrono>
#include <cstdint>
#include <deque>
#include <filesystem>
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

inline CharacterRecord make_record(std::uint32_t unique, int level, const char* name = "Tamer") {
    dw4::save::Record r;
    r.blank = false;
    r.used = true;
    r.unique = unique;
    r.digimon = "p_dorumon";
    r.name = dw4::save::name_to_card(name);
    r.level = level;
    r.hp = r.max_hp = 100 + level;
    r.devices.fill(-1);
    r.disks.fill(-1);
    r.bank.fill(-1);
    r.power_socket.fill(-1);
    r.power_pocket.fill(-1);
    r.main_slot = r.sub_slot = -1;
    r.main_pocket.fill(-1);
    r.base_level.fill(1);
    CharacterRecord out{};
    const auto bytes = dw4::save::encode(r);
    std::copy(bytes.begin(), bytes.end(), out.begin());
    return out;
}

// An Agumon with a row of the extra form (Kuzuhamon Maid Mode), who plays her (`active`) or not.
inline CharacterRecord make_extra_record(std::uint32_t unique, int level, const dw4::save::ExtraForm& extra) {
    auto r = dw4::save::decode(make_record(unique, level).bytes);
    r.digimon = "p_agumon";
    r.base_isuse[0] = 1;
    r.base_level[0] = level;
    if (extra.active) r.level = extra.level;
    CharacterRecord out{};
    const auto bytes = dw4::save::encode(r);
    std::copy(bytes.begin(), bytes.end(), out.begin());
    out.extra = extra;
    return out;
}

inline HttpResponse answer(int status, std::string body) {
    HttpResponse r;
    r.status = status;
    r.body = std::move(body);
    return r;
}

// `game_save`: the newest save as a server of 0.3.2 names it, by the record its game sent (0: a 0.3.1 server, no such fields).
inline std::string character_json(int revision, const CharacterRecord& record, long long play, int reward_base = 0, const std::string& base_digest = {},
                                  int game_save = 0, const std::string& game_digest = {}) {
    return "{\"revision\":" + std::to_string(revision) + ",\"record\":\"" + base64_encode(record) + "\",\"playSeconds\":" + std::to_string(play) +
           (reward_base ? ",\"rewardBase\":" + std::to_string(reward_base) : "") +
           (reward_base ? ",\"rewardBaseDigest\":" + (base_digest.empty() ? std::string("null") : "\"" + base_digest + "\"") : "") +
           (game_save ? ",\"gameSave\":" + std::to_string(game_save) + ",\"gameSaveDigest\":\"" + game_digest + "\"" : "") +
           ",\"flagged\":false,\"summary\":{}}";
}

struct FakeHttp {
    std::deque<std::pair<std::uint64_t, HttpRequest>> sent;
    std::uint64_t next = 1;
    std::uint64_t submit(HttpRequest request) {
        sent.emplace_back(next, std::move(request));
        return next++;
    }
    std::pair<std::uint64_t, HttpRequest> take() {
        check(!sent.empty(), "a request was sent");
        auto r = std::move(sent.front());
        sent.pop_front();
        return r;
    }
};

inline std::string header(const HttpRequest& r, const std::string& name) {
    for (const auto& [k, v] : r.headers)
        if (k == name) return v;
    return {};
}

inline CharacterRecord body_record(const HttpRequest& r) {
    const auto v = json::parse(r.body);
    check(v.has_value(), "the PUT body is JSON");
    const auto bytes = base64_decode((*v)["record"].str().value_or(""));
    check(bytes && bytes->size() == dw4::save::kRecordSize, "the PUT carries a 3316-byte record");
    CharacterRecord out{};
    std::copy(bytes->begin(), bytes->end(), out.begin());
    return out;
}

inline std::filesystem::path fresh_folder(const char* name) {
    const auto folder = std::filesystem::temp_directory_path() /
                        ("dw4_online_character_" + std::string(name) + "_" +
                         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    return folder;
}
} // namespace dw4::test
