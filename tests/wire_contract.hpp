#pragma once

// data/online/wire.json, what the game and the relay must agree on byte for
// byte (docs/DEVELOPMENT.md "The contract with the server"): the protocol,
// the message types, the limits, the settings hash, the reserved user names
// and the messages' golden bytes ("vectors"). This suite holds the game's
// encoders and decoders to it, the server's WireGoldenTests the relay's: both
// read this one file. The game writes it (dw4_online_wire_tests --write FILE);
// "minimum" and "refused" are kept by hand.
#include "online/json.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace wire_contract {
using Bytes = std::vector<std::uint8_t>;

inline std::string hex(const Bytes& bytes) {
    std::string out;
    for (const auto b : bytes) {
        out += "0123456789abcdef"[b >> 4];
        out += "0123456789abcdef"[b & 15];
    }
    return out;
}

// Lower-case digits; blanks between fields are for the reader's eye.
inline Bytes unhex(std::string_view text) {
    std::string digits;
    for (const char c : text) {
        if (c == ' ') continue;
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) throw std::runtime_error("not lower-case hex: " + std::string(text));
        digits += c;
    }
    if (digits.size() % 2) throw std::runtime_error("half a byte: " + std::string(text));
    Bytes out;
    for (std::size_t i = 0; i < digits.size(); i += 2) out.push_back(std::uint8_t(std::stoi(digits.substr(i, 2), nullptr, 16)));
    return out;
}

