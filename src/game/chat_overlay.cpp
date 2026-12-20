// The online chat on the PC (chat_overlay.hpp).
#include "chat_overlay.hpp"

#include "game_font.hpp"
#include "host_view.hpp"
#include "online/session.hpp"
#include "settings.hpp"

#include "dw4/engine/managers.hpp"
#include "dw4/textures.hpp"

#include <SDL3/SDL_opengl.h>
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>

namespace dw4::game {
namespace chat = online::chat;

namespace {
ImU32 im_colour(std::uint32_t rgba, float alpha) {
    const float a = float(rgba & 0xFFu) * std::clamp(alpha, 0.0f, 1.0f);
    return IM_COL32((rgba >> 24) & 0xFFu, (rgba >> 16) & 0xFFu, (rgba >> 8) & 0xFFu, unsigned(a + 0.5f));
}

// The box's place and size (the chat design 5.1): the window's left edge
// (on 16:9 it starts in the bar beside the 4:3 picture), its foot at 62 % of
// the height: above the quick panel that opens over player 1's status
// panel, below the quest timer. Rows of 11 / 480 of the height at scale 100.
constexpr float kBoxFoot = 0.62f;
constexpr float kRowOf480 = 11.0f;

// The label's colour (the channel the line goes to).
std::uint32_t label_colour(const std::string& label) {
    if (label == "Instance") return 0x8CC8FFFFu;
    if (label == "Party") return 0x7DE67DFFu;
    if (label == "Notice") return 0xFFD24BFFu;
    if (label == "Global") return chat::kGlobalColour;
    if (label == "Command") return 0xB9B9B9FFu;
    if (label.starts_with("To ") || label == "Whisper" || label == "Reply") return 0xFFA0D2FFu;
    return 0xFFFFFFFFu;
}
} // namespace

std::u16string to_u16(std::u32string_view text) {
    std::u16string out;
    out.reserve(text.size());
    // (The chat's characters are all in the BMP: chat_charset.txt.)
    for (const char32_t c : text) out.push_back(c <= 0xFFFF ? char16_t(c) : u'?');
    return out;
}

bool GameText::ready(const engine::FontImage& font) {
    if (!font.binding || !font.binding->image.document()) return false;
    const void* image = &font.binding->image;
    if (texture_ && font_ == &font && image_ == image) return true;
    if (failed_ && font_ == &font) return false;
    if (texture_) {
        GLuint old = texture_;
        glDeleteTextures(1, &old);
        texture_ = 0;
    }
    font_ = &font;
    image_ = image;
    failed_ = true;
    RgbaImage atlas;
    try {
        atlas = decode_igb_texture(*font.binding->image.document(), font.binding->image.reference());
    } catch (const std::exception& error) {
        std::printf("chat: the game font's atlas does not decode: %s\n", error.what());
        return false;
    }
    if (atlas.width == 0 || atlas.height == 0 || atlas.rgba.size() < std::size_t(atlas.width) * atlas.height * 4) return false;
    GLuint name = 0;
    glGenTextures(1, &name);
    glBindTexture(GL_TEXTURE_2D, name);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, GLsizei(atlas.width), GLsizei(atlas.height), 0, GL_RGBA, GL_UNSIGNED_BYTE, atlas.rgba.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    texture_ = name;
    failed_ = false;
    // (The rows' height: the chat's characters, not the font's button cells.)
    ascent_ = descent_ = 0;
    bool first = true;
    for (const char32_t c : chat::charset()) {
        const auto found = font.glyphs.find(std::uint32_t(c));
        if (found == font.glyphs.end() || found->second.height <= 0) continue;
        const float top = found->second.y_offset + found->second.height, foot = found->second.y_offset;
        ascent_ = first ? top : std::max(ascent_, top);
        descent_ = first ? foot : std::min(descent_, foot);
        first = false;
    }
    if (height() <= 0) ascent_ = font.line_height > 0 ? font.line_height : 1.0f, descent_ = 0;
    return true;
}

float GameText::width(std::u16string_view text) const {
    // The pen's advance (a caret after a space stands after the space).
    return font_ ? overlay_advance(*font_, text) : 0.0f;
}

void GameText::draw(ImDrawList* draw, std::u16string_view text, float x, float top, float scale, std::uint32_t rgba, float alpha,
                    bool outline, std::size_t split, std::uint32_t rgba_split) const {
    if (!draw || !font_ || !texture_ || text.empty() || alpha <= 0) return;
    const TextRun run = overlay_text(*font_, text);
    const std::size_t split_quads = run.first_quad[std::min(split, text.size())];
    const ImTextureRef texture(ImTextureID(static_cast<std::uintptr_t>(texture_)));
    const auto quads = [&](float dx, float dy, ImU32 first, ImU32 rest) {
        for (std::size_t q = 0; q < run.quads.size(); ++q) {
            const auto& quad = run.quads[q];
            ImVec2 p[4], uv[4];
            for (std::size_t k = 0; k < 4; ++k) {
                p[k] = ImVec2(x + dx + quad.corner[k][0] * scale, top + dy + (ascent_ - quad.corner[k][1]) * scale);
                uv[k] = ImVec2(quad.uv[k][0], quad.uv[k][1]);
            }
            draw->AddImageQuad(texture, p[0], p[1], p[2], p[3], uv[0], uv[1], uv[2], uv[3], q < split_quads ? first : rest);
        }
    };
    if (outline) {
        // (A thin dark outline like the name tags'.)
        const float o = std::max(1.0f, scale * height() / 18.0f);
        const ImU32 dark = im_colour(0x000000FFu, alpha * 0.8f);
        for (const auto& [dx, dy] : {std::pair{-o, 0.0f}, std::pair{o, 0.0f}, std::pair{0.0f, -o}, std::pair{0.0f, o}}) quads(dx, dy, dark, dark);
    }
    quads(0, 0, im_colour(rgba_split, alpha), im_colour(rgba, alpha));
}

// ---- The keys.

bool ChatOverlay::event(const SDL_Event& e, online::Session* session, bool available, const Settings& settings, double now,
                        SDL_Window* window) {
    if (!line_.is_open()) {
        if (!available || !session || e.type != SDL_EVENT_KEY_DOWN || e.key.repeat) return false;
        if (e.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI)) return false;
        // (Online the chat key wins over a game binding of the same key.)
        if (e.key.scancode == settings.chat_key) {
            open(false, window);
            return true;
        }
        if (e.key.scancode == SDL_SCANCODE_KP_DIVIDE) {
            open(true, window);
            return true;
        }
        return false;
    }
    if (!session) return false;
    switch (e.type) {
    case SDL_EVENT_TEXT_INPUT: {
        const std::string_view text = e.text.text ? e.text.text : "";
        // (The opening key's own character, should the system still deliver it.)
        if (swallow_ && chat::length(text) == 1) {
            swallow_ = false;
            return true;
        }
        swallow_ = false;
        session->chat_tab_reset();
        (void)line_.insert(text);
        return true;
    }
    case SDL_EVENT_MOUSE_WHEEL:
        scroll_by(e.wheel.y > 0 ? 3 : e.wheel.y < 0 ? -3 : 0);
        return true;
    case SDL_EVENT_KEY_DOWN: break;
    default: return false;
    }
    // (F1 opens the menu, which closes the line; F11 the full screen.)
    if (e.key.key == SDLK_F1 || e.key.key == SDLK_F11) return false;
    if (e.key.scancode != SDL_SCANCODE_TAB) session->chat_tab_reset();
    const bool ctrl = (e.key.mod & SDL_KMOD_CTRL) != 0;
    switch (e.key.scancode) {
    case SDL_SCANCODE_ESCAPE:
        if (!e.key.repeat) close(window);
        break;
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER:
        if (!e.key.repeat) submit(*session, now, window);
        break;
    case SDL_SCANCODE_BACKSPACE: line_.backspace(); break;
    case SDL_SCANCODE_DELETE: line_.erase(); break;
    case SDL_SCANCODE_LEFT: line_.left(); break;
    case SDL_SCANCODE_RIGHT: line_.right(); break;
    case SDL_SCANCODE_HOME: line_.home(); break;
    case SDL_SCANCODE_END: line_.end(); break;
    case SDL_SCANCODE_UP: line_.up(); break;
    case SDL_SCANCODE_DOWN: line_.down(); break;
    case SDL_SCANCODE_TAB: line_.set(session->chat_tab(line_.text())); break;
    case SDL_SCANCODE_PAGEUP: scroll_by(long(std::max<std::size_t>(page_, 2) - 1)); break;
    case SDL_SCANCODE_PAGEDOWN: scroll_by(-long(std::max<std::size_t>(page_, 2) - 1)); break;
    case SDL_SCANCODE_V:
        if (ctrl)
            if (char* clip = SDL_GetClipboardText()) {
                // (One line: a pasted line break ends the paste.)
                std::string text(clip);
                SDL_free(clip);
                text = text.substr(0, text.find_first_of("\r\n"));
                (void)line_.insert(text);
            }
        break;
    default: break;
    }
    // Every other key is the line's too: typing never reaches the game.
    return true;
}

