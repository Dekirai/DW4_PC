#pragma once

// The crash report (docs/DEVELOPMENT.md "Crash reports"; for players
// docs/PLAYER_GUIDE.md "Files next to the program" and README.md "Reporting
// problems"): a crash leaves its traces in the crash folder of the game's
// folder (app_root()/crash) and the next start names them in a notice, so a
// player can attach them to a bug report.
//  - Windows: an unhandled exception (an access violation, a stack overflow
//    in any thread, ...), an uncaught C++ exception (std::terminate in the
//    main thread, the abort() it ends in on other threads: with the
//    exception's text), abort() or an invalid parameter of a C runtime
//    function writes one entry in crash.log (the time, the build, the
//    exception, the faulting address and the call stack as module+offset;
//    its last line names the report's files or why one is missing), a
//    minidump (dw4_crash_<date>_<time>.dmp: the threads' stacks and registers
//    and the loaded modules; no heap memory, and of the stacks only the
//    values a stack walk reads, return addresses and stack pointers, the
//    rest zeroed: the main thread's stack holds the account forms; so no
//    saves, settings or logins) and, when the game's lines go to
//    saves/game.log, a copy of that log up to the crash
//    (dw4_crash_<date>_<time>.log). crash.log's entry and the
//    marker come first, the slower steps after them. One report per run: a
//    second thread that crashes meanwhile waits for the process's end. A
//    stack overflow's report is written by a thread of its own (made at the
//    install, it only waits): the faulting thread has too little stack left.
//  - Android: a fatal signal (SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT,
//    SIGTRAP) writes a small text report (dw4_crash_<date>_<time>.txt: the
//    signal, the faulting address, pc / lr / sp and a backtrace as
//    library+offset) and the same crash.log entry, then hands the signal on
//    to the handler before it (Android's debuggerd still writes its
//    tombstone and the process ends as before). The report's first line and
//    the marker use write(2) and arithmetic only; crash.log's entry, the
//    registers (dladdr) and the backtrace (the unwinder) take locks, so they
//    come after them, the backtrace last.
// The newest kKeep reports stay; older ones are removed at the next start.
// When no report file could be written, the marker names crash.log.
// DW4_NO_CRASH_HANDLER=1 installs nothing (sanitizer and debugger runs; the
// notice of an earlier crash still shows).
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace dw4::game {

struct CrashNotice {
    std::string title;
    std::string text;
    std::string file; // the report's file name (dw4_crash_..., or crash.log; in the crash folder)
};

// At the start of main, after the program output's routing: `folder` the
// crash folder (app_root()/"crash"), `game_log` the file the game's lines go
// to (copied beside a Windows dump; empty: none). Reads and removes the last
// run's marker first (take_crash_notice).
void install_crash_handler(const std::filesystem::path& folder, const std::filesystem::path& game_log);
// The game's lines go to `game_log` from now on (a start from a console that
// leaves it, leave_console).
void set_crash_game_log(const std::filesystem::path& game_log);
// The graphics line of this run (graphics_facts.hpp), one line of every
// crash.log entry written from now on (Android: also of the text report).
// Kept in a fixed buffer: the handler only reads it.
void set_crash_graphics(std::string_view line);

// The last run's crash, once (install_crash_handler read it); nullopt when the
// last run ended without one.
std::optional<CrashNotice> take_crash_notice();
bool crash_notice_waits(); // there is one to take

// Test runs only (a --smoke-test run): DW4_TEST_CRASH=FRAME[:abort|:call]
// ends the run at that frame as a crash would (a write through a null
// pointer, abort(), or a call through a null function pointer), so the
// handler and the next start's notice can be checked.
void test_crash_at(int frame);

// The mark of a run that plays the game (Windows; nothing elsewhere: Android
// ends an app in the background as it likes): crash/running.txt, held open
// while the game runs and removed at its normal end. A run that was killed,
// or that went with the graphics driver (it ends the program without an
// exception, so the handler above writes no report), leaves it, and the next
// start says so. It also counts the troubles in a row: each run left like that
// and each reset of the driver (gl_reset.hpp), so one run can bring two.
class RunMark {
public:
    RunMark() = default;
    RunMark(const RunMark&) = delete;
    RunMark& operator=(const RunMark&) = delete;
    ~RunMark() { end(); }
    // `reported`: the last run left a crash report, whose notice comes
    // instead. A second game from the same folder leaves the first one's
    // mark alone and has none.
    void begin(const std::filesystem::path& folder, bool reported);
    // The graphics line of a last run that did not end normally (maybe
    // empty); nullopt when it did.
    const std::optional<std::string>& left() const { return left_; }
    // The troubles in a row before this run; forget_trouble starts the count again.
    int trouble() const { return trouble_; }
    void forget_trouble();
    void graphics(std::string_view line); // this run's graphics line
    // The graphics driver was reset in this run: written at once, a second
    // reset may end the program.
    void note_reset();
    void end();                           // the normal end
    // The game's window (its HWND): when Windows ends the session (a shutdown
    // or a sign-out with the game open), it ends the program after telling its
    // window so, which counts as a normal end. (A message Windows sends, not
    // posts: SDL's message hook never sees it.)
    void watch(void* window);

private:
    void write(bool running);
    std::filesystem::path file_;
    void* handle_ = nullptr;
    std::optional<std::string> left_;
    std::string graphics_;
    int trouble_ = 0, resets_ = 0;
};
// The notice for left().
inline constexpr const char* kLeftRunNotice =
    "The last run did not end normally. If the screen went black, the graphics driver was reset.";

// The crash folder's report names (tests): dw4_crash_YYYYMMDD_HHMMSS from a
// calendar time; stores and arithmetic only (async-signal-safe), seconds since
// 1970 UTC.
void crash_stamp(long long unix_seconds, char (&out)[32]);

} // namespace dw4::game
