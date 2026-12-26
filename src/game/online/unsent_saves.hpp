#pragma once

// The unsent saves of the boxes that are not played (release 0.4.0, docs/SAVES.md "Online"). A box's own unsent save goes up
// when its character is loaded (CharacterSync::enter); with up to four characters the others would wait until each is
// played again on this machine, and meanwhile another PC goes on from an older save. So before Play they get a short path
// of their own: a look (GET without load, which tells nobody that a game has the character), then the upload. It never
// touches the card that is played, and what cannot be settled in the time it gets waits as before.
#include "character.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace dw4::game::online {

// One request and its answer; nothing when the time is up.
using AskServer = std::function<std::optional<HttpResponse>(HttpRequest)>;

enum class UnsentSave : std::uint8_t {
    none,  // the cache holds none (any more: the server had it already)
    sent,
    waits, // no answer, a rate limit, a closed box, a character on hold: it stays pending
    aside, // in the backups: the character went on without it or has ended, or the server refused it
};
// `which` has the character's number for a state of 0.3.2, which names none (0: unknown, it waits).
UnsentSave send_unsent_save(const OnlineCard& card, const character_api::Which& which, const character_api::Context& context, const AskServer& ask,
                            std::filesystem::path* kept = nullptr);

// All boxes but `played`. `first`: the number of box 1's character (0: none). What the player is told.
std::vector<std::string> send_unsent_saves(const std::filesystem::path& online_folder, const std::string& account, int played, std::int64_t first,
                                           const character_api::Context& context, const AskServer& ask);

} // namespace dw4::game::online