void ChatOverlay::update(bool available, SDL_Window* window) {
    swallow_ = false;
    if (line_.is_open() && !available) close(window);
}

void ChatOverlay::open(bool command, SDL_Window* window) {
    if (command) line_.open_command();
    else line_.open();
    swallow_ = true;
    scroll_ = 0;
    unread_.seen_up_to(last_seq_);
    start_text_input(window, false, false, true);
}

void ChatOverlay::close(SDL_Window* window) {
    line_.close();
    closed_ = true;
    scroll_ = 0;
    // (An F1 field that wants the typing keeps SDL's text input.)
    if (window && !(ImGui::GetCurrentContext() && ImGui::GetIO().WantTextInput)) SDL_StopTextInput(window);
}

void ChatOverlay::submit(online::Session& session, double now, SDL_Window* window) {
    switch (session.chat_submit(line_.text(), now)) {
    case chat::Action::none:
        line_.clear();
        close(window);
        break;
    case chat::Action::send:
        line_.sent();
        close(window);
        break;
    case chat::Action::set_channel: line_.clear(); break;
    case chat::Action::local: break; // (the refusal is in the box; the text stays for a fix)
    }
}

void ChatOverlay::scroll_by(long rows) {
    if (rows >= 0) scroll_ += std::size_t(rows);
    else scroll_ = scroll_ > std::size_t(-rows) ? scroll_ - std::size_t(-rows) : 0;
}

