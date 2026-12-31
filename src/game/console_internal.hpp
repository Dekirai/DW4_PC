#pragma once

// The console F1 menu's insides (console_menu.cpp draws and runs it,
// console_pages.cpp builds its pages): a page's rows with their values and
// callbacks, rebuilt every pass from Settings and F1Actions (immediate mode:
// nothing of the settings is kept here), and the one State both screens show.
#include "console_glyphs.hpp"
#include "console_menu.hpp"
#include "console_nav.hpp"
#include "f1_actions.hpp"
#include "lexicon_pictures.hpp"
#include "lexicon_view.hpp"
#include "menu_ops.hpp"
#include "online/chat_page.hpp"

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

struct ImDrawList;
struct ImFont;

namespace dw4::game {
struct HostView;
}

namespace dw4::game::console {

struct Option {
    std::string label;
    double value = 0;
};

// A question before something that cannot be undone (or replaces a lot).
struct Confirm {
    std::string row;   // the row that asked (logs)
    std::string title; // "Overwrite state 2?"
    std::string text;
    std::vector<InfoLine> notes;
    std::vector<std::string> buttons;              // left to right
    std::vector<std::function<void()>> actions;    // per button; empty: cancel
    int focus = 0;                                 // the start focus (the safe button unless the spec says otherwise)
    int danger = -1;                               // the destructive button (red)
};

struct Cell {
    std::string label;
    PromptFace glyph; // binding cells: the input's picture
    bool has_glyph = false;
    std::string locked; // why it does nothing now
    std::function<void()> run;
    std::shared_ptr<Confirm> confirm;
};

// The room at a row's right edge that the row's page draws itself (a table's
// columns; pixels, `scale` for the menu's units).
struct RowSide {
    ImDrawList* list;
    ImFont* font;
    float scale;
    float left, top, right, bottom;
    float label; // where the row's words begin
    float alpha;
};

struct Row {
    std::string id;
    RowKind kind = RowKind::info;
    std::string label, desc, value, badge, locked;
    InfoTone tone = InfoTone::dim; // info rows
    std::vector<InfoLine> extra;   // coloured lines under the label, always shown
    bool destructive = false;
    std::string more;              // a folding info's text ("More")
    std::vector<PromptFace> glyphs; // info rows: button pictures under the text (the prompts' preview)
    std::vector<std::string> glyph_captions; // ... each picture's caption before it ("L"), when given
    PadFamily glyph_family = PadFamily::generic;
    // toggle
    bool on = false;
    std::function<void(bool)> toggle;
    // choice / stepper: the options (a foreign value among them), the current one
    std::vector<Option> options;
    int current = -1;
    std::function<void(int)> pick;
    std::function<void(int)> step;     // Left / Right instead of the index arithmetic (the preset's confirm)
    std::function<void(int)> choose;   // the picker's answer instead of pick (the preset's confirm)
    std::function<bool(int)> can_step; // whether Left (-1) / Right (+1) does something (its arrow lit); none: the index arithmetic
    std::vector<int> picker_hidden;    // options the picker leaves out (the preset's "Custom")
    // action / entry
    std::function<void()> run;
    std::shared_ptr<Confirm> confirm;
    // link
    std::string target;
    bool from_top = false; // the page opens at its top, not where it was left
    // text / password / number
    std::string text, hint;
    std::size_t max_length = 64;
    double min = 0, max = 0;
    bool plain = false;     // a name or a path: the system keyboard without suggestions, autocorrection or capitals
    std::string next_focus; // the row the focus goes to after Done (else the next focusable one)
    std::function<void(const std::string&)> commit;
    // cells / binding
    std::vector<Cell> cells;
    PadKey key = PadKey::a;
    std::function<void(int)> clear_cell; // binding: X / a long press
    std::function<void()> second_run;    // X on another row (CH4: Write's quick phrases)
    std::string second_hint = "Quick phrases"; // the hint bar's word for it
    // entry
    std::string right;
    float progress = -1;
    std::vector<float> graph; // a progress row as a line graph of these values (ms; Performance)
    float graph_full = 33.4f; // the graph's top (ms)
    InfoTone right_tone = InfoTone::dim;
    bool right_value = false; // `right` in the values' blue; on a link it stands in the chevron's place
    std::string unit;         // the small word under `right` ("defeated")
    std::string note;         // dim words behind the label ("Death Valley"), below it where there is no room
    bool dimmed = false; // an entry this machine cannot reach (an online achievement): paler words
    bool highlight = false;
    // B taken by the row (Phase D)
    std::function<void()> on_back;
    // The hint bar's words for A (action / entry rows; default: the row's
    // label) and for a row's own B (default: "Close").
    std::string ok_hint, back_hint;
    std::uint32_t name_style = 0;
    std::uint32_t chat_sender_colour = 0;
    std::size_t chat_name_chars = 0;
    std::u32string chat_text; // display cells for chat rows with inline emotes
    bool no_ok = false; // A does nothing on it: the hint bar leaves A out
    // A square picture before the label (the Digimon Lexicon's rows), asked
    // for in its pixels and only while the row is drawn, and the letter on
    // its tile while there is none. No letter: no tile, no room is kept.
    std::function<std::optional<LexiconPicture>(int, int)> picture;
    std::string tile;
    // What the page draws at the right edge, over `side_width` units of it
    // (section, info, link and entry rows; a section's line gives way to it).
    std::function<void(const RowSide&)> side;
    float side_width = 0;
    bool unknown = false; // a kind nobody met: a darker tile, a dim label
    // info rows: a button at the right end (also X's: second_run)
    std::string button;
    std::function<void()> button_run;
    // portrait: the large figure (`picture`, `tile`) with the name (`label`),
    // `value` (its type), `desc` and these lines beside it
    std::vector<LexiconFact> facts;
    bool focus_portrait = false; // the row takes the focus (the rows below it do not show with it)

