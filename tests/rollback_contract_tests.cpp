// The rollback contract's rules as far as the sources show them
// (docs/ROLLBACK_D1.md). In every build, without game data:
//  (a) a static or thread_local of the engine that owns memory takes it from
//      the host: it names HostAlloc / HostScratchAlloc, or it is made under
//      DW4_HOST_HEAP_SCOPE. The same for a variable of a namespace without the
//      keyword, unless it is const (made at the program's start, before any
//      arena, it never grows). Where the elements own memory too, which the
//      allocator does not reach, they are added with the host heap open;
//  (b) the game does not write the flags the engine raises for it (it takes
//      them through a function of the engine);
//  (c) the game changes the engine through the references cheats(), flags(),
//      counters() and messenger() only while a DW4_ENGINE_WRITE stands open in
//      the block around it;
//  (d) the game's headers keep no pointer to an engine object, and nothing
//      casts an AddressKey back.
// What a rule cannot see is on a list below, each entry with its reason.
//
// This reads tokens, not C++: comments, texts and preprocessor lines are left
// out, brackets are matched, a brace is a namespace's, a class's or code's. The
// self test at the end holds each rule against small texts.

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
namespace fs = std::filesystem;
using Names = std::set<std::string_view>;

// ---------------------------------------------------------------------------
// The accepted exceptions: the file, a part of the line, why it is no breach.
// ---------------------------------------------------------------------------
struct Accepted {
    std::string_view file, line, reason;
};
constexpr Accepted kStatics[] = {
    {"src/engine/collision.cpp", "static const std::string none;", "empty for good: it never allocates"},
    {"src/engine/collision.cpp", "static const std::vector<std::uint32_t> no_triangles;", "empty for good"},
    {"src/engine/collision.cpp", "thread_local std::vector<std::uint32_t> merged;",
     "std::vector<std::uint32_t>, as a pointer to it or to a grid list is taken; both places that grow it open the host heap"},
    {"src/engine/engine.cpp", "static const std::vector<std::uint32_t> none;", "empty for good"},
    {"src/engine/lua_host.cpp", "static const Lua4Value nil;", "a nil value holds no text"},
    {"src/engine/tick_state.cpp", "static const Node fresh{};", "an untouched node: every list of it is empty"},
    {"src/engine/managers_core.cpp", "static std::string last;", "a trace's line, assigned under DW4_HOST_HEAP_SCOPE"},
    {"src/engine/model_ctrl.cpp", "static std::vector<std::string> dumped;", "a trace's names, added with DW4_ON_HOST_HEAP"},
    {"src/axmix.cpp", "static const Resampler filter;",
     "the core library knows no scopes: SoundManager::render makes it on the host heap before it opens the state"},
};
constexpr Accepted kWrites[] = {
    {"src/game/game_main.cpp", "f1.cheats = ", "the F1 menu's cheat rows: locked in a session, so they write offline only"},
};
constexpr Accepted kPointers[] = {
    {"src/game/chat_overlay.hpp", "const void* log_", "the chat log is the host's"},
    {"src/game/online_ui.hpp", "const void* source", "the chat log is the host's"},
    {"src/game/online_script.hpp", "const engine::RoomStory* room_story", "the session's story is the host's"},
    {"src/game/gl_renderer.hpp", "const engine::ShadowFrame* shadow_", "the shadow's lists are the host's, set anew for every picture"},
    {"src/game/hud_insert.hpp", "const engine::Node* anchor", "a HUD insert names the model of the current picture only"},
    {"src/game/hud_insert.hpp", "const engine::GeometryData* short_caption", "another mesh for the same picture only"},
    {"src/game/form_portrait.hpp", "const engine::GeometryData* mesh", "an extra form's own mesh, for one call"},
    {"src/game/form_portrait.hpp", "const engine::FormImage* image", "an extra form's own picture, for one call"},
    {"src/game/interpolation.hpp", "const engine::DrawItem* item", "a trace's pointer into the host's own blended list"},
};

// ---------------------------------------------------------------------------
// The names the rules know
// ---------------------------------------------------------------------------
// Types that own heap memory (`auto` hides whether it does), the repo's own
// that have been a static somewhere included.
const Names kOwners{"vector", "map", "set", "unordered_map", "unordered_set", "multimap", "multiset", "unordered_multimap", "deque", "list",
                    "forward_list", "queue", "priority_queue", "stack", "string", "u16string", "u32string", "wstring", "function",
                    "unique_ptr", "shared_ptr", "any", "path", "stringstream", "ostringstream", "auto", "Resampler", "Lua4Value", "Node",
                    "SessionValueTables", "Packet", "GeometryData", "RenderState"};
const Names kHostAllocators{"HostAlloc", "HostScratchAlloc", "CollisionScratch"}; // (CollisionScratch: collision.hpp's alias)
const Names kHostScopes{"DW4_HOST_HEAP_SCOPE", "DW4_ON_HOST_HEAP"};
const Names kHostScope{"DW4_HOST_HEAP_SCOPE"};
// Words of a namespace's declaration that is no variable of its own, or one
// that never grows (`static` and `thread_local` are looked at by themselves).
const Names kNoVariable{"static", "thread_local", "extern", "using", "typedef", "namespace", "template", "class", "struct", "union", "enum",
                        "friend", "static_assert", "concept", "operator", "const", "constexpr"};
