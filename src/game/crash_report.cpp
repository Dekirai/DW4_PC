#include "crash_report.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <system_error>
#include <utility>
#include <vector>

#ifndef DW4_PC_VERSION
#define DW4_PC_VERSION "?"
#endif
#ifndef DW4_PC_COMMIT
#define DW4_PC_COMMIT ""
#endif

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
// (dbghelp.h after windows.h.)
#include <dbghelp.h>

#include <csignal>
#include <exception>
#elif defined(__ANDROID__)
#include <dlfcn.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>
#include <unwind.h>
#endif

namespace dw4::game {

namespace {
// The newest reports kept (older ones go at the next start).
constexpr std::size_t kKeep = 5;
constexpr const char* kMarker = "pending.txt";
constexpr char kPrefix[] = "dw4_crash_";
// The marker's name when no report file could be written: the entry in crash.log is all there is.
constexpr const char* kLogName = "crash.log";

std::optional<CrashNotice> g_notice;
char g_graphics[1024]; // set_crash_graphics' line; empty: none yet

// The build in one line: "DW4_PC 0.51.1, commit none" (string literals only:
// the Android handler writes it inside a signal handler).
const char* build_line() {
    return DW4_PC_COMMIT[0] ? "DW4_PC " DW4_PC_VERSION ", commit " DW4_PC_COMMIT : "DW4_PC " DW4_PC_VERSION ", commit none";
}

// `width` decimal digits of value at out (leading zeros); returns the end.
char* put_digits(char* out, unsigned long long value, int width) {
    for (int i = width - 1; i >= 0; --i) {
        out[i] = char('0' + value % 10);
        value /= 10;
    }
    return out + width;
}

// "2026-12-09 17:30:12 UTC" (async-signal-safe: arithmetic and stores only).
void utc_text(long long unix_seconds, char (&out)[32]) {
    long long days = unix_seconds >= 0 ? unix_seconds / 86400 : (unix_seconds - 86399) / 86400;
    const long long rest = unix_seconds - days * 86400;
    // Howard Hinnant's civil_from_days.
    days += 719468;
    const long long era = (days >= 0 ? days : days - 146096) / 146097;
    const unsigned doe = unsigned(days - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const long long y0 = (long long)yoe + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    const unsigned d = doy - (153 * mp + 2) / 5 + 1;
    const unsigned m = mp < 10 ? mp + 3 : mp - 9;
    const long long y = std::clamp(y0 + (m <= 2 ? 1 : 0), 0ll, 9999ll);
    char* p = put_digits(out, (unsigned long long)y, 4);
    *p++ = '-';
    p = put_digits(p, m, 2);
    *p++ = '-';
    p = put_digits(p, d, 2);
    *p++ = ' ';
    p = put_digits(p, (unsigned long long)(rest / 3600), 2);
    *p++ = ':';
    p = put_digits(p, (unsigned long long)(rest / 60 % 60), 2);
    *p++ = ':';
    p = put_digits(p, (unsigned long long)(rest % 60), 2);
    std::memcpy(p, " UTC", 5);
}

// The notice of the marker the last crash left: its report's file name, or
// crash.log when the crash could write no report file of its own.
std::optional<CrashNotice> notice_for(const std::string& file) {
    const bool report = file.rfind(kPrefix, 0) == 0;
    if (file.empty() || (!report && file != kLogName) || file.find_first_of("/\\") != std::string::npos) return std::nullopt;
    CrashNotice notice;
    notice.title = "Crash report";
    notice.file = file;
    const std::string saved = report ? "A report was saved as " : "Its report is the last entry of ";
#ifdef __ANDROID__
    notice.text = "The game closed after an error last time. " + saved + "Android/data/org.dw4pc.game/files/crash/" + file +
                  " (reach it from a PC over USB). Please attach it to your bug report.";
#else
    notice.text = "The game closed after an error last time. " + saved + "crash\\" + file +
                  " in the game's folder. Please attach it to your bug report.";
#endif
    return notice;
}

// The last run's marker: read and removed; the oldest reports beyond kKeep removed.
void take_marker_and_prune(const std::filesystem::path& folder) {
    std::error_code error;
    const auto marker = folder / kMarker;
    if (std::filesystem::is_regular_file(marker, error)) {
        std::string name;
        if (std::ifstream in(marker); in) std::getline(in, name);
        while (!name.empty() && (name.back() == '\r' || name.back() == '\n' || name.back() == ' ')) name.pop_back();
        g_notice = notice_for(name);
        std::filesystem::remove(marker, error);
    }
    // dw4_crash_<date>_<time>.<ext>: the stems sort by time. (The names in the
    // system's own form: string() would throw on Windows for a name the ANSI
    // code page cannot hold, such as a file a player put there.)
    using Native = std::filesystem::path::string_type;
    const Native prefix = std::filesystem::path(kPrefix).native();
    std::map<Native, std::vector<std::filesystem::path>> reports;
    for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
        if (it->path().filename().native().rfind(prefix, 0) == 0) reports[it->path().stem().native()].push_back(it->path());
    }
    if (reports.size() <= kKeep) return;
    std::size_t drop = reports.size() - kKeep;
    for (auto& [stem, files] : reports) {
        if (drop == 0) break;
        for (const auto& file : files) std::filesystem::remove(file, error);
        --drop;
    }
}

// DW4_NO_CRASH_HANDLER (once, at the install): the run says so in its log.
bool handler_off() {
    const char* off = std::getenv("DW4_NO_CRASH_HANDLER");
    if (!off || !*off || std::strcmp(off, "0") == 0) return false;
    std::printf("crash report: no handler in this run (DW4_NO_CRASH_HANDLER)\n");
    std::fflush(stdout);
    return true;
}

} // namespace

void crash_stamp(long long unix_seconds, char (&out)[32]) {
    char text[32];
    utc_text(unix_seconds, text);
    // "YYYY-MM-DD HH:MM:SS UTC" -> "dw4_crash_YYYYMMDD_HHMMSS" (stores only)
    constexpr int kFrom[] = {0, 1, 2, 3, 5, 6, 8, 9, -1, 11, 12, 14, 15, 17, 18};
    std::memcpy(out, kPrefix, sizeof kPrefix - 1);
    char* p = out + (sizeof kPrefix - 1);
    for (const int from : kFrom) *p++ = from < 0 ? '_' : text[from];
    *p = 0;
}

std::optional<CrashNotice> take_crash_notice() { return std::exchange(g_notice, std::nullopt); }
bool crash_notice_waits() { return g_notice.has_value(); }

void set_crash_graphics(std::string_view line) {
    // (The buffer's last byte stays 0: a crash in the middle of this still finds an end.)
    const std::size_t size = std::min(line.size(), sizeof g_graphics - 1);
    for (std::size_t i = 0; i < size; ++i) g_graphics[i] = static_cast<unsigned char>(line[i]) < 0x20 ? ' ' : line[i];
    g_graphics[size] = 0;
}

// ===================================================================== Windows
#ifdef _WIN32
namespace {
wchar_t g_dir[1024];       // the crash folder
wchar_t g_log[1024];       // the game log to copy, or empty
// The thread that writes the report (0: none yet): one report per run. A
// crash in another thread meanwhile waits for the process's end; one inside
// the report (the same thread) ends the process there (claim_report).
volatile LONG g_owner = 0;
// A stack overflow's report is written by a thread of its own, made at the
// install: the faulting thread has only a few KB of stack left. Any other
// crash writes its report on its own thread: that thread may hold a lock the
// report needs (the heap's, inside malloc), which it may take again but a
// second thread would wait for.
HANDLE g_request = nullptr;                      // set: a stack overflow's report is wanted
HANDLE g_done = nullptr;                         // set: that report is written
DWORD g_reporter = 0;                            // the reporter thread's id
EXCEPTION_POINTERS* volatile g_request_ep = nullptr;
volatile DWORD g_request_thread = 0;
// How long a crashing thread waits for another thread's report (then it ends the process itself).
constexpr DWORD kWaitMs = 60000;

constexpr DWORD kTerminate = 0xE0D40001;        // an uncaught C++ exception (std::terminate, or abort() with one in flight)
constexpr DWORD kAbort = 0xE0D40002;            // abort()
constexpr DWORD kInvalidParameter = 0xE0D40003; // an invalid parameter of a C runtime function
constexpr DWORD kPureCall = 0xE0D40004;         // a pure virtual function call
constexpr DWORD kCppException = 0xE06D7363;     // MSVC's C++ exception, unhandled ("msc")

long long unix_now() {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    const unsigned long long ticks = (unsigned long long)ft.dwHighDateTime << 32 | ft.dwLowDateTime;
    return (long long)(ticks / 10000000ull) - 11644473600ll;
}

void put(HANDLE file, const char* text) {
    DWORD written = 0;
    if (file != INVALID_HANDLE_VALUE) WriteFile(file, text, DWORD(std::strlen(text)), &written, nullptr);
}

// "dw4_game.exe+0x1A2B3C" (the module's file name, never its folder).
void module_text(DWORD64 address, char* out, std::size_t size) {
    HMODULE module = nullptr;
    if (address && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                      reinterpret_cast<LPCWSTR>(address), &module) && module) {
        wchar_t path[MAX_PATH];
        const DWORD n = GetModuleFileNameW(module, path, MAX_PATH);
        const wchar_t* name = path;
        for (DWORD i = 0; i < n && i < MAX_PATH; ++i)
            if (path[i] == L'\\' || path[i] == L'/') name = path + i + 1;
        char narrow[MAX_PATH * 3] = "?";
        if (n) WideCharToMultiByte(CP_UTF8, 0, name, -1, narrow, int(sizeof narrow), nullptr, nullptr);
        std::snprintf(out, size, "%s+0x%llX", narrow, (unsigned long long)(address - reinterpret_cast<DWORD64>(module)));
    } else {
        std::snprintf(out, size, "0x%016llX", (unsigned long long)address);
    }
}

// The call stack from a context (x64 unwind data; no symbols needed). A
// plain function: __try around the unwinder, which may meet a broken stack.
int walk_stack(const CONTEXT& start, DWORD64* frames, int max) {
    int count = 0;
#if defined(_M_X64)
    CONTEXT context = start;
    __try {
        // (The first frame also at address 0: a call through a null function
        // pointer or vtable faults there, its caller's return address on top
        // of the stack.)
        while (count < max && (context.Rip || count == 0)) {
            frames[count++] = context.Rip;
            DWORD64 base = 0;
            if (const PRUNTIME_FUNCTION function = RtlLookupFunctionEntry(context.Rip, &base, nullptr)) {
                void* data = nullptr;
                DWORD64 frame = 0;
                RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, context.Rip, function, &context, &data, &frame, nullptr);
            } else {
                // A leaf function or no code at all: the return address on top of the stack.
                context.Rip = *reinterpret_cast<const DWORD64*>(context.Rsp);
                context.Rsp += 8;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
#else
    (void)start;
    (void)frames;
    (void)max;
#endif
    return count;
}

const char* exception_name(DWORD code) {
    switch (code) {
    case EXCEPTION_ACCESS_VIOLATION: return "access violation";
    case EXCEPTION_STACK_OVERFLOW: return "stack overflow";
    case EXCEPTION_ILLEGAL_INSTRUCTION: return "illegal instruction";
    case EXCEPTION_INT_DIVIDE_BY_ZERO: return "integer division by zero";
    case EXCEPTION_IN_PAGE_ERROR: return "in-page error";
    case EXCEPTION_PRIV_INSTRUCTION: return "privileged instruction";
    case STATUS_HEAP_CORRUPTION: return "heap corruption";
    case kTerminate: return "uncaught C++ exception";
    case kAbort: return "abort()";
    case kInvalidParameter: return "invalid C runtime parameter";
    case kPureCall: return "pure virtual call";
    case kCppException: return "uncaught C++ exception, no text";
    default: return "exception";
    }
}

// True for the first crashing thread: it writes the report. Another thread
// waits for the process's end (kWaitMs at most, then it ends the process
// itself); a crash inside the report (its own thread, or the reporter
// thread) gets false and ends the process at once.
bool claim_report() {
    const DWORD self = GetCurrentThreadId();
    if (self == g_reporter) return false;
    const LONG owner = InterlockedCompareExchange(&g_owner, LONG(self), 0);
    if (owner == 0) return true;
    if (DWORD(owner) != self) Sleep(kWaitMs);
    return false;
}

// The marker the next start's notice reads.
void set_marker(const char* name) {
    wchar_t path[1200];
    std::swprintf(path, 1200, L"%ls\\%hs", g_dir, kMarker);
    const HANDLE marker = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    put(marker, name);
    if (marker != INVALID_HANDLE_VALUE) CloseHandle(marker);
}

// The written minidump `file` (opened for reading and writing) keeps only
// what a debugger's stack walk reads: in every memory range outside the
// modules' images (the threads' stacks), each aligned 8 bytes stay only when
// they point into a module's image (return addresses) or into a dumped stack
// (saved frame and stack pointers); all else becomes 0. A stack holds what
// its functions work with: the main thread's always holds the frame of the
// game's run(), with the online account forms (user name, e-mail address)
// and the cloud backup's login in it, and a worker's may hold a request on
// its way to the server. Players attach the dump to a public bug report.
// (MiniDumpFilterMemory promises this but leaves x64 stacks as they are.)
// The code bytes around the threads' instruction pointers (inside an image)
// and the threads' registers stay. 0, or why the dump cannot be kept (the
// caller deletes it: never an unfiltered dump).
DWORD filter_dump(HANDLE file) {
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size)) return GetLastError();
    if (size.QuadPart < LONGLONG(sizeof(MINIDUMP_HEADER))) return ERROR_INVALID_DATA;
    const HANDLE mapping = CreateFileMappingW(file, nullptr, PAGE_READWRITE, 0, 0, nullptr);
    if (!mapping) return GetLastError();
    auto* const base = static_cast<unsigned char*>(MapViewOfFile(mapping, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, 0));
    if (!base) {
        const DWORD error = GetLastError();
        CloseHandle(mapping);
        return error;
    }
    const auto bytes = ULONG64(size.QuadPart);
    // A stream and its entry count (0 without the stream, or when its entries would run past its end).
    const auto stream = [&](ULONG type, ULONG entry_size, ULONG32& count) -> const void* {
        MINIDUMP_DIRECTORY* entry = nullptr;
        void* data = nullptr;
        ULONG length = 0;
        count = 0;
        if (!MiniDumpReadDumpStream(base, type, &entry, &data, &length) || !data || length < sizeof(ULONG32)) return nullptr;
        std::memcpy(&count, data, sizeof count);
        if (ULONG64(count) * entry_size > length - sizeof(ULONG32)) count = 0;
        return data;
    };
    ULONG32 modules = 0, threads = 0, ranges = 0, ranges64 = 0;
    const auto* module_list = static_cast<const MINIDUMP_MODULE_LIST*>(stream(ModuleListStream, sizeof(MINIDUMP_MODULE), modules));
    const auto* thread_list = static_cast<const MINIDUMP_THREAD_LIST*>(stream(ThreadListStream, sizeof(MINIDUMP_THREAD), threads));
    const auto* memory_list = static_cast<const MINIDUMP_MEMORY_LIST*>(stream(MemoryListStream, sizeof(MINIDUMP_MEMORY_DESCRIPTOR), ranges));
    // (A full dump's memory: never with the flags below, and it would carry the heap.)
    const bool memory64 = stream(Memory64ListStream, 1, ranges64) != nullptr;
    // [address, address + length) inside one module's image.
    const auto in_image = [&](ULONG64 address, ULONG64 length) {
        for (ULONG32 i = 0; i < modules; ++i) {
            const MINIDUMP_MODULE& m = module_list->Modules[i];
            if (address >= m.BaseOfImage && address - m.BaseOfImage < m.SizeOfImage && length <= m.SizeOfImage - (address - m.BaseOfImage))
                return true;
        }
        return false;
    };
    const auto in_stack = [&](ULONG64 address) {
        for (ULONG32 i = 0; i < threads; ++i) {
            const MINIDUMP_MEMORY_DESCRIPTOR& s = thread_list->Threads[i].Stack;
            if (address >= s.StartOfMemoryRange && address - s.StartOfMemoryRange < s.Memory.DataSize) return true;
        }
        return false;
    };
    DWORD result = thread_list && threads > 0 && !memory64 ? 0 : ERROR_INVALID_DATA;
    const auto filter = [&](const MINIDUMP_MEMORY_DESCRIPTOR& range) {
        const ULONG64 start = range.StartOfMemoryRange, length = range.Memory.DataSize;
        if (length == 0 || in_image(start, length)) return;
        if (range.Memory.Rva > bytes || length > bytes - range.Memory.Rva) {
            result = ERROR_INVALID_DATA;
            return;
        }
        unsigned char* const data = base + range.Memory.Rva;
        for (ULONG64 at = 0; at < length;) {
            if ((start + at) % 8 != 0 || length - at < 8) {
                data[at++] = 0;
                continue;
            }
            ULONG64 value = 0;
            std::memcpy(&value, data + at, sizeof value);
            if (!in_image(value, 1) && !in_stack(value)) std::memset(data + at, 0, sizeof value);
            at += 8;
        }
    };
    // (The thread list's stacks are ranges of the memory list as well: filtering twice changes nothing.)
    if (result == 0) {
        for (ULONG32 i = 0; i < threads; ++i) filter(thread_list->Threads[i].Stack);
        for (ULONG32 i = 0; i < ranges; ++i) filter(memory_list->MemoryRanges[i]);
    }
    if (!FlushViewOfFile(base, 0) && result == 0) result = GetLastError();
    UnmapViewOfFile(base);
    CloseHandle(mapping);
    return result;
}

// The report of the exception `ep` of thread `thread`: crash.log's entry and
// the marker first (a process ended during the slower steps still leaves
// them), then the game's log and its copy, the minidump, the entry's last
// line and the marker naming the report. (Never inlined into the filter: a
// stack overflow's filter must stay small.)
__declspec(noinline) void write_report(EXCEPTION_POINTERS* ep, const char* detail, DWORD thread) {
    CreateDirectoryW(g_dir, nullptr);
    char stamp[32];
    const long long now = unix_now();
    crash_stamp(now, stamp);
    char when[32];
    utc_text(now, when);
    const DWORD code = ep->ExceptionRecord->ExceptionCode;
    const DWORD64 at = reinterpret_cast<DWORD64>(ep->ExceptionRecord->ExceptionAddress);
    char where[MAX_PATH * 3 + 32];
    module_text(at, where, sizeof where);
    char what[320];
    if (code == EXCEPTION_ACCESS_VIOLATION && ep->ExceptionRecord->NumberParameters >= 2) {
        const auto kind = ep->ExceptionRecord->ExceptionInformation[0];
        std::snprintf(what, sizeof what, "exception 0x%08lX (access violation %s 0x%016llX)", code,
                      kind == 8 ? "running code at" : kind ? "writing" : "reading",
                      (unsigned long long)ep->ExceptionRecord->ExceptionInformation[1]);
    } else {
        std::snprintf(what, sizeof what, "exception 0x%08lX (%s%s%s)", code, exception_name(code), detail && *detail ? ": " : "",
                      detail ? detail : "");
    }
    DWORD64 frames[32];
    const int count = walk_stack(*ep->ContextRecord, frames, 32);
    // crash.log: one entry per crash, appended (its last line, the report's
    // files, comes after them).
    wchar_t path[1200];
    std::swprintf(path, 1200, L"%ls\\%hs", g_dir, kLogName);
    const HANDLE entry = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    char line[1024];
    std::snprintf(line, sizeof line, "%s  %s  %s at %s\r\n", when, build_line(), what, where);
    put(entry, line);
    if (g_graphics[0]) {
        put(entry, "  graphics: ");
        put(entry, g_graphics);
        put(entry, "\r\n");
    }
    for (int i = 0; i < count; ++i) {
        char frame[MAX_PATH * 3 + 32];
        module_text(frames[i], frame, sizeof frame);
        std::snprintf(line, sizeof line, "  #%02d %s\r\n", i, frame);
        put(entry, line);
    }
    set_marker(kLogName);
    // The game's own log (the lines before the crash; the copy below).
    std::fprintf(stderr, "crash: %s at %s\n", what, where);
    for (int i = 0; i < count; ++i) {
        char frame[MAX_PATH * 3 + 32];
        module_text(frames[i], frame, sizeof frame);
        std::fprintf(stderr, "crash:   #%02d %s\n", i, frame);
    }
    std::fflush(nullptr);
    bool log_copied = false;
    DWORD log_error = 0; // (a run with a game log and no copy: crash.log says why)
    if (g_log[0]) {
        const HANDLE in = CreateFileW(g_log, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                      FILE_ATTRIBUTE_NORMAL, nullptr);
        if (in != INVALID_HANDLE_VALUE) {
            std::swprintf(path, 1200, L"%ls\\%hs.log", g_dir, stamp);
            const HANDLE out = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (out != INVALID_HANDLE_VALUE) {
                static char buffer[16384];
                DWORD got = 0, put_bytes = 0;
                while (ReadFile(in, buffer, sizeof buffer, &got, nullptr) && got && WriteFile(out, buffer, got, &put_bytes, nullptr)) {
                }
                CloseHandle(out);
                log_copied = true;
            } else {
                log_error = GetLastError();
            }
            CloseHandle(in);
        } else {
            log_error = GetLastError();
        }
    }
    // The minidump: the threads' stacks and registers, the module list; no
    // heap memory, and the stacks filtered down to what a stack walk reads
    // (filter_dump: no saves, settings or logins in a file players share).
    std::swprintf(path, 1200, L"%ls\\%hs.dmp", g_dir, stamp);
    bool dumped = false;
    DWORD dump_error = 0;
    const HANDLE dump = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (dump != INVALID_HANDLE_VALUE) {
        MINIDUMP_EXCEPTION_INFORMATION info{thread, ep, FALSE};
        const auto type = static_cast<MINIDUMP_TYPE>(MiniDumpNormal | MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules);
        dumped = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), dump, type, &info, nullptr, nullptr) != FALSE;
        if (!dumped) dump_error = GetLastError();
        else if ((dump_error = filter_dump(dump)) != 0) dumped = false;
        CloseHandle(dump);
        if (!dumped) DeleteFileW(path);
    } else {
        dump_error = GetLastError();
    }
    char report[64];
    std::snprintf(report, sizeof report, "%s.%s", stamp, dumped ? "dmp" : log_copied ? "log" : "");
    // The entry's last line: the report's files, or why one is missing.
    char outcome[200];
    if (dumped) std::snprintf(outcome, sizeof outcome, "  report %s", report);
    else if (log_copied) std::snprintf(outcome, sizeof outcome, "  no dump (error %lu), log %s", dump_error, report);
    else std::snprintf(outcome, sizeof outcome, "  no dump (error %lu)", dump_error);
    const std::size_t used = std::strlen(outcome);
    if (dumped && log_copied) std::snprintf(outcome + used, sizeof outcome - used, ", log %s.log", stamp);
    else if (g_log[0] && !log_copied) std::snprintf(outcome + used, sizeof outcome - used, ", no log copy (error %lu)", log_error);
    std::snprintf(line, sizeof line, "%s\r\n", outcome);
    put(entry, line);
    if (entry != INVALID_HANDLE_VALUE) CloseHandle(entry);
    // The marker names the dump, else the log's copy (else it stays crash.log).
    if (dumped || log_copied) set_marker(report);
}

