#pragma once

// The online character (docs/SEAMLESS.md 9): the character of the box that is
// played (up to four per account since 0.4.0, characters_api.hpp), stored on
// the server, played from a virtual memory card.
//
//   GET / PUT /online-characters/{box}, with the character's number (Which):
//                            the same bodies as below; 404 character_not_started: taken, no save yet; 404 box_empty and
//                            409 character_replaced: this character has ended
// and without a number the living character of box 1, as every game before
// protocol 62 asks for it:
//
//   GET  /online-character   -> revision, record (base64, 3316 bytes), playSeconds, flagged, summary; 404: none yet
//   PUT  /online-character   {record, playSeconds, context, staffOps, baseDigest, extraForm?, baseExtraDigest?} with If-Match:
//                            "<revision>" (update) or If-None-Match: * (create) -> revision; 409 carries currentRevision
//   POST /online-character/reset {currentPassword} -> 204
// An explicit kuzuhamonUnlocked on GET enables a separate 100-byte DW4F
// extraForm (base64). A card or a cached PUT cannot grant this permission.
//
// The virtual card (docs/SEAMLESS.md 9.2; 0.2.6, the DB design's stage C).
// Entering a room, the client builds card A in memory (save::CardStore::memory,
// never the player's own saves/savedata.dat) from the server's answer: the
// server's record in box 0; card B is absent. No online character (404) leaves
// the card empty: the original new game flow. Every write of the card (the
// save room, the automatic saves) also goes to
// saves/online/<account>/online_card.dat, a crash-recovery copy that nothing
// reads for play: an edited file cannot change what the title loads. The
// server is the truth.
// Beside it, online_card.state remembers the revision the cache was built
// from and whether it holds a save the server has not confirmed yet (a crash
// between a save and its upload): the next room entry uploads it when the
// server still has that revision or advanced only through reward credits.
// The card holds it only once the server
// took it (CharacterSync::settle: the server's record read again after the
// upload). It also names the save that went up on that
// revision without an answer that settled it (in flight, its answer lost, a
// server error): when the server's next revision (a create: its revision) is
// that very record, it is this PC's own write, not another PC's (int-022
// review: Android ended the app after onStop cut the PUT, the network stayed
// away, a crash, the leave's wait ran out), and a newer pending save goes up
// on it.
//
// What the game holds for a revision (0.3.2). The server's record of a
// revision can have changes this game lacks until it loads the character again
// (a reward, a staff change). So the state also names the digest of the record
// the game holds for its revision (base_digest: the server's record after a
// load, the own save after an accepted upload), and every update sends it as
// `baseDigest`: it says what the save is progress over, also for the pending
// save of the next room entry, which comes after that entry's load and maybe
// with a new login. The other way round the server names the newest save of a
// game by the record that game sent (gameSave, gameSaveDigest): it is this
// PC's own write although the server's record has another digest. Both digests
// cover the original record alone. The extra form has a pair of its own, the
// SHA-256 of the 100 bytes of `extraForm`: `baseExtraDigest` (base_extra in the
// state) of the one the game holds, `gameSaveExtraDigest` of the one that game
// sent, so a change of the extra form alone is told apart as well. A
// cache whose record is not the one the state describes (a crash between the
// two writes) never sends the digests. With an older server nothing changes: it
// ignores the fields and names no gameSave.
//
// The uploads (CharacterSync). A save is a 3316-byte record:
//   - the save room: card_written for the own slot (the box the game wrote);
//   - automatically at every stage change (the barrier tick, from the state
//     the member carries into the next stage) and when the member leaves the
//     room (user decision, question 3 of SEAMLESS.md 18).
// Each save goes into the card cache first (pending), then PUT with
// If-Match. One upload at a time; a newer save replaces a waiting one.
// A 409 (the account saved from another PC meanwhile) never overwrites: the
// uploads stop for this room session, the server's character is loaded into
// the card cache again (the local cache is kept in backups/ first) and the
// player is told (a 409 that names the revision the save was based on is a
// race lost inside the server, a database deadlock, and goes again after 2 s,
// at most three times in a row). A record of another character (another UNIQUE) is not
// uploaded (the server would refuse it: reset the online character first), and
// neither is a character the title's character select made new while the
// account has an online character (new_game: its UNIQUE is the frame count of
// its creation and may even be the online character's); the player is told
// at the Game Start and the status line says so. Whether the game is a new
// character is decided at the Game Start from the title's last choice: Create
// Digimon reports new_character already at the status window, and B takes it
// back (round 59 review: a player who then called the online character from
// the card was never saved). A box the save room filled with another
// character is not the online character either when it is called later. A
// refused login (401 / 403, e.g. after "Log out everywhere" or a password
// change on another PC), an outdated version (426) or a newer connection of
// the account on another PC (the relay replaced this one) stops the uploads,
// but the saves still go into the card cache as pending: the next room entry
// uploads the newest when the server still has the revision it was based on.
// After a 409 the session's later saves go into the backup made then.
//
// The staff ops an upload names (0.2.6 GM4b; `staffOps` of the upload): the
// ids of the own slot's applied data ops (STAFF ops 1-5, 7, 8, 13-17; the
// session's take_staff_applied, live and replayed steps) that no accepted
// upload named yet, oldest first, at most kStaffNamed; each save takes the
// list as it is at its record's step, and an accepted upload removes the ids
// it named. Stage changes, save room and leave also upload. Each card box
// remembers the list of the record written into it: a character called from a
// box (the title's Game Start, a call in the save room) plays that record, so
// the list becomes that box's (an op applied after the box was written is not
// in the game any more and must not be named). A crash copy remembers the ids
// of its own record, and a pending save goes up with them.
// Which character (0.4.0). Every request names the box and the character's
// number, and the card cache's state keeps the number beside the revision, so
// nothing of an erased character reaches the one that took its box: the
// server answers it with character_replaced or box_empty. Such a save goes
// into the backups, nothing is read again or retried, and the visit has to end
// (ended()). Box n's record lies on the card's place n-1, box n's cache in a
// folder of its own (box 1: the account's, as before). A state without a
// number (0.3.2) is box 1's character when that one still has the revision it
// was based on: a box's revisions are never used twice.
// 422 `staff_op_unknown` lists the named ids the server refuses
// (`ids`): exactly those are dropped, from this save, the list and every
// later upload of this room session, and the same save goes again, once.
// Not the pending save of the last session when the server's character holds
// more than this game knew (rewards above its revision, or changes in this
// game's own save): that save goes into backups/ and the server's character is
// played.
#include "http.hpp"

