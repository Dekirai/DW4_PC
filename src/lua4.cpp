#include "dw4/lua4.hpp"
#include "dw4/sim_math.hpp"

#include <cstring>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <charconv>
#include <cmath>
#include <limits>
#include <optional>
#include <map>
#include <string_view>
#include <unordered_set>
#include <utility>

namespace dw4 {
namespace {
// Independently implemented from the Lua 4.0.1 format and VM specifications.
// Primary references and intentional unsupported behavior are in docs/LUA4.md.
constexpr std::size_t max_value_string = 1024u * 1024u;
constexpr std::size_t max_prototype_stack = 250;
constexpr std::size_t fields_per_flush = 62; // Lua 4.0.1: min(64, MAXSTACK / 4).
constexpr std::uint32_t signed_bias = 33554431;
// Lua stack reserves of the GameCube build, in slots: luaD_checkstack
// (80278088) lends EXTRA_STACK = 40 (+0x280 at 0x802780DC) after a first
// overflow; luaV_execute (802834F8) checks maxstacksize + 8 on entry
// (0x80283540); callCclosure (80278340) checks nupvalues + LUA_MINSTACK 20.
constexpr std::size_t extra_stack = 40, frame_reserve = 8, c_reserve = 20;
constexpr std::array<std::string_view, 49> op_names{
    "END", "RETURN", "CALL", "TAILCALL", "PUSHNIL", "POP", "PUSHINT", "PUSHSTRING",
    "PUSHNUM", "PUSHNEGNUM", "PUSHUPVALUE", "GETLOCAL", "GETGLOBAL", "GETTABLE",
    "GETDOTTED", "GETINDEXED", "PUSHSELF", "CREATETABLE", "SETLOCAL", "SETGLOBAL",
    "SETTABLE", "SETLIST", "SETMAP", "ADD", "ADDI", "SUB", "MULT", "DIV", "POW",
    "CONCAT", "MINUS", "NOT", "JMPNE", "JMPEQ", "JMPLT", "JMPLE", "JMPGT", "JMPGE",
    "JMPT", "JMPF", "JMPONT", "JMPONF", "JMP", "PUSHNILJMP", "FORPREP", "FORLOOP",
    "LFORPREP", "LFORLOOP", "CLOSURE"};
[[noreturn]] void fail(const std::string& reason) { throw Lua4Error("Lua 4: " + reason); }
// Errors of a running script are Lua errors (lua_error 8027894C ->
// luaD_breakrun 8027898C with LUA_ERRRUN): they first call the script's
// _ERRORMESSAGE, then end the invocation at its protected call. A break
// without a message (luaD_breakrun with LUA_ERRMEM or LUA_ERRERR) skips
// _ERRORMESSAGE.
class Lua4Break : public Lua4Error { public: using Lua4Error::Lua4Error; };
// Host-side or API faults (a callback exception or malformed result, an
// abandoned invocation, a broken invariant): not script errors of the
// original, they stop the VM for good.
class Lua4Fault : public Lua4Error { public: using Lua4Error::Lua4Error; };
[[noreturn]] void fault(const std::string& reason) { throw Lua4Fault("Lua 4: " + reason); }
std::string error_text(std::string_view diagnostic) {
    constexpr std::string_view prefix = "Lua 4: ";
    if (diagnostic.starts_with(prefix)) diagnostic.remove_prefix(prefix.size());
    return std::string(diagnostic.substr(0, max_value_string));
}
void limit(std::size_t value, std::size_t ceiling, std::string_view name) {
    if (!value || value > ceiling) fail(std::string(name) + " limit is outside the supported range");
}
void charge(std::size_t& remaining, std::size_t amount, std::string_view name) {
    if (amount > remaining) fail(std::string(name) + " budget exhausted");
    remaining -= amount;
}
std::string safe_label(std::string_view value) {
    if (value.size() > 4096) fail("source label exceeds 4096 bytes");
    std::string result;
    for (const unsigned char c : value) result += (c >= 32 && c < 127) ? static_cast<char>(c) : '?';
    return result;
}
struct Proto {
    std::string path;
    std::size_t parameters{}, stack{};
    bool vararg{};
    std::vector<std::shared_ptr<const std::string>> strings;
    std::vector<double> numbers;
    std::vector<std::shared_ptr<const Proto>> children;
    std::vector<std::uint32_t> code;
    std::size_t upvalues{};
};
// The collector's count of a loaded program (retained_bytes, the Lua 4.0.1
// nblocks model's share of the chunk) in fixed sizes, the same on every
// platform: the members' heap estimates, their collections and so their tick
// states (STATEHASH) must agree between a PC and an Android device. The
// sizes are those of the MSVC x64 build, which counted with sizeof until
// round det51 (libc++'s std::string is 24 bytes, MSVC's 32: an Android
// device counted 8 bytes less per prototype, and every STATEHASH of a mixed
// instance differed in the Lua section while the game itself agreed).
constexpr std::size_t kProtoBytes = 160;         // sizeof(Proto) on MSVC x64
constexpr std::size_t kSharedPointerBytes = 16;  // sizeof(std::shared_ptr<T>)
constexpr std::size_t kNumberBytes = 8, kInstructionBytes = 4;
#if defined(_MSC_VER) && defined(_WIN64)
static_assert(sizeof(Proto) == kProtoBytes, "the collector's prototype size is the MSVC x64 build's sizeof(Proto)");
#endif
static_assert(sizeof(std::shared_ptr<const Proto>) == kSharedPointerBytes && sizeof(double) == kNumberBytes &&
              sizeof(std::uint32_t) == kInstructionBytes);
struct Reader {
    std::span<const std::uint8_t> bytes;
    Lua4ReadLimits limits;
    Lua4ProgramInfo info;
    std::size_t at{}, strings_remaining{}, code_remaining{}, functions_remaining{};
    std::size_t records_remaining = 1048576;
    std::size_t retained_bytes{};
    std::size_t allocation_remaining = 64u * 1024u * 1024u;
    bool little{};
    std::span<const std::uint8_t> take(std::size_t count) {
        if (count > bytes.size() - at) fail("truncated chunk at byte " + std::to_string(at));
        const auto result = bytes.subspan(at, count); at += count; return result;
    }
    std::uint8_t byte() { return take(1)[0]; }
    std::uint32_t word() {
        const auto data = take(4); std::uint32_t value{};
        for (std::size_t i = 0; i < 4; ++i) value |= std::uint32_t(data[i]) << (8 * (little ? i : 3 - i));
        return value;
    }
    double number() {
        const auto data = take(8); std::uint64_t value{};
        for (std::size_t i = 0; i < 8; ++i) value |= std::uint64_t(data[i]) << (8 * (little ? i : 7 - i));
        const auto result = std::bit_cast<double>(value);
        if (!std::isfinite(result)) fail("non-finite binary number");
        return result;
    }
    std::size_t count(std::size_t maximum, std::string_view name) {
        const auto value = word();
        if (value > maximum) fail(std::string(name) + " count exceeds its limit");
        charge(records_remaining, value, "chunk record work"); return value;
    }
    std::shared_ptr<const std::string> string(bool required = false) {
        const auto length = word();
        if (!length) {
            if (required) fail("null string constant");
            return {};
        }
        if (length > max_value_string + 1) fail("chunk string exceeds 1 MiB");
        charge(strings_remaining, length, "serialized chunk strings");
        charge(allocation_remaining, length + 128, "chunk allocation");
        const auto data = take(length);
        if (data.back() != 0) fail("chunk string has no final NUL terminator");
        info.string_bytes += length;
        return std::make_shared<const std::string>(data.begin(), data.end() - 1);
    }
    std::shared_ptr<const Proto> function(std::size_t depth, std::string path) {
        if (depth >= limits.max_depth) fail("prototype nesting depth exceeded");
        charge(functions_remaining, 1, "prototype count"); ++info.functions;
        charge(allocation_remaining, kProtoBytes + path.size() + 128, "chunk allocation");
        auto result = std::make_shared<Proto>(); result->path = std::move(path);
        retained_bytes += kProtoBytes + result->path.size() + 64;
        static_cast<void>(string()); // Embedded source is debug metadata only.
        static_cast<void>(word()); // Definition line.
        result->parameters = word();
        const auto vararg = byte(); result->stack = word();
        if (vararg > 1 || result->parameters > 100 || result->stack > max_prototype_stack ||
            result->parameters + vararg > result->stack) fail("invalid prototype parameter/vararg/stack layout");
        result->vararg = vararg != 0;
        const auto locals = count(262144, "debug local");
        charge(allocation_remaining, locals * sizeof(std::pair<std::uint32_t, std::uint32_t>), "chunk allocation");
        std::vector<std::pair<std::uint32_t, std::uint32_t>> local_ranges;
        local_ranges.reserve(locals);
        for (std::size_t i = 0; i < locals; ++i) {
            static_cast<void>(string(true));
            const auto start = word(), end = word();
            if (start > end) fail("inverted debug local range");
            local_ranges.emplace_back(start, end);
        }
        const auto lines = count(262144, "debug line");
        static_cast<void>(take(lines * 4));
        const auto strings = count(65536, "constant string");
        charge(allocation_remaining, strings * sizeof(std::shared_ptr<const std::string>), "chunk allocation");
        result->strings.reserve(strings);
        for (std::size_t i = 0; i < strings; ++i) {
            result->strings.push_back(string(true));
            retained_bytes += result->strings.back()->size() + kSharedPointerBytes + 96;
        }
        const auto numbers = count(262144, "constant number");
        charge(allocation_remaining, numbers * sizeof(double), "chunk allocation"); result->numbers.reserve(numbers);
        retained_bytes += numbers * kNumberBytes;
        for (std::size_t i = 0; i < numbers; ++i) result->numbers.push_back(number());
        const auto children = count(functions_remaining, "child prototype");
        charge(allocation_remaining, children * sizeof(std::shared_ptr<const Proto>), "chunk allocation"); result->children.reserve(children);
        retained_bytes += children * kSharedPointerBytes;
        for (std::size_t i = 0; i < children; ++i)
            result->children.push_back(function(depth + 1, result->path + "/" + std::to_string(i)));
        const auto instructions = count(code_remaining, "instruction");
        charge(code_remaining, instructions, "instruction storage"); info.instructions += instructions;
        charge(allocation_remaining, instructions * sizeof(std::uint32_t), "chunk allocation");
        retained_bytes += instructions * kInstructionBytes;
        result->code.reserve(instructions);
        for (std::size_t i = 0; i < instructions; ++i) result->code.push_back(word());
        if (result->code.empty() || result->code.back() != 0) fail("prototype must end with exact END instruction");
        for (const auto& range : local_ranges)
            if (range.second > instructions) fail("debug local range exceeds code");
        for (std::size_t pc = 0; pc < instructions; ++pc) {
            const auto raw = result->code[pc], op = raw & 63, u = raw >> 6, a = raw >> 15, b = (raw >> 6) & 511;
            if (op >= op_names.size()) fail("unknown opcode " + std::to_string(op));
            if ((op == 7 || op == 12 || op == 14 || op == 16 || op == 19) && u >= strings)
                fail("instruction string index is outside constants");
            if ((op == 8 || op == 9) && u >= numbers) fail("instruction number index is outside constants");
            if ((op == 2 || op == 3) && (a >= result->stack ||
                (op == 2 && b != 255 && b > result->stack - a)))
                fail("call target or fixed results exceed declared stack");
            if ((op == 11 || op == 15 || op == 18) && u >= result->stack) fail("local index exceeds declared stack");
            if (op == 10) {
                if (u >= 32) fail("upvalue index exceeds the supported profile");
                result->upvalues = std::max(result->upvalues, std::size_t(u + 1));
            }
            if (op == 48 && (a >= children || b > 32 || b < result->children[a]->upvalues))
                fail("closure prototype or capture count is invalid");
            if ((op >= 32 && op <= 42) || (op >= 44 && op <= 47)) {
                const auto target = static_cast<std::int64_t>(pc) + 1 + static_cast<std::int64_t>(u) - signed_bias;
                if (target < 0 || target >= static_cast<std::int64_t>(instructions)) fail("jump target is outside prototype");
            }
            if (op == 43 && pc + 2 >= instructions) fail("PUSHNILJMP target is outside prototype");
            if ((op == 4 && !u) || (op == 29 && u < 2)) fail("invalid zero/short stack operand");
        }
        return result;
    }
};
} // namespace

struct Lua4Program::Impl {
    Lua4ProgramInfo info;
    std::shared_ptr<const Proto> root;
    std::size_t retained_bytes{};
};
const Lua4ProgramInfo& Lua4Program::info() const {
    if (!impl_) fail("empty program"); return impl_->info;
}
Lua4Program read_lua4_chunk(std::span<const std::uint8_t> bytes, std::string_view label, Lua4ReadLimits limits) {
    limit(limits.max_bytes, 16u * 1024u * 1024u, "chunk byte");
    limit(limits.max_instructions, 1048576, "instruction storage");
    limit(limits.max_functions, 4096, "prototype count");
    limit(limits.max_string_bytes, 8u * 1024u * 1024u, "serialized string");
    limit(limits.max_depth, 64, "prototype depth");
    if (bytes.size() > limits.max_bytes) fail("chunk exceeds caller byte limit");
    Reader reader{bytes, limits, {safe_label(label)}, 0, limits.max_string_bytes,
        limits.max_instructions, limits.max_functions};
    const auto header = reader.take(13);
    constexpr std::array<std::uint8_t, 7> sizes{4, 4, 4, 32, 6, 9, 8};
    if (header[0] != 0x1b || header[1] != 'L' || header[2] != 'u' || header[3] != 'a' ||
        header[4] != 0x40 || header[5] > 1 || !std::equal(sizes.begin(), sizes.end(), header.begin() + 6))
        fail("unsupported binary chunk header/profile");
    reader.little = header[5] != 0;
    if (std::abs(reader.number() - 314159265.3589793) > 0.000001) fail("binary number format check failed");
    auto impl = std::make_shared<Lua4Program::Impl>();
    impl->root = reader.function(0, "main");
    if (impl->root->upvalues) fail("top-level prototype cannot require captured upvalues");
    if (reader.at != bytes.size()) fail("trailing bytes after the binary chunk");
    impl->info = std::move(reader.info);
    // Includes conservative metadata/vector overhead, not just serialized bytes.
    impl->retained_bytes = reader.retained_bytes + impl->info.label.size() + 128;
    impl->info.retained_bytes = impl->retained_bytes;
    Lua4Program result; result.impl_ = std::move(impl); return result;
}

Lua4Value Lua4Value::number(double value) {
    if (!std::isfinite(value)) fail("non-finite value");
    Lua4Value result; result.type_ = Lua4Type::Number; result.number_ = value; return result;
}
Lua4Value Lua4Value::string(std::string value) {
    if (value.size() > max_value_string) fail("value string exceeds 1 MiB");
    Lua4Value result; result.type_ = Lua4Type::String;
    result.text_ = std::make_shared<const std::string>(std::move(value)); return result;
}
Lua4Value Lua4Value::host_object(std::string name) {
    auto result = string(std::move(name)); result.type_ = Lua4Type::HostObject; return result;
}
Lua4Value Lua4Value::host_function(std::string name) {
    auto result = string(std::move(name)); result.type_ = Lua4Type::HostFunction; return result;
}
double Lua4Value::as_number() const {
    if (type_ != Lua4Type::Number) fail("value is not a number"); return number_;
}
std::string_view Lua4Value::as_string() const {
    if (type_ != Lua4Type::String) fail("value is not a string"); return *text_;
}
std::string_view Lua4Value::host_name() const {
    if (type_ != Lua4Type::HostObject && type_ != Lua4Type::HostFunction) fail("value is not a host symbol");
    return *text_;
}
std::string Lua4Value::describe() const {
    switch (type_) {
    case Lua4Type::Nil: return "nil";
    case Lua4Type::Number: {
        std::array<char, 64> buffer{};
        const auto converted = std::to_chars(buffer.data(), buffer.data() + buffer.size(), number_, std::chars_format::general, 16);
        return std::string(buffer.data(), converted.ptr);
    }
    case Lua4Type::String: return "string[" + std::to_string(text_->size()) + "]";
    case Lua4Type::Table: return "table";
    case Lua4Type::Function: return "Lua closure";
    case Lua4Type::HostObject: return "host object " + safe_label(text_->substr(0, 4096));
    case Lua4Type::HostFunction: return "host function " + safe_label(text_->substr(0, 4096));
    }
    return "invalid value";
}

struct Lua4Execution::Impl : std::enable_shared_from_this<Lua4Execution::Impl> {
    struct Call {
        Lua4Value function;
        std::vector<Lua4Value> arguments;
        Lua4Site site;
        std::uint32_t base{}, results{};
        std::uint64_t id{};
        bool tail{}, entered{};
        Lua4ResumableHostHandler handler;
        std::weak_ptr<Impl> child;
    };
    struct Frame {
        std::shared_ptr<const Lua4Program::Impl> program;
        std::shared_ptr<const Proto> proto;
        std::vector<Lua4Value> captures, stack;
        std::size_t pc{};
        std::size_t base{}; // Absolute stack slot of local 0 (the slot above the called function).
        std::optional<Call> call;
    };
    std::weak_ptr<Lua4Vm::Impl> owner;
    std::shared_ptr<const Lua4Program::Impl> program;
    std::weak_ptr<Impl> parent;
    std::uint64_t id{}, parent_call{};
    std::size_t func{}; // Absolute stack slot of the chunk's closure (or the handler function).
    std::vector<std::unique_ptr<Frame>> frames;
    Lua4RunResult result;
    bool resumable=true, initialized{}, executing{}, finished{};
    void abandon() noexcept;
    ~Impl();
};

struct Lua4Vm::Impl {
    using Execution=Lua4Execution::Impl;
    struct Key {
        Lua4Type type{};
        double number{};
        std::string text;
        std::uint64_t handle{};
        bool operator<(const Key& other) const {
            if (type != other.type) return type < other.type;
            if (type == Lua4Type::Number) return number < other.number;
            if (type == Lua4Type::String || type == Lua4Type::HostObject || type == Lua4Type::HostFunction)
                return text < other.text;
            return handle < other.handle;
        }
    };
    struct Table { std::map<Key, Lua4Value> values; };
    struct Closure {
        std::shared_ptr<const Lua4Program::Impl> program;
        std::shared_ptr<const Proto> proto;
        std::vector<Lua4Value> upvalues;
    };
    // Slots of one object kind. A freed slot is reused (last freed first) with
    // its generation advanced, so a stale handle can never reach the new object.
    template<class T> struct Arena {
        std::vector<std::unique_ptr<T>> slots;
        std::vector<std::uint32_t> generation, free;
        static std::uint32_t index(std::uint64_t handle) { return static_cast<std::uint32_t>(handle); }
        bool live(std::uint64_t handle) const {
            const auto at = index(handle);
            return at < slots.size() && slots[at] && generation[at] == static_cast<std::uint32_t>(handle >> 32);
        }
        std::uint64_t place(std::unique_ptr<T> object) {
            std::uint32_t at;
            if (!free.empty()) { at = free.back(); free.pop_back(); slots[at] = std::move(object); }
            else {
                if (slots.size() >= std::numeric_limits<std::uint32_t>::max()) fail("VM arena slot space exhausted");
                at = static_cast<std::uint32_t>(slots.size()); slots.push_back(std::move(object)); generation.push_back(0);
            }
            return std::uint64_t(generation[at]) << 32 | at;
        }
        std::size_t sweep(const std::vector<std::uint8_t>& marks) {
            std::size_t kept = 0;
            for (std::uint32_t at = 0; at < slots.size(); ++at) {
                if (!slots[at]) continue;
                if (marks[at]) { ++kept; continue; }
                slots[at].reset(); ++generation[at]; free.push_back(at);
            }
            return kept;
        }
    };
    // Lua 4.0.1 accounting (lstate.h nblocks) with the original sizes of the
    // GameCube build: lua_State 0x74 bytes plus its fixed 1024-slot stack of
    // 16-byte TObjects (lua_open 8027E9D4 is called with stack size 0 by
    // igLuaState 80272594, f_luaopen 8027E924 uses 1024); a table is a 24-byte
    // Hash with 40-byte nodes (luaH_new 8028111C, setnodevector 80281044);
    // a closure 16 + 16 per upvalue (sizeclosure); a string 21 + its length
    // (sizestring). Collections never change script results, only when
    // memory is given back, so these sizes only pace the collector.
    static constexpr std::size_t state_bytes = 0x74 + 1024 * 16;
    static constexpr std::size_t hash_bytes = 24, node_bytes = 40;
    static constexpr std::size_t closure_bytes(std::size_t upvalues) { return 16 + 16 * upvalues; }
    static constexpr std::size_t string_bytes(std::size_t length) { return 21 + length; }
    // Objects / entries one step can create before the next boundary check:
    // a table or closure (or a vararg table when a call enters), SETLIST /
    // SETMAP / vararg packing of at most a declared stack of values.
    static constexpr std::size_t object_reserve = 2, entry_reserve = 256;
    Lua4Limits limits;
    std::uint64_t identity{};
    Lua4HostHandler host;
    Lua4ResumableHostHandler resumable_host;
    std::weak_ptr<Execution> active_execution;
    Execution* callback_execution{};
    Execution::Call* callback{};
    std::uint64_t next_execution=1,next_call=1;
    std::map<std::string, Lua4Value, std::less<>> globals;
    Arena<Table> tables;
    Arena<Closure> closures;
    // Every execution handle alive, in creation order: their frames, pending
    // calls and kept results are the collector's roots besides the globals.
    std::vector<Execution*> executions;
    std::size_t nblocks = state_bytes, threshold = 2 * state_bytes, collections{};
    std::size_t objects_live{}, entries_live{}, object_trigger{}, entry_trigger{};
    std::size_t work_remaining{};
    std::size_t instructions{}, host_calls{}, depth{};
    // The one Lua stack (lstate.h): stack_last = L->stack_last as a slot
    // index (stacksize - 1, raised by EXTRA_STACK after a first overflow
    // until the protected call restores it); error_top = L->top where a
    // script error is raised (its _ERRORMESSAGE goes there); callback_top =
    // L->top inside the running host callback (a nested chunk's closure).
    std::size_t stack_last{}, stack_peak{}, error_top{}, callback_top{};
    bool stopped{}, running{};
    bool strings_by_content{}; // the collector counts a string once per content (online), else per object
    Lua4Site site;