LONG WINAPI on_exception(EXCEPTION_POINTERS* ep) {
    if (claim_report()) {
        if (ep->ExceptionRecord->ExceptionCode == EXCEPTION_STACK_OVERFLOW && g_request) {
            g_request_ep = ep;
            g_request_thread = GetCurrentThreadId();
            SetEvent(g_request);
            WaitForSingleObject(g_done, kWaitMs);
        } else {
            write_report(ep, nullptr, GetCurrentThreadId());
        }
    }
    return EXCEPTION_EXECUTE_HANDLER; // (the process ends with the exception's code, without Windows' error dialog)
}

// The reporter thread: waits until a stack overflow's report is wanted.
DWORD WINAPI reporter_main(void*) {
    errno = 0; // (this thread's C runtime data now, not in the middle of a crash)
    WaitForSingleObject(g_request, INFINITE);
    write_report(g_request_ep, nullptr, g_request_thread);
    SetEvent(g_done);
    return 0;
}

// A failure without an exception: the report at this place under one of the kDump codes, then the end.
[[noreturn]] void report_here(DWORD code, const char* detail) {
    if (claim_report()) {
        CONTEXT context{};
        RtlCaptureContext(&context);
        EXCEPTION_RECORD record{};
        record.ExceptionCode = code;
#if defined(_M_X64)
        record.ExceptionAddress = reinterpret_cast<void*>(context.Rip);
#endif
        EXCEPTION_POINTERS ep{&record, &context};
        write_report(&ep, detail, GetCurrentThreadId());
    }
    std::_Exit(3);
}