#include "dw4/card_store.hpp"
#include "dw4/engine/online_story.hpp"
#include "dw4/save_data.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dw4::game::online {

// RFC 4648 base64 (the record field of the API).
std::string base64_encode(std::span<const std::uint8_t> bytes);
std::optional<std::vector<std::uint8_t>> base64_decode(std::string_view text);

// Keep the card's LEVEL in memory. The REST representation projects an
// active extra form onto the original actor's LEVEL for the base record only.
struct CharacterRecord {
    std::array<std::uint8_t, save::kRecordSize> bytes{};
    std::optional<save::ExtraForm> extra;
    bool operator==(const CharacterRecord&) const = default;

    // The existing byte offsets and story operations all refer to the base.
    auto begin() { return bytes.begin(); }
    auto end() { return bytes.end(); }
    auto begin() const { return bytes.begin(); }
    auto end() const { return bytes.end(); }
    auto& operator[](std::size_t i) { return bytes[i]; }
    const auto& operator[](std::size_t i) const { return bytes[i]; }
};

// A confirmed story as a record's story bytes (the server's
// StoryRecord.Compose: BASE_FLAG, BASE_FLAGFOLDER, BASE_COUNTER big endian).
save::StoryBytes record_story_bytes(const engine::RoomStory& story);

namespace character_api {

// The play context an upload reports (the server's PlayContext; online
// play has no cheats, no rebalancing and no save states).
struct Context {
    std::string room_code;
    int players = 1;          // members of this machine's stage instance (1-4)
    int room_players = 0;     // members of the room (1-10; 0: not sent), as the achievements report it
    bool randomizer = false;  // the room's randomizer setting
    bool cheats = false;      // the engine's cheat flags (God mode, Infinite MP, One-hit)
    bool staff_cheats = false; // 0.2.6: staff one-hit / God on for the own slot ("staffCheats", 026_GM_design.md 4)
    bool rebalanced = false;  // the engine's rebalancing (EXP / damage rates not 100%)
    int difficulty = 0;       // the room's difficulty
    int protocol = 0;
    std::string client_version;
};

// Which character a request means (protocol 62): the box 1 to 4 and the character's permanent number. Without a number the
// old address, /online-character: the living character of box 1.
struct Which {
    int box = 1;
    std::int64_t character = 0;
    int place() const { return box < 1 ? 0 : box > int(save::kRecordsPerCopy) ? int(save::kRecordsPerCopy) - 1 : box - 1; } // on the card (0-3)
};

struct Character {
    int revision = 0;
    int box = 1;
    std::int64_t character = 0; // its number (0: the old address does not say it)
    CharacterRecord record{};
    std::int64_t play_seconds = 0;
    bool flagged = false;
    int reward_base = 0; // earliest retained revision followed only by reward credits, 0 if none
    std::string reward_base_digest; // record_digest of the save a game wrote as reward_base, "" if none did or the server does not say
    int game_save = 0;              // the newest revision a game saved when only reward credits came after it, 0 if none (or a 0.3.1 server)
    std::string game_save_digest;   // record_digest of the record that game sent for it (a merged save's record has another one)
    std::string game_save_extra;    // the digest of the extra form that game sent with it ("": none, or the server does not say)
};

// GET /online-character. load: the game's load at room entry (?load=1): the server counts the revision it serves as
// loaded by this login's game (a merge of staff changes the game had not loaded ends there). The reload after a 409 and the
// lobby's look at the character are no load (the running game keeps what it has).
HttpRequest get_request(bool load, const Which& which = {});
// `revision` 0 creates the character (If-None-Match: *). `staff_ops`: the GM
// op ids the record holds ("staffOps", always sent, at most 32).
// `base_digest`: record_digest of what the game holds for `revision`
// ("baseDigest"; not sent when empty, nor for a new character).
// `base_extra`: the same of its extra form ("baseExtraDigest"; only beside an extraForm).
HttpRequest put_request(const CharacterRecord& record, int revision, std::int64_t play_seconds, const Context& context,
                        std::span<const std::uint32_t> staff_ops = {}, const Which& which = {}, const std::string& base_digest = {},
                        const std::string& base_extra = {});
HttpRequest reset_request(const std::string& current_password);

// GET 200: the character; nothing for another answer or a malformed record.
std::optional<Character> parse_character(const HttpResponse& response);
// PUT 200 / 201: the new revision.
std::optional<int> parse_saved(const HttpResponse& response);
// The problem's "code" ("revision_conflict", "invalid_record", ...), "" when none.
std::string problem_code(const HttpResponse& response);
// 409: the server's current revision.
std::optional<int> current_revision(const HttpResponse& response);
// 422 staff_op_unknown: the refused ids ("ids"; none when absent or malformed).
std::vector<std::uint32_t> problem_ids(const HttpResponse& response);

} // namespace character_api