// The calls that may make a new element of a container (besides `[]` and an assignment).
const Names kGrowing{"insert", "emplace", "emplace_hint", "try_emplace", "insert_or_assign", "push_back", "emplace_back", "push_front",
                     "emplace_front", "push", "assign", "append", "resize", "merge", "swap"};
const Names kWriteScope{"DW4_ENGINE_WRITE"};
// The engine's flags for the host.
const Names kRaised{"title_game_start", "common_rebuilt", "callshop_refused", "traversal_ns", "traversal_count"};
// The engine's references to its own state, and their members that only read.
const Names kReferences{"cheats", "flags", "counters", "messenger"};
const Names kReading{"find", "begin", "end", "cbegin", "cend", "size", "empty", "contains", "at", "count", "lower_bound", "upper_bound",
                     "equal_range", "rows", "stale_bool", "message_objects", "between_steps", "enemy_shuffle", "zone_shuffle", "original"};
// Functions of the game that take such a reference as const.
const Names kReaders{"randomizer_from_cheats"};
// Objects of the engine (besides every *Manager and every engine::X).
const Names kObjects{"Node", "ModelRam", "ActionRam", "Ram", "GameSystem", "GeometryData", "Attribute", "IgbDocument", "FontImage",
                     "DrawItem", "CollisionWorld", "StageSnapshot", "MessengerRow"};