// ---- The box.

void ChatOverlay::draw(const chat::Log& log, const std::string& label, const engine::FontImage* font, const Settings& settings, bool hide,
                       double now) {
    if (&log != log_ || log.last_seq() < last_seq_) {
        log_ = &log;
        unread_ = {};
        scroll_ = 0;
    }
    last_seq_ = log.last_seq();
    if (!font || !text_.ready(*font)) {
        if (!logged_font_ && log.size() > 0) {
            std::printf("chat: the game font is not loaded: the box waits for it\n");
            logged_font_ = true;
        }
        return;
    }
    const bool typing = line_.is_open();
    if (hide && settings.chat_hide_in_scenes && !typing) return;
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    if (display.x <= 0 || display.y <= 0) return;
    const float row = display.y * kRowOf480 / 480.0f * float(settings.chat_scale) / 100.0f;
    const float scale = row * 0.8f / text_.height();
    const float pad = row * 0.35f;
    const float left = row * 0.5f;
    const float width = std::min(display.x - 2 * left, std::max(display.x * 0.4f, display.y * 0.55f));
    const auto measure = [&](std::u32string_view run) { return text_.width(to_u16(run)) * scale; };

    chat::BoxInput in;
    in.mode = chat::parse_box_mode(settings.chat_box);
    in.typing = typing;
    in.system_lines = settings.chat_system_lines;
    in.global = settings.chat_global;
    in.timestamps = settings.chat_timestamps;
    in.show_seconds = settings.chat_fade;
    in.scroll = scroll_;
    in.now = now;
    in.lower_chat = lower_chat_;
    const auto view = chat::box_view(log, in, width - 2 * pad, measure);
    scroll_ = view.scroll;
    page_ = typing ? in.rows_typing : in.rows;
    // (Hidden in a scene the box returned above: what came meanwhile and
    // faded is missed, the marker tells once the box is back.)
    unread_.drawn(log, view, now);

    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    const float foot = display.y * kBoxFoot;
    const float input_height = typing ? row + pad : 0;
    float top = foot - input_height - float(view.rows.size()) * row - 2 * pad;
    if (view.visible) {
        float strongest = 0;
        for (const auto& r : view.rows) strongest = std::max(strongest, r.alpha);
        const float panel = typing || scroll_ > 0 ? 0.62f : 0.42f * strongest;
        // (The game's message windows: a dark blue, translucent.)
        draw->AddRectFilled(ImVec2(left, top), ImVec2(left + width, foot), im_colour(0x101A38FFu, panel), row * 0.3f);
        if (typing || scroll_ > 0)
            draw->AddRect(ImVec2(left, top), ImVec2(left + width, foot), im_colour(0x8CA0D2FFu, 0.7f), row * 0.3f, 0, std::max(1.0f, row / 14));
        float y = top + pad;
        for (const auto& r : view.rows) {
            const std::uint32_t colour = chat::line_colour(*r.line);
            const std::uint32_t name = settings.chat_name_colours ? chat::name_colour(*r.line) : colour;
            text_.draw(draw, to_u16(r.text), left + pad, y + row * 0.1f, scale, colour, r.alpha, true, r.name, name);
            y += row;
        }
        if (scroll_ > 0) {
            const std::u16string more = u"(more below: PageDown)";
            const float w = text_.width(more) * scale * 0.8f;
            text_.draw(draw, more, left + width - pad - w, foot - input_height - row * 0.85f, scale * 0.8f, 0xB9B9B9FFu, 1.0f);
        }
    }
    if (typing) {
        // The input line: "(Lobby) " in the channel's colour, the text, the caret.
        const float y = foot - pad - row;
        draw->AddLine(ImVec2(left + pad, y - pad * 0.5f), ImVec2(left + width - pad, y - pad * 0.5f), im_colour(0x8CA0D2FFu, 0.5f));
        const std::u16string tag = to_u16(U"(") + std::u16string(label.begin(), label.end()) + u") ";
        const float tag_width = text_.width(tag) * scale;
        text_.draw(draw, tag, left + pad, y + row * 0.1f, scale, label_colour(label), 1.0f);
        const std::u16string typed = to_u16(line_.chars());
        const float x0 = left + pad + tag_width, room = width - 2 * pad - tag_width;
        const float caret = text_.width(std::u16string_view(typed).substr(0, line_.cursor())) * scale;
        // (A line longer than the room scrolls with the caret.)
        const float shift = std::max(0.0f, caret - room + row * 0.5f);
        draw->PushClipRect(ImVec2(x0, y - pad), ImVec2(left + width - pad, y + row + pad), true);
        text_.draw(draw, typed, x0 - shift, y + row * 0.1f, scale, 0xFFFFFFFFu, 1.0f);
        if (std::fmod(now, 1.0) < 0.6)
            draw->AddRectFilled(ImVec2(x0 - shift + caret, y + row * 0.08f), ImVec2(x0 - shift + caret + std::max(1.0f, row / 12), y + row * 0.92f),
                                im_colour(0xFFFFFFFFu, 0.9f));
        draw->PopClipRect();
    }
    // "2 new": whispers and party lines the box did not show.
    if (!typing) {
        const std::string marker = unread_.text(now);
        if (!marker.empty()) {
            const std::u16string text(marker.begin(), marker.end());
            const float w = text_.width(text) * scale + 2 * pad;
            const float y = view.visible ? foot + pad * 0.5f : foot - row - pad;
            draw->AddRectFilled(ImVec2(left, y), ImVec2(left + w, y + row + pad * 0.5f), im_colour(0x101A38FFu, 0.62f), row * 0.3f);
            text_.draw(draw, text, left + pad, y + row * 0.1f + pad * 0.25f, scale, 0xFFA0D2FFu, 1.0f);
        }
    }
}