// ---------------------------------------------------------------------------
// The virtual card (the cache of the online character)
// ---------------------------------------------------------------------------
struct CardCacheState {
    int revision = 0;              // the server revision the cache was built from or last uploaded as (0: none)
    std::int64_t play_seconds = 0; // the character's play time at that revision (or the pending save's)
    bool pending = false;          // the cache holds a save the server has not confirmed
    int box = 0;                   // the online character's place in the cache file (0-3; not its box on the server)
    std::uint32_t unique = 0;      // its UNIQUE (0: unknown)
    // record_digest of the save sent on `revision` that no answer settled ("": none): the server may hold it as the
    // revision after `revision` (a create: as its first revision).
    std::string sent;
    // The pending cache record can be newer than the unsettled upload above.
    std::string pending_digest;
    std::vector<std::uint32_t> staff_ops;
    std::string base_digest; // record_digest of the record the game holds for `revision` ("": not known, a 0.3.1 state)
    std::string sent_extra; // the corresponding DW4F digest, outside the server's base-record digest
    std::string base_extra; // the DW4F digest of what the game holds for `revision` ("": no extra form, or not known)
    std::int64_t character = 0;    // its number (0: written by 0.3.2, or the old address)
    // Subset of staff_ops not in the unsettled PUT. The two records can have identical bytes.
    std::vector<std::uint32_t> later_staff_ops;
    bool operator==(const CardCacheState&) const = default;
};