// `bytes` with the blanks of `old`; when the message has another length now,
// as far as the digits are the old ones.
inline std::string grouped(const std::string& bytes, const std::string& old) {
    const bool same_length = std::size_t(std::count_if(old.begin(), old.end(), [](char c) { return c != ' '; })) == bytes.size();
    std::string out;
    std::size_t at = 0;
    for (const char c : old) {
        if (c == ' ') out += c;
        else if (same_length || (at < bytes.size() && bytes[at] == c)) out += bytes[at++];
        else break;
    }
    if (at < bytes.size()) out += (out.empty() || out.back() == ' ' || at % 2 ? "" : " ") + bytes.substr(at);
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

class File {
public:
    using Texts = std::map<std::string, std::string>;
    static constexpr const char* kFormat = "dw4-wire/1";
    static constexpr const char* kHow = " (after a change on purpose: dw4_online_wire_tests --write data/online/wire.json)";

    // `write`: collect what the code gives instead of comparing; render() is the new file.
    void load(const std::string& text, bool write) {
        writing_ = write;
        const auto root = dw4::game::online::json::parse(text);
        if (!root) throw std::runtime_error("data/online/wire.json is not JSON");
        if ((*root)["format"].str() != kFormat) throw std::runtime_error(std::string("data/online/wire.json: the format is not ") + kFormat);
        protocol_ = std::uint32_t((*root)["protocol"].u64().value_or(0));
        minimum_ = std::uint32_t((*root)["minimum"].u64().value_or(0));
        for (const auto& [name, v] : (*root)["types"].members) types_[name] = v.str().value_or("");
        for (const auto& [name, v] : (*root)["limits"].members) limits_[name] = v.u64().value_or(0);
        for (const auto& [name, v] : (*root)["settingsHash"].members) settings_[name] = {v["text"].str().value_or(""), v["hash"].str().value_or("")};
        for (const auto& v : (*root)["reservedNames"].items) names_.insert(v.str().value_or(""));
        for (const auto& [name, v] : (*root)["vectors"].members) vectors_[name] = v.str().value_or("");
        for (const auto& [type, cases] : (*root)["refused"].members)
            for (const auto& [why, v] : cases.members) refused_[type][why] = v.str().value_or("");
    }

    std::uint32_t protocol() const { return protocol_; }
    std::uint32_t minimum() const { return minimum_; }
    void protocol(std::uint32_t value) {
        if (writing_) protocol_ = value;
        else same("the protocol", std::to_string(value), std::to_string(protocol_));
    }
    void types(const Texts& all) { whole("types", all, types_); }
    void limits(const std::map<std::string, std::uint64_t>& all) {
        Texts own, file;
        for (const auto& [name, value] : all) own[name] = std::to_string(value);
        for (const auto& [name, value] : limits_) file[name] = std::to_string(value);
        whole("limits", own, file);
        limits_ = all;
    }
    void reserved_names(const std::set<std::string>& all) {
        Texts own, file;
        for (const auto& name : all) own[name] = "reserved";
        for (const auto& name : names_) file[name] = "reserved";
        whole("reservedNames", own, file);
        names_ = all;
    }
    void settings_hash(const std::map<std::string, std::pair<std::string, std::string>>& all) {
        Texts own, file;
        for (const auto& [name, v] : all) own[name] = v.first + " " + v.second;
        for (const auto& [name, v] : settings_) file[name] = v.first + " " + v.second;
        whole("settingsHash", own, file);
        settings_ = all;
    }

    // The encoder's bytes are the vector's; gives them back for the decoder.
    Bytes golden(const std::string& name, const Bytes& bytes) {
        if (!used_.insert(name).second) throw std::runtime_error("the vector \"" + name + "\" stands twice in this suite");
        const auto own = hex(bytes);
        const auto found = vectors_.find(name);
        if (writing_) {
            written_[name] = found == vectors_.end() ? own : grouped(own, found->second);
            return bytes;
        }
        if (found == vectors_.end()) throw std::runtime_error("data/online/wire.json has no vector \"" + name + "\"" + kHow);
        same("the vector \"" + name + "\"", own, hex(unhex(found->second)));
        return bytes;
    }

    // The payloads of a message type that neither side's decoder may take.
    const std::map<std::string, Texts>& refused() const { return refused_; }

    // At the end: every vector of the file was asked for.
    void finish() const {
        if (writing_) return;
        for (const auto& [name, bytes] : vectors_)
            if (!used_.contains(name)) throw std::runtime_error("data/online/wire.json's vector \"" + name + "\" is not checked here" + kHow);
    }
    const std::set<std::string>& used() const { return used_; }

    std::string render() const {
        using dw4::game::online::json::quote;
        std::string out = "{\n  \"format\": " + quote(kFormat) + ",\n";
        out += "  \"source\": \"tests/online_wire_tests.cpp (dw4_online_wire_tests --write)\",\n";
        out += "  \"protocol\": " + std::to_string(protocol_) + ",\n  \"minimum\": " + std::to_string(minimum_) + ",\n";
        const auto object = [&](const char* key, const auto& all, const auto& value) {
            out += "  " + quote(key) + ": {\n";
            std::size_t n = 0;
            for (const auto& [name, v] : all) out += "    " + quote(name) + ": " + value(v) + (++n < all.size() ? ",\n" : "\n");
            out += "  },\n";
        };
        const auto text = [](const std::string& v) { return quote(v); };
        object("types", types_, text);
        object("limits", limits_, [](std::uint64_t v) { return std::to_string(v); });
        object("settingsHash", settings_, [](const auto& v) { return "{\"text\": " + quote(v.first) + ", \"hash\": " + quote(v.second) + "}"; });
        out += "  \"reservedNames\": [";
        std::size_t n = 0;
        for (const auto& name : names_) out += (n++ ? ", " : "") + quote(name);
        out += "],\n";
        object("vectors", written_, text);
        out += "  \"refused\": {\n";
        n = 0;
        for (const auto& [type, cases] : refused_) {
            out += "    " + quote(type) + ": {\n";
            std::size_t k = 0;
            for (const auto& [why, bytes] : cases) out += "      " + quote(why) + ": " + quote(bytes) + (++k < cases.size() ? ",\n" : "\n");
            out += ++n < refused_.size() ? "    },\n" : "    }\n";
        }
        return out + "  }\n}\n";
    }

private:
    static void same(const std::string& what, const std::string& own, const std::string& file) {
        if (own != file)
            throw std::runtime_error("data/online/wire.json differs in " + what + ": the file has " + file + ", the game " + own + kHow);
    }
    void whole(const std::string& part, const Texts& own, Texts& file) {
        if (writing_) {
            file = own;
            return;
        }
        for (const auto& [name, value] : own) same(part + " \"" + name + "\"", value, file.contains(name) ? file.at(name) : "nothing");
        for (const auto& [name, value] : file)
            if (!own.contains(name)) same(part + " \"" + name + "\"", "nothing", value);
    }

    bool writing_{};
    std::uint32_t protocol_{}, minimum_{};
    Texts types_, vectors_, written_;
    std::map<std::string, std::uint64_t> limits_;
    std::map<std::string, std::pair<std::string, std::string>> settings_;
    std::set<std::string> names_, used_;
    std::map<std::string, Texts> refused_;
};

} // namespace wire_contract
