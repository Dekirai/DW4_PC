#pragma once

// The graphics line of the game's log and of every crash.log entry: the card,
// its driver and the options in use, so a player's report names them. One
// line, no OpenGL in here (the tests check the text): the renderer hands in
// the driver's three strings, game_main.cpp the rest. Nothing in it says who
// plays or where the game lies: no folder, no file and no pack name (a path
// may hold a person's name), only whether a texture pack is there and how
// many textures it has.
#include "graphics_options.hpp"

#include <cstddef>
#include <string>
#include <string_view>

namespace dw4::game {

// GL_VENDOR, GL_RENDERER and GL_VERSION as the driver gives them (a null
// string: empty). NVIDIA's version string carries the driver's version.
struct GlStrings {
    std::string vendor, renderer, version;
};

struct GraphicsFacts {
    GlStrings gl;
    int width = 0, height = 0; // the window in pixels
    bool fullscreen = false;
    double display_hz = 0;     // 0: unknown
    int msaa = 0, msaa_asked = 0;
    bool vsync_asked = false;
    int swap_interval = 0;     // what the driver took (0: no vsync)
    int fps_limit = 0;         // 0: none
    bool smooth_motion = false;
    GraphicsOptions options;
    bool pack = false;
    std::size_t pack_textures = 0;
    bool reset_notification = false; // the driver tells the game about a reset (gl_reset.hpp)
};

// A driver's string for the log: control characters become blanks, at most
// 120 characters; "unknown" when there is none.
std::string clean_gl_string(std::string_view text);

// "<vendor>, <renderer>, OpenGL <version>; window 1920x1080, full screen,
// 144 Hz; anti-aliasing 4x (asked 4x); vsync off (asked off), limit 110,
// smooth motion on; Custom: textures ultra, filter ..., ...; texture memory
// 4096 MiB; texture pack: 1697 textures; reset notification on"
std::string graphics_line(const GraphicsFacts& facts);

// This machine's local time for a log line: "2026-12-22 19:10:05".
std::string local_time_text();

} // namespace dw4::game
