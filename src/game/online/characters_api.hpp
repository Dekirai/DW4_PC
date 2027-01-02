#pragma once

// The up to four online characters of an account (release 0.4.0, protocol 62;
// the server's OnlineCharactersEndpoints). data/online/characters.json holds
// every body once; this suite and the server's test read the same file.
//
//   GET    /online-characters                        -> maxBoxes, paused, lastBox, boxes [4], ended
//   POST   /online-characters/{box}  {kind, fixedSeed?} -> the box, taken: the new character's number
//   DELETE /online-characters/{box}?character=N      -> 204: a taken box without a save is empty again
//   POST   /online-characters/{box}/erase      {currentPassword, character, name} -> what ended, and until when it can come back
//   POST   /online-characters/{box}/bring-back {currentPassword, character}       -> the box
//   GET / PUT /online-characters/{box}               character_api::get_request / put_request with a Which
//   GET    /online-characters/{box}/history
//
// A box is 1 to 4 (never a card's place 0 to 3). A character's number is
// permanent and never 0: everything that is sent for a character names it, so
// nothing meant for an erased one reaches its successor.
#include "character.hpp"
#include "http.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace dw4::game::online::characters_api {

inline constexpr int kBoxes = 4;

enum class BoxState : std::uint8_t {
    empty,
    taken,  // a character without a save yet ("Not started yet")
    living,
};

enum class Preset : std::uint8_t { normal, light, full, chaos, custom };
struct Mode {
    Preset preset;
    const char* kind;
    const char* label;
    const char* description;
};
inline constexpr std::array<Mode, 5> kModes{{
    {Preset::normal, "normal", "Normal", "The usual loot, enemies, weapons and dungeon entrances."},
    {Preset::light, "light", "Randomizer: Light", "Each place has its own loot. Enemies and your starting weapon change."},
    {Preset::full, "full", "Randomizer: Full", "As in Light, but dungeon entrances also lead to other dungeons in the same area."},
    {Preset::chaos, "chaos", "Randomizer: Chaos", "Full with a separate roll for every eligible enemy."},
    {Preset::custom, "custom", "Randomizer: Custom", "Choose rules or enter a shared code. Loot per place and starting weapons stay on."},
}};
inline const Mode& mode(Preset preset) { return kModes.at(static_cast<std::size_t>(preset)); }
inline constexpr std::array<const char*, 6> kCustomLabels{
    "Roll each enemy separately", "Shuffle dungeon entrances", "Shuffle elemental weaknesses",
    "Extra weapon shop offers", "Shuffle field links", "Shuffle dungeon keys"};
inline constexpr Preset preset_for(unsigned flags) {
    return flags == 0 ? Preset::light : flags == 2 ? Preset::full : flags == 3 ? Preset::chaos : Preset::custom;
}
inline const char* badge(Preset preset) {
    return preset == Preset::light ? "R Light" : preset == Preset::full ? "R Full" : preset == Preset::chaos ? "R Chaos" : "R Custom";
}

struct Box {
    int box = 1;
    BoxState state = BoxState::empty;
    bool locked = false;          // it cannot be entered or taken now; what is in it stays
    std::int64_t character = 0;   // 0: empty
    std::string name;             // from here on only with BoxState::living
    std::string digimon;          // the current form's model (p_agumon)
    int form = -1;                // 0 to 15
    int level = 0;
    int extra_level = 0;          // it plays Kuzuhamon MM now, at this level (the fields above stay the regular record's); 0: it does not
    int clears = 0;               // bit 0 Normal, 1 Hard, 2 Very Hard, 3 Ultimate
    std::int64_t play_seconds = 0;
    int revision = 0;
    std::string created_at, last_played_at, last_saved_at; // ISO 8601, UTC; "" none
    Preset preset = Preset::normal;
    unsigned custom_flags{};
    bool playing = false;         // in the world now
};

// An erased character that can still be brought back.
struct Ended {
    std::int64_t character = 0;
    int box = 1;
    std::string name, digimon;
    int form = -1, level = 0;
    std::int64_t play_seconds = 0;
    std::string ended_at, until;
};

struct List {
    int max_boxes = 1;
    bool paused = false; // the boxes above 1 are closed for now
    int last_box = 1;
    std::array<Box, kBoxes> boxes{};
    std::vector<Ended> ended;
};

HttpRequest list_request();
HttpRequest take_request(int box, Preset preset = Preset::normal, int fixed_seed = 0, unsigned flags = 0);
HttpRequest cancel_request(int box, std::int64_t character);
HttpRequest erase_request(int box, std::int64_t character, const std::string& name, const std::string& password);
HttpRequest bring_back_request(int box, std::int64_t character, const std::string& password);
HttpRequest history_request(int box);

// Nothing for another answer, a list without its four boxes, or a character without a number.
std::optional<List> parse_list(const HttpResponse& response);
// The line for a player whose list did not come. A server from before online
// protocol 62 does not know the address (404 without a code of ours): the two do
// not fit, and that is what the line says.
std::string list_failed_text(const HttpResponse& response, int protocol);
std::optional<Box> parse_box(const HttpResponse& response);     // take, bring-back
std::optional<Ended> parse_ended(const HttpResponse& response); // erase

// Whether this account's box pages show: more than one box is open, or something is in a box above 1 (then its player has to
// see it, also while the server allows only one box). Otherwise everything looks as with one character per account.
bool shows_boxes(const List& list);

// Whether the account plays another box than `box` now, and `character` is still in that one: nobody else writes it.
bool plays_another(const List& list, int box, std::int64_t character);

// The server's refusals. The game acts on these and never on the text.
enum class Refusal : std::uint8_t {
    none,               // another answer, or a code this version does not know
    box_empty,          // 404
    not_started,        // 404: taken, no save yet. The only answer that may start the new game
    box_locked,         // 403
    box_taken,          // 409
    replaced,           // 409: another character is in the box now. The save becomes a backup and never goes up; a visit ends
    playing,            // 409
    started,            // 409: it has a save, erase it instead
    bring_back_expired, // 409
    too_many,           // 429
    on_hold,            // 503
    invalid,            // 422: a request this version should not have sent (box, kind, number)
    name_mismatch,      // 422
};
Refusal refusal(const HttpResponse& response);
// too_many: in how many seconds a new one is possible again (0: the server did not say).
std::int64_t retry_after(const HttpResponse& response);

// The refusal of a reconnect's ticket (POST /world/ticket): why the visit is over, for the player. "": nothing that lasts
// (no answer, a rate limit, the server stops or starts): ask again.
std::string visit_end(const HttpResponse& ticket);

} // namespace dw4::game::online::characters_api