const Names kKeys{"AddressKey", "AddressMark"};
const Names kCasts{"static_cast", "reinterpret_cast", "const_cast", "bit_cast"};
const Names kAssignments{"=", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<=", ">>="};

// ---------------------------------------------------------------------------
// A source as tokens
// ---------------------------------------------------------------------------
struct Token {
    enum class Kind : unsigned char { none, name, number, text, mark };
    std::string_view text;
    int line = 0;
    Kind kind = Kind::none;
};
enum class Brace : unsigned char { space, type, code };

class Source {
public:
    Source(std::string name, std::string text) : name_(std::move(name)), text_(std::move(text)) {
        std::erase(text_, '\r');
        lex();
        nest();
    }
    Source(const Source&) = delete;
    Source& operator=(const Source&) = delete;

    const std::string& name() const { return name_; }
    int size() const { return int(tokens_.size()); }
    // (Out of range: an empty token, so the rules look around freely.)
    const Token& operator[](int i) const {
        static const Token none;
        return i >= 0 && i < size() ? tokens_[std::size_t(i)] : none;
    }
    bool is(int i, std::string_view mark) const { return (*this)[i].kind == Token::Kind::mark && (*this)[i].text == mark; }
    bool named(int i) const { return (*this)[i].kind == Token::Kind::name; }
    // The partner of a bracket; the innermost bracket / brace around a token (-1: none).
    int partner(int i) const { return partner_[std::size_t(i)]; }
    int around(int i) const { return around_[std::size_t(i)]; }
    int brace(int i) const {
        do i = around(i);
        while (i >= 0 && !is(i, "{"));
        return i;
    }
    Brace kind(int brace) const { return kinds_[std::size_t(brace)]; }
    bool in_code(int i) const {
        for (int b = brace(i); b >= 0; b = brace(b))
            if (kind(b) == Brace::code) return true;
        return false;
    }
    // The end of the statement token `i` stands in: its `;` or the bracket
    // that closes around it.
    int statement_end(int i) const {
        for (; i < size(); ++i) {
            if (opens(i)) i = partner(i);
            else if (is(i, ";") || closes(i)) return i;
        }
        return i;
    }
    bool opens(int i) const { return is(i, "(") || is(i, "[") || is(i, "{"); }
    bool closes(int i) const { return is(i, ")") || is(i, "]") || is(i, "}"); }
    // One of `names` stands before token `i` in a block that is still open
    // there (a scope object of that macro is alive).
    bool scope_open(int i, const Names& names) const {
        int before = i;
        for (int b = brace(i);; b = brace(b)) {
            for (int k = b + 1; k < before; ++k) {
                if ((is(k, "{") || is(k, "(")) && partner(k) < before) k = partner(k);
                else if (names.contains((*this)[k].text)) return true;
            }
            if (b < 0) return false;
            before = b;
        }
    }
    std::string line_of(int i) const {
        std::size_t at = 0;
        for (int n = 1; n < (*this)[i].line; ++n) at = text_.find('\n', at) + 1;
        const auto end = std::min(text_.find('\n', at), text_.size());
        const auto first = std::min(text_.find_first_not_of(" \t", at), end);
        return text_.substr(first, end - first);
    }
    // The line where the brackets stop matching (0: they match).
    int broken() const { return broken_; }

private:
    void lex() {
        // (The longest first. `>>` stays two marks: it closes two template lists.)
        static constexpr std::string_view kMarks[]{"<=>", "<<=", ">>=", "...", "->*", "==", "!=", "<=", ">=", "->", "::", "++", "--",
                                                   "&&",  "||",  "+=",  "-=",  "*=",  "/=", "%=", "&=", "|=", "^=", "<<", ".*"};
        const std::string_view x = text_;
        std::size_t i = 0;
        int line = 1;
        bool fresh = true; // nothing but blanks on this line so far
        const auto at = [&](std::size_t k) { return k < x.size() ? x[k] : '\0'; };
        const auto word = [&](std::size_t k) { return k < x.size() && (std::isalnum(static_cast<unsigned char>(x[k])) || x[k] == '_'); };
        const auto digit = [&](std::size_t k) { return k < x.size() && std::isdigit(static_cast<unsigned char>(x[k])); };
        const auto add = [&](std::size_t from, std::size_t to, Token::Kind kind) { tokens_.push_back({x.substr(from, to - from), line, kind}); };
        const auto pass = [&](std::size_t to) { // to `to`, counting the lines
            to = std::min(to, x.size());
            line += int(std::count(x.begin() + std::ptrdiff_t(i), x.begin() + std::ptrdiff_t(to), '\n'));
            i = to;
        };
        const auto comment = [&] {
            if (at(i) != '/') return false;
            if (at(i + 1) == '*') {
                const auto end = x.find("*/", i + 2);
                pass(end == x.npos ? x.size() : end + 2);
                return true;
            }
            if (at(i + 1) != '/') return false;
            auto end = i;
            while (end < x.size() && x[end] != '\n') end += x[end] == '\\' ? 2 : 1;
            pass(end);
            return true;
        };
        while (i < x.size()) {
            const char c = x[i];
            if (c == '\n') {
                ++line;
                ++i;
                fresh = true;
            } else if (std::isspace(static_cast<unsigned char>(c))) {
                ++i;
            } else if (comment()) {
            } else if (c == '#' && fresh) {
                while (i < x.size() && x[i] != '\n')
                    if (!comment()) pass(i + (x[i] == '\\' ? 2 : 1));
            } else {
                fresh = false;
                auto end = i;
                if (std::isdigit(static_cast<unsigned char>(c)) || (c == '.' && digit(i + 1))) {
                    while (word(end) || at(end) == '.' || (at(end) == '\'' && word(end + 1))) ++end;
                    add(i, end, Token::Kind::number);
                    i = end;
                } else if (word(i)) {
                    while (word(end)) ++end;
                    const auto name = x.substr(i, end - i);
                    if (at(end) == '"' && (name == "R" || name == "LR" || name == "uR" || name == "UR" || name == "u8R")) {
                        const auto open = std::min(x.find('(', end), x.size());
                        const std::string close = ")" + std::string(x.substr(end + 1, open - end - 1)) + "\"";
                        add(i, i, Token::Kind::text);
                        const auto found = x.find(close, open);
                        pass(found == x.npos ? x.size() : found + close.size());
                    } else if ((at(end) == '"' || at(end) == '\'') && (name == "L" || name == "u" || name == "U" || name == "u8")) {
                        i = end; // (a text's prefix)
                    } else {
                        add(i, end, Token::Kind::name);
                        i = end;
                    }
                } else if (c == '"' || c == '\'') {
                    ++end;
                    while (end < x.size() && x[end] != c && x[end] != '\n') end += x[end] == '\\' ? 2 : 1;
                    add(i, i, Token::Kind::text);
                    pass(at(end) == c ? end + 1 : end);
                } else {
                    const auto mark = std::find_if(std::begin(kMarks), std::end(kMarks), [&](std::string_view m) { return x.substr(i, m.size()) == m; });
                    end = i + (mark == std::end(kMarks) ? 1 : mark->size());
                    add(i, end, Token::Kind::mark);
                    i = end;
                }
            }
        }
    }

    void nest() {
        partner_.assign(tokens_.size(), -1);
        around_.assign(tokens_.size(), -1);
        kinds_.assign(tokens_.size(), Brace::code);
        std::vector<int> open;
        for (int i = 0; i < size(); ++i) {
            if (closes(i)) {
                const std::string_view want = is(i, ")") ? "(" : is(i, "]") ? "[" : "{";
                if (open.empty() || !is(open.back(), want)) {
                    broken_ = (*this)[i].line;
                    return;
                }
                partner_[std::size_t(i)] = open.back();
                partner_[std::size_t(open.back())] = i;
                open.pop_back();
            }
            around_[std::size_t(i)] = open.empty() ? -1 : open.back();
            if (opens(i)) open.push_back(i);
        }
        if (!open.empty()) {
            broken_ = (*this)[open.back()].line;
            return;
        }
        for (int i = 0; i < size(); ++i)
            if (is(i, "{")) kinds_[std::size_t(i)] = classify(i);
    }

    // What a brace opens, by the words of its statement before it.
    Brace classify(int brace) const {
        if (around(brace) >= 0 && !is(around(brace), "{")) return Brace::code; // (an argument, a lambda)
        std::vector<int> words;
        bool call = false;
        for (int i = brace - 1; i >= 0 && !is(i, ";") && !is(i, "{") && !is(i, "}"); --i) {
            if (is(i, ")") || is(i, "]")) {
                i = partner(i);
                if (is(i, "(") && (*this)[i - 1].text != "alignas" && (*this)[i - 1].text != "__declspec") call = true;
            } else {
                words.push_back(i);
            }
        }
        std::reverse(words.begin(), words.end());
        bool type = false, value = false;
        for (std::size_t w = 0; w < words.size(); ++w) {
            if ((*this)[words[w]].text == "template") { // (its parameters say `class` too)
                int depth = 0;
                while (++w < words.size()) {
                    if (is(words[w], "<")) ++depth;
                    if (is(words[w], ">") && --depth == 0) break;
                }
                continue;
            }
            const auto& token = (*this)[words[w]];
            if (token.text == "namespace" || (token.text == "extern" && w + 1 < words.size() && (*this)[words[w + 1]].kind == Token::Kind::text))
                return Brace::space;
            if (token.text == "class" || token.text == "struct" || token.text == "union" || token.text == "enum") type = true;
            if (is(words[w], "=")) value = true;
        }
        return type && !call && !value ? Brace::type : Brace::code;
    }

    std::string name_, text_;
    std::vector<Token> tokens_;
    std::vector<int> partner_, around_;
    std::vector<Brace> kinds_;
    int broken_ = 0;
};

// ---------------------------------------------------------------------------
// The rules: what each finds in one source
// ---------------------------------------------------------------------------
struct Finding {
    int token;
    std::string what;
};
using Findings = std::vector<Finding>;

bool holds(const Source& s, int from, int to, const Names& names) {
    for (int i = from; i < to; ++i)
        if (names.contains(s[i].text)) return true;
    return false;
}

// A declaration of a namespace begins at token `i`.
bool begins_in_namespace(const Source& s, int i) {
    const int b = s.around(i);
    if (b >= 0 && (!s.is(b, "{") || s.kind(b) != Brace::space)) return false;
    return (i == 0 || s.is(i - 1, ";") || s.is(i - 1, "{") || s.is(i - 1, "}")) && (s.named(i) || s.is(i, "::") || s.is(i, "["));
}
// A type that owns memory stands in the template list of another one (a
// pointer to it owns nothing).
bool owner_within_owner(const Source& s, int from, int to) {
    int angle = 0, outer = -1; // (the depth the outer one stands at)
    for (int i = from; i < to; ++i) {
        if (s.is(i, "<")) ++angle;
        else if (s.is(i, ">")) {
            if (--angle <= outer) outer = -1;
        } else if (kOwners.contains(s[i].text) && !s.is(i + 1, "*")) {
            if (outer >= 0 && angle > outer) return true;
            if (outer < 0) outer = angle;
        }
    }
    return false;
}
// The host heap is open at token `i`: under a scope, or in DW4_ON_HOST_HEAP(...).
bool on_host_heap(const Source& s, int i) {
    for (int b = s.around(i); b >= 0 && s.is(b, "("); b = s.around(b))
        if (s[b - 1].text == "DW4_ON_HOST_HEAP") return true;
    return s.scope_open(i, kHostScope);
}

// (a) `seen`, if given, counts the statics that own memory.
Findings owning_statics(const Source& s, int* seen = nullptr) {
    Findings found;
    for (int i = 0; i < s.size(); ++i) {
        const bool keyword = s[i].text == "static" || s[i].text == "thread_local";
        if (keyword ? s[i - 1].text == "static" || s[i - 1].text == "thread_local" : !begins_in_namespace(s, i)) continue;
        // The declaration up to its value, its `;` or a parenthesis.
        int end = keyword ? i + 1 : i, angle = 0, name = -1;
        bool pointer = false, other = false;
        for (; end < s.size(); ++end) {
            other = other || (angle <= 0 && kNoVariable.contains(s[end].text));
            if (s.is(end, "<")) ++angle;
            else if (s.is(end, ">")) --angle;
            else if (s.is(end, "[") || (angle > 0 && s.opens(end))) end = s.partner(end);
            else if (angle <= 0 && (s.is(end, "(") || s.is(end, "{") || s.is(end, "=") || s.is(end, ";"))) break;
            else if (angle <= 0 && s.is(end, "*")) pointer = true;
            else if (s.named(end)) name = end;
        }
        if (pointer || (other && !keyword) || !holds(s, i, end, kOwners)) continue;
        if (s.is(end, "(") && !s.in_code(i)) continue; // (a function)
        if (seen) ++*seen;
        if (holds(s, i, end, kHostAllocators)) {
            if (!owner_within_owner(s, i, end)) continue;
            const int block = s.brace(i), last = block < 0 ? s.size() : s.partner(block);
            for (int k = end; k < last; ++k) {
                if (s[k].text != s[name].text || s.is(k - 1, ".") || s.is(k - 1, "->") || s.is(k - 1, "::")) continue;
                const bool grows = s.is(k + 1, "[") || s.is(k + 1, "=") || s.is(k + 1, "+=") || (s.is(k + 1, ".") && kGrowing.contains(s[k + 2].text));
                if (grows && !on_host_heap(s, k))
                    found.push_back({k, "the elements of the static '" + std::string(s[name].text) + "' own memory its allocator does not reach: add them on the host heap"});
            }
            continue;
        }
        if (holds(s, end, s.statement_end(end), kHostScopes) || s.scope_open(i, kHostScope)) continue;
        found.push_back({i, "the static '" + std::string(s[name].text) + "' owns memory that may come from the arena"});
    }
    return found;
}

// The expression around a member's name: `x.y().name(...)[...].z`.
int expression_begin(const Source& s, int i) {
    while (s.is(i - 1, ".") || s.is(i - 1, "->") || s.is(i - 1, "::")) {
        i -= 2;
        while (s.is(i, ")") || s.is(i, "]")) i = s.partner(i) - 1;
        if (!s.named(i)) return i + 1;
    }
    return i;
}
int expression_end(const Source& s, int i) {
    for (++i; i < s.size();) {
        if (s.is(i, "(") || s.is(i, "[")) i = s.partner(i) + 1;
        else if (s.is(i, ".") || s.is(i, "->") || s.is(i, "::") || s.is(i, ".*") || s.is(i, "->*")) i += 2;
        else break;
    }
    return i;
}
bool assigned(const Source& s, int begin, int end) {
    if (s[end].kind == Token::Kind::mark && (kAssignments.contains(s[end].text) || s.is(end, "++") || s.is(end, "--"))) return true;
    return s.is(begin - 1, "++") || s.is(begin - 1, "--");
}

// (b)
Findings raised_flag_writes(const Source& s) {
    Findings found;
    for (int i = 0; i < s.size(); ++i)
        if (kRaised.contains(s[i].text) && (s.is(i - 1, ".") || s.is(i - 1, "->")) && assigned(s, expression_begin(s, i), expression_end(s, i)))
            found.push_back({i, "the game writes the engine's flag " + std::string(s[i].text)});
    return found;
}

// `engine`, `engine_`, `e()`, `engine_()` ...: the expression that ends at `i`.
bool names_engine(const Source& s, int i) {
    if (s.is(i, ")")) i = s.partner(i) - 1;
    const auto name = s[i].text;
    return s.named(i) && (name == "engine" || name == "engine_" || name == "e" || name.ends_with("_engine"));
}
// The declaration that ends at `i` says `const`.
bool declared_const(const Source& s, int i) {
    for (; i >= 0 && !s.is(i, ";") && !s.is(i, "{") && !s.is(i, "}") && !s.is(i, "("); --i) {
        if (s.is(i, ")") || s.is(i, "]")) i = s.partner(i);
        else if (s[i].text == "const") return true;
    }
    return false;
}
// How a use of a reference of the engine (from `begin` to before `end`, its
// name at `i`) may change the engine; empty: it only reads.
std::string change(const Source& s, int i, int begin, int end) {
    if (assigned(s, begin, end)) return "assigned";
    const int after = i + 3; // behind `name()`
    if ((s.is(after, ".") || s.is(after, "->")) && s.is(after + 2, "(") && !kReading.contains(s[after + 1].text))
        return "changed by " + std::string(s[after + 1].text) + "()";
    if (end != after) return {};
    // The reference itself goes somewhere.
    const int before = begin - 1;
    if (s.is(before, "&") && (s.is(before - 1, "=") || s.is(before - 1, "(") || s.is(before - 1, ",") || s[before - 1].text == "return"))
        return "its address is taken";
    if (s[before].text == "return") return "returned";
    if (s.is(before, "=") && s.named(before - 1) && s.is(before - 2, "&") && !declared_const(s, before - 1)) return "bound to a reference";
    const int around = s.around(i);
    if (around < 0 || !s.is(around, "(")) return {};
    const auto function = s[around - 1].text;
    if (s.is(before, ":") && function == "for") {
        for (int k = around + 1; k < before; ++k)
            if (s.is(k, "&") && !declared_const(s, before - 1)) return "walked by reference";
        return {};
    }
    if ((s.is(before, "(") || s.is(before, ",")) && (s.is(end, ",") || s.is(end, ")")) && s.named(around - 1) && !kReaders.contains(function))
        return "passed to " + std::string(function) + "()";
    return {};
}
// (c) `seen`, if given, counts the changes, those under a scope included.
Findings unscoped_writes(const Source& s, int* seen = nullptr) {
    Findings found;
    for (int i = 0; i < s.size(); ++i) {
        if (!kReferences.contains(s[i].text) || !(s.is(i - 1, ".") || s.is(i - 1, "->")) || !s.is(i + 1, "(") || !s.is(i + 2, ")")) continue;
        if (!names_engine(s, i - 2)) continue;
        const auto how = change(s, i, expression_begin(s, i), expression_end(s, i));
        if (how.empty()) continue;
        if (seen) ++*seen;
        if (!s.scope_open(i, kWriteScope)) found.push_back({i, std::string(s[i].text) + "() " + how + " without an open DW4_ENGINE_WRITE"});
    }
    return found;
}

// (d) The type before a `*`: an object of the engine, or a pointer to anything.
bool engine_pointer(const Source& s, int star) {
    int type = star - 1;
    bool constant = s[type].text == "const";
    if (constant) --type;
    if (!s.named(type)) return false;
    int first = type;
    while (s.is(first - 1, "::") && s.named(first - 2)) first -= 2;
    constant = constant || s[first - 1].text == "const";
    const auto name = s[type].text;
    if (name == "void") return constant; // (`void*`: the system's handles)
    if (kObjects.contains(name) || name.ends_with("Manager")) return true;
    if (name == "Engine") return false; // (the object keeps its address)
    for (int k = first; k < type; k += 2)
        if (s[k].text == "engine") return true;
    return false;
}
Findings kept_pointers(const Source& s) {
    Findings found;
    for (int b = 0; b < s.size(); ++b) {
        if (!s.is(b, "{") || s.kind(b) != Brace::type || s.in_code(b)) continue;
        const int end = s.partner(b);
        for (int i = b + 1; i < end;) {
            // One member's declaration up to its value, its body or its `;`.
            int at = i, angle = 0, pointer = -1, name = -1;
            bool function = false, alias = false;
            for (; at < end; ++at) {
                if (s.is(at, "<")) ++angle;
                else if (s.is(at, ">")) --angle;
                else if (s.is(at, "(") || s.is(at, "[")) {
                    if (s.is(at, "(") && angle <= 0) function = true;
                    at = s.partner(at); // (a pointer among a callable's parameters is not kept)
                } else if (angle <= 0 && (s.is(at, ";") || s.is(at, "{") || s.is(at, "="))) break;
                else if (s.is(at, "*") && pointer < 0 && engine_pointer(s, at)) pointer = at;
                else if (s.named(at) && angle <= 0) {
                    name = at;
                    alias = alias || s[at].text == "using" || s[at].text == "typedef" || s[at].text == "friend";
                }
            }
            if (pointer >= 0 && !function && !alias) found.push_back({pointer, "the member '" + std::string(s[name].text) + "' keeps a pointer to the engine"});
            if (at < end && s.is(at, "{")) at = s.partner(at) + 1;
            else at = s.statement_end(at) + 1;
            i = std::max(at, i + 1);
        }
    }
    return found;
}
// (d) `seen`, if given, counts the names declared as keys.
Findings key_casts(const Source& s, int* seen = nullptr) {
    Names keys; // the variables declared as keys here
    for (int i = 0; i < s.size(); ++i)
        if (kKeys.contains(s[i].text) && s.named(i + 1)) keys.insert(s[i + 1].text);
    if (seen) *seen += int(keys.size());
    Findings found;
    for (int i = 0; i < s.size(); ++i) {
        if (!kCasts.contains(s[i].text) || !s.is(i + 1, "<")) continue;
        int at = i + 1, angle = 0;
        do {
            if (s.is(at, "<")) ++angle;
            else if (s.is(at, ">")) --angle;
            ++at;
        } while (angle > 0 && at < s.size());
        bool key = holds(s, i, at, kKeys);
        if (s.is(at, "("))
            for (int k = at; k < s.partner(at); ++k) key = key || kKeys.contains(s[k].text) || (keys.contains(s[k].text) && s.is(k + 1, ")"));
        if (key) found.push_back({i, "an AddressKey goes through a cast"});
    }
    return found;
}

// ---------------------------------------------------------------------------
// The sources
// ---------------------------------------------------------------------------
int g_breaches = 0;

template <std::size_t N> void report(const Source& s, const Findings& findings, const Accepted (&accepted)[N]) {
    for (const auto& finding : findings) {
        const auto line = s.line_of(finding.token);
        if (std::any_of(std::begin(accepted), std::end(accepted),
                        [&](const Accepted& a) { return a.file == s.name() && line.find(a.line) != line.npos; }))
            continue;
        ++g_breaches;
        std::fprintf(stderr, "%s:%d: %s\n    %s\n", s.name().c_str(), s[finding.token].line, finding.what.c_str(), line.c_str());
    }
}
constexpr Accepted kNone[] = {{"", "", ""}};

std::vector<std::unique_ptr<Source>> read_sources(const fs::path& root, std::initializer_list<const char*> folders, bool deep) {
    std::vector<fs::path> files;
    const auto take = [&](const fs::directory_entry& entry) {
        const auto extension = entry.path().extension();
        if (entry.is_regular_file() && (extension == ".cpp" || extension == ".hpp")) files.push_back(entry.path());
    };
    for (const auto* folder : folders) {
        if (deep)
            for (const auto& entry : fs::recursive_directory_iterator(root / folder)) take(entry);
        else
            for (const auto& entry : fs::directory_iterator(root / folder)) take(entry);
    }
    std::sort(files.begin(), files.end());
    std::vector<std::unique_ptr<Source>> sources;
    for (const auto& file : files) {
        std::ifstream in(file, std::ios::binary);
        std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        auto source = std::make_unique<Source>(file.lexically_relative(root).generic_string(), std::move(text));
        if (const int line = source->broken()) {
            ++g_breaches;
            std::fprintf(stderr, "%s:%d: the brackets do not match for this test\n", source->name().c_str(), line);
            continue;
        }
        sources.push_back(std::move(source));
    }
    return sources;
}

// ---------------------------------------------------------------------------
// The self test
// ---------------------------------------------------------------------------
int g_checks = 0;
void check(bool condition, const std::string& message) {
    ++g_checks;
    if (!condition) throw std::runtime_error(message);
}
template <class Rule> void expect(Rule&& rule, std::size_t count, const char* text) {
    const Source source("text.hpp", text);
    check(!source.broken(), std::string("brackets of: ") + text);
    const Findings found = rule(source);
    check(found.size() == count, std::to_string(found.size()) + " findings, not " + std::to_string(count) + ", in: " + text);
}

void self_test() {
    {
        const Source s("s", "a /* static { */ = 1'000 + '}'; // {\r\n#define X { \\\r\n {\nb = u8\"\\\"{\" R\"x({\")x\";\nstruct S { int c{}; };");
        check(!s.broken() && s.size() == 21, "comments, texts, digits and directives are left out");
        check(s[0].line == 1 && s[2].text == "1'000" && s[4].kind == Token::Kind::text && s[6].text == "b" && s[6].line == 4, "tokens and lines");
        check(s.line_of(6).starts_with("b = u8"), "the line of a token");
        check(Source("s", "void f() { (] }").broken() == 1 && Source("s", "\n{").broken() == 2, "brackets that do not match");
    }
    {
        const Source s("s", "namespace a { template <class T> struct B : C<T> { void f() { if (x) { y; } } }; enum class E { z }; auto l = [] { w; }; }");
        int at[4]{};
        for (int i = 0; i < s.size(); ++i)
            for (int k = 0; k < 4; ++k)
                if (s[i].text == std::string_view(&"xyzw"[k], 1)) at[k] = i;
        check(s.in_code(at[0]) && s.in_code(at[1]) && !s.in_code(at[2]) && s.in_code(at[3]), "code, types and namespaces");
        check(s.kind(s.brace(at[2])) == Brace::type && s.kind(s.brace(s.brace(at[2]))) == Brace::space, "the kinds of braces");
    }
    // (a)
    const auto statics = [](const Source& s) { return owning_statics(s); };
    expect(statics, 1, "void f() { static std::vector<int> v; }");
    expect(statics, 1, "void f() { static std::map<int, int> m(1); }");
    expect(statics, 1, "void f() { static const auto t = make(); }");
    expect(statics, 1, "thread_local static std::string s;");
    expect(statics, 1, "struct A { static inline std::array<std::string, 2> names{}; };");
    expect(statics, 1, "void f() { { DW4_HOST_HEAP_SCOPE(); } static std::string s = g(); }");
    expect(statics, 0, "void f() { DW4_HOST_HEAP_SCOPE(); static std::string s = g(); }");
    expect(statics, 0, "void f() { static const std::string s = [] { DW4_HOST_HEAP_SCOPE(); return g(); }(); }");
    expect(statics, 0, "void f() { static std::vector<int, HostAlloc<int>> v; thread_local CollisionScratch<int> w; }");
    expect(statics, 0, "static std::vector<int> f(int a); struct A { static std::string name(); };");
    expect(statics, 0, "void f() { static const char* const names[] = {\"a\"}; static const std::string* p = nullptr; static int n = 0; }");
    expect(statics, 0, "// static std::string s;\nstatic_assert(true); static const std::array<std::string_view, 2> a{};");
    expect(statics, 1, "namespace { std::vector<int> v; }");
    expect(statics, 1, "namespace a { std::map<int, int> m{{1, 2}}; }");
    expect(statics, 1, "int n = 0; inline std::string s = f();");
    expect(statics, 0, "namespace a { const std::map<int, int> m{{1, 2}}; } inline const std::string s = f(); constexpr std::string_view v = \"a\";");
    expect(statics, 0, "std::vector<int, HostAlloc<int>> v; extern std::string s; const std::string* p = nullptr; std::string* q = nullptr;");
    expect(statics, 0, "std::string A::f(int a) { return {}; } A& A::operator=(const std::string& a) { x; } using S = std::vector<int>;");
    expect(statics, 0, "A::A(int a) : b_{a}, c_(a) { x = 1; } std::vector<int> f(); template <class T> std::vector<T> h();");
    expect(statics, 0, "void f() { std::string s; g([] { std::string t; }); } struct C { std::string s; void h() { std::string u; } };");
    expect(statics, 2, "void f() { static std::map<int, std::string, L, HostAlloc<int>> m; m[1] = s; if (m.find(1) == m.end()) m.emplace(1, s); }");
    expect(statics, 1, "void f() { static std::set<std::string, L, HostAlloc<std::string>> m; { DW4_HOST_HEAP_SCOPE(); } m.insert(s); }");
    expect(statics, 0, "void f() { static std::map<int, std::string, L, HostAlloc<int>> m; DW4_ON_HOST_HEAP(if (!m.insert(s).second) return) }");
    expect(statics, 0, "void f() { static std::map<int, std::string, L, HostAlloc<int>> m; { DW4_HOST_HEAP_SCOPE(); m[1] = s; } return m.at(1); }");
    expect(statics, 0, "void f() { static std::vector<const Node*, HostAlloc<const Node*>> v; v.push_back(n); }");
    expect(statics, 0, "void f() { static std::array<std::vector<int, HostAlloc<int>>, 2> a; a[0].push_back(1); }");
    // (b)
    expect(raised_flag_writes, 1, "void f() { engine.title_game_start = false; }");
    expect(raised_flag_writes, 1, "void f() { e().traversal_ns[0] += 1; }");
    expect(raised_flag_writes, 1, "void f() { ++engine_->callshop_refused; }");
    expect(raised_flag_writes, 0, "void f() { if (engine.common_rebuilt == true || !engine.title_game_start) n = engine.callshop_refused; }");
    // (c)
    const auto writes = [](const Source& s) { return unscoped_writes(s); };
    expect(writes, 1, "void f() { engine.cheats().god = true; }");
    expect(writes, 1, "void f() { engine.cheats() = cheats; }");
    expect(writes, 1, "void f() { ++engine.counters()[1]; }");
    expect(writes, 1, "void f() { engine_().flags()[n] |= 1; }");
    expect(writes, 1, "void f() { e().flags().erase(3); }");
    expect(writes, 1, "void f() { apply(settings, engine.cheats()); }");
    expect(writes, 2, "void f() { const Messenger::PortOnly q(engine.messenger()); engine.messenger().send(engine, \"A\"); }");
    expect(writes, 1, "void f() { auto& cheats = engine.cheats(); }");
    expect(writes, 1, "void f() { auto* cheats = &engine.cheats(); }");
    expect(writes, 1, "void f() { for (auto& [flag, value] : engine.flags()) value = 0; }");
    expect(writes, 1, "auto f = [&]() -> Cheats& { return engine.cheats(); };");
    expect(writes, 0, "void f() { DW4_ENGINE_WRITE(engine); engine.cheats().god = true; if (a) { ++engine.counters()[1]; } }");
    expect(writes, 1, "void f() { if (a) { DW4_ENGINE_WRITE(engine); } engine.cheats().god = true; }");
    expect(writes, 1, "void f() { g([&] { DW4_ENGINE_WRITE(engine); }); engine.cheats().god = true; }");
    expect(writes, 0, "void f() { const auto& c = engine.cheats(); auto d = engine.cheats(); bool g = engine.cheats().god; v.flags = engine.flags(); }");
    expect(writes, 0, "void f() { for (const auto& [flag, value] : engine.flags()) if (value) g(flag); }");
    expect(writes, 0, "void f() { if (engine.flags().find(3) != engine.flags().end() && engine.messenger().count(\"A\") == 1) g(); }");
    expect(writes, 0, "void f() { options.flags().clear(); f1.cheats().god = true; g(randomizer_from_cheats(engine.cheats())); }");
    // (d)
    expect(kept_pointers, 1, "class A { public: void f(); private: const engine::Node* node_{}; int n; };");
    expect(kept_pointers, 1, "struct A { std::map<std::pair<const void*, int>, int> seen_; };");
    expect(kept_pointers, 2, "struct A { engine::SoundManager* sound = nullptr; struct B { IgbDocument const* document; } b; };");
    expect(kept_pointers, 1, "struct A { const engine::ModelCtrlManager::ModelRam* model{}; };");
    expect(kept_pointers, 0, "struct A { const engine::Node* find(const Node* n) const; std::function<int(const Node*)> look_; void* handle_{}; };");
    expect(kept_pointers, 0, "struct A { engine::Engine* engine_{}; AddressKey node_; using N = Node*; int f() { Node* n = g(); return h(n); } };");
    expect(kept_pointers, 0, "inline void f() { struct L { const Node* n; }; } const Node* g();");
    const auto casts = [](const Source& s) { return key_casts(s); };
    expect(casts, 1, "void f() { p = static_cast<const Node*>(AddressKey(q)); }");
    expect(casts, 1, "AddressKey key_; void f() { n = std::bit_cast<std::uintptr_t>(key_); }");
    expect(casts, 0, "AddressKey key_; void f() { n = static_cast<int>(size); key_ = AddressKey(static_cast<const void*>(p)); }");
}
} // namespace