// The text of the C++ exception in flight on this thread (one std::terminate
// was called for), else nullptr.
const char* exception_in_flight() {
    static char text[256];
    const std::exception_ptr current = std::current_exception();
    if (!current) return nullptr;
    std::memcpy(text, "unknown exception", sizeof "unknown exception");
    try {
        std::rethrow_exception(current);
    } catch (const std::exception& error) {
        std::snprintf(text, sizeof text, "%s", error.what());
    } catch (...) {
    }
    return text;
}

void on_terminate() {
    const char* what = exception_in_flight();
    report_here(kTerminate, what ? what : "no exception");
}

// abort(). The UCRT keeps std::set_terminate's handler per thread (only the
// main thread has on_terminate): an exception that leaves another thread's
// function (a std::thread's is noexcept) ends in std::terminate's default,
// abort(), with the exception still in flight; its text is read here.
void on_abort(int) {
    if (const char* what = exception_in_flight()) report_here(kTerminate, what);
    report_here(kAbort, nullptr);
}
void on_invalid_parameter(const wchar_t*, const wchar_t*, const wchar_t*, unsigned, std::uintptr_t) { report_here(kInvalidParameter, nullptr); }
void on_pure_call() { report_here(kPureCall, nullptr); }

void copy_wide(const std::filesystem::path& from, wchar_t (&to)[1024]) {
    const std::wstring text = from.wstring();
    if (text.size() >= std::size(to)) {
        to[0] = 0;
        return;
    }
    std::wmemcpy(to, text.c_str(), text.size() + 1);
}
} // namespace

