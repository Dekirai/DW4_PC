#pragma once

// The account and room screens (docs/SEAMLESS.md 10) in ImGui: the title
// menu's third entry "Online" opens them over the title (large, in the
// game's colours), and the F1 Online tab draws the same screens of one
// OnlineLobby (online/lobby.hpp). Everything is English and ASCII; the
// screens work with a controller first (the D-pad or stick moves, A presses,
// B goes back a screen and from the first one to the title menu, text fields
// open an on-screen keyboard), the keyboard (arrows, Enter, Esc, typing) and
// the mouse.
//
// Presentation only: nothing here touches the engine. The host (game_main)
// starts and ends the session the lobby prepares.
#include "lan_page.hpp"
#include "online/chat_page.hpp"
#include "online/http.hpp"
#include "online/lobby.hpp"
#include "online/look.hpp"

struct ImFont;

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace dw4::game {

// In place of the online settings' randomizer (online::online_settings).
inline constexpr const char* kOnlineRandomizerNote =
    "Online, choose Normal, Light, Full, Chaos or Custom when you create a Digimon. The host's rules apply when you join a game.";
// Why the offline randomizer's rows are locked: in the online world, and in a LAN game (`session`: either of them).
inline constexpr const char* randomizer_lock(bool session, bool online_world) {
    return !session ? "" : online_world ? "Online, choose Normal, Light, Full, Chaos or Custom when you create a Digimon." : "On LAN, the host's settings apply.";
}

// The running world session as this machine's session sees it (the relay's
// INSTANCE_INFO and the own stage group), filled by the host every frame.
struct RoomLive {
    bool active = false;                 // the world session runs
    std::string code, name;              // (unused since round I1a)
    std::uint32_t own_style = 0;
    std::uint32_t member = 0xFFFFFFFFu;  // the own member id
    int own_slot = 0;                    // the engine slot in the own instance
    std::uint32_t inst = 0;
    std::string mode;                    // solo, sealed, parked, ...
    int delay = 0;
    bool leave_prompt = false;           // B + X + START asked "Go offline?"
    bool in_game = false;                // the game started (past the title's Game Start / Call Digimon)
    std::string character;               // the online character's save state (CharacterSync::status_text)
    std::string story;                   // "Story: yours" / "Story: <host>'s, ..." (round G-core)
    // Round I1a (19.5.4): the own instance (wid 0: home), its host, its
    // visibility (0 Public, 1 Friends, 2 Private), whether this member hosts it.
    std::uint32_t wid = 0, host = 0;
    std::string host_name;
    std::string run_line;
    // The host chooses the world. The R on a card always describes the character.
    std::string card_rules(std::uint32_t style) const {
        if (style & online::look::randomizer)
            return run_line.empty() ? "Randomizer Digimon in a normal game. Results count as Randomizer."
                                    : "Randomizer Digimon. " + run_line;
        return run_line.empty() ? "" : "Normal Digimon. " + run_line;
    }
    int visibility = 0;
    bool is_host = false;
    bool may_remove = false;             // round I1b: the host, or staff playing in the instance (Remove on the player card)
    std::string area;                    // the instance's area key (death_valley, ...)
    struct Member {
        std::uint32_t member = 0;        // the member id
        std::string name, stage;         // stage empty: hidden (loading, a scene, a menu)
        std::uint32_t inst = 0;
        int level = 0, hp = 0, max_hp = 0;
        bool connected = false, lagging = false, owner = false; // owner: the instance's host
        std::uint32_t style = 0;
    };
    std::vector<Member> members;         // the instance's players (INSTANCE_INFO)
    // Round I1b (19.30.6): the *Go along* box: one row per offer (newest
    // first), the own waiting request's row (A cancels it) and its line.
    struct GoRow {
        std::uint16_t id = 0;
        std::string text;                // "Kim is in Ancient Ruins B1." / the closing line
        std::string grey;                // why A does nothing now ("(defeated)", ...); "" usable
        bool closing = false;            // its 3 s closing line
        bool own = false;                // the own request is on this row
        bool cancellable = false;        // ... and still waits (A: Cancel); stamped or going: nothing to cancel
    };
    std::vector<GoRow> go_rows;
    std::string go_line;                 // the waiting row's text ("Going along when Kim's floor is ready...")
    // Release 0.2.6 (the chat design 6): the shown party invite (0: none) and
    // its text ("kim invites you to a party.").
    std::uint32_t party_invite = 0;
    std::string party_invite_text;
    // Protocol 58: the way to a party member ("Following kim. ..."; "" none),
    // and whether it can still be cancelled.
    std::string follow_line;
    bool follow_cancellable = false;
};

// CH4 (the chat design 5.3, 5.4): the chat as the pad's and the Thor's
// pages see it: the PC's F1 Online tab (its Chat section), the console
// menu's F1 > Online > Chat and the lower screen's Chat tab. The host fills
// ChatFacts every frame while a world session runs and carries out what the
// pages asked for (ChatAsk) before the next frame's pages draw. A report
// goes through OnlineUiState::report_requested as the instance card's.
struct FinderEntry {
    std::string label, command;
};
struct ChatFacts {
    std::vector<FinderEntry> finder;
    bool active = false;                          // a world session runs
    std::vector<online::chat::PageLine> lines;    // the log as a page (chat_page.hpp), newest last
    std::uint64_t last_seq = 0;                   // the newest line's seq (0: none)
    online::chat::Current current;                // the input line's channel
    std::string label;                            // its label ("Lobby", "To kim")
    std::vector<online::chat::Current> channels;  // the channel buttons (chat::channels)
    std::vector<std::string> channel_labels;
    std::array<std::string, online::chat::kPhraseCount> phrases; // [chat] phrase1..16 or the defaults
    // (The host's: the log and the filter `lines` were made from; they are
    // made again only when a line came or a setting changed.)
    const void* source = nullptr;
    online::chat::PageFilter filter;
};
struct ChatAsk {
    std::vector<std::string> send;                // typed lines and quick phrases, as typed
    std::optional<online::chat::Current> channel; // a channel button
    bool cycle = false;                           // Y: the next channel
    std::string whisper, block;                   // a card's Whisper / Block (the name)
};

// P2 (the chat design 6): the small party as the pages see it: the PC's F1
// Online tab (its Party section), the console menu's F1 > Online > Party and
// the lower screen's Chat tab. The host fills PartyFacts every frame while a
// world session runs (from the session's PARTY_STATE) and carries out what
// the pages asked for (PartyAsk) through the session before the next frame.
// Presentation only: nothing here reaches the engine or the sealed record.
struct PartyFacts {
    bool active = false;                 // a world session runs
    bool connected = false;              // ... and its link is up (the buttons wait otherwise)
    std::uint32_t party = 0;             // 0: in none
    bool leader = false;                 // the own row leads (Promote and Remove)
    struct Row {
        std::uint32_t member = 0;
        std::string name;
        std::string where;               // "Goblin Pass", "Offline", "Loading or in a scene" (+ ", at home")
        int level = 0, hp = 0, hp_max = 0;
        bool leader = false, connected = false, you = false;
        // Protocol 58: another member out in a field or dungeon: *Join*, why
        // it is greyed (empty: it may go), or *Cancel* while the own request
        // for this member runs (its line: `line`).
        bool out = false, following = false, cancellable = false;
        std::string join_grey, line;
        std::uint32_t style = 0;
    };
    std::vector<Row> rows;               // in the order they joined
    // The lower screen's follow offer, or the rules question in all three menus.
    std::uint32_t follow = 0;
    bool rule_question = false;
    double follow_shown_at = 0, follow_now = 0;
    static constexpr double kRulesGuard = 0.5;
    bool asking_rules() const { return active && connected && rule_question && follow != 0; }
    bool can_answer() const {
        return active && connected && follow != 0 && (!rule_question || follow_now - follow_shown_at >= kRulesGuard);
    }
    std::string follow_text;             // "Follow kim to Dry Land?"
    std::uint32_t invite = 0;            // the open invite to this player (0: none)
    std::string invite_text;             // "kim invites you to a party."
    int invite_seconds = 0;              // its seconds left
    struct Sent {
        std::string name;
        int seconds = 0;                 // left; 0: the relay has not answered yet
    };
    std::vector<Sent> sent;              // the invites this player sent that are open
    // The player cards' *Invite to party*: why it is greyed per member (no
    // entry: it may go). The instance's members and the chat card's sender.
    std::vector<std::pair<std::uint32_t, std::string>> card_grey;
    const std::string* grey_of(std::uint32_t member) const {
        for (const auto& [m, why] : card_grey)
            if (m == member) return &why;
        return nullptr;
    }
};
struct PartyAsk {
    std::uint32_t invite_member = 0;     // a card's *Invite to party*
    std::string invite_name;             // the page's *Invite* (a typed name)
    int answer = 0;                      // the page's open invite: 1 accept, 2 decline ...
    std::uint32_t answer_id = 0;         // ... of this invite
    bool leave = false;
    std::uint32_t promote = 0, remove = 0;
    std::uint32_t join = 0;              // *Join* on this member (the menu closes)
    bool join_cancel = false;            // *Cancel* of the running request
    int follow = 0;                      // 1 Follow / Join, 2 Stay / Back
    std::uint32_t follow_id = 0;
    double follow_shown_at = 0;
    // The host sends this next frame. A reopened gate can have the same world id;
    // it must not inherit the click. Both screens can draw in a single frame.
    void answer_follow(const PartyFacts& f, bool yes) {
        if (follow || !f.can_answer()) return;
        follow = yes ? 1 : 2;
        follow_id = f.follow;
        follow_shown_at = f.follow_shown_at;
    }
    bool answers(std::uint32_t id, double shown_at) const {
        return follow != 0 && follow_id == id && follow_shown_at == shown_at;
    }
};

// Where the chat section shows: the F1 menu, the panels' window over the
// running game, the Thor's lower screen. (none: nowhere.)
enum class ChatPlace : std::uint8_t { none, menu, overlay, lower };

// The form fields and the selection (kept across frames; the test-run script
// fills them too, so a screenshot shows a filled form).
struct OnlineUiState {
    char login_name[32]{}, login_password[160]{};
    bool login_remember = true;
    char reg_name[32]{}, reg_password[160]{}, reg_again[160]{}, reg_email[128]{};
    bool reg_remember = true;
    char rec_name[32]{}, rec_code[96]{}, rec_password[160]{}, rec_again[160]{};
    char pw_current[160]{}, pw_next[160]{}, pw_again[160]{};
    char reset_password[160]{};
    // "Your characters" (release 0.4.0): the forms of erase and bring back.
    char erase_password[160]{}, erase_name[64]{}, bring_back_password[160]{};
    char friend_name[24]{};
    char creation_seed[32]{};
    std::string friend_remove;
    // Online > Settings (round I1a): the online preferences' form, filled
    // from the server's when the screen opens.
    int set_visibility = 0, set_camera = 0, set_light = 1;
    bool settings_filled = false;
    bool leave_asked = false;            // "Go offline?" on the playing screen
    int leave_prompt_frame = -10;        // the last frame the playing screen showed "Go offline?" (its buttons take the focus when it opens)
    int leave_prompt_frames = 0;         // the frames in a row it has shown it
    // The Instance page (19.5.4): "Leave instance?" asked; out: the host's
    // visibility choice and the confirmed leave, which the host sends.
    bool leave_instance_asked = false;
    bool focus_visibility = false;       // in: the menu opened from the status window's line ("View: change")
    // Round I1b (19.30.6): in: View opened the menu while a go-along notice
    // had been up for half a second (the box's first row takes the focus;
    // earlier the cursor stays below the box, so a reflexive A goes nowhere);
    // out: A on a row (the offer id), A on the own waiting row (Cancel), B in
    // the box (that offer's notices off; the menu closes).
    bool focus_go = false;
    std::uint16_t focus_go_id = 0;       // in: the row focus_go focuses (0: the first; the own waiting row's offer while it waits)
    bool focus_below_go = false;         // in: the menu opened within a notice's first half second: the cursor below the box
    int go_requested = 0;
    bool go_cancel_requested = false;
    int go_closed = 0;
    // Release 0.2.6: the *Party invite* box above it: in: View opened the
    // menu while the invite's notice had been up for half a second (its row
    // takes the focus); out: A Accept (1) or B / Decline (2) on the invite
    // `party_answer_id`, which the host answers through the session.
    bool focus_party = false;
    int party_answer = 0;
    std::uint32_t party_answer_id = 0;
    int visibility_requested = -1;
    bool leave_instance_requested = false;
    // The player card (round I1b, 19.5.2 / 19.5.4): A on another member's row
    // opens it (*Report*, and *Remove* for the host and staff playing); in: the
    // member it shows (0: closed), the open question; out: the confirmed
    // removal and the report with its reason (1 griefing, 2 cheating, 3 name,
    // 4 other), which the host sends.
    std::uint32_t card_member = 0;
    bool card_remove_asked = false, card_report_open = false, card_block_asked = false; // (CH4: Block's question)
    bool card_focus = false;             // the controller's focus goes to the card's first button
    bool card_cursor = false;            // (UI scripts' card: as A on the row with the controller, its cursor shown)
    std::uint32_t remove_requested = 0;
    std::uint32_t report_requested = 0;
    int report_reason_requested = 0;     // (protocol 55: 5 offensive chat, the chat card's and the instance card's)
    online::Screen last_screen = online::Screen::welcome;
    bool focus_pending = false;          // put the controller's focus on the new screen's first item
    bool focus_main = false;             // ... of "Your characters" on the chosen box, of the erase form on Keep it
    bool close_requested = false;        // out: "Play" on the playing screen (the host closes the screens)
    bool stay_requested = false;         // out: "Stay" answered B + X + START's "Go offline?" (the host closes that prompt)
    // The on-screen keyboard: a text field the controller activated.
    struct Keyboard {
        bool open = false;
        char* target = nullptr;          // the field's buffer
        std::size_t size = 0;
        std::string label;
        bool secret = false;             // a password: shown as dots
        bool shift = false, symbols = false;
        bool focus = false;              // the controller's focus goes to the first key
        int drawn_frame = -1;            // (drawn once a frame: the F1 Online tab draws the online screens and the LAN page)
    } keyboard;
    // The LAN page (lan_page.hpp) in the PC's F1 Online tab: the address
    // field's text (filled from the page once), the question before a running
    // game ends (1 Host, 2 Join), Leave's question; the controller's focus
    // request ("host", "join", "cancel", "leave", "stay", "question": a new
    // phase's button, a question's Cancel or Stay; UI scripts' lan-focus) and
    // whether it shows the cursor; the last phase drawn and when.
    // CH4: the chat pages' facts (in) and requests (out); the PC section's
    // Write field (UTF-8, the chat's characters only), its on-screen
    // keyboard, the quick phrases' fold, the card of a line's sender
    // (member 0: closed; step 0 the buttons, 1 Report's reasons, 2 Block's
    // question) and the controller's focus requests.
    ChatFacts chat;
    ChatAsk chat_ask;
    ImFont* chat_font = nullptr;
    char chat_write[484]{};
    online::chat::Keys chat_keys;
    bool chat_keys_open = false, chat_keys_focus = false;
    unsigned chat_keys_popup = 0;         // (its ImGui popup)
    bool chat_phrases_open = false;
    std::uint32_t chat_card_member = 0;
    std::string chat_card_name;
    std::uint32_t chat_card_style = 0;
    int chat_card_step = 0;
    bool chat_card_focus = false;
    // The place whose Write field takes the keyboard next (Whisper on a card;
    // Enter in the F1 menu's field), and whether a controller asked for it:
    // the chat's own keyboard opens then.
    ChatPlace chat_write_focus = ChatPlace::none;
    bool chat_write_pad = false;
    int chat_write_frame = -10;           // ... the frame the field was asked to
    bool chat_stick[2] = {true, true};    // the log (F1, second screen) follows new lines while it shows its end
    // P2: the Party section's facts (in) and requests (out); its Invite
    // field; the question open on the PC and the lower screen (1 Leave, 2
    // Remove of `party_row`); the member whose Promote / Remove show there.
    PartyFacts party;
    PartyAsk party_ask;
    double rules_focus_at = -1; // select Back once when a rules question appears in the menu
    char party_name[24]{};
    int party_step = 0;
    std::uint32_t party_row = 0;
    char lan_address[256]{};
    bool lan_filled = false;
    int lan_asked = 0;
    bool lan_leave_asked = false;
    std::string lan_focus;
    int lan_focus_frames = 0;
    bool lan_cursor = false;
    int lan_phase = -1;
    int lan_drawn_frame = -1;
};

// Sets a form field by its script name ("login.name", "settings.camera", ...);
// false for an unknown field or value.
bool set_ui_field(OnlineUiState& state, const std::string& field, const std::string& value);

// One area line for a stage folder: "Death Valley: Humid Cave", "Menus" for
// the title and save screens, "Loading or in a scene" for a hidden member
// ("Title screen" for the title's hub instance, which has no stage).
std::string area_line(const std::string& stage, bool hub = false);

// Whether the lobby's refusal (online/cpu_gate.hpp) comes before the
// server's state wherever the online state is told (F1 > Online, the second
// screen's Online panel): in a build without an HTTPS transport, where no
// form could ever reach the server (an Android build without Java, dw4_det);
// elsewhere, the PC and the Android app alike, the gate's refusal shows
// after the server's state, once logged in.
inline bool online_refusal_first() { return !online::https_transport(); }

// The note under "Remember me" (online/token_store.hpp: Windows' DPAPI on the
// PC, the Android Keystore on Android), shared with the console menu's
// Online page.
const char* remember_note();

// An account's recovery code into the clipboard for the screens' Copy, kept
// out of the system's clipboard history (secret_clipboard.cpp: Windows'
// history and cloud clipboard formats; Android: the clip marked sensitive,
// DW4Activity.copySecretText); elsewhere ImGui's clipboard.
void copy_secret(const std::string& text);

// The names of the title options as the room settings use them.
const char* camera_mode_name(int mode);
const char* light_mode_name(int mode);
// The screens' words, shared with the console menu's Online page
// (console_pages.cpp): "3 h 05 min", the story clears ("Normal, Hard" /
// "none yet"), the difficulty (0 Normal, 1 Hard, 2 Very Hard, 3 Ultimate), the
// visibility (0 Public, 1 Friends, 2 Private), the randomizer's enemy and
// loading zone modes.
std::string online_play_time(std::int64_t seconds);
void wipe_character_forms(OnlineUiState& s); // erase and bring back: nothing typed stays when the screen changes
std::string online_clears_text(int clears);
const char* online_difficulty_name(int difficulty);
const char* online_visibility_name(int visibility);

// The screens of the lobby (the body of the F1 Online tab and of the title's
// online screens). `live`: the running world session (nullptr when none).
void draw_online_screens(online::OnlineLobby& lobby, OnlineUiState& state, const RoomLive* live);
// CH4: the F1 Online tab's Chat section while a world session runs (the
// log, the card of a line's sender, the channel buttons, Write with the
// chat's own on-screen keyboard on a controller, the quick phrases).
// `place`: the second screen's Chat tab too (the Thor's lower screen, the
// overlay): the log fills the panel, the phrases always show, Write takes
// the system keyboard (Android's, with its suggestions: normal text). Enter
// in the overlay's Write sends and gives the keyboard back to the game, as
// the chat's own line does. Without a session it draws nothing and closes
// what the last one left open.
void draw_chat_section(OnlineUiState& state, ChatPlace place = ChatPlace::menu);
// The F1 menu closed (every way it can): the on-screen keyboards, an open
// question and a focus nobody took go with it, the text typed so far stays
// in its field. ImGui keeps the popups of a window that is not drawn any
// more: a keyboard left open would hold the mouse and the keys unseen.
void online_menu_closed(OnlineUiState& state);
// P2: the Party section (the chat design 6) while a world session runs: (on
// the lower screen) the open invite with Accept and Decline (the PC has it
// in the playing screen's Party invite box), the members (leader mark, where they are,
// level, HP; the leader's Promote, greyed on an offline row, and Remove),
// the invites sent that are open, Invite by name and Leave party. `touch`:
// the lower screen's Chat tab, as a header above the chat.
void draw_party_section(OnlineUiState& state, bool touch = false);
// Both friends menus send a normal party invite by account name.
std::string friend_invite_lock(const PartyFacts& party, const online::api::Friend& player);
// The members' card's *Invite to party* (the instance card and the chat
// card): the button, greyed with the reason when the relay would refuse.
const std::string* party_card_button(OnlineUiState& state, std::uint32_t member); // (nullptr: usable or not shown)

// The LAN page (lan_page.hpp) in the PC's F1 Online tab: its lines, then by
// phase the Host and Join forms (with the question while a game runs), the
// wait's Cancel or the session's Leave (with its question).
void draw_lan_page(lan::LanPage& page, const lan::Facts& facts, OnlineUiState& state);

// The online screens over the title (the title menu's third entry opens
// them): centred on the 4:3 picture, in the game's colours, with `heading`
// and `body` (null: ImGui's own) at sizes that follow the window's height.
// B, Esc or Back go back a screen; from the first screen (or a closed gate)
// they ask the host to close the screens: `close` is set, and the title menu
// takes the input again.
struct TitleOnline {
    bool active = false;                 // shown over the title, takes the input
    bool focus = false;                  // give it the keyboard / controller focus this frame
    bool close = false;                  // out: back from the first screen
    bool vr_controls = false;            // show Touch hints on the virtual screen
};
void draw_title_online(online::OnlineLobby& lobby, OnlineUiState& state, TitleOnline& screens, const RoomLive* live, ImFont* heading,
                       ImFont* body);

} // namespace dw4::game
