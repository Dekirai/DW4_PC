#include "unsent_saves.hpp"

#include "characters_api.hpp"

#include <algorithm>

namespace dw4::game::online {

UnsentSave send_unsent_save(const OnlineCard& card, const character_api::Which& which, const character_api::Context& context, const AskServer& ask,
                            std::filesystem::path* kept) {
    using characters_api::Refusal;
    auto state = card.state();
    if (!state.pending) return UnsentSave::none;
    const auto cached = card.read_cache_file();
    auto record = cached ? record_of_box(*cached, state.box, true) : std::nullopt;
    if (!record || !record_used(*record)) return UnsentSave::none;
    const character_api::Which of{which.box, state.character ? state.character : which.character};
    if (!of.character) return UnsentSave::waits;

    // Nothing pending any more, on the server's revision `revision`. (What the game holds for it is not said: this box's
    // next load reads the server's record anyway.)
    const auto settle = [&](int revision, std::int64_t play_seconds) {
        CardCacheState s{revision, play_seconds, false, state.box, state.unique};
        s.character = of.character;
        card.set_state(s);
    };
    const auto aside = [&] {
        const auto path = card.backup(*cached);
        if (!path) return UnsentSave::waits;
        if (kept) *kept = *path;
        settle(state.revision, state.play_seconds);
        return UnsentSave::aside;
    };
    const auto ended = [](Refusal r) { return r == Refusal::replaced || r == Refusal::box_empty; };

    const auto look = ask(character_api::get_request(false, of));
    if (!look) return UnsentSave::waits;
    const auto refusal = characters_api::refusal(*look);
    if (ended(refusal)) return aside();
    int revision = 0;
    std::int64_t play_seconds = state.play_seconds;
    if (const auto server = character_api::parse_character(*look)) {
        if (server->character != of.character || server->box != of.box) return UnsentSave::waits;
        // (A look names the extra form for a character that had it in a game, while the account has it. Without its name such a save
        // is neither sent nor given up here; its box's own load decides.)
        if (record->extra && !server->record.extra) return UnsentSave::waits;
        const auto plan = plan_unsent(state, *record, *server);
        if (plan.what == UnsentPlan::What::aside) return aside();
        if (plan.what == UnsentPlan::What::held) {
            settle(server->revision, server->play_seconds);
            return UnsentSave::none;
        }
        revision = plan.revision;
        play_seconds = std::max(play_seconds, server->play_seconds);
        record = plan.record;
        state.base_digest = plan.base_digest;
        state.base_extra = plan.base_extra;
        state.staff_ops = plan.upload_ops;
        // (The account's own story, as every upload carries it.)
        std::copy_n(server->record.begin() + std::ptrdiff_t(save::kStoryOffset), save::kStoryBytes, record->begin() + std::ptrdiff_t(save::kStoryOffset));
    } else if (refusal != Refusal::not_started || state.revision != 0 || record->extra) {
        return UnsentSave::waits;
    }

    // Named in the state before it leaves, so a lost answer is this PC's own write at the next look.
    state.character = of.character;
    state.revision = revision;
    state.play_seconds = play_seconds;
    state.later_staff_ops.clear(); // this PUT includes every remaining id
    state.sent = record_digest(*record);
    state.sent_extra = extra_digest(*record);
    state.pending_digest = pending_digest(*record);
    card.set_state(state);
    const auto answer = ask(character_api::put_request(*record, revision, play_seconds, context, state.staff_ops, of, state.base_digest, state.base_extra));
    if (!answer || answer->status == 0 || answer->status >= 500) return UnsentSave::waits;
    if (const auto saved = character_api::parse_saved(*answer)) {
        settle(*saved, play_seconds);
        return UnsentSave::sent;
    }
    // (An answer that refuses it: the server does not hold it.)
    state.sent.clear();
    state.sent_extra.clear();
    card.set_state(state);
    if (ended(characters_api::refusal(*answer))) return aside();
    if (answer->status == 409) return character_api::current_revision(*answer) == revision ? UnsentSave::waits : aside(); // (or a lost race)
    // (Staff ops the server does not know are dropped when this character is played: CharacterSync knows how.)
    if (answer->status == 422 && character_api::problem_code(*answer) != "staff_op_unknown") return aside();
    return UnsentSave::waits;
}

std::vector<std::string> send_unsent_saves(const std::filesystem::path& online_folder, const std::string& account, int played, std::int64_t first,
                                           const character_api::Context& context, const AskServer& ask) {
    std::vector<std::string> told;
    for (int box = 1; box <= characters_api::kBoxes; ++box) {
        if (box == played) continue;
        std::filesystem::path kept;
        const auto done = send_unsent_save(OnlineCard(online_card_folder(online_folder, account, box)), {box, box == 1 ? first : 0}, context, ask, &kept);
        if (done == UnsentSave::sent) told.push_back("The last save of box " + std::to_string(box) + ", which did not reach the server before, is online now.");
        if (done == UnsentSave::aside)
            told.push_back("Unsent save, box " + std::to_string(box) + ": the server could not take it any more. It was kept in " + kept.generic_string() + ".");
    }
    return told;
}

} // namespace dw4::game::online