void install_crash_handler(const std::filesystem::path& folder, const std::filesystem::path& game_log) {
    if (folder.empty()) return;
    take_marker_and_prune(folder);
    if (handler_off()) return;
    copy_wide(folder, g_dir);
    copy_wide(game_log, g_log);
    if (!g_dir[0]) return;
    // The stack overflow's reporter thread (a stack of its own; it only waits).
    if (!g_request) {
        g_request = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        g_done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        const HANDLE reporter =
            g_request && g_done ? CreateThread(nullptr, 256 * 1024, reporter_main, nullptr, STACK_SIZE_PARAM_IS_A_RESERVATION, &g_reporter) : nullptr;
        if (reporter) {
            CloseHandle(reporter);
        } else {
            if (g_request) CloseHandle(g_request);
            if (g_done) CloseHandle(g_done);
            g_request = g_done = nullptr;
        }
    }
    // Room for a report written in place after the main thread's stack
    // overflow (without the reporter thread).
    ULONG guarantee = 64 * 1024;
    SetThreadStackGuarantee(&guarantee);
    SetUnhandledExceptionFilter(on_exception);
    std::set_terminate(on_terminate);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    std::signal(SIGABRT, on_abort);
    _set_invalid_parameter_handler(on_invalid_parameter);
    _set_purecall_handler(on_pure_call);
}