    explicit Impl(Lua4Limits requested) : limits(requested), work_remaining(requested.max_string_work) {
        limit(limits.max_instructions, 10000000, "execution instruction");
        limit(limits.max_call_depth, 4096, "call depth");
        limit(limits.stack_size, 65536, "stack size");
        stack_last = limits.stack_size - 1;
        if (limits.api_stack_top >= stack_last) fail("API stack top limit is outside the supported range");
        limit(limits.max_heap_bytes, 128u * 1024u * 1024u, "heap byte");
        limit(limits.max_objects, 262144, "object");
        limit(limits.max_table_entries, 1048576, "table entry");
        limit(limits.max_globals, 65536, "global");
        limit(limits.max_host_calls, 65536, "host call");
        limit(limits.max_string_work, 1024u * 1024u * 1024u, "string work");
        static std::atomic<std::uint64_t> next{1}; identity = next.fetch_add(1);
        if (!identity) fail("VM identity space exhausted");
        set_count_triggers();
    }
    // Real allocations raise the live estimate; nothing is freed or checked
    // here: collections run only at boundaries where every value is rooted.
    void allocate(std::size_t bytes) { nblocks = bytes > SIZE_MAX - nblocks ? SIZE_MAX : nblocks + bytes; }
    // The per-root guards (instructions, host calls, string work) stand for
    // runaway scripts the original would just keep running: they end the
    // invocation without calling _ERRORMESSAGE, like a break.
    [[noreturn]] static void guard(const std::string& name) { throw Lua4Break("Lua 4: " + name + " budget exhausted"); }
    void work(std::size_t bytes) { if (bytes > work_remaining) guard("VM string work"); work_remaining -= bytes; }
    // luaD_checkstack (80278088): fails when stack_last - top <= n. The
    // first overflow lends the error handler EXTRA_STACK slots and raises
    // "stack overflow" (lua_error, so _ERRORMESSAGE runs); another one
    // before the protected call restored the limit breaks with LUA_ERRERR
    // and no message.
    void check_stack(std::size_t top, std::size_t n) {
        stack_peak = std::max(stack_peak, top + n);
        if (top + n < stack_last) return;
        error_top = top;
        if (stack_last > limits.stack_size - 1) throw Lua4Break("Lua 4: stack overflow while handling a stack overflow");
        stack_last += extra_stack;
        fail("stack overflow");
    }
    // A C function's stack needs (callCclosure): the igLua binding's method
    // closures (be:X, 8026BB48) carry their method as one upvalue; library
    // functions registered by name (gsub, format, floor, ...) carry none.
    static std::size_t host_upvalues(const Lua4Value& function) {
        return function.text_ && function.text_->find('.') != std::string::npos ? 1 : 0;
    }
    // The binding's tag methods are C calls too: getglobal / setglobal for
    // nil values (80270BC4: 8026C8C8 / 8026C980, no upvalue) and gettable
    // per class (8026E65C -> 8026E590: 8026D2B8 with the class as one
    // upvalue). luaV_getglobal / luaV_setglobal (80282D10 / 80282DE4) check
    // 3 slots, luaV_gettable (80282A90) 2, then the function and its
    // arguments sit above top for callCclosure.
    void tag_method_call(std::size_t top, std::size_t pushed, std::size_t upvalues) {
        check_stack(top, pushed);
        check_stack(top + pushed, upvalues + c_reserve);
    }
    void validate(const Lua4Value& value) const {
        if (value.type_ == Lua4Type::Table || value.type_ == Lua4Type::Function) {
            if (value.owner_ != identity) fail("value belongs to another VM");
            if ((value.type_ == Lua4Type::Table && !tables.live(value.handle_)) ||
                (value.type_ == Lua4Type::Function && !closures.live(value.handle_)))
                fail("invalid or collected VM-owned handle");
        }
        if (value.text_ && value.text_->size() > max_value_string) fail("oversized imported string");
        if (value.type_ == Lua4Type::Number && !std::isfinite(value.number_)) fail("non-finite imported number");
    }
    Table& table_at(const Lua4Value& value) { return *tables.slots[Arena<Table>::index(value.handle_)]; }
    Closure& closure_at(const Lua4Value& value) { return *closures.slots[Arena<Closure>::index(value.handle_)]; }
    void import(const Lua4Value& value) {
        validate(value);
        if (value.text_) allocate(string_bytes(value.text_->size()));
    }
    Key key(const Lua4Value& value, bool charged = true) {
        validate(value);
        if (value.type_ == Lua4Type::Nil) fail("nil table key");
        if (value.text_ && charged) work(value.text_->size());
        return {value.type_, value.number_, value.text_ ? *value.text_ : std::string{}, value.handle_};
    }
    Lua4Value string(std::string value) {
        if (value.size() > max_value_string) fail("computed string exceeds 1 MiB");
        allocate(string_bytes(value.size())); return Lua4Value::string(std::move(value));
    }
    void new_object() {
        if (objects_live >= limits.max_objects) fail("VM object count budget exhausted");
        ++objects_live;
    }
    Lua4Value table() {
        new_object(); allocate(hash_bytes + node_bytes);
        Lua4Value value; value.type_ = Lua4Type::Table; value.owner_ = identity;
        value.handle_ = tables.place(std::make_unique<Table>()); return value;
    }
    Lua4Value closure(std::shared_ptr<const Lua4Program::Impl> program, std::shared_ptr<const Proto> proto,
        std::vector<Lua4Value> upvalues) {
        new_object(); allocate(closure_bytes(upvalues.size()));
        Lua4Value value; value.type_ = Lua4Type::Function; value.owner_ = identity;
        value.handle_ = closures.place(std::make_unique<Closure>(Closure{std::move(program), std::move(proto), std::move(upvalues)}));
        return value;
    }
    Lua4Value table_get(const Lua4Value& value, const Lua4Value& index, bool charged = true) {
        validate(value);
        if (value.type_ != Lua4Type::Table) fail("table access needs a table, got " + value.describe());
        if (index.type_ == Lua4Type::Nil) return {};
        const auto& entries = table_at(value).values;
        const auto found = entries.find(key(index, charged)); return found == entries.end() ? Lua4Value{} : found->second;
    }
    // top: L->top during luaV_gettable, the key just below it.
    Lua4Value get(const Lua4Value& value, const Lua4Value& index, std::size_t top) {
        error_top = top;
        if (value.type_ == Lua4Type::HostObject) {
            tag_method_call(top, 2, 1); // The class's gettable method finds be:X.
            if (index.type_ != Lua4Type::String) fail("host object method key must be a string");
            if (value.text_->size() + index.text_->size() + 1 > 4096) fail("host function name exceeds 4096 bytes");
            auto name = *value.text_ + "." + *index.text_;
            allocate(string_bytes(name.size())); return Lua4Value::host_function(std::move(name));
        }
        return table_get(value, index);
    }
    void set(const Lua4Value& value, const Lua4Value& index, const Lua4Value& assigned) {
        validate(value); validate(assigned);
        if (value.type_ != Lua4Type::Table) fail("table assignment needs a table");
        auto& entries = table_at(value).values;
        const auto converted = key(index); const auto found = entries.find(converted);
        if (found == entries.end()) {
            if (assigned.type_ == Lua4Type::Nil) return;
            if (entries_live >= limits.max_table_entries) fail("table entry budget exhausted");
            ++entries_live;
            allocate(node_bytes + (converted.text.empty() ? 0 : string_bytes(converted.text.size())));
            entries.emplace(converted, assigned);
        } else {
            // A nil value keeps its node until the next collection drops the
            // dead key (collect: an approximation of luaH_remove).
            found->second = assigned;
        }
    }
    void set_global(std::string name, const Lua4Value& value) {
        if (name.size() > max_value_string) fail("global name exceeds 1 MiB");
        validate(value);
        const auto found = globals.find(name);
        if (found == globals.end()) {
            if (globals.size() >= limits.max_globals) fail("global count limit exceeded");
            allocate(node_bytes + string_bytes(name.size())); globals.emplace(std::move(name), value);
        } else found->second = value;
    }
    Lua4Value get_global(std::string_view name, bool charged = true) {
        if (name.size() > max_value_string) fail("global name exceeds 1 MiB");
        if (charged) work(name.size());
        const auto found = globals.find(name); return found == globals.end() ? Lua4Value{} : found->second;
    }
    void set_count_triggers() {
        // Collect before a step could need more objects / entries than the
        // limits allow, but only once something new exists since the last one.
        object_trigger = std::max(objects_live + 1, limits.max_objects > object_reserve ? limits.max_objects - object_reserve + 1 : 1);
        entry_trigger = std::max(entries_live + 1, limits.max_table_entries > entry_reserve ? limits.max_table_entries - entry_reserve + 1 : 1);
    }
    // luaC_checkGC (80279894): the original checks after every call
    // (luaD_call 80278448) and at CREATETABLE / CONCAT / CLOSURE
    // (luaV_execute 802834F8); before loading a chunk protectedparser
    // (80278708) has its own 80 % test (process). The port checks at every
    // instruction boundary, where all live values sit in frames.
    void check_gc() {
        if (nblocks >= std::min(threshold, limits.max_heap_bytes) || objects_live >= object_trigger || entries_live >= entry_trigger)
            collect();
    }
    // luaC_collectgarbage (80279830): mark from the roots, sweep the rest,
    // threshold = 2 x the live bytes. The original's only gc tag methods are
    // the igLua binding's per-class "gc" methods (80270BC4 / 8026E65C) for
    // userdata; the port's scripts hold no userdata (be is a permanent host
    // global), so no tag method runs. Marks per slot, roots and sweep in
    // slot order: the result is independent of addresses.
    void collect() {
        ++collections;
        std::vector<std::uint8_t> table_marks(tables.slots.size()), closure_marks(closures.slots.size());
        std::vector<std::uint32_t> table_work, closure_work;
        // Sharing sets: membership only, so the byte sum does not depend on hashing order.
        // A string counts once per content, as Lua 4's interned TStrings do
        // (luaS_new): the sum does not depend on which values happen to share
        // one std::string, which a restored tick state (round J) cannot keep
        // (values sharing a program's constant or a host's string; a joiner's
        // collections came at other times than its members'). Online only
        // (strings_by_content, set by the engine from its online rules; round
        // J's review): offline the count stays per std::string object, as
        // before round J, so offline collections come at the same steps.
        std::unordered_set<std::string_view> strings;
        std::unordered_set<const std::string*> string_objects;
        std::unordered_set<const Lua4Program::Impl*> programs;
        std::size_t live = state_bytes, entries = 0;
        auto text = [&](const std::shared_ptr<const std::string>& value) {
            if (!value) return;
            if (strings_by_content ? strings.insert(std::string_view(*value)).second : string_objects.insert(value.get()).second)
                live += string_bytes(value->size());
        };
        auto object = [&](Lua4Type type, std::uint64_t handle) {
            const auto at = static_cast<std::uint32_t>(handle);
            if (type == Lua4Type::Table && tables.live(handle) && !table_marks[at]) { table_marks[at] = 1; table_work.push_back(at); }
            if (type == Lua4Type::Function && closures.live(handle) && !closure_marks[at]) { closure_marks[at] = 1; closure_work.push_back(at); }
        };
        auto mark = [&](const Lua4Value& value) {
            if (value.type_ == Lua4Type::Table || value.type_ == Lua4Type::Function) {
                if (value.owner_ == identity) object(value.type_, value.handle_);
            } else text(value.text_);
        };
        auto program = [&](const Lua4Program::Impl* value) {
            if (value && programs.insert(value).second) live += value->retained_bytes;
        };
        for (auto entry = globals.begin(); entry != globals.end();) {
            if (entry->second.type_ == Lua4Type::Nil) { entry = globals.erase(entry); continue; }
            live += node_bytes + string_bytes(entry->first.size()); mark(entry->second); ++entry;
        }
        for (const auto* execution : executions) {
            program(execution->program.get());
            for (const auto& frame : execution->frames) {
                program(frame->program.get());
                for (const auto& value : frame->captures) mark(value);
                for (const auto& value : frame->stack) mark(value);
                if (frame->call) { mark(frame->call->function); for (const auto& value : frame->call->arguments) mark(value); }
            }
            for (const auto& value : execution->result.returned) mark(value);
        }
        while (!table_work.empty() || !closure_work.empty()) {
            if (!closure_work.empty()) {
                const auto& value = *closures.slots[closure_work.back()]; closure_work.pop_back();
                live += closure_bytes(value.upvalues.size()); program(value.program.get());
                for (const auto& upvalue : value.upvalues) mark(upvalue);
                continue;
            }
            auto& values = tables.slots[table_work.back()]->values; table_work.pop_back();
            // Dead keys (nil values) are erased. The original's traversetable
            // (in markall 802790CC, 0x80279184..0x802791C4) calls luaH_remove
            // (80280F48) for them and then still marks key and value:
            // number keys and string keys of 30 bytes or less stay as they
            // are, longer strings, tables and functions become an unused
            // number key of the same main position; no node is freed until
            // the next rehash, which only moves non-nil entries. A nil-valued
            // node reads as absent everywhere (gets, getn's probes, host
            // table_get), and the port has no next / foreach / LFOR traversal
            // (no game chunk has LFORPREP), so erasing changes only the
            // live estimate and the max_table_entries / max_globals guards.
            for (auto entry = values.begin(); entry != values.end();) {
                if (entry->second.type_ == Lua4Type::Nil) { entry = values.erase(entry); continue; } // dead key
                const auto& k = entry->first;
                if (k.type == Lua4Type::Table || k.type == Lua4Type::Function) object(k.type, k.handle);
                else if (!k.text.empty()) live += string_bytes(k.text.size());
                mark(entry->second); ++entries; ++entry;
            }
            live += hash_bytes + node_bytes * std::max<std::size_t>(1, values.size());
        }
        objects_live = tables.sweep(table_marks) + closures.sweep(closure_marks);
        entries_live = entries;
        nblocks = live; threshold = live > SIZE_MAX / 2 ? SIZE_MAX : 2 * live;
        set_count_triggers();
        // Like the allocator's failure (luaM_realloc 8027BD18 ->
        // luaD_breakrun LUA_ERRMEM): a break without an error message.
        if (live > limits.max_heap_bytes)
            throw Lua4Break("Lua 4: not enough memory: " + std::to_string(live) + " live bytes exceed the VM heap of " +
                std::to_string(limits.max_heap_bytes));
    }
    double numeric(const Lua4Value& value) {
        if (value.type_ == Lua4Type::Number) return value.number_;
        if (value.type_ != Lua4Type::String) fail("arithmetic/tag method unsupported for " + value.describe());
        work(value.text_->size());
        std::string_view input = *value.text_;
        auto whitespace = [](char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; };
        while (!input.empty() && whitespace(input.front())) input.remove_prefix(1);
        while (!input.empty() && whitespace(input.back())) input.remove_suffix(1);
        if (!input.empty() && input.front() == '+') {
            input.remove_prefix(1);
            if (!input.empty() && (input.front() == '+' || input.front() == '-')) fail("invalid numeric string sign");
        }
        double result{};
        const auto parsed = std::from_chars(input.data(), input.data() + input.size(), result, std::chars_format::general);
        if (parsed.ec != std::errc{} || parsed.ptr != input.data() + input.size() || !std::isfinite(result))
            fail("unsupported numeric string or arithmetic tag method");
        return result;
    }
    // luaL_check_number (80274214) inside math_pow: a numeric string
    // converts, anything else is luaL_argerror's "number expected"; a tag
    // method call has no function name, so it shows as `?'.
    double pow_argument(const Lua4Value& value, int argument) {
        if (value.type_ == Lua4Type::Number || value.type_ == Lua4Type::String) return numeric(value);
        const char* type = value.type_ == Lua4Type::Nil ? "nil" : value.type_ == Lua4Type::Table ? "table" :
            value.type_ == Lua4Type::HostObject ? "userdata" : "function";
        fail("bad argument #" + std::to_string(argument) + " to `?' (number expected, got " + type + ")");
    }
    std::string text(const Lua4Value& value) {
        if (value.type_ == Lua4Type::String) { work(value.text_->size()); return *value.text_; }
        if (value.type_ == Lua4Type::Number) return value.describe();
        fail("concatenation tag method is unsupported for " + value.describe());
    }
    bool equal(const Lua4Value& a, const Lua4Value& b) {
        if (a.type_ != b.type_) return false;
        if (a.type_ == Lua4Type::Nil) return true;
        if (a.type_ == Lua4Type::Number) return a.number_ == b.number_;
        if (a.text_) { work(a.text_->size() + b.text_->size()); return *a.text_ == *b.text_; }
        return a.owner_ == b.owner_ && a.handle_ == b.handle_;
    }
    bool less(const Lua4Value& a, const Lua4Value& b) {
        if (a.type_ == Lua4Type::Number && b.type_ == Lua4Type::Number) return a.number_ < b.number_;
        if (a.type_ == Lua4Type::String && b.type_ == Lua4Type::String) {
            work(a.text_->size() + b.text_->size());
            return std::lexicographical_compare(a.text_->begin(), a.text_->end(), b.text_->begin(), b.text_->end(),
                [](unsigned char l, unsigned char r) { return l < r; });
        }
        fail("comparison tag method is unsupported");
    }
    bool pending_execution() const {
        const auto active=active_execution.lock();return active && !active->finished;
    }
    void release_frames(Execution& execution) noexcept {
        depth-=execution.frames.size();
        execution.frames.clear();
    }
    // luaD_call (80278448) with the function at slot func and its arguments
    // above it: luaV_execute (802834F8) checks maxstacksize + 8 slots above
    // that top (0x80283540), then local 0 is func + 1.
    void enter_frame(Execution& execution,const Lua4Value& function,std::span<const Lua4Value> arguments,std::size_t func) {
        validate(function);
        error_top=func+1+arguments.size();
        if(function.type_!=Lua4Type::Function) fail("cannot call " + function.describe());
        const auto& value=closure_at(function);
        check_stack(func+1+arguments.size(),value.proto->stack+frame_reserve);
        if(depth>=limits.max_call_depth) fail("call depth budget exhausted");
        auto frame=std::make_unique<Execution::Frame>();
        frame->base=func+1;
        frame->program=value.program;frame->proto=value.proto;frame->captures=value.upvalues;frame->stack.reserve(value.proto->stack);
        const auto& proto=*frame->proto;
        for(std::size_t i=0;i<proto.parameters;++i) frame->stack.push_back(i<arguments.size() ? arguments[i] : Lua4Value{});
        if(proto.vararg) {
            auto packed=table();const auto count=arguments.size()>proto.parameters ? arguments.size()-proto.parameters : 0;
            for(std::size_t i=0;i<count;++i) set(packed,Lua4Value::number(static_cast<double>(i+1)),arguments[proto.parameters+i]);
            set(packed,string("n"),Lua4Value::number(static_cast<double>(count)));frame->stack.push_back(packed);
        }
        execution.frames.push_back(std::move(frame));++depth;
    }
    void finish_frame(Execution& execution,std::vector<Lua4Value> returned) {
        for(;;) {
            --depth;execution.frames.pop_back();
            if(execution.frames.empty()) {
                execution.result.returned=std::move(returned);execution.result.completed=true;
                execution.result.stop=Lua4RunStop::completed;execution.finished=true;return;
            }
            auto& frame=*execution.frames.back();
            if(!frame.call) fault("missing retained caller result boundary");
            const auto base=frame.call->base,count=frame.call->results;const bool tail=frame.call->tail;
            site=frame.call->site;frame.stack.resize(base);
            const auto desired=tail || count==255 ? returned.size() : count;
            if(desired>frame.proto->stack-frame.stack.size()) fail("call results exceed declared stack");
            for(std::size_t i=0;i<desired;++i) frame.stack.push_back(i<returned.size() ? returned[i] : Lua4Value{});
            frame.call.reset();
            if(!tail)return;
            if(count>frame.stack.size()) fail("tail return begins beyond active stack");
            returned.assign(frame.stack.begin()+count,frame.stack.end());
        }
    }
    void host_results(Execution& execution,Execution::Frame& frame,std::vector<Lua4Value> returned) {
        try {
            if(returned.size()>max_prototype_stack) fail("host returned too many values");
            for(const auto& value:returned) import(value);
        } catch (const Lua4Fault&) { throw; }
        catch (const std::exception& error) { throw Lua4Fault(error.what()); }
        const auto base=frame.call->base,count=frame.call->results;const bool tail=frame.call->tail;
        frame.stack.resize(base);
        const auto desired=tail || count==255 ? returned.size() : count;
        if(desired>frame.proto->stack-frame.stack.size()) fail("call results exceed declared stack");
        for(std::size_t i=0;i<desired;++i) frame.stack.push_back(i<returned.size() ? returned[i] : Lua4Value{});
        frame.call.reset();
        if(tail) {
            if(count>frame.stack.size()) fail("tail return begins beyond active stack");
            finish_frame(execution,{frame.stack.begin()+count,frame.stack.end()});
        }
    }
    bool pending_call(Execution& execution,Execution::Frame& frame) {
        auto& call=*frame.call;site=call.site;validate(call.function);
        // The function at slot base + A, its arguments above: the call top.
        const auto func=frame.base+call.base,top=func+1+call.arguments.size();
        error_top=top;
        if(call.function.type_!=Lua4Type::HostFunction) {
            if(call.entered) fault("retained Lua call has no child frame");
            call.entered=true;enter_frame(execution,call.function,call.arguments,func);return true;
        }
        const auto upvalues=host_upvalues(call.function);
        if(!call.entered) {
            check_stack(top,upvalues+c_reserve); // callCclosure (80278340, 0x80278368)
            if(host_calls>=limits.max_host_calls) guard("host call");
            if(!next_call) fault("host call identity space exhausted");
            ++host_calls;call.id=next_call++;call.entered=true;
        }
        const Lua4HostCall request{*call.function.text_,call.arguments,call.site,execution.id,call.id};
        if(!execution.resumable) {
            if(!host) fault("unbound native host function " + safe_label(*call.function.text_));
            std::vector<Lua4Value> returned;
            try { returned=host(request); }
            catch (const Lua4Fault&) { throw; }
            catch (const std::exception& error) { throw Lua4Fault(error.what()); }
            site=call.site;error_top=top;
            if(stopped)fault("VM faulted during a nested invocation");
            host_results(execution,frame,std::move(returned));return true;
        }
        if(!call.handler)call.handler=resumable_host;
        if(!call.handler) {
            execution.result.diagnostic="Lua 4: unbound native host function " + safe_label(*call.function.text_);
            return false;
        }
        // A chunk the callback runs (lua_dobuffer) gets its closure at the C
        // function's top: above the arguments and the pushed upvalues.
        struct CallbackScope {
            Impl& vm;Execution* previous_execution;Execution::Call* previous_call;std::size_t previous_top;
            CallbackScope(Impl& value,Execution& execution,Execution::Call& call,std::size_t top)
                :vm(value),previous_execution(value.callback_execution),previous_call(value.callback),previous_top(value.callback_top) {
                vm.callback_execution=&execution;vm.callback=&call;vm.callback_top=top;
            }
            ~CallbackScope(){vm.callback_execution=previous_execution;vm.callback=previous_call;vm.callback_top=previous_top;}
        };
        Lua4HostResult returned;
        try {
            CallbackScope scope(*this,execution,call,top+upvalues);
            returned=call.handler(request);
        }
        catch (const Lua4Fault&) { throw; }
        catch (const std::exception& error) { throw Lua4Fault(error.what()); }
        site=call.site;error_top=top; // A nested chunk moved it.
        // A nested chunk's script error ended only that chunk (its own
        // protected lua_call); only a fault or abandonment stops the VM.
        if(stopped)fault("VM faulted during a nested invocation");
        if(!returned.completed) {
            if(!returned.returned.empty())fault("incomplete host call cannot return values");
            if(returned.diagnostic.size()>4096)fault("host suspension diagnostic exceeds 4096 bytes");
            execution.result.diagnostic=std::move(returned.diagnostic);return false;
        }
        if(const auto child=call.child.lock();child && !child->finished)fault("complete the owned nested invocation before returning host results");
        host_results(execution,frame,std::move(returned.returned));return true;
    }
    void process(Execution& execution) {
        if(!execution.initialized) {
            execution.initialized=true;error_top=execution.func;
            if(!execution.program)fault("empty program");
            // lua_dobuffer 80278810 -> protectedparser 80278708 collects
            // when nblocks/8 >= GCthreshold/10 (unsigned, 0x80278730..
            // 0x80278744: srwi, divwu, luaC_collectgarbage), about 80 % of
            // the threshold, not luaC_checkGC's nblocks >= GCthreshold.
            // Then every run undumps its chunk again; the new blocks raise
            // the threshold too, as they probably stay. The port's object /
            // entry guards wait for the first instruction boundary.
            if(nblocks/8>=threshold/10) collect();
            allocate(execution.program->retained_bytes);
            threshold=execution.program->retained_bytes>SIZE_MAX-threshold ? SIZE_MAX : threshold+execution.program->retained_bytes;
            // f_parser pushes the main closure at the caller's top (slot 0
            // for a run from the game, the callback's top for a nested
            // one); lua_call 80278648 calls it without arguments.
            enter_frame(execution,closure(execution.program,execution.program->root,{}),{},execution.func);
        }
        while(!execution.finished) {
            if(stopped)fault("VM faulted during a nested invocation");
            check_gc();
            auto& frame=*execution.frames.back();
            if(frame.call) {
                if(!pending_call(execution,frame)) {execution.result.stop=Lua4RunStop::host_required;return;}
                continue;
            }
            const auto& program=frame.program;const auto& proto=frame.proto;const auto& captures=frame.captures;
            auto& stack=frame.stack;auto& pc=frame.pc;
            auto need=[&](std::size_t n){if(n>stack.size())fail("stack underflow");};
            auto push=[&](Lua4Value value){if(stack.size()>=proto->stack)fail("declared prototype stack exceeded");stack.push_back(std::move(value));};
            auto local=[&](std::size_t index)->Lua4Value {if(index>=stack.size())fail("local is outside the active stack");return stack[index];};
            auto pop=[&](){need(1);auto value=stack.back();stack.pop_back();return value;};
            if (pc >= proto->code.size()) fail("execution left the prototype code");
            site = {program->info.label, proto->path, pc};
            // Absolute top before the instruction: L->top for the errors it
            // raises with its operands still on the stack.
            const auto top = frame.base + stack.size();
            error_top = top;
            if (instructions >= limits.max_instructions) guard("instruction");
            ++instructions;
            const auto raw = proto->code[pc++], op = raw & 63, u = raw >> 6, a = raw >> 15, b = (raw >> 6) & 511;
            const auto s = static_cast<std::int64_t>(u) - signed_bias;
            auto jump = [&]() {
                const auto destination = static_cast<std::int64_t>(pc) + s;
                if (destination < 0 || destination >= static_cast<std::int64_t>(proto->code.size())) fail("invalid jump destination");
                pc = static_cast<std::size_t>(destination);
            };
            auto constant = [&]() {
                if (u >= proto->strings.size()) fail("invalid string constant");
                Lua4Value value; value.type_ = Lua4Type::String; value.text_ = proto->strings[u]; return value;
            };
            switch (op) {
            case 0: finish_frame(execution,{});break;
            case 1:
                if(u>stack.size())fail("return begins beyond the active stack");
                finish_frame(execution,{stack.begin()+u,stack.end()});break;
            case 2: case 3: {
                if(a>=stack.size())fail("call target is outside the active stack");
                Execution::Call call;call.function=stack[a];call.arguments.assign(stack.begin()+a+1,stack.end());
                call.site=site;call.base=a;call.results=b;call.tail=op==3;
                frame.call=std::move(call);break;
            }
            case 4:
                if (!u || u > proto->stack - stack.size()) fail("PUSHNIL exceeds declared stack");
                stack.resize(stack.size() + u); break;
            case 5: need(u); stack.resize(stack.size() - u); break;
            case 6: push(Lua4Value::number(static_cast<double>(s))); break;
            case 7: push(constant()); break;
            case 8: case 9:
                if (u >= proto->numbers.size()) fail("invalid number constant");
                push(Lua4Value::number(op == 8 ? proto->numbers[u] : -proto->numbers[u])); break;
            case 10:
                if (u >= captures.size()) fail("closure upvalue index is unbound"); push(captures[u]); break;
            case 11: push(local(u)); break;
            case 12: { // A nil global goes through the binding's getglobal method.
                const auto value = get_global(constant().as_string());
                if (value.type_ == Lua4Type::Nil) tag_method_call(top, 3, 0);
                push(value); break;
            }
            // L->top in luaV_gettable: GETTABLE has table and key on the
            // stack; GETDOTTED, GETINDEXED and PUSHSELF push the key first.
            case 13: { const auto index = pop(); const auto value = pop(); push(get(value, index, top)); break; }
            case 14: { const auto value = pop(); push(get(value, constant(), top + 1)); break; }
            case 15: { const auto index = local(u); const auto value = pop(); push(get(value, index, top + 1)); break; }
            case 16: { const auto receiver = pop(); push(get(receiver, constant(), top + 1)); push(receiver); break; }
            case 17:
                if (u > limits.max_table_entries) fail("table size hint exceeds table limit"); push(table()); break;
            case 18: { const auto value = pop(); if (u >= stack.size()) fail("local assignment exceeds active stack"); stack[u] = value; break; }
            case 19: { // Over a nil (or absent) global the binding's setglobal method sets it.
                auto name = std::string(constant().as_string());
                if (get_global(name, false).type_ == Lua4Type::Nil) tag_method_call(top, 3, 0);
                const auto value = pop(); set_global(std::move(name), value); break;
            }
            case 20:
                need(a); need(b);
                if (a < 3) fail("SETTABLE has no table/key/value operands");
                set(stack[stack.size() - a], stack[stack.size() - a + 1], stack.back());
                stack.resize(stack.size() - b); break;
            case 21: {
                need(std::size_t(b) + 1); const auto base = stack.size() - b - 1;
                for (std::size_t n = b; n; --n)
                    set(stack[base], Lua4Value::number(static_cast<double>(a * fields_per_flush + n)), stack[base + n]);
                stack.resize(base + 1); break;
            }
            case 22: {
                const auto count = std::size_t(u); need(count * 2 + 1); const auto base = stack.size() - count * 2 - 1;
                for (std::size_t n = count; n; --n) set(stack[base], stack[base + n * 2 - 1], stack[base + n * 2]);
                stack.resize(base + 1); break;
            }
            case 23: case 25: case 26: case 27: {
                const auto right = numeric(pop()), left = numeric(pop());
                const auto value = op == 23 ? left + right : op == 25 ? left - right : op == 26 ? left * right : left / right;
                push(Lua4Value::number(value)); break;
            }
            case 24: { const auto value = numeric(pop()); push(Lua4Value::number(value + static_cast<double>(s))); break; }
            case 28: {
                // OP_POW converts nothing itself: call_binTM looks for a pow
                // tag method on the first operand's tag, then the second's,
                // then the global one. The only one is the math library's
                // for numbers (igLuaState opens it, lua_mathlibopen 8027BC14
                // -> math_pow 8027B668), so a number on either side calls
                // math_pow(a, b, "pow"), else "undefined operation".
                need(2);
                const auto right = stack.back(), left = stack[stack.size() - 2];
                if (left.type_ != Lua4Type::Number && right.type_ != Lua4Type::Number) fail("undefined operation");
                // The event name and the method go on the stack (lua_pushstring,
                // luaD_openstack), then callCclosure checks 20 slots.
                check_stack(top + 2, c_reserve);
                // math_pow reads argument 2 before argument 1, then pow (800A2D14).
                const auto exponent = pow_argument(right, 2), value = pow_argument(left, 1);
                stack.resize(stack.size() - 2); push(Lua4Value::number(dw4::sim::pow(value, exponent))); break;
            }
            case 29: {
                need(u); if (u < 2) fail("CONCAT requires at least two operands");
                const auto base = stack.size() - u; std::string joined;
                for (std::size_t n = base; n < stack.size(); ++n) {
                    const auto value = text(stack[n]);
                    if (value.size() > max_value_string - joined.size()) fail("concatenated string exceeds 1 MiB");
                    joined += value;
                }
                stack.resize(base); push(string(std::move(joined))); break;
            }
            case 30: { const auto value = numeric(pop()); push(Lua4Value::number(-value)); break; }
            case 31: { const auto value = pop(); push(value.truthy() ? Lua4Value{} : Lua4Value::number(1)); break; }
            case 32: case 33: case 34: case 35: case 36: case 37: {
                const auto right = pop(), left = pop();
                const bool branch = op == 32 ? !equal(left, right) : op == 33 ? equal(left, right) :
                    op == 34 ? less(left, right) : op == 35 ? !less(right, left) : op == 36 ? less(right, left) : !less(left, right);
                if (branch) jump(); break;
            }
            case 38: case 39: { const auto value = pop(); if (value.truthy() == (op == 38)) jump(); break; }
            case 40: case 41:
                need(1); if (stack.back().truthy() == (op == 40)) jump(); else stack.pop_back(); break;
            case 42: jump(); break;
            case 43: push({}); ++pc; break;
            case 44: case 45: {
                need(3); const auto base = stack.size() - 3;
                auto index = op == 44 ? numeric(stack[base]) : stack[base].as_number();
                const auto end = op == 44 ? numeric(stack[base + 1]) : stack[base + 1].as_number();
                const auto step = op == 44 ? numeric(stack[base + 2]) : stack[base + 2].as_number();
                if (op == 45) index += step;
                stack[base] = Lua4Value::number(index); stack[base + 1] = Lua4Value::number(end); stack[base + 2] = Lua4Value::number(step);
                const bool finished = step > 0 ? index > end : index < end;
                if (finished) { stack.resize(base); if (op == 44) jump(); }
                else if (op == 45) jump();
                break;
            }
            case 46: case 47: fail("LFOR table iteration requires an unverified original hash traversal order");
            case 48: {
                need(b); if (a >= proto->children.size()) fail("invalid closure prototype");
                std::vector<Lua4Value> values(stack.end() - b, stack.end()); stack.resize(stack.size() - b);
                push(closure(program, proto->children[a], std::move(values))); break;
            }
            default: fail("unknown opcode " + std::to_string(op));
            }
        }
    }
    // lua_error (8027894C) -> message (802788A4): before luaD_breakrun the
    // original looks up _ERRORMESSAGE raw in the globals and, if it is a
    // function, calls it with the error text on top of the failing frames,
    // without protection (func.lua: be:MsgBox(msg, 0)). An error inside it
    // calls it again further up, until one call completes or a break without
    // a message (out of memory, the second stack overflow) ends the chain;
    // then everything unwinds to the protected call (resume). Only a Lua
    // closure is called: the base library's C _ERRORMESSAGE (stderr through
    // _ALERT, replaced by func.lua) has no port counterpart. A host pause
    // inside the chain cannot be served while unwinding and ends it.
    void error_message(const std::shared_ptr<Impl>& self, const Execution& failed, std::string message) {
        std::vector<std::shared_ptr<Execution>> handlers; // Kept until the break, like the stack below.
        struct Release {
            Impl& vm; std::vector<std::shared_ptr<Execution>>& runs;
            ~Release() { for (auto at = runs.rbegin(); at != runs.rend(); ++at) { (*at)->finished = true; vm.release_frames(**at); } }
        } release{*this, handlers};
        // The handler and the text go at L->top of the error; a level that
        // fails starts the next one at its own error top, at least one slot
        // higher, so the stack check ends any chain within this many levels.
        auto top = error_top;
        for (std::size_t level = 0; level < limits.stack_size + extra_stack + 2; ++level) {
            const auto handler = get_global("_ERRORMESSAGE", false);
            if (handler.type_ != Lua4Type::Function || !next_execution) return;
            auto run = std::make_shared<Execution>();
            run->owner = self; run->program = closure_at(handler).program; run->resumable = failed.resumable;
            run->id = next_execution++; run->initialized = true; run->func = top;
            executions.push_back(run.get()); handlers.push_back(run);
            try {
                const Lua4Value text = string(std::move(message));
                enter_frame(*run, handler, std::span<const Lua4Value>(&text, 1), top); // luaD_call(top, 0 results)
                process(*run);
                return;
            }
            catch (const Lua4Fault&) { throw; }
            catch (const Lua4Break&) { return; }
            catch (const Lua4Error& error) { message = error_text(error.what()); top = error_top; }
        }
    }
};

void Lua4Execution::Impl::abandon() noexcept {
    if(!finished)if(const auto vm=owner.lock())vm->stopped=true;
}
Lua4Execution::Impl::~Impl() {
    abandon();
    if(const auto vm=owner.lock()) {
        vm->release_frames(*this);
        if(const auto at=std::find(vm->executions.begin(),vm->executions.end(),this);at!=vm->executions.end())vm->executions.erase(at);
    }
}
Lua4Execution::Lua4Execution(std::shared_ptr<Impl> impl):impl_(std::move(impl)) {}
Lua4Execution::Lua4Execution(Lua4Execution&&) noexcept=default;
Lua4Execution& Lua4Execution::operator=(Lua4Execution&& other) noexcept {
    if(this!=&other) {
        if(impl_)impl_->abandon();
        impl_=std::move(other.impl_);
    }
    return *this;
}
Lua4Execution::~Lua4Execution() {if(impl_)impl_->abandon();}
std::uint64_t Lua4Execution::id() const noexcept {return impl_ ? impl_->id : 0;}
bool Lua4Execution::completed() const noexcept {return impl_ && impl_->result.completed;}

Lua4Vm::Lua4Vm(Lua4Limits limits) : impl_(std::make_shared<Impl>(limits)) {}
Lua4Vm::~Lua4Vm() = default;
Lua4Vm::Lua4Vm(Lua4Vm&&) noexcept = default;
Lua4Vm& Lua4Vm::operator=(Lua4Vm&&) noexcept = default;
void Lua4Vm::set_host_handler(Lua4HostHandler handler) {
    if (!impl_ || impl_->running || impl_->stopped || impl_->pending_execution()) fail("cannot modify an inactive/running/stopped VM or suspended VM");
    impl_->host = std::move(handler);
}
void Lua4Vm::set_resumable_host_handler(Lua4ResumableHostHandler handler) {
    if(!impl_ || impl_->running || impl_->stopped || (impl_->pending_execution() && impl_->resumable_host))
        fail("cannot replace the resumable host owner of an inactive/running/stopped or suspended VM");
    impl_->resumable_host=std::move(handler);
}
void Lua4Vm::set_strings_by_content(bool on) {
    if (impl_) impl_->strings_by_content = on;
}
void Lua4Vm::set_global(std::string name, const Lua4Value& value) {
    if (!impl_ || impl_->running || impl_->stopped || impl_->pending_execution()) fail("cannot modify an inactive/running/stopped VM or suspended VM");
    impl_->import(value); impl_->set_global(std::move(name), value);
}
Lua4Value Lua4Vm::get_global(std::string_view name) const {
    if (!impl_) fail("inactive VM"); return impl_->get_global(name, false);
}
Lua4Value Lua4Vm::table_get(const Lua4Value& table, const Lua4Value& key) const {
    if (!impl_) fail("inactive VM"); return impl_->table_get(table, key, false);
}
void Lua4Vm::collect_garbage() {
    if (!impl_ || impl_->running || impl_->stopped || impl_->pending_execution()) fail("cannot collect in an inactive/running/stopped or suspended VM");
    try { impl_->collect(); } catch (const Lua4Break&) { throw; } catch (...) { impl_->stopped = true; throw; }
}
bool Lua4Vm::stopped() const noexcept { return !impl_ || impl_->stopped; }
Lua4HeapStats Lua4Vm::heap_stats() const {
    if (!impl_) fail("inactive VM");
    return {impl_->nblocks, impl_->threshold, impl_->collections, impl_->objects_live, impl_->entries_live, impl_->stack_peak};
}
Lua4Execution Lua4Vm::begin_execution(const Lua4Program& program) {
    if(!impl_ || impl_->running || impl_->stopped || impl_->pending_execution())
        fail("cannot begin another root in an inactive/running/stopped or suspended VM");
    if(!impl_->next_execution)fail("execution identity space exhausted");
    auto execution=std::make_shared<Lua4Execution::Impl>();execution->owner=impl_;execution->program=program.impl_;
    execution->id=impl_->next_execution++;impl_->active_execution=execution;
    execution->func=impl_->limits.api_stack_top; // What the game leaves on the API stack.
    impl_->instructions=impl_->host_calls=0;impl_->work_remaining=impl_->limits.max_string_work;impl_->site={};
    impl_->executions.push_back(execution.get());
    return Lua4Execution(std::move(execution));
}
Lua4Execution Lua4Vm::begin_nested(const Lua4Program& program) {
    if(!impl_ || impl_->stopped || !impl_->running || !impl_->callback || !impl_->callback_execution || !impl_->callback_execution->resumable)
        fail("nested execution requires its currently invoked resumable host callback");
    if(const auto child=impl_->callback->child.lock();child && !child->finished)
        fail("resume the existing nested invocation before beginning another child");
    if(!impl_->next_execution)fail("execution identity space exhausted");
    auto execution=std::make_shared<Lua4Execution::Impl>();execution->owner=impl_;execution->program=program.impl_;
    execution->id=impl_->next_execution++;execution->parent=impl_->callback_execution->shared_from_this();
    execution->parent_call=impl_->callback->id;impl_->callback->child=execution;
    execution->func=impl_->callback_top;
    impl_->executions.push_back(execution.get());
    return Lua4Execution(std::move(execution));
}
Lua4RunResult Lua4Vm::resume(Lua4Execution& handle) {
    if(!impl_ || !handle.impl_ || handle.impl_->owner.lock()!=impl_)fail("execution belongs to another or expired VM");
    auto execution=handle.impl_;auto state=impl_;
    if(execution->finished)return execution->result;
    if(execution->executing)fail("an execution cannot recursively resume itself");
    if(execution->parent_call) {
        const auto parent=execution->parent.lock();
        if(!parent || state->callback_execution!=parent.get() || !state->callback || state->callback->id!=execution->parent_call ||
           state->callback->child.lock()!=execution)
            fail("resume the nested invocation through its original owning host callback");
    } else if(state->running || state->active_execution.lock()!=execution)fail("another execution owns the VM");
    struct RunScope {
        Impl& vm;Lua4Execution::Impl& execution;bool previous;
        RunScope(Impl& owner,Lua4Execution::Impl& run):vm(owner),execution(run),previous(owner.running){vm.running=true;execution.executing=true;}
        ~RunScope(){execution.executing=false;vm.running=previous;}
    } scope(*state,*execution);
    execution->result.diagnostic.clear();
    // A script error ends this invocation at its protected call like
    // lua_dobuffer's lua_call (80278648 -> luaD_runprotected 802789E4):
    // _ERRORMESSAGE first, then the frames go, the VM and its globals stay
    // (igLuaState::runBuffer 80272768 only logs "failed - reason"); a
    // nested chunk's error leaves its parent running. Faults stop the VM.
    enum class Stop { none, script, quiet, terminal } stop=Stop::none;
    try {
        if(state->stopped)fault("VM is stopped; an incomplete invocation was faulted or abandoned");
        state->process(*execution);
    }
    catch (const Lua4Fault& error) { stop=Stop::terminal;execution->result.diagnostic=error.what(); }
    catch (const Lua4Break& error) { stop=Stop::quiet;execution->result.diagnostic=error.what(); }
    catch (const Lua4Error& error) { stop=Stop::script;execution->result.diagnostic=error.what(); }
    catch (const std::exception& error) { stop=Stop::terminal;execution->result.diagnostic=error.what(); }
    catch (...) { stop=Stop::terminal;execution->result.diagnostic="Lua 4: unknown host exception"; }
    const auto failed_at=state->site;
    if(stop==Stop::script) {
        try { state->error_message(state,*execution,error_text(execution->result.diagnostic)); }
        catch (const std::exception& error) { stop=Stop::terminal;execution->result.diagnostic+=std::string("; in _ERRORMESSAGE: ")+error.what(); }
        catch (...) { stop=Stop::terminal;execution->result.diagnostic+="; in _ERRORMESSAGE: unknown host exception"; }
    }
    if(stop!=Stop::none) {
        execution->result.stop=Lua4RunStop::faulted;
        // restore_stack_limit (80278100) with the top restored to the call's
        // (the closure slot + 1): a lent EXTRA_STACK is taken back.
        if(execution->func+1<state->limits.stack_size-1)state->stack_last=state->limits.stack_size-1;
    }
    if(stop==Stop::terminal)state->stopped=true;
    state->site=failed_at;
    auto& result=execution->result;
    result.site=state->site;result.instructions=state->instructions;result.host_calls=state->host_calls;
    result.stack_base=execution->func;
    if(result.stop==Lua4RunStop::faulted) {
        result.completed=false;execution->finished=true;state->release_frames(*execution);
        if(!result.site.source.empty())result.diagnostic+=" at "+result.site.source+" "+result.site.prototype+" pc "+std::to_string(result.site.pc);
    }
    return result;
}
// ---- The tick state (round J): little-endian fields, strings with a u32
// length, numbers as their bits.
namespace {
struct StateWriter {
    std::vector<std::uint8_t>& out;
    void u8(std::uint8_t v) { out.push_back(v); }
    void u32(std::uint32_t v) { for (int i = 0; i < 4; ++i) out.push_back(std::uint8_t(v >> (8 * i))); }
    void u64(std::uint64_t v) { for (int i = 0; i < 8; ++i) out.push_back(std::uint8_t(v >> (8 * i))); }
    void f64(double v) { std::uint64_t b; std::memcpy(&b, &v, 8); u64(b); }
    void str(std::string_view s) { u32(std::uint32_t(s.size())); out.insert(out.end(), s.begin(), s.end()); }
};
struct StateReader {
    std::span<const std::uint8_t> in;
    std::size_t& at;
    void need(std::size_t n) const { if (n > in.size() - at) fail("tick state: truncated Lua state"); }
    std::uint8_t u8() { need(1); return in[at++]; }
    std::uint32_t u32() { need(4); std::uint32_t v = 0; for (int i = 0; i < 4; ++i) v |= std::uint32_t(in[at++]) << (8 * i); return v; }
    std::uint64_t u64() { need(8); std::uint64_t v = 0; for (int i = 0; i < 8; ++i) v |= std::uint64_t(in[at++]) << (8 * i); return v; }
    double f64() { const auto b = u64(); double v; std::memcpy(&v, &b, 8); return v; }
    std::string str() {
        const auto n = u32();
        if (n > max_value_string) fail("tick state: oversized Lua string");
        need(n);
        std::string s(reinterpret_cast<const char*>(in.data() + at), n);
        at += n;
        return s;
    }
    std::uint32_t count(std::uint32_t limit) { const auto n = u32(); if (n > limit) fail("tick state: implausible Lua count"); return n; }
};
std::shared_ptr<const Proto> proto_at(const std::shared_ptr<const Proto>& root, std::string_view path) {
    if (!root) return nullptr;
    if (root->path == path) return root;
    for (const auto& child : root->children)
        if (auto found = proto_at(child, path)) return found;
    return nullptr;
}
} // namespace

void Lua4Vm::write_value(std::vector<std::uint8_t>& out, const Lua4Value& value) const {
    StateWriter w{out};
    w.u8(std::uint8_t(value.type_));
    switch (value.type_) {
    case Lua4Type::Nil: break;
    case Lua4Type::Number: w.f64(value.number_); break;
    case Lua4Type::String: case Lua4Type::HostObject: case Lua4Type::HostFunction:
        w.str(value.text_ ? std::string_view(*value.text_) : std::string_view()); break;
    case Lua4Type::Table: case Lua4Type::Function: w.u64(value.handle_); break;
    }
}
Lua4Value Lua4Vm::read_value(std::span<const std::uint8_t> in, std::size_t& at) const {
    StateReader r{in, at};
    Lua4Value v;
    const auto type = r.u8();
    if (type > std::uint8_t(Lua4Type::HostFunction)) fail("tick state: an unknown Lua value type");
    v.type_ = Lua4Type(type);
    switch (v.type_) {
    case Lua4Type::Nil: break;
    case Lua4Type::Number: v.number_ = r.f64(); break;
    case Lua4Type::String: case Lua4Type::HostObject: case Lua4Type::HostFunction:
        v.text_ = std::make_shared<const std::string>(r.str()); break;
    case Lua4Type::Table: case Lua4Type::Function:
        v.handle_ = r.u64();
        v.owner_ = impl_ ? impl_->identity : 0;
        break;
    }
    return v;
}

std::vector<std::uint8_t> Lua4Vm::save_state(const std::function<std::uint64_t(const void* program)>& program_id) const {
    if (!impl_) fail("inactive VM");
    const auto& s = *impl_;
    if (s.running || s.pending_execution() || !s.executions.empty()) fail("tick state: a Lua state inside a run");
    std::vector<std::uint8_t> out;
    StateWriter w{out};
    w.u32(std::uint32_t(s.globals.size()));
    for (const auto& [name, value] : s.globals) {
        w.str(name);
        write_value(out, value);
    }
    // Tables: every slot (present or not), then the generations and the free list.
    w.u32(std::uint32_t(s.tables.slots.size()));
    for (const auto& table : s.tables.slots) {
        w.u8(table ? 1 : 0);
        if (!table) continue;
        w.u32(std::uint32_t(table->values.size()));
        for (const auto& [key, value] : table->values) {
            w.u8(std::uint8_t(key.type));
            w.f64(key.number);
            w.str(key.text);
            w.u64(key.handle);
            write_value(out, value);
        }
    }
    for (const auto g : s.tables.generation) w.u32(g);
    w.u32(std::uint32_t(s.tables.free.size()));
    for (const auto f : s.tables.free) w.u32(f);
    w.u32(std::uint32_t(s.closures.slots.size()));
    for (const auto& closure : s.closures.slots) {
        w.u8(closure ? 1 : 0);
        if (!closure) continue;
        w.u64(program_id(closure->program.get()));
        w.str(closure->proto ? std::string_view(closure->proto->path) : std::string_view());
        w.u32(std::uint32_t(closure->upvalues.size()));
        for (const auto& value : closure->upvalues) write_value(out, value);
    }
    for (const auto g : s.closures.generation) w.u32(g);
    w.u32(std::uint32_t(s.closures.free.size()));
    for (const auto f : s.closures.free) w.u32(f);
    for (const auto v : {s.nblocks, s.threshold, s.collections, s.objects_live, s.entries_live, s.object_trigger, s.entry_trigger,
                         s.work_remaining, s.instructions, s.host_calls, s.depth, s.stack_last, s.stack_peak, s.error_top, s.callback_top})
        w.u64(v);
    w.u8(s.stopped ? 1 : 0);
    w.str(s.site.source);
    w.str(s.site.prototype);
    w.u64(s.site.pc);
    w.u64(s.next_execution);
    w.u64(s.next_call);
    return out;
}

void Lua4Vm::load_state(std::span<const std::uint8_t> bytes, const std::function<Lua4Program(std::uint64_t id)>& program) {
    if (!impl_) fail("inactive VM");
    auto& s = *impl_;
    if (s.running || s.pending_execution() || !s.executions.empty()) fail("tick state: a Lua state inside a run");
    std::size_t at = 0;
    StateReader r{bytes, at};
    s.globals.clear();
    for (auto n = r.count(1u << 20); n > 0; --n) {
        auto name = r.str();
        s.globals[std::move(name)] = read_value(bytes, at);
    }
    const auto tables = r.count(1u << 24);
    s.tables.slots.clear();
    s.tables.slots.resize(tables);
    for (auto& table : s.tables.slots) {
        if (!r.u8()) continue;
        table = std::make_unique<Impl::Table>();
        for (auto n = r.count(1u << 24); n > 0; --n) {
            Impl::Key key;
            const auto type = r.u8();
            if (type > std::uint8_t(Lua4Type::HostFunction)) fail("tick state: an unknown Lua key type");
            key.type = Lua4Type(type);
            key.number = r.f64();
            key.text = r.str();
            key.handle = r.u64();
            table->values[std::move(key)] = read_value(bytes, at);
        }
    }
    s.tables.generation.resize(tables);
    for (auto& g : s.tables.generation) g = r.u32();
    s.tables.free.resize(r.count(tables));
    for (auto& f : s.tables.free) f = r.u32();
    const auto closures = r.count(1u << 24);
    s.closures.slots.clear();
    s.closures.slots.resize(closures);
    for (auto& closure : s.closures.slots) {
        if (!r.u8()) continue;
        closure = std::make_unique<Impl::Closure>();
        const auto id = r.u64();
        const auto path = r.str();
        const Lua4Program p = program(id);
        if (!p.impl_) fail("tick state: a closure of an unknown program");
        closure->program = p.impl_;
        closure->proto = proto_at(p.impl_->root, path);
        if (!closure->proto) fail("tick state: a closure of an unknown prototype " + path);
        for (auto n = r.count(1u << 16); n > 0; --n) closure->upvalues.push_back(read_value(bytes, at));
    }
    s.closures.generation.resize(closures);
    for (auto& g : s.closures.generation) g = r.u32();
    s.closures.free.resize(r.count(closures));
    for (auto& f : s.closures.free) f = r.u32();
    // The free lists name empty slots of their arrays, each once (round J's
    // review: Arena::place wrote slots[free.back()] unchecked, and a forged
    // checkpoint with its own hash wrote past the array).
    auto check_free = [](const auto& arena, const char* what) {
        std::vector<std::uint8_t> seen(arena.slots.size());
        for (const auto f : arena.free) {
            if (f >= arena.slots.size() || arena.slots[f] || seen[f]) fail(std::string("tick state: a bad Lua ") + what + " free list");
            seen[f] = 1;
        }
    };
    check_free(s.tables, "table");
    check_free(s.closures, "closure");
    for (auto* v : {&s.nblocks, &s.threshold, &s.collections, &s.objects_live, &s.entries_live, &s.object_trigger, &s.entry_trigger,
                    &s.work_remaining, &s.instructions, &s.host_calls, &s.depth, &s.stack_last, &s.stack_peak, &s.error_top,
                    &s.callback_top})
        *v = std::size_t(r.u64());
    s.stopped = r.u8() != 0;
    s.site.source = r.str();
    s.site.prototype = r.str();
    s.site.pc = std::size_t(r.u64());
    s.next_execution = r.u64();
    s.next_call = r.u64();
    if (at != bytes.size()) fail("tick state: trailing Lua state bytes");
}

Lua4RunResult Lua4Vm::execute(const Lua4Program& program) {
    if(!impl_)fail("inactive VM");
    if(impl_->running || impl_->stopped || impl_->pending_execution()) {
        Lua4RunResult result;result.diagnostic="Lua 4: VM is running or stopped; construct a fresh VM before executing again";return result;
    }
    auto execution=begin_execution(program);execution.impl_->resumable=false;
    return resume(execution);
}
} // namespace dw4
