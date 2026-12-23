#pragma once

// A reset of the graphics driver (docs/DEVELOPMENT.md "A graphics reset"):
// Windows restarts the driver when the card does not answer for about two
// seconds, and every OpenGL object of every program is gone then. The window
// asks for a context that says so (GL_ARB_robustness: lose the context on a
// reset, game_main.cpp open_game_window), the loop asks it once per pass,
// and this guard decides: wait until the driver is back, make the context
// and every object again once, and else end the game in the normal way, with
// everything saved.
//
// No OpenGL and no SDL in here: the parts that need them are handed in
// (ResetHost), so tests/gl_reset_tests.cpp runs every way through it.
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dw4::game {

struct ResetHost {
    // glGetGraphicsResetStatus: 0 (GL_NO_ERROR) without a reset, else
    // whose fault it was for as long as the driver is not back.
    std::function<unsigned()> status;
    // A new context, current, the lost one gone; false and why otherwise.
    std::function<bool(std::string& why)> new_context;
    // Every object made again in it; throws when it cannot.
    std::function<void()> rebuild;
    std::function<double()> now;        // seconds
    std::function<void(double)> wait;   // seconds
    std::function<void(const std::string&)> log;
    std::function<std::string()> where; // the stage and the frame, for the log
};

class ResetGuard {
public:
    // The driver gets this long to come back; the game is rebuilt once in
    // this time, a second reset within it ends the game.
    static constexpr double kWaitSeconds = 2.0, kQuietSeconds = 300.0;

    enum class Outcome {
        none,    // no reset
        rebuilt, // the game goes on in a new context
        ended    // the game must end: reason() says why, no OpenGL call may follow
    };
    // Once per pass, before its first OpenGL call.
    Outcome check(const ResetHost& host);
    const std::string& reason() const { return reason_; }
    // The resets seen in this run.
    int count() const { return count_; }

private:
    std::optional<double> last_;
    std::string reason_;
    int count_ = 0;
};

// Whether a context tells about resets, from its GL_RESET_NOTIFICATION_STRATEGY
// (-1 when it wrote nothing) and the error that reading it left. A context
// that does not know the question says GL_INVALID_ENUM; one that writes
// nothing for another reason is lost already: it does tell, and must be asked.
bool tells_resets(int strategy, unsigned error);

// The log's words for a status ("this game's commands", "another program",
// "an unknown cause").
const char* reset_cause(unsigned status);

// DW4_TEST_GL_RESET=[status]FRAME[:stuck|:nocontext|:noshader|:memory][,...] (test
// runs): at that frame the status says a reset as a driver would (nothing
// touches the driver): it clears after two asks, or never (stuck); then no new
// context can be made (nocontext), or its shaders do not compile (noshader).
// memory: no reset, the renderer sees a made-up GL_OUT_OF_MEMORY.
// "status" before the frame ("status5"): at that frame of the screens before
// the game (the LAN lobby) instead of the game's.
struct ResetTest {
    enum class Kind { plain, stuck, nocontext, noshader, memory };
    int frame = 0;
    Kind kind = Kind::plain;
    bool status_screen = false;
    bool operator==(const ResetTest&) const = default;
};
// In frame order; entries that are none are left out.
std::vector<ResetTest> parse_reset_tests(std::string_view list);

// What the player reads: after a rebuild (a notice), and at the end (a
// message box after the normal shutdown).
inline constexpr const char* kResetNotice = "The graphics driver was reset. The game goes on.";
inline constexpr const char* kResetEnd = "The graphics driver stopped working and could not be restarted. The game was closed. "
                                         "Progress since your last save may be lost.";
// The program's exit code after such an end.
inline constexpr int kGraphicsLostExit = 4;

} // namespace dw4::game