class OnlineCard {
public:
    OnlineCard() : OnlineCard(std::filesystem::path{}) {}
    // `folder`: saves/online/<account folder> (online_card_folder). Copies of
    // an OnlineCard share one card in memory.
    explicit OnlineCard(std::filesystem::path folder);
    const std::filesystem::path& folder() const { return folder_; }
    std::filesystem::path file() const { return folder_ / "online_card.dat"; }
    std::filesystem::path state_file() const { return folder_ / "online_card.state"; }
    std::filesystem::path backups() const { return folder_ / "backups"; }
    // The engine's card store: slot A = the card in memory (each write also to
    // file(), the crash-recovery copy), slot B never holds a save (the room's
    // card B is absent; Engine::set_card_setting(1, none) as well).
    save::CardStore store() const;

    // The card in play (memory); none when it holds no save.
    std::optional<std::vector<std::uint8_t>> read() const;
    // The card in memory and in file(); false (nothing changed) when file()
    // cannot be written.
    bool write(std::span<const std::uint8_t> gci, std::string* error = nullptr) const;
    // The card in memory only: file() keeps the save it holds (a recovered
    // save that waits for the server's answer).
    void hold(std::span<const std::uint8_t> gci) const;
    // No card in memory; file() keeps the save it holds.
    void forget() const;
    // No card: the memory empty, file() removed (no backup).
    void drop() const;
    // file() as it is on disk: crash recovery at the room entry only (an
    // unsent save to upload or to keep in backups/), never played.
    std::optional<std::vector<std::uint8_t>> read_cache_file() const;
    // Copies the card in play (or `gci`) to
    // backups/online_card-YYYYMMDD-HHMMSS.dat; the path, none when there was
    // nothing to keep.
    std::optional<std::filesystem::path> backup() const;
    std::optional<std::filesystem::path> backup(std::span<const std::uint8_t> gci) const;

    CardCacheState state() const; // defaults when the file is missing or damaged
    bool set_state(const CardCacheState& state) const;

private:
    std::filesystem::path folder_;
    std::shared_ptr<save::MemoryCard> memory_;
};

// saves/online/<account> (account folded like the token file's name) for box 1, box2 to box4 in it for the others.
std::filesystem::path online_card_folder(const std::filesystem::path& online_folder, const std::string& account, int box = 1);

// The card file (GCI bytes) with `record` in `box` of both data copies:
// `base` (the cache before, when it holds a valid save) gives the directory
// entry, the 8 KB header and the other boxes; without it the file is new
// (an empty header, the other boxes empty). `keep_others` false empties the
// other boxes even with a base (the card a room entry builds holds only the
// online character).
std::vector<std::uint8_t> card_with_record(const std::vector<std::uint8_t>* base, const CharacterRecord& record, int box, bool keep_others,
                                           std::uint32_t modified);
// The record in the first valid copy. Extra progress must be requested
// explicitly so an original-only caller cannot mistake it for Agumon.
std::optional<CharacterRecord> record_of_box(std::span<const std::uint8_t> gci, int box, bool allow_extra = false);
// The box of the account's character on the online card, asked from box `first`
// on; none for an account without one. The card is the server's answer, so a
// character with the extra form's progress counts like every other.
std::optional<int> character_box(std::span<const std::uint8_t> gci, int first);
// A record's UNIQUE, ISUSE and the player name (ASCII) without a full decode.
std::uint32_t record_unique(const CharacterRecord& record);
bool record_used(const CharacterRecord& record);
std::string record_name(const CharacterRecord& record);
// SHA-256 (hex) of the record without its story bytes (zeroed): the server
// keeps an upload as it came outside the story (it composes the account's own
// story in), so a record and the server's revision of it agree here.
std::string record_digest(const CharacterRecord& record);
// SHA-256 (hex) of the 100 bytes of its extra form; "" without one.
std::string extra_digest(const CharacterRecord& record);
// Both, for what a card cache waits with: the digests of the server cover the original record alone, and two saves can
// differ in the extra form only.
std::string pending_digest(const CharacterRecord& record);

// What the unsent save of a card cache is beside the server's character (the
// room entry, and the other boxes' saves before Play).
struct UnsentPlan {
    enum class What : std::uint8_t {
        held,   // the server holds it: its answer was lost
        upload, // it goes up on `revision`
        aside,  // the server went on without it, or it is another character's: backups/
    };
    What what = What::aside;
    CharacterRecord record; // the save, with the extra form as this character may have it now
    int revision = 0;
    std::string base_digest, base_extra; // what the game holds for `revision` ("": not known for sure)
    bool own_write = false; // the server holds this PC's earlier save, whose answer was lost
    std::vector<std::uint32_t> upload_ops; // ids still needed on this base revision
    bool another = false;   // aside: of another character
    bool forms = false;     // aside: it plays a form the server does not name for this character now
};
UnsentPlan plan_unsent(const CardCacheState& state, const CharacterRecord& unsent, const character_api::Character& server);