void set_crash_game_log(const std::filesystem::path& game_log) { copy_wide(game_log, g_log); }

namespace {
// RunMark::watch: the mark and the window's own procedure (SDL's).
RunMark* g_watching = nullptr;
WNDPROC g_watched_window = nullptr;
LRESULT CALLBACK watch_session(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_ENDSESSION && wparam && g_watching) g_watching->end();
    return CallWindowProcW(g_watched_window, window, message, wparam, lparam);
}
} // namespace

// running.txt: "running" (or "reset": a normal end after a reset of the
// driver), the troubled runs in a row with this run's resets, the graphics
// line.
void RunMark::begin(const std::filesystem::path& folder, bool reported) {
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    file_ = folder / "running.txt";
    const HANDLE file = CreateFileW(file_.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return; // (another game of this folder holds it, or the folder cannot be written)
    handle_ = file;
    char text[2048];
    DWORD size = 0;
    if (!ReadFile(file, text, sizeof text, &size, nullptr)) size = 0;
    std::istringstream in(std::string(text, size));
    std::string state, count, graphics;
    std::getline(in, state);
    std::getline(in, count);
    std::getline(in, graphics);
    if (state == "running" || state == "reset") trouble_ = std::clamp(std::atoi(count.c_str()), 0, 1000);
    if (state == "running" && !reported) {
        ++trouble_;
        left_ = graphics;
    }
    write(true);
}

void RunMark::write(bool running) {
    if (!handle_) return;
    const std::string text = std::string(running ? "running" : "reset") + "\n" + std::to_string(trouble_ + resets_) + "\n" + graphics_ + "\n";
    SetFilePointer(handle_, 0, nullptr, FILE_BEGIN);
    SetEndOfFile(handle_);
    put(handle_, text.c_str());
    FlushFileBuffers(handle_); // (the PC may go with the driver)
}

void RunMark::graphics(std::string_view line) {
    graphics_ = line.substr(0, 1024);
    write(true);
}

void RunMark::forget_trouble() {
    trouble_ = 0;
    write(true);
}

void RunMark::note_reset() {
    ++resets_;
    write(true);
}

void RunMark::watch(void* window) {
    const auto handle = static_cast<HWND>(window);
    const auto own = reinterpret_cast<LONG_PTR>(&watch_session);
    if (!handle || GetWindowLongPtrW(handle, GWLP_WNDPROC) == own) return;
    g_watched_window = reinterpret_cast<WNDPROC>(GetWindowLongPtrW(handle, GWLP_WNDPROC));
    g_watching = this;
    SetWindowLongPtrW(handle, GWLP_WNDPROC, own);
}

void RunMark::end() {
    if (g_watching == this) g_watching = nullptr;
    if (!handle_) return;
    if (resets_) write(false);
    CloseHandle(handle_);
    handle_ = nullptr;
    if (!resets_) DeleteFileW(file_.c_str());
}

// ===================================================================== Android
#elif defined(__ANDROID__)
namespace {
char g_dir[1024];
std::size_t g_dir_size = 0;
// The thread that writes the report (0: none yet; __atomic builtins, lock-free).
int g_owner = 0;
// How long a crashing thread waits for another thread's report, in seconds
// (then it hands its own signal on).
constexpr int kWaitSeconds = 10;
constexpr int kSignals[] = {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT, SIGTRAP};
struct sigaction g_old[NSIG];
alignas(16) char g_alt_stack[64 * 1024];

// Async-signal-safe output: write(2) and arithmetic only.
void put(int fd, const char* text) {
    if (fd >= 0) (void)!write(fd, text, std::strlen(text));
}
void put_hex(int fd, std::uintptr_t value) {
    char text[2 + 16 + 1] = "0x";
    for (int i = 0; i < 16; ++i) text[2 + i] = "0123456789abcdef"[(value >> (60 - 4 * i)) & 0xF];
    text[18] = 0;
    put(fd, text);
}
void put_dec(int fd, long long value) {
    char text[24];
    int n = 0;
    const bool negative = value < 0;
    unsigned long long v = negative ? 0ull - (unsigned long long)value : (unsigned long long)value;
    do {
        text[n++] = char('0' + v % 10);
        v /= 10;
    } while (v && n < 22);
    if (negative) text[n++] = '-';
    char out[24];
    for (int i = 0; i < n; ++i) out[i] = text[n - 1 - i];
    out[n] = 0;
    put(fd, out);
}
// "libmain.so+0x1a2b (symbol)". dladdr is not async-signal-safe: it takes the
// linker's lock (a crash inside the linker may fail or hang here), so it runs
// after the report's first line and the marker.
void put_place(int fd, std::uintptr_t pc) {
    Dl_info info{};
    if (pc && dladdr(reinterpret_cast<void*>(pc), &info) && info.dli_fbase) {
        const char* name = info.dli_fname ? info.dli_fname : "?";
        for (const char* c = name; *c; ++c)
            if (*c == '/') name = c + 1;
        put(fd, name);
        put(fd, "+");
        put_hex(fd, pc - reinterpret_cast<std::uintptr_t>(info.dli_fbase));
        if (info.dli_sname) {
            put(fd, " (");
            put(fd, info.dli_sname);
            put(fd, ")");
        }
    } else {
        put_hex(fd, pc);
    }
}

const char* signal_name(int sig) {
    switch (sig) {
    case SIGSEGV: return "SIGSEGV";
    case SIGBUS: return "SIGBUS";
    case SIGFPE: return "SIGFPE";
    case SIGILL: return "SIGILL";
    case SIGABRT: return "SIGABRT";
    case SIGTRAP: return "SIGTRAP";
    default: return "signal";
    }
}

struct Unwind {
    int fd;
    int count;
};
_Unwind_Reason_Code unwind_frame(struct _Unwind_Context* context, void* arg) {
    auto* u = static_cast<Unwind*>(arg);
    const std::uintptr_t pc = _Unwind_GetIP(context);
    if (!pc || u->count >= 32) return _URC_END_OF_STACK;
    put(u->fd, "  #");
    if (u->count < 10) put(u->fd, "0");
    put_dec(u->fd, u->count++);
    put(u->fd, " ");
    put_place(u->fd, pc);
    put(u->fd, "\n");
    return _URC_NO_REASON;
}

// g_dir + "/" + name into out.
bool path_of(const char* name, char (&out)[1200]) {
    const std::size_t n = std::strlen(name);
    if (g_dir_size + 1 + n + 1 > sizeof out) return false;
    std::memcpy(out, g_dir, g_dir_size);
    out[g_dir_size] = '/';
    std::memcpy(out + g_dir_size + 1, name, n + 1);
    return true;
}

void write_report(int sig, siginfo_t* info, ucontext_t* uc) {
    mkdir(g_dir, 0770);
    timespec now{};
    clock_gettime(CLOCK_REALTIME, &now);
    char stamp[32], when[32];
    crash_stamp(now.tv_sec, stamp);
    utc_text(now.tv_sec, when);
    char name[48];
    std::memcpy(name, stamp, std::strlen(stamp) + 1);
    std::strcat(name, ".txt");
    std::uintptr_t pc = 0, lr = 0, sp = 0;
#if defined(__aarch64__)
    if (uc) {
        pc = uc->uc_mcontext.pc;
        lr = uc->uc_mcontext.regs[30];
        sp = uc->uc_mcontext.sp;
    }
#elif defined(__x86_64__)
    if (uc) {
        pc = std::uintptr_t(uc->uc_mcontext.gregs[REG_RIP]);
        sp = std::uintptr_t(uc->uc_mcontext.gregs[REG_RSP]);
    }
#elif defined(__arm__)
    if (uc) {
        pc = uc->uc_mcontext.arm_pc;
        lr = uc->uc_mcontext.arm_lr;
        sp = uc->uc_mcontext.arm_sp;
    }
#else
    (void)uc;
#endif
    char path[1200];
    const int fd = path_of(name, path) ? open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0660) : -1;
    // The order: the steps that only write first (the report's first line,
    // then the marker), then those that take locks (dladdr: crash.log's entry,
    // logcat's line and the registers; the unwinder: the backtrace), so a
    // crash whose locks are held still leaves its first line and the notice.
    auto head = [&](int out, bool place) {
        put(out, when);
        put(out, "  ");
        put(out, build_line());
        put(out, "  signal ");
        put_dec(out, sig);
        put(out, " (");
        put(out, signal_name(sig));
        put(out, "), code ");
        put_dec(out, info ? info->si_code : 0);
        put(out, ", fault address ");
        put_hex(out, info ? reinterpret_cast<std::uintptr_t>(info->si_addr) : 0);
        put(out, " at ");
        if (place) put_place(out, pc);
        else put_hex(out, pc);
    };
    head(fd, false);
    put(fd, "\n");
    if (path_of(kMarker, path)) {
        const int marker = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0660);
        put(marker, fd >= 0 ? name : kLogName);
        if (marker >= 0) close(marker);
    }
    // crash.log, then logcat (stderr goes there, platform_android.cpp)
    auto brief = [&](int out) {
        head(out, true);
        put(out, fd >= 0 ? "  report " : "  no report file");
        put(out, fd >= 0 ? name : "");
        put(out, "\n");
        if (g_graphics[0]) {
            put(out, "  graphics: ");
            put(out, g_graphics);
            put(out, "\n");
        }
    };
    if (path_of(kLogName, path)) {
        const int entry = open(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0660);
        brief(entry);
        if (entry >= 0) close(entry);
    }
    brief(STDERR_FILENO);
    if (fd >= 0) {
        if (g_graphics[0]) {
            put(fd, "graphics: ");
            put(fd, g_graphics);
            put(fd, "\n");
        }
        put(fd, "pc ");
        put_place(fd, pc);
        put(fd, "\nlr ");
        put_place(fd, lr);
        put(fd, "\nsp ");
        put_hex(fd, sp);
        put(fd, "\nbacktrace:\n");
        Unwind u{fd, 0};
        _Unwind_Backtrace(unwind_frame, &u);
        close(fd);
    }
}