void ChatOverlay::draw_notice(const chat::Log& log, const engine::FontImage* font, double now) {
    notices_.take(log, now);
    const auto shown = notices_.current(now);
    if (shown.text.empty() || !font || !text_.ready(*font)) return;
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    // About 2.5 times the box's text, "Notice" in gold above, at most two
    // lines, over everything (also the F1 menu and the loading screens).
    const float row = display.y * kRowOf480 / 480.0f * 2.5f;
    const float scale = row * 0.8f / text_.height();
    const auto measure = [&](std::u32string_view run) { return text_.width(to_u16(run)) * scale; };
    auto lines = chat::wrap(online::wire::decode_utf8(shown.text).value_or(U"?"), display.x * 0.85f, measure);
    if (lines.size() > 2) lines.resize(2);
    const float title_scale = scale * 0.6f, title_row = row * 0.6f;
    const float height = title_row + row * float(lines.size());
    float y = display.y * 0.32f - height * 0.5f;
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    draw->AddRectFilled(ImVec2(0, y - row * 0.3f), ImVec2(display.x, y + height + row * 0.3f), im_colour(0x000000FFu, 0.55f * shown.alpha));
    const std::u16string title = u"Notice";
    text_.draw(draw, title, (display.x - text_.width(title) * title_scale) * 0.5f, y, title_scale, 0xFFD24BFFu, shown.alpha);
    y += title_row;
    for (const auto& line : lines) {
        const std::u16string text = to_u16(line);
        text_.draw(draw, text, (display.x - text_.width(text) * scale) * 0.5f, y, scale, 0xFFFFFFFFu, shown.alpha);
        y += row;
    }
}