// ---------------------------------------------------------------------------
// The uploads
// ---------------------------------------------------------------------------
class CharacterSync {
public:
    enum class Why : std::uint8_t { save_room, stage_change, leave, recovered, staff_change, periodic };
    struct Config {
        OnlineCard card;
        character_api::Which which; // the character that is played; without a number the old address
        bool several = false;       // the account shows its boxes: the texts name them
        character_api::Context context;
        // Queues a request on the room's HTTP worker; the id comes back to
        // on_response.
        std::function<std::uint64_t(HttpRequest)> submit;
        bool trace = false; // "online-character: ..." lines on stdout (test runs)
        // In someone else's room (round G-core, 8.8): the engine's records hold
        // the room owner's story, so every cached or uploaded record gets the
        // own story. The room owner's engine story is his own (the room story):
        // his records keep it, and a save that only moved it on goes up.
        bool guest = false;
        // Development builds (DW4_ONLINE_TEST_STAFF_UNKNOWN, the 422
        // staff_op_unknown scenario): the first upload that names a staff op
        // names this id too (0: none).
        std::uint32_t test_unknown_staff_op = 0;
    };
    explicit CharacterSync(Config config);

    // Room entry with the answer of GET /online-character: builds the card
    // cache (or recovers an unsent save of a crash). False (with `error`)
    // when the server's answer is neither the character nor 404: the room is
    // not entered then (the card would be a guess).
    bool enter(const HttpResponse& get_response, std::string& error);
    bool entered() const { return entered_; }
    // After enter(), before the title may load the card (stage C): waits
    // (`wait`: a request's answer) for the answer to a recovered save and for
    // the server's record read again after it, so the card only ever holds
    // what the server holds. Taken: the card is the server's record read
    // again; refused (a 422): the card is the server's record of the room
    // entry and the cache file's save is kept in backups/; a 409: the
    // conflict's reload. False (with `error`) when the card cannot be settled
    // (no answer, a server error, a rate limit, a refused login, the reload
    // failed): the room is not entered and the cache keeps the save pending
    // for the next Play. True at once without a recovered save.
    bool settle(const std::function<HttpResponse(std::uint64_t)>& wait, std::string& error);
    const OnlineCard& card() const { return config_.card; }
    bool kuzuhamon_unlocked() const { return kuzuhamon_unlocked_; }
    // The relay added a first, empty row to this character's running game.
    void earned_kuzuhamon() { kuzuhamon_unlocked_ = true; }

    // The save room wrote the card (card_written for the own slot, card A):
    // the record of `box` in the cache file goes up.
    void card_written(int box);
    // An automatic save (stage change, leaving the room, staff edit, periodic): the record goes
    // into the cache's character box, then up.
    void auto_save(const CharacterRecord& record, Why why);
    // The title's character select made a new character (port event
    // new_character of the own slot, already at the status window), called
    // one from a card box (character_called), and the title started a game
    // (TITLE2 GAMESTART). The Game Start decides from the last of the two: a
    // new character while the account has an online character, or a box the
    // save room filled with another character, is another character whose
    // saves are not uploaded until a game starts with the card's online
    // character again (round 56 and 59 reviews).
    void new_game(std::uint32_t unique);
    void character_called(int box, std::uint32_t unique);
    void game_started();
    // A newer connection of this account (another PC) replaced this one in
    // the room: the uploads stop, the saves stay pending in the card cache
    // (the other PC goes on from the server's revision; this PC's last
    // progress goes up at its next room entry if nobody saved since).
    void replaced();
    // The relay opened another box than the one entered: nothing goes up, the saves stay pending as above.
    void wrong_box();
    bool foreign() const { return foreign_; }
    // Play time without loads (live steps in a started game).
    void add_play_time(double seconds) {
        session_play_ += seconds;
        since_snapshot_ += seconds;
    }
    // Ride shortcuts affect the reported play time only, never the
    // periodic-save clock, retries, or any real-time deadline.
    void add_ride_time(double seconds) { session_play_ += seconds; }
    bool periodic_save_due() const;
    // The room's context changes (members, ...).
    void set_context(const character_api::Context& context) { config_.context = context; }
    // GM4b (above, "The staff ops an upload names"): an applied data op of
    // the own slot (the session's take_staff_applied), once per id.
    static constexpr std::size_t kStaffNamed = 32;
    void staff_applied(std::uint32_t id);
    // Live equipment needs an early normal save even without a database op.
    void kit_applied() { if (kit_due_ < 0) kit_due_ = now_ + 2; }
    // Only on a confirmed, safe step of this character. A normal save may already have taken the batch.
    bool staff_save_due() const;
    const std::vector<std::uint32_t>& staff_named() const { return named_; }
    std::uint64_t staff_overflow() const { return staff_overflow_; } // ids that left the list unnamed
    // Round G-core (docs/SEAMLESS.md 8.8): the account's own story bytes
    // (record 792..1891) from the record GET /online-character returned at the
    // room entry, from the record of a 409 reload, zeros without a character on
    // the server (404). The room entry puts them into every used box of the
    // card cache; a guest's records carry them in the cache and in every
    // upload (Config::guest; the server composes the own story anyway; the
    // cache and its backups so never hold a borrowed story), and a guest's
    // online card store writes them (save::CardStore::set_story_override).
    const save::StoryBytes& own_story() const { return own_story_; }
    void put_own_story(CharacterRecord& record) const;
    // Round I1a's review: the own story moves on at home and as a host; the
    // session's own confirmed story (STORY_ACK with the own owner key) keeps
    // these bytes current, so the card cache, its backups and the uploads
    // carry the newest own story (before: the story of the session's entry,
    // and a save that only moved the own story on was "unchanged").
    void set_own_story(const save::StoryBytes& story) { own_story_ = story; }