void on_signal(int sig, siginfo_t* info, void* context) {
    // One report per run: the first crashing thread writes it. Another one
    // waits for the process's end (kWaitSeconds at most); a crash inside the
    // report (the same thread) goes straight on.
    const int self = int(gettid());
    int owner = 0;
    if (__atomic_compare_exchange_n(&g_owner, &owner, self, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
        write_report(sig, info, static_cast<ucontext_t*>(context));
    } else if (owner != self) {
        for (int i = 0; i < kWaitSeconds; ++i) sleep(1);
    }
    // On to the handler before (debuggerd's tombstone, then the default end):
    // a fault runs its instruction again under it on return; a sent signal
    // (abort, kill: si_code <= 0) is sent again.
    if (sig > 0 && sig < NSIG) sigaction(sig, &g_old[sig], nullptr);
    if (!info || info->si_code <= 0) raise(sig);
}
} // namespace

void install_crash_handler(const std::filesystem::path& folder, const std::filesystem::path&) {
    if (folder.empty()) return;
    take_marker_and_prune(folder);
    if (handler_off()) return;
    const std::string text = folder.string();
    if (text.size() + 1 > sizeof g_dir) return;
    std::memcpy(g_dir, text.c_str(), text.size() + 1);
    g_dir_size = text.size();
    stack_t stack{};
    stack.ss_sp = g_alt_stack;
    stack.ss_size = sizeof g_alt_stack;
    sigaltstack(&stack, nullptr);
    struct sigaction action{};
    action.sa_sigaction = on_signal;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&action.sa_mask);
    for (const int sig : kSignals) sigaction(sig, &action, &g_old[sig]);
}