#ifdef DW4_ONLINE_DEV
void ChatOverlay::preview(std::string_view mode, const engine::FontImage* font, const Settings& settings, double now) {
    static chat::Log log;
    // ("faded": a frozen clock and lines of several ages, the box mid-fade.)
    static double start = now;
    const bool faded = mode == "faded";
    if (log.size() == 0) {
        using C = online::wire::ChatChannel;
        static const double kAges[] = {30, 30, 20, 10.25, 4, 2, 1};
        std::size_t k = 0;
        const auto add = [&](C channel, std::string name, std::string text, std::uint8_t flags = 0, std::string other = {}) {
            chat::Line line;
            line.channel = channel;
            line.sender_name = std::move(name);
            line.other = std::move(other);
            line.text = std::move(text);
            line.flags = flags;
            line.at = faded ? start - kAges[std::min(k++, std::size(kAges) - 1)] : now;
            line.wall = std::int64_t(std::time(nullptr));
            line.local = channel == C::system;
            line.toast = channel == C::system;
            log.add(std::move(line));
        };
        add(C::system, "", "ann joined your instance.");
        add(C::room, "kim", "Anyone up for the Goblin Pass boss?", online::wire::Chat::staff);
        add(C::instance, "ann", "On my way!", online::wire::Chat::friend_);
        add(C::whisper_from, "ann", "Meet me at the gate.");
        add(C::whisper_to, "", "See you there.", 0, "ann");
        add(C::room, "bob", "The Bomb Mines are much harder with four players, bring "
                            "some Recovery Floppies and keep the Digivolve gauge full before the last room.");
        add(C::global, "lee", "Anyone selling a Gold Floppy?");
        if (mode == "notice") add(C::notice, "", "Server restart at 20:00. Please finish your quests before then.");
    }
    Settings shown = settings;
    if (!faded) shown.chat_fade = 0; // (always: the screenshot comes long after the lines)
    if (mode == "typing" && !line_.is_open()) {
        line_.open();
        line_.set("/w ann Thanks, see you at the gate!");
    }
    draw(log, mode == "typing" ? "To ann" : "Goblin Pass", font, shown, false, faded ? start : now);
    if (mode == "notice") draw_notice(log, font, now);
}
#endif

} // namespace dw4::game