    // An answer of the HTTP worker; false when the id is not this sync's.
    bool on_response(std::uint64_t id, const HttpResponse& response);
    // Retries after a network problem or a rate limit.
    void tick(double now);
    // The member leaves the room now (its short last wait for the uploads,
    // int-022 review): a save owed after a lost answer or a server error goes
    // at once, and again 1 s after another one (not 10 s); a rate limit's wait
    // stays.
    void leaving();

    // Nothing more goes up: nothing in flight, and nothing waiting or owed
    // unless the uploads stopped (a 409, a refused login, a replaced
    // connection: those saves stay pending in the card cache).
    bool idle() const { return in_flight_ == 0 && !reload_ && (blocked() || (!waiting_ && !resend_)); }
    // The uploads stopped for this room session (409 or a refused account).
    bool blocked() const { return blocked_ || auth_blocked_; }
    // The server says that this character has ended (erased, or another one is in its box): the visit has to end, with
    // this text ("": it goes on). Its last save is in the backups, and nothing goes up any more.
    const std::string& ended() const { return ended_; }
    int revision() const { return revision_; }
    int box() const { return box_; } // the online character's place in the card cache (0-3)
    const character_api::Which& which() const { return config_.which; }
    std::uint32_t unique() const { return unique_; }
    std::int64_t play_seconds() const;
    std::uint64_t uploads() const { return uploads_; }
    // One line for the Online tab ("Saved (revision 7)", "Saving...", ...).
    std::string status_text() const;
    // Messages for the player (toasts), oldest first.
    std::vector<std::string> take_notices();
    // Achievements the server added with the uploads since the last call for
    // what the character already held before they existed (online/achievement_api.hpp).
    int take_caught_up() { return std::exchange(caught_up_, 0); }

    static const char* why_name(Why why);

private:
    struct Save {
        CharacterRecord record{};
        Why why = Why::save_room;
        std::vector<std::uint32_t> staff_ops{}; // the named list at the record's step
        bool staff_retried = false;             // went again after a 422 staff_op_unknown
    };
    void request(const Save& save, bool write_cache);
    void send(const Save& save);
    void notice(std::string text);
    void trace(const std::string& line) const;
    void reload(bool load = false);
    void after_reload(const HttpResponse& response);
    void keep_here(std::string problem, std::string told); // the uploads stop, the saves stay pending in the card cache
    // The answer that says that the character has ended (ended()); keep: a save asked, and goes into the backups.
    void end(std::string reason, bool keep);
    // The card state without an unsent save, on revision_.
    void remember(std::int64_t play_seconds) const;
    // The recovered save's answer refused it for good: the card of the room entry's answer, the cache file's save kept.
    void recovery_refused();
    void skipped(Why why); // a save of another character than the online one
    // The card state on revision_ (with flying_'s digest while it is unsettled_).
    void store_state(bool pending, std::uint32_t unique = 0) const;
    // `record` is what the game holds for revision_ from now on.
    void hold(const CharacterRecord& record);

