#pragma once

// The clear, an old save's first load or an online grant can come at the
// title or during the staff roll. Wait until that character has control in
// the lobby. A different character can have taken the same slot by then.
#include "dw4/engine/engine.hpp"
#include "dw4/engine/extra_forms.hpp"
#include "dw4/engine/port_events.hpp"

#include <cstdint>
#include <deque>
#include <functional>
#include <set>
#include <string>

namespace dw4::game {

class FormNotices {
public:
    void observe(const engine::PortEvent& event, bool local) {
        if (event.kind != engine::PortEvent::Kind::extra_form_unlocked || !local) return;
        waiting_.push_back({event.slot, std::uint32_t(event.value)});
    }
    // At most one dialog per step. 0 none, 1..4 that player, 5 a solo game.
    // The slot must still be playing the character with this UNIQUE.
    std::uint8_t take(bool ready, bool several, const std::function<bool(int slot, std::uint32_t unique)>& has_form) {
        while (ready && !waiting_.empty()) {
            const auto [slot, unique] = waiting_.front();
            waiting_.pop_front();
            if (has_form(slot, unique) && told_.insert(unique).second) return several ? std::uint8_t(slot + 1) : 5;
        }
        return 0;
    }

    // Three free bits in a logged step. Replaying a save state must stop on
    // the same frame and consume the same button press as the original.
    static constexpr std::uint8_t step_bits(std::uint8_t page) {
        return std::uint8_t(((page & 1) << 4) | ((page & 6) << 5));
    }
    static constexpr std::uint8_t step_page(std::uint8_t flags) {
        return std::uint8_t(((flags >> 4) & 1) | ((flags >> 5) & 6));
    }
    static std::string text(std::uint8_t page) {
        return (page == 5 ? std::string("You") : "Player " + std::to_string(page)) +
               " unlocked " + std::string(engine::extra_forms::name) + "!\r\nDigivolve at the Digi-Lab.";
    }

    // func.lua's funcOpenMessage("mess"), funcOneMessage, funcCloseMessage.
    // Plain demo records keep the window and its confirm key in save states.
    static void show(engine::Engine& game, std::uint8_t page) {
        if (!page || page > 5) return;
        DW4_ENGINE_WRITE(game);
        auto work = std::make_unique<engine::DemoWork>();
        auto send = [&](const char* category, const char* name, const char* command, std::string argument = {}, int wait = 0) {
            auto& record = work->records.emplace_back();
            record.category = category;
            if (name) record.name = name;
            record.index = name ? 0 : -1;
            record.command = command;
            record.type = wait;
            if (!argument.empty()) record.argument = std::move(argument);
        };
        send("PLAYER", nullptr, "OFCTRL");
        send("MODELCTRL", "i_messwn", "GENERATE", "SQ_OPEN");
        send("MODELCTRL", "i_messwn", "ISRUN", {}, 1);
        send("MODELCTRL", "i_messwn", "ISSEQNAME", "SQ_OPEN", 1);
        send("MODELCTRL", "i_messwn", "ISSEQNAME", "SQ_OPEN", 2);
        send("TEXTCTL", nullptr, "ALIGN", "TALKFONT01/font00/LEFT");
        send("TEXTCTL", nullptr, "DEFAULTCOLOR", "TALKFONT01/font00");
        send("TEXTCTL", nullptr, "TEXTSET", "TALKFONT01/font00/" + text(page));
        send("TEXTCTL", nullptr, "SWITCH", "TALKFONT01/font00/SET");
        send("SELECTCTRL", "i_messky", "GENERATE");
        send("SELECTCTRL", "i_messky", "ISEND", {}, 2);
        send("SELECTCTRL", "i_messky", "ISEND", {}, 1);
        send("TEXTCTL", nullptr, "SWITCH", "TALKFONT01/font00/CLR");
        send("MODELCTRL", "i_messwn", "SQ_CLOSE");
        send("MODELCTRL", "i_messwn", "ISRUN", {}, 2);
        send("PLAYER", nullptr, "ONCTRL");
        game.demo().start(std::move(work));
    }

private:
    struct Waiting {
        int slot;
        std::uint32_t unique;
    };
    std::set<std::uint32_t> told_; // UNIQUEs
    std::deque<Waiting> waiting_;
};

} // namespace dw4::game