    NavRow nav() const;
};

struct Page {
    std::string title;
    std::vector<Row> rows;
    bool valid = true; // false: the page is gone (back to its parent)
    bool live = false; // redrawn every frame (Performance)
    std::function<void(int)> step; // L1 / R1 in the list: the page before (-1) or after (+1) this one; none: the category
};

struct Layout {
    bool valid = false;
    float view = 0, content = 0;            // the list's visible and whole height (u)
    float width = 0;                        // the list's width (u)
    std::vector<std::pair<float, float>> rows; // each row's top and height (u)
    int visible_rows = 4;
};

struct Hit {
    enum Kind : std::uint8_t {
        row, arrow_left, arrow_right, cell_button, category, back, close, picker_entry, picker_outside, confirm_button, capture_cancel, capture_clear,
        text_done, text_cancel, card, key, // (key: the keys modal's key `index`: row * 10 + column)
        list_area, sidebar_area, // (a column's background: a drag or a fling starts there; a tap does nothing)
        row_button // (an info row's button; new kinds at the end: tools/menu/menu_layout_check.py counts them)
    } kind = row;
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0; // px of the drawing context
    int index = -1;                       // row / category / entry / button
    int cell = -1;
    bool contains(float x, float y) const { return x >= x0 && x < x1 && y >= y0 && y < y1; }
};

struct TouchPlace {
    Gesture list, sidebar, picker;
    Gesture* active = nullptr;
    Hit pressed;
    bool has_press = false;
    double repeat_next = 0;
    std::vector<Hit> hits;
    float sidebar_scroll = 0, picker_scroll = 0;
    int sidebar_shown = -1;     // the category the sidebar showed in view last (its reveal on a change)
    bool sidebar_reveal = true; // the selected category into view at the next draw (opened, a new size)
    float last_scale = 0, last_width = 0; // the menu size and the width it was laid out for
};

struct State {
    explicit State(F1Actions& a) : actions(a) {}
    F1Actions& actions;
    NavCore nav;
    Buttons buttons;
    Page page;
    std::vector<NavRow> nav_rows;
    double now = 0, last_draw = 0;
    MenuPlatform platform = MenuPlatform::pc;
    bool developer = false, trace = false, layout_log = false;
    bool latch_next = false;
    std::string close_request;
    bool classic = false;
    std::set<std::string> expanded; // folded infos open
    // ---- modals' content
    std::string picker_row, picker_title;
    std::vector<Option> picker_options;
    std::vector<int> picker_index; // the row's option index of each entry
    int picker_current = -1;
    std::shared_ptr<Confirm> confirm;
    // the text sheet
    std::string text_row, text_title, text_hint, text_error;
    RowKind text_kind = RowKind::text;
    bool text_plain = false;
    std::string text_next;
    std::array<char, 256> text_buffer{};
    std::size_t text_max = 64;
    double text_min = 0, text_max_value = 0;
    std::function<void(const std::string&)> text_commit;
    int text_frames = 0;
    bool text_logged_active = false;
    bool text_release = false; // the field lets go (ClearActiveID in the context that shows it)
    // the keys modal (CH4: the chat's own on-screen keyboard): its row, its
    // title (the channel), the keys; `keys_done` gets the text and whether
    // it was sent (START, Send) or closed (B, the menu closing: a draft)
    std::string keys_row, keys_title;
    online::chat::Keys keys;
    std::function<void(const std::string&, bool)> keys_done;
    // the capture
    CaptureClock capture;
    PadKey capture_key = PadKey::a;
    std::size_t capture_slot = 0;
    bool capture_running = false;
    std::uint32_t capture_cancels = 0; // view.capture_cancels when the capture started (the Back key's cancel)
    // the lock reason's blink
    std::string blink_row;
    double blink_until = 0;
    // a state load waits a pass: the "Loading state N" card shows first (the load holds the game's thread)
    int pending_load = -1;
    bool pending_load_drawn = false;
    std::string pending_load_row;
    bool peek = false; // Y held: the top screen shows the game (a look at a graphics change)
    // the build of this pass's page (update builds it; draw reuses it)
    int pass = 0, built_pass = -1;
    // the widest option label of a choice / stepper row (its value zone stays put while it steps)
    struct Widest {
        std::size_t key = 0;
        float width = 0;
    };
    std::map<std::string, Widest> widest;
    // the cloud backup page's local save (read every 2 s and after a request, not every pass)
    struct CloudLocal {
        double read_at = -1;
        bool has = false;
        std::string describe;
        std::vector<std::string> boxes;
        bool was_busy = false;
        bool was_logging_in = false;
    } cloud_local;
    // scrolling
    Layout layout[2];
    int last_place = 0;
    bool reveal = false;
    float ease_from = 0, ease_to = 0;
    double ease_start = -1;
    float stick_scroll = 0;
    TouchPlace touch[2];
    std::string last_layout_log[2];
    std::string last_hits[2];
    float hint_width = 0, hint_room = 0; // the hint bar's entries and the room for them (px)
    std::string last_focus_trace;
    std::string last_scroll_trace; // "<page> <u>" of the last settled scroll (DW4_MENU_TRACE)
    // a row's result line for a while (a saved state, a cloud answer)
    std::string note_row, note_text;
    InfoTone note_tone = InfoTone::ok;
    double note_until = 0;
    // the Online page: the lobby's screen it showed last (a new screen puts the
    // focus on its first row, as the PC's screens do)
    int online_screen = -1;
    int farm_pen = 0;
    int rush_board_course = 0, rush_board_grade = 0, rush_board_size = 0;
    bool online_leave_prompt = false; // the B + X + START question showed last pass (its Go offline row takes the focus once)
    bool online_focus_set = false;    // this build's screen put the focus on a row of its own (the go-along box, the visibility)
    int lan_phase = -1;               // the LAN page's phase it showed last (a new one puts the focus on its first button)
    // live texts (2 Hz)
    double live_at = -1;
    std::string live_fps, live_memory;
    std::array<float, 240> live_frames{};
};

// ---- console_pages.cpp
// The categories' root page ids in the sidebar's order and their titles.
std::vector<std::string> category_roots(const State& st);
const char* category_title(const std::string& root);
// The page at the nav's path into `page` (rows, title, validity).
void build_page(State& st, HostView& view, Page& page);
// The title of every page on the path ("Saves > Cloud backup").
std::string page_trail(State& st, HostView& view);
// A row's logged value ("On", the option's label, the text).
std::string row_value_text(const Row& row);

// ---- console_menu.cpp, for the pages
void open_confirm(State& st, std::shared_ptr<Confirm> confirm);
// CH4: the chat's own on-screen keyboard over the page (the row that opened
// it, the title, the draft, what to do with the text: sent or closed).
void open_keys(State& st, const std::string& row, const std::string& title, const std::string& draft,
               std::function<void(const std::string&, bool)> done);
void log_change(State& st, const Row& row, const std::string& value);
void log_action(State& st, const Row& row, const std::string& action, bool confirmed);
void request_close(State& st, const char* input);
ops::Target page_ops(HostView& view);

} // namespace dw4::game::console