    Config config_;
    save::StoryBytes own_story_{};    // the account's own story bytes (round G-core)
    bool entered_ = false;
    bool kuzuhamon_unlocked_ = false;
    int revision_ = 0;                // the server's revision of the online character (0: none yet)
    std::string base_digest_;         // record_digest of what the game holds for revision_ ("": not known)
    std::string base_extra_;          // the digest of its extra form ("": none, or not known)
    std::uint32_t unique_ = 0;        // the online character's UNIQUE (0: none yet)
    double base_play_ = 0;            // play seconds at revision_
    double session_play_ = 0;         // play seconds of this session since entering
    double since_snapshot_ = 0;       // live play since the last save check, independent of HTTP replies
    double sent_play_ = 0;            // session_play_ when the upload in flight left
    int box_ = 0;                     // the character's place in the card cache
    std::uint64_t in_flight_ = 0;     // the PUT in flight (0: none)
    Save flying_{};
    std::optional<Save> waiting_;     // the next save while one is in flight (the newest wins)
    // The answer to flying_ never came (or a server error): the server may have written flying_, so flying_ goes again
    // first (the server's replay rule answers it with the revision it made; a create too since the int-022 review) and a
    // newer save (waiting already, or coming before the retry) after it; the newer save on the old revision would meet
    // that write as a 409 ("saved on another PC"). Set until an answer settles it (saved, refused, a conflict, or a 409 at
    // the base revision).
    bool resend_ = false;
    // flying_ went up on revision_ and no answer settled it yet (in flight, lost, a server error; a refused login or a
    // rate limit on its resend leaves it so): the server may hold it, so the card state names it (CardCacheState::sent).
    bool unsettled_ = false;
    bool rate_limited_ = false;       // the due retry waits for a rate limit (429)
    bool leaving_ = false;            // leaving(): owed saves go at once
    std::optional<CharacterRecord> confirmed_; // the last record the server confirmed (identical saves are skipped)
    std::uint64_t reload_ = 0;        // the GET after a conflict
    std::string ended_;               // ended()
    bool blocked_ = false;            // 409: the server's character changed; nothing goes up or into the cache
    bool auth_blocked_ = false;       // 401 / 403 / 426: nothing goes up, the saves stay pending in the cache
    bool foreign_ = false;            // the game is a character made new while the online character exists
    enum class TitleChoice : std::uint8_t { none, made_new, called };
    TitleChoice title_choice_ = TitleChoice::none; // the character select's last choice since the last game_started
    int called_box_ = -1;
    std::set<int> foreign_boxes_;     // card boxes the save room filled with another character this session
    std::optional<std::filesystem::path> blocked_backup_; // the backup a 409 made: later saves of the session go there
    bool skip_told_ = false;          // the player was told that this game is not saved online
    // Stage C: a save of the cache file (an unsent save of a crash) went up at the room entry and no answer settled it
    // yet; the card holds the entry's server record meanwhile (the cache file keeps the save).
    bool recovering_ = false;
    bool card_settled_ = true;        // the card in memory is the server's (false from a recovery until a GET rebuilt it)
    std::optional<std::vector<std::uint8_t>> recovered_gci_; // the cache file's bytes of the recovery (backups/ when refused)
    std::optional<character_api::Character> entry_;           // the room entry's answer (none: 404)
    double retry_at_ = -1;            // a retry is due then (-1: none)
    int races_ = 0;                   // 409s at the revision the save was based on (lost server races) in a row
    double now_ = 0;
    std::uint64_t uploads_ = 0;
    // GM4b: the named list, each card box's list (of the record written into it), the ids a 422 refused (this room
    // session), the ids that left the list unnamed, the development hook's id gone out.
    std::vector<std::uint32_t> named_;
    double staff_due_ = -1, next_staff_save_ = 0, kit_due_ = -1;
    std::string pending_digest_;
    std::array<std::vector<std::uint32_t>, save::kRecordsPerCopy> card_named_{};
    std::set<std::uint32_t> refused_ops_;
    std::uint64_t staff_overflow_ = 0;
    bool test_unknown_sent_ = false;
    std::string last_problem_;
    std::vector<std::string> notices_;
    int caught_up_ = 0;
};

} // namespace dw4::game::online