int main() {
    try {
        self_test();
        const fs::path root = DW4_SOURCE_DIR;
        int statics = 0, writes = 0, keys = 0;
        std::size_t files = 0;
        // (a) the engine and the core library.
        for (const auto& sources : {read_sources(root, {"src/engine", "src/i18n", "include/dw4"}, true), read_sources(root, {"src"}, false)}) {
            files += sources.size();
            for (const auto& source : sources) report(*source, owning_statics(*source, &statics), kStatics);
        }
        check(files > 100 && statics > 10, "the engine's sources were read (" + std::to_string(files) + " files, " + std::to_string(statics) + " statics)");
        // (b) to (d) the game.
        const auto game = read_sources(root, {"src/game"}, true);
        for (const auto& source : game) {
            report(*source, raised_flag_writes(*source), kNone);
            report(*source, unscoped_writes(*source, &writes), kWrites);
            if (source->name().ends_with(".hpp")) report(*source, kept_pointers(*source), kPointers);
            if (!source->name().ends_with("/address_key.hpp")) report(*source, key_casts(*source, &keys), kNone);
        }
        check(game.size() > 150 && writes > 10 && keys > 5, "the game's sources were read (" + std::to_string(game.size()) + " files, " +
                                                                std::to_string(writes) + " writes, " + std::to_string(keys) + " keys)");
        if (g_breaches) {
            std::fprintf(stderr, "rollback contract: %d breaches (docs/ROLLBACK_D1.md)\n", g_breaches);
            return 1;
        }
        std::printf("rollback contract holds (%d self checks; %zu engine and %zu game files, %d statics, %d writes)\n", g_checks, files, game.size(),
                    statics, writes);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "rollback contract tests failed: %s\n", error.what());
        return 1;
    }
    return 0;
}
