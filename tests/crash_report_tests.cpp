// The crash report (src/game/crash_report.hpp): the report names, the next
// start's notice from the last crash's marker (once; crash.log when no report
// file could be written), the clean-up of old reports (also beside names the
// ANSI code page cannot hold). On Windows also the handler itself: this
// program started again as a child that crashes on purpose (a write through
// a null pointer with and without a game log to copy, one whose dump cannot
// be written, a call through a null function pointer, an exception leaving a
// std::thread, a stack overflow in the main and in a worker thread, two
// threads crashing at once, text on two threads' stacks that the dump must
// not keep), its crash folder checked afterwards. The game's own crash is checked by a test run
// (DW4_TEST_CRASH); DW4_NO_CRASH_HANDLER keeps the bookkeeping checks from
// installing the handler.
#include "../src/game/crash_report.hpp"

#include <climits>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <string>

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

#include <atomic>
#include <thread>
#endif

namespace {
using namespace dw4::game;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

void touch(const std::filesystem::path& path, const std::string& text = "x") {
    std::ofstream out(path, std::ios::binary);
    out << text;
}

std::string read_all(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

std::filesystem::path test_root() { return std::filesystem::temp_directory_path() / "dw4_crash_report_tests"; }

void stamps() {
    char out[32];
    crash_stamp(0, out);
    check(std::string(out) == "dw4_crash_19700101_000000", std::string("the epoch: ") + out);
    crash_stamp(951782400 + 86399, out); // 2000-02-29 23:59:59 UTC (a leap day)
    check(std::string(out) == "dw4_crash_20000229_235959", std::string("a leap day: ") + out);
    crash_stamp(1796837412, out); // 2026-12-09 17:30:12 UTC
    check(std::string(out) == "dw4_crash_20261209_173012", std::string("a December day: ") + out);
}

void notices(const std::filesystem::path& dir) {
    // No marker: no notice.
    install_crash_handler(dir, {});
    check(!take_crash_notice(), "no marker, no notice");
    // Seven reports and the marker of the newest.
    for (int i = 1; i <= 7; ++i) {
        const std::string stem = "dw4_crash_2026120" + std::to_string(i) + "_120000";
        touch(dir / (stem + ".dmp"));
        touch(dir / (stem + ".log"));
    }
    touch(dir / "crash.log", "entries");
    touch(dir / "pending.txt", "dw4_crash_20261207_120000.dmp\r\n");
    install_crash_handler(dir, {});
    const auto notice = take_crash_notice();
    check(notice && notice->file == "dw4_crash_20261207_120000.dmp" && notice->title == "Crash report" &&
              notice->text.find("dw4_crash_20261207_120000.dmp") != std::string::npos && notice->text.find("bug report") != std::string::npos,
          "the notice names the report");
    check(!take_crash_notice(), "the notice comes once");
    check(!std::filesystem::exists(dir / "pending.txt"), "the marker is gone");
    // The five newest reports stay (both files of each), crash.log too.
    for (int i = 1; i <= 7; ++i) {
        const std::string stem = "dw4_crash_2026120" + std::to_string(i) + "_120000";
        const bool kept = i >= 3;
        check(std::filesystem::exists(dir / (stem + ".dmp")) == kept && std::filesystem::exists(dir / (stem + ".log")) == kept,
              "report " + std::to_string(i) + (kept ? " kept" : " removed"));
    }
    check(std::filesystem::exists(dir / "crash.log"), "crash.log stays");
    // A crash that could write no report file: the marker names crash.log.
    touch(dir / "pending.txt", "crash.log");
    install_crash_handler(dir, {});
    const auto log_notice = take_crash_notice();
    check(log_notice && log_notice->file == "crash.log" && log_notice->text.find("crash.log") != std::string::npos,
          "a marker naming crash.log gives the notice");
    // A marker that names no report (a foreign or broken file): no notice.
    touch(dir / "pending.txt", "..\\settings.ini");
    install_crash_handler(dir, {});
    check(!take_crash_notice() && !std::filesystem::exists(dir / "pending.txt"), "a foreign marker gives no notice");
    // A missing folder: nothing happens.
    install_crash_handler(dir / "none", {});
    check(!take_crash_notice(), "no folder, no notice");
}

// Names the ANSI code page of a Western Windows cannot hold (a picture a
// player put there, a renamed report): the start goes on, the clean-up too.
void foreign_names(const std::filesystem::path& dir) {
    std::filesystem::create_directories(dir);
    const std::filesystem::path picture(u8"写真.png");
    touch(dir / picture);
    touch(dir / std::filesystem::path(u8"dw4_crash_日本.dmp"));
    for (int i = 1; i <= 6; ++i) touch(dir / ("dw4_crash_2026120" + std::to_string(i) + "_120000.dmp"));
    touch(dir / "pending.txt", "dw4_crash_20261206_120000.dmp");
    try {
        install_crash_handler(dir, {});
    } catch (const std::exception& error) {
        check(false, std::string("foreign names: the start threw: ") + error.what());
    }
    const auto notice = take_crash_notice();
    check(notice && notice->file == "dw4_crash_20261206_120000.dmp", "foreign names: the notice");
    int reports = 0;
    const auto prefix = std::filesystem::path("dw4_crash_").native();
    for (const auto& entry : std::filesystem::directory_iterator(dir))
        if (entry.path().filename().native().rfind(prefix, 0) == 0) ++reports;
    check(reports == 5, "foreign names: five reports kept, " + std::to_string(reports) + " found");
    check(std::filesystem::exists(dir / picture), "foreign names: the foreign file stays");
}

#ifdef _WIN32
// The mark of a run (RunMark): left behind, a normal end, a second game of
// the same folder, the count of troubles and its new start.
void run_marks(const std::filesystem::path& dir) {
    const auto file = dir / "running.txt";
    {
        RunMark mark; // the first start ever: the folder is made
        mark.begin(dir, false);
        check(!mark.left() && mark.trouble() == 0 && std::filesystem::exists(file), "a first run leaves its mark while it runs");
        mark.graphics("Card, Driver 1");
        check(read_all(file) == "running\n0\nCard, Driver 1\n", "the mark holds the graphics line: " + read_all(file));
        RunMark second;
        second.begin(dir, false);
        check(!second.left() && second.trouble() == 0, "a second game of the folder says nothing about the first");
        second.graphics("Other");
        second.end();
        check(read_all(file) == "running\n0\nCard, Driver 1\n", "and leaves its mark alone");
    }
    check(!std::filesystem::exists(file), "a normal end removes the mark");
    // Ends without a normal end: the file stays as the process left it.
    touch(file, "running\n0\nCard, Driver 1\n");
    {
        RunMark mark;
        mark.begin(dir, false);
        check(mark.left() == "Card, Driver 1" && mark.trouble() == 1, "a run that did not end is noticed with its graphics line");
        check(read_all(file) == "running\n1\n\n", "and counted in this run's mark: " + read_all(file));
    }
    check(!std::filesystem::exists(file), "a normal end after it starts the count again");
    touch(file, "running\n1\nCard\n");
    {
        RunMark mark;
        mark.begin(dir, false);
        check(mark.trouble() == 2, "two in a row");
        mark.forget_trouble();
        check(mark.trouble() == 0 && read_all(file) == "running\n0\n\n", "the player was asked: the count starts again");
    }
    // A crash with a report: its own notice, not this one.
    touch(file, "running\n1\nCard\n");
    {
        RunMark mark;
        mark.begin(dir, true);
        check(!mark.left() && mark.trouble() == 1, "a reported crash is no unknown end");
    }
    // Resets of the driver: the run ended normally, but counts.
    {
        RunMark mark;
        mark.begin(dir, false);
        mark.graphics("Card");
        mark.note_reset();
        check(read_all(file) == "running\n1\nCard\n", "a reset is on the disk at once: " + read_all(file));
    }
    check(read_all(file) == "reset\n1\nCard\n", "a run with a reset is remembered: " + read_all(file));
    {
        RunMark mark;
        mark.begin(dir, false);
        check(!mark.left() && mark.trouble() == 1, "it did end normally: no notice");
        mark.note_reset();
    }
    {
        RunMark mark;
        mark.begin(dir, false);
        check(!mark.left() && mark.trouble() == 2, "two runs with a reset");
    }
    check(!std::filesystem::exists(file), "a quiet run ends the row");
    // Two resets in one run (the second one soon after ends the game): the
    // next start already asks.
    {
        RunMark mark;
        mark.begin(dir, false);
        mark.graphics("Card");
        mark.note_reset();
        mark.note_reset();
    }
    check(read_all(file) == "reset\n2\nCard\n", "each reset of a run counts: " + read_all(file));
    {
        RunMark mark;
        mark.begin(dir, false);
        check(!mark.left() && mark.trouble() == 2, "two resets in one run are two");
    }
    check(!std::filesystem::exists(file), "a quiet run ends this row, too");
    // A reset the game went on after, and later in the same run the driver
    // ended it: a noted reset and a run without an end.
    touch(file, "running\n1\nCard\n");
    {
        RunMark mark;
        mark.begin(dir, false);
        check(mark.left() == "Card" && mark.trouble() == 2, "a reset and a hard end in one run are two");
    }
    // Windows ends its session with the game open: it tells the window, then
    // ends the program.
    {
        RunMark mark;
        mark.begin(dir, false);
        const HWND window = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, nullptr, nullptr);
        check(window != nullptr, "a hidden window");
        mark.watch(window);
        mark.watch(window); // (twice does no harm)
        SendMessageW(window, WM_QUERYENDSESSION, 0, 0);
        SendMessageW(window, WM_ENDSESSION, FALSE, 0);
        check(std::filesystem::exists(file), "the session does not end after all: the mark stays");
        SendMessageW(window, WM_ENDSESSION, TRUE, 0);
        check(!std::filesystem::exists(file), "the session ends: a normal end");
        SendMessageW(window, WM_ENDSESSION, TRUE, 0);
        DestroyWindow(window);
    }
    // A file that is no mark.
    touch(file, "\xff\xfe" + std::string(5000, 'x'));
    {
        RunMark mark;
        mark.begin(dir, false);
        check(!mark.left() && mark.trouble() == 0, "a foreign file is no mark");
    }
}

// ---------------------------------------------------------------- the child
volatile int g_depth_limit = INT_MAX;
int deep(int n) {
    volatile char pad[256];
    pad[n % 256] = char(n);
    if (n >= g_depth_limit) return pad[0];
    return deep(n + 1) + pad[n % 256];
}
std::atomic<int> g_go{0};
volatile std::uintptr_t g_zero = 0;

// The game log the "log" child's report copies (as saves\game.log).
constexpr const char* kGameLog = "the game's first line\r\nthe line before the crash\r\n";
// The "secret" child's text on its stacks: the main thread's (the game's
// account forms lie in run()'s frame) and a waiting worker's (a request).
constexpr const char* kStackTexts[] = {"main-form-player@example.invalid", "worker-request-password-0123456789"};

// The graphics line the game sets (graphics_facts.hpp); a line break in it must not break crash.log's entry.
constexpr const char* kGraphics = "Vendor, Card/PCIe, OpenGL 3.3.0 Driver 1.2; window 1280x960\nno";

int child(const std::string& mode, const std::string& run) {
    // (No Windows error dialog should anything get past the handler.)
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    _putenv_s("DW4_NO_CRASH_HANDLER", "");
    std::filesystem::path game_log;
    if (mode == "log") {
        game_log = test_root() / run / "game.log";
        touch(game_log, kGameLog);
    }
    install_crash_handler(test_root() / run / "crash", game_log);
    if (mode != "call") set_crash_graphics(kGraphics); // ("call": a crash before the window is open)
    if (mode == "write" || mode == "log") {
        *reinterpret_cast<volatile int*>(g_zero) = 1;
    } else if (mode == "call") {
        void (*volatile none)() = nullptr;
        none();
    } else if (mode == "main-overflow") {
        g_depth_limit = deep(0);
    } else if (mode == "thread-throw") {
        std::thread worker([] { throw std::runtime_error("the worker's own text"); });
        worker.join();
    } else if (mode == "thread-overflow") {
        std::thread worker([] { g_depth_limit = deep(0); });
        worker.join();
    } else if (mode == "secret") {
        volatile char form[64] = {};
        for (std::size_t i = 0; kStackTexts[0][i]; ++i) form[i] = kStackTexts[0][i];
        std::thread worker([] {
            volatile char request[64] = {};
            for (std::size_t i = 0; kStackTexts[1][i]; ++i) request[i] = kStackTexts[1][i];
            g_go = 1;
            for (;;) Sleep(1000 + request[0]);
        });
        worker.detach();
        while (!g_go.load()) Sleep(1);
        *reinterpret_cast<volatile int*>(g_zero) = form[0];
    } else if (mode == "two") {
        std::thread a([] {
            while (!g_go.load()) {
            }
            *reinterpret_cast<volatile int*>(g_zero + 8) = 1;
        });
        std::thread b([] {
            while (!g_go.load()) {
            }
            Sleep(1);
            *reinterpret_cast<volatile int*>(g_zero + 16) = 2;
        });
        g_go = 1;
        a.join();
        b.join();
    }
    return 99; // (no crash)
}

// --------------------------------------------------------------- the parent
// This program again as `--child MODE RUN` (its output into NUL); its exit
// code (a minute at most).
DWORD run_child(const std::string& mode, const std::string& run) {
    wchar_t self[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    std::wstring line = L"\"" + std::wstring(self) + L"\" --child " + std::wstring(mode.begin(), mode.end()) + L" " +
                        std::wstring(run.begin(), run.end());
    std::filesystem::create_directories(test_root() / run); // (the game's folder of the child's crash folder)
    SECURITY_ATTRIBUTES inherit{sizeof inherit, nullptr, TRUE};
    const HANDLE nul = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr);
    check(nul != INVALID_HANDLE_VALUE, mode + ": NUL opens");
    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = startup.hStdOutput = startup.hStdError = nul;
    PROCESS_INFORMATION process{};
    const bool started = CreateProcessW(self, line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process) != FALSE;
    CloseHandle(nul);
    check(started, mode + ": the child starts");
    DWORD code = 0;
    if (WaitForSingleObject(process.hProcess, 60000) != WAIT_OBJECT_0) {
        TerminateProcess(process.hProcess, 1);
        WaitForSingleObject(process.hProcess, 10000);
        code = 0xFFFFFFFF;
    } else {
        GetExitCodeProcess(process.hProcess, &code);
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return code;
}

// What a crash leaves besides crash.log's entry.
enum class Report {
    Dump,        // the minidump (the marker names it)
    DumpAndLog,  // the minidump and the game log's copy
    CrashLogOnly // neither could be written: the marker names crash.log
};

std::size_t count_of(const std::string& text, const std::string& part) {
    std::size_t n = 0;
    for (auto at = text.find(part); at != std::string::npos; at = text.find(part, at + part.size())) ++n;
    return n;
}

bool ends_with(const std::string& text, const std::string& end) {
    return text.size() >= end.size() && text.compare(text.size() - end.size(), end.size(), end) == 0;
}

// A child that crashes as `mode`: its exit code, crash.log's one entry (with
// `expect` in it and a last line naming the report's files, or why there are
// none), the dump and the log's copy, the marker and the notice it gives.
// Returns the marker's name (the dump's, or crash.log).
std::string handler_run(const std::string& mode, const std::string& run, DWORD exit_code, const std::string& expect, Report want = Report::Dump) {
    const auto dir = test_root() / run / "crash";
    if (want == Report::CrashLogOnly) {
        // The dump's name taken for the next 40 seconds (a folder of that
        // name, not empty: the child's start prunes the old reports): the
        // dump cannot be written; the child has no game log.
        const long long now = (long long)std::time(nullptr);
        for (long long t = now - 2; t <= now + 40; ++t) {
            char stamp[32];
            crash_stamp(t, stamp);
            const auto taken = dir / (std::string(stamp) + ".dmp");
            std::filesystem::create_directories(taken);
            touch(taken / "taken");
        }
    }
    const DWORD code = run_child(mode, run);
    std::ostringstream hex;
    hex << std::hex << code;
    check(code == exit_code, run + ": exit code 0x" + hex.str());
    const std::string log = read_all(dir / "crash.log");
    check(count_of(log, " UTC  DW4_PC ") == 1, run + ": one entry in crash.log: " + log.substr(0, 400));
    const std::string graphics = "\r\n  graphics: Vendor, Card/PCIe, OpenGL 3.3.0 Driver 1.2; window 1280x960 no\r\n  #00 ";
    check(count_of(log, "graphics:") == (mode == "call" ? 0u : 1u) && (mode == "call" || log.find(graphics) != std::string::npos),
          run + ": the graphics line in crash.log: " + log.substr(0, 400));
    check(log.find(expect) != std::string::npos, run + ": crash.log has \"" + expect + "\": " + log.substr(0, 400));
    const std::string marker = read_all(dir / "pending.txt");
    if (want == Report::CrashLogOnly) {
        const auto last = log.rfind("\r\n  no dump (error ");
        check(last != std::string::npos && ends_with(log, ")\r\n") && log.find(", log", last) == std::string::npos &&
                  log.find("no log copy", last) == std::string::npos,
              run + ": crash.log's last line says why there is no dump: " + log.substr(last == std::string::npos ? 0 : last));
        check(marker == "crash.log", run + ": the marker names crash.log: " + marker);
    } else {
        check(marker.size() > 14 && marker.rfind("dw4_crash_", 0) == 0 && ends_with(marker, ".dmp"), run + ": the marker names the dump: " + marker);
        const std::string stem = marker.substr(0, marker.size() - 4);
        const std::string last = "\r\n  report " + marker + (want == Report::DumpAndLog ? ", log " + stem + ".log" : "") + "\r\n";
        check(ends_with(log, last), run + ": crash.log's last line names the report: " + log.substr(log.size() > 200 ? log.size() - 200 : 0));
        const std::string dump = read_all(dir / marker);
        check(dump.size() > 1000 && dump.rfind("MDMP", 0) == 0, run + ": the dump, " + std::to_string(dump.size()) + " bytes");
        if (want == Report::DumpAndLog) check(read_all(dir / (stem + ".log")) == kGameLog, run + ": the game log's copy");
        else check(!std::filesystem::exists(dir / (stem + ".log")), run + ": no log copy without a game log");
    }
    install_crash_handler(dir, {});
    const auto notice = take_crash_notice();
    check(notice && notice->file == marker && notice->text.find(marker) != std::string::npos, run + ": the notice");
    return marker;
}

// The "secret" child's dump: none of the stacks' text (no 8 characters of it
// in a row), but the crashing thread's stack still holds addresses in the
// program (the return addresses a debugger's stack walk reads).
void stack_text_checks(const std::string& dump) {
    for (const char* text : kStackTexts) {
        const std::string whole(text);
        for (std::size_t at = 0; at + 8 <= whole.size(); at += 4)
            check(dump.find(whole.substr(at, 8)) == std::string::npos, "secret: the dump holds \"" + whole.substr(at, 8) + "\" of \"" + whole + "\"");
    }
    void* const base = const_cast<char*>(dump.data());
    MINIDUMP_DIRECTORY* entry = nullptr;
    void* data = nullptr;
    ULONG size = 0;
    check(MiniDumpReadDumpStream(base, ExceptionStream, &entry, &data, &size) && size >= sizeof(MINIDUMP_EXCEPTION_STREAM), "secret: the exception");
    const ULONG32 thread = static_cast<const MINIDUMP_EXCEPTION_STREAM*>(data)->ThreadId;
    check(MiniDumpReadDumpStream(base, ModuleListStream, &entry, &data, &size) && size >= sizeof(ULONG32) + sizeof(MINIDUMP_MODULE),
          "secret: the module list");
    const MINIDUMP_MODULE& program = static_cast<const MINIDUMP_MODULE_LIST*>(data)->Modules[0]; // (the first module: the program)
    check(MiniDumpReadDumpStream(base, ThreadListStream, &entry, &data, &size) && size >= sizeof(ULONG32), "secret: the thread list");
    const auto* threads = static_cast<const MINIDUMP_THREAD_LIST*>(data);
    int returns = -1;
    for (ULONG32 i = 0; i < threads->NumberOfThreads && (i + 1) * sizeof(MINIDUMP_THREAD) + sizeof(ULONG32) <= size; ++i) {
        const MINIDUMP_MEMORY_DESCRIPTOR& stack = threads->Threads[i].Stack;
        if (threads->Threads[i].ThreadId != thread) continue;
        check(std::size_t(stack.Memory.Rva) + stack.Memory.DataSize <= dump.size(), "secret: the stack lies inside the dump");
        returns = 0;
        for (ULONG32 at = 0; at + 8 <= stack.Memory.DataSize; at += 8) {
            ULONG64 value = 0;
            std::memcpy(&value, dump.data() + stack.Memory.Rva + at, sizeof value);
            if (value >= program.BaseOfImage && value - program.BaseOfImage < program.SizeOfImage) ++returns;
        }
    }
    check(returns >= 2, "secret: the crashing thread's stack keeps addresses in the program: " + std::to_string(returns));
}

void handler_runs() {
    // A write through a null pointer (the game's DW4_TEST_CRASH=N).
    handler_run("write", "write", 0xC0000005, "(access violation writing 0x0000000000000000) at ");
    // The same with a game log: its copy beside the dump.
    handler_run("log", "log", 0xC0000005, "(access violation writing 0x0000000000000000) at ", Report::DumpAndLog);
    // No dump and no log copy: crash.log's entry and a marker naming it.
    handler_run("write", "no-dump", 0xC0000005, "(access violation writing 0x0000000000000000) at ", Report::CrashLogOnly);
    // A call through a null function pointer: the stack walk goes on from the
    // caller's return address (frame #01 and on).
    handler_run("call", "call", 0xC0000005, "running code at 0x0000000000000000) at 0x0000000000000000\r\n  #00 0x0000000000000000\r\n  #01 ");
    // An exception that leaves a std::thread's function: abort(), with its text.
    handler_run("thread-throw", "thread-throw", 3, "uncaught C++ exception: the worker's own text");
    // A stack overflow, in the main thread and in a worker thread: the reporter thread writes the report.
    handler_run("main-overflow", "main-overflow", 0xC00000FD, "(stack overflow) at ");
    handler_run("thread-overflow", "thread-overflow", 0xC00000FD, "(stack overflow) at ");
    // Two threads crash at once: one complete report.
    for (const char* run : {"two-1", "two-2", "two-3"}) handler_run("two", run, 0xC0000005, "(access violation writing 0x00000000000000");
    // Text on two threads' stacks (the game's account forms lie in its main
    // thread's): the dump keeps none of it, but the return addresses.
    const std::string secret = handler_run("secret", "secret", 0xC0000005, "(access violation writing 0x0000000000000000) at ");
    stack_text_checks(read_all(test_root() / "secret" / "crash" / secret));
}
#endif

} // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    if (argc >= 4 && std::string(argv[1]) == "--child") return child(argv[2], argv[3]);
    _putenv_s("DW4_NO_CRASH_HANDLER", "1");
#else
    (void)argc;
    (void)argv;
    setenv("DW4_NO_CRASH_HANDLER", "1", 1);
#endif
    const auto dir = test_root();
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir / "notices");
    try {
        stamps();
        notices(dir / "notices");
        foreign_names(dir / "foreign");
#ifdef _WIN32
        run_marks(dir / "marks" / "crash");
        handler_runs();
#endif
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        std::filesystem::remove_all(dir, ec);
        return 1;
    }
    std::filesystem::remove_all(dir, ec);
    std::cout << "crash_report: " << checks << " checks passed\n";
    return 0;
}