void set_crash_game_log(const std::filesystem::path&) {}

// ===================================================================== others
#else
void install_crash_handler(const std::filesystem::path& folder, const std::filesystem::path&) {
    if (!folder.empty()) take_marker_and_prune(folder);
}
void set_crash_game_log(const std::filesystem::path&) {}
#endif

#ifndef _WIN32
void RunMark::begin(const std::filesystem::path&, bool) {}
void RunMark::write(bool) {}
void RunMark::graphics(std::string_view) {}
void RunMark::forget_trouble() {}
void RunMark::note_reset() {}
void RunMark::watch(void*) {}
void RunMark::end() {}
#endif

void test_crash_at(int frame) {
    struct Spec {
        int frame = 0;
        bool abort = false;
        bool call = false;
    };
    static const Spec spec = [] {
        Spec s;
        const char* text = std::getenv("DW4_TEST_CRASH");
        if (!text || !*text) return s;
        s.frame = std::atoi(text);
        s.abort = std::strstr(text, ":abort") != nullptr;
        s.call = std::strstr(text, ":call") != nullptr;
        return s;
    }();
    if (spec.frame <= 0 || frame < spec.frame) return;
    std::printf("test crash at frame %d (%s)\n", frame,
                spec.abort ? "abort" : spec.call ? "a call through a null function pointer" : "a write through a null pointer");
    std::fflush(stdout);
    if (spec.abort) std::abort();
    if (spec.call) {
        void (*volatile none)() = nullptr;
        none();
    }
    volatile std::uintptr_t zero = 0;
    *reinterpret_cast<volatile int*>(zero) = 1;
}

} // namespace dw4::game
