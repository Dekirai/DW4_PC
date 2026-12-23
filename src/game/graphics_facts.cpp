#include "graphics_facts.hpp"

#include <cmath>
#include <cstdio>
#include <ctime>

namespace dw4::game {

std::string clean_gl_string(std::string_view text) {
    constexpr std::size_t kMost = 120;
    std::string out;
    for (const char c : text.substr(0, kMost)) out += static_cast<unsigned char>(c) < 0x20 || c == 0x7F ? ' ' : c;
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out.empty() ? "unknown" : out;
}

namespace {
std::string samples_text(int samples) { return samples > 1 ? std::to_string(samples) + "x" : "off"; }
const char* on_off(bool on) { return on ? "on" : "off"; }
} // namespace

std::string graphics_line(const GraphicsFacts& f) {
    const std::string version = clean_gl_string(f.gl.version);
    std::string line = clean_gl_string(f.gl.vendor) + ", " + clean_gl_string(f.gl.renderer) + ", ";
    // (OpenGL ES says so in its version string.)
    line += (version.rfind("OpenGL", 0) == 0 ? "" : "OpenGL ") + version;
    line += "; window " + std::to_string(f.width) + "x" + std::to_string(f.height) + (f.fullscreen ? ", full screen, " : ", ");
    if (f.display_hz > 0) {
        char hz[32];
        // (59.94 stays readable, 144 has no decimals.)
        const double whole = std::round(f.display_hz);
        std::snprintf(hz, sizeof hz, std::abs(f.display_hz - whole) < 0.005 ? "%.0f Hz" : "%.2f Hz", f.display_hz);
        line += hz;
    } else {
        line += "unknown Hz";
    }
    line += "; anti-aliasing " + samples_text(f.msaa) + " (asked " + samples_text(f.msaa_asked) + ")";
    line += std::string("; vsync ") + on_off(f.swap_interval != 0) + " (asked " + on_off(f.vsync_asked) + "), " +
            (f.fps_limit > 0 ? "limit " + std::to_string(f.fps_limit) : std::string("no limit")) + ", smooth motion " + on_off(f.smooth_motion);
    const auto& o = f.options;
    char bias[32];
    std::snprintf(bias, sizeof bias, "%.2f", double(o.lod_bias));
    line += std::string("; ") + (is_original_graphics(o) ? "Original" : is_modernized_graphics(o) ? "Modernized" : "Custom") + ": textures " +
            texture_quality_name(o.texture_quality) + ", filter " + texture_filter_name(o.texture_filter) + ", LOD bias " + bias + ", sharpening " +
            sharpening_name(o.sharpening) + ", shadows " + shadow_quality_name(o.shadow_quality);
    line += "; texture memory " + std::to_string(o.texture_memory_mb) + " MiB";
    line += f.pack ? "; texture pack: " + std::to_string(f.pack_textures) + " textures" : std::string("; no texture pack");
    line += std::string("; reset notification ") + on_off(f.reset_notification);
    return line;
}

std::string local_time_text() {
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    if (localtime_s(&local, &now) != 0) return "unknown time";
#else
    if (!localtime_r(&now, &local)) return "unknown time";
#endif
    char text[32];
    return std::strftime(text, sizeof text, "%Y-%m-%d %H:%M:%S", &local) ? text : "unknown time";
}

} // namespace dw4::game
