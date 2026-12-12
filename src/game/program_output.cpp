#include "program_output.hpp"

#include <cstdio>
#include <iostream>
#include <system_error>

#if defined(_WIN32) && defined(DW4_GAME_WINDOWED)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <fcntl.h>
#include <io.h>
#include <share.h>
#include <sys/stat.h>
#endif

namespace dw4::game {

#if defined(_WIN32) && defined(DW4_GAME_WINDOWED)
namespace {
// route_program_output attached this process to the console it was started
// from (leave_console detaches it).
bool g_attached = false;

// A standard handle the starter gave this process (a pipe, a file, a console
// it shares): its output stays there.
bool usable(HANDLE handle) {
    return handle != nullptr && handle != INVALID_HANDLE_VALUE && GetFileType(handle) != FILE_TYPE_UNKNOWN;
}

// stderr writes where stdout writes: one file object, one position, the lines
// in order. (A stream without a handle must never be written to: the C runtime
// ends the program at the first line, as Engine::log's std::cerr would.)
void stderr_to_stdout() {
    FILE* stream = nullptr;
    if (freopen_s(&stream, "NUL", "w", stderr) != 0) return;
    if (_fileno(stdout) >= 0 && _fileno(stderr) >= 0) _dup2(_fileno(stdout), _fileno(stderr));
    std::setvbuf(stderr, nullptr, _IONBF, 0);
}

// stdout into log_file, written anew (the one before kept as
// <stem>.previous<ext>), unbuffered (a crash loses no line); else into NUL (a
// folder the game cannot write to: the lines go nowhere). Returns the file's
// name, "" for NUL.
std::string stdout_to_log(const std::filesystem::path& log_file) {
    std::error_code error;
    std::filesystem::create_directories(log_file.parent_path(), error);
    if (std::filesystem::exists(log_file, error)) {
        auto previous = log_file;
        previous.replace_extension(".previous" + log_file.extension().string());
        std::filesystem::rename(log_file, previous, error);
    }
    // stdout on NUL first (a descriptor of its own), then the log file's
    // descriptor in its place, opened for others to read while the game runs
    // (an editor, the crash report's copy): _wfreopen_s's file would be this
    // process's alone. Others may read it, never write it: a second game
    // started from the same folder can neither move it aside nor open it, and
    // writes into NUL as before (with write sharing it would empty this
    // game's log and both would write into it).
    FILE* stream = nullptr;
    if (freopen_s(&stream, "NUL", "w", stdout) != 0) return {};
    int fd = -1;
    if (_wsopen_s(&fd, log_file.c_str(), _O_WRONLY | _O_CREAT | _O_TRUNC | _O_TEXT, _SH_DENYWR, _S_IREAD | _S_IWRITE) == 0) {
        const bool moved = _dup2(fd, _fileno(stdout)) == 0;
        _close(fd);
        if (moved) {
            std::setvbuf(stdout, nullptr, _IONBF, 0);
            const auto text = log_file.u8string();
            return std::string(text.begin(), text.end());
        }
    }
    return {};
}
} // namespace

std::string route_program_output(const std::filesystem::path& log_file) {
    if (usable(GetStdHandle(STD_OUTPUT_HANDLE))) {
        // ("> out.txt" in a console gives a Windows program stdout only.)
        if (!usable(GetStdHandle(STD_ERROR_HANDLE))) {
            stderr_to_stdout();
            std::cerr.clear();
        }
        return {};
    }
    FILE* stream = nullptr;
    std::string where;
    if (AttachConsole(ATTACH_PARENT_PROCESS) && freopen_s(&stream, "CONOUT$", "w", stdout) == 0) {
        // (The prompt of cmd or PowerShell does not wait for a Windows program: the lines come after it.)
        where = "the console it was started from";
        g_attached = true;
    } else {
        where = stdout_to_log(log_file);
    }
    stderr_to_stdout();
    std::cout.clear();
    std::cerr.clear();
    if (g_attached) std::cout << '\n';
    return where;
}

std::string leave_console(const std::filesystem::path& log_file, const std::string& program) {
    if (!g_attached) return {};
    g_attached = false;
    const auto text = log_file.u8string();
    std::cout << program << ": the game runs; its lines go to " << std::string(text.begin(), text.end()) << '\n' << std::flush;
    const std::string where = stdout_to_log(log_file);
    stderr_to_stdout();
    std::cout.clear();
    std::cerr.clear();
    // (The console's Ctrl+C, Ctrl+Break and closing no longer reach this process.)
    FreeConsole();
    return where;
}
#else
std::string route_program_output(const std::filesystem::path&) { return {}; }
std::string leave_console(const std::filesystem::path&, const std::string&) { return {}; }
#endif

} // namespace dw4::game
