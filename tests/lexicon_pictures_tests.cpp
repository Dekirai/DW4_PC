// The Digimon Lexicon's pictures (lexicon_pictures.hpp).
// Without game data: what every kind is drawn as. With it (argument 1) and an
// OpenGL 3.3 context (a hidden window; skipped where there is none):
// - all: the 34 small pictures from the disc's files, none empty, none cut,
//   no two alike, and what one costs the picture it is made in.
// - kept: read back from the folder, a damaged, a cut, a wrong and an empty
//   file made again, let go unasked, nothing written without a folder.
// - stage: a kind met in a running stage from that stage's own model, one a
//   second, none while a scene runs, none for a model that is not there.
// - turning: the large figure of every kind at any size, turning, never cut at
//   the edge, let go when nobody asks.
// - renderer: the window's picture and the OpenGL state before and after, with
//   multisampling, sharpening and trilinear textures; nothing left behind.
// - lost: another context, and none any more.
// - damaged: a file of the disc that cannot be read ends nothing.
// --gles: the same with an OpenGL ES 3.0 context, as on Android (skipped where
// the driver has none). --only NAME: one of the parts above.
// --pictures FOLDER writes the pictures as files instead of testing.
#include "lexicon_pictures.hpp"

#include "gl_renderer.hpp"
#include "lexicon_data.hpp"
#include "texture_pack.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <SDL3/SDL_opengl_glext.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {
using namespace dw4::engine;
using namespace dw4::game;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
double ms_since(Clock::time_point start) { return std::chrono::duration<double, std::milli>(Clock::now() - start).count(); }
std::string name_of(int kind) { return std::string(lexicon_kind(kind)->name) + " (" + std::to_string(kind) + ")"; }

void sources() {
    std::set<std::string> models;
    for (int kind = 1; kind <= kLexiconKinds; ++kind) {
        const auto* source = lexicon_model_source(kind);
        check(source && source->model && source->file, "a source for kind " + std::to_string(kind));
        const auto* of = lexicon_kind_of_model(source->model);
        check(of && of->id == kind, std::string(source->model) + " is no model of " + name_of(kind));
        check(models.insert(source->model).second, std::string(source->model) + " is drawn for two kinds");
    }
    check(!lexicon_model_source(0) && !lexicon_model_source(-1) && !lexicon_model_source(kLexiconKinds + 1), "no kind, no source");
}

// ------------------------------------------------------------------ the window

bool es{}; // the context is an OpenGL ES one

struct Window {
    SDL_Window* window{};
    SDL_GLContext context{};
    static constexpr int kWidth = 640, kHeight = 360;

    explicit Window(int samples) {
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, es ? 0 : 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, es ? SDL_GL_CONTEXT_PROFILE_ES : SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, samples > 1 ? 1 : 0);
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, samples > 1 ? samples : 0);
        window = SDL_CreateWindow("lexicon pictures", kWidth, kHeight, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
        if (window) context = SDL_GL_CreateContext(window);
        if (context) SDL_GL_SetSwapInterval(0);
    }
    ~Window() {
        if (context) SDL_GL_DestroyContext(context);
        if (window) SDL_DestroyWindow(window);
    }
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;
    void other_context() {
        const auto fresh = SDL_GL_CreateContext(window);
        check(fresh != nullptr, "another context");
        SDL_GL_MakeCurrent(window, fresh);
        SDL_GL_DestroyContext(context);
        context = fresh;
    }
};

// ------------------------------------------------------------------ pictures

struct Image {
    int width{}, height{};
    std::vector<std::uint8_t> rgba; // the top row first
    const std::uint8_t* at(int x, int y) const { return &rgba[(std::size_t(y) * std::size_t(width) + std::size_t(x)) * 4]; }
    bool operator==(const Image&) const = default;
};
Image image_of(const LexiconPicture& picture) {
    check(picture.u0 == 0 && picture.u1 == 1 && picture.v0 == 1 && picture.v1 == 0, "a figure's picture stands upright in its texture");
    Image out{picture.width, picture.height};
    static const auto make = reinterpret_cast<PFNGLGENFRAMEBUFFERSPROC>(SDL_GL_GetProcAddress("glGenFramebuffers"));
    static const auto bind = reinterpret_cast<PFNGLBINDFRAMEBUFFERPROC>(SDL_GL_GetProcAddress("glBindFramebuffer"));
    static const auto hang = reinterpret_cast<PFNGLFRAMEBUFFERTEXTURE2DPROC>(SDL_GL_GetProcAddress("glFramebufferTexture2D"));
    static const auto status = reinterpret_cast<PFNGLCHECKFRAMEBUFFERSTATUSPROC>(SDL_GL_GetProcAddress("glCheckFramebufferStatus"));
    static const auto away = reinterpret_cast<PFNGLDELETEFRAMEBUFFERSPROC>(SDL_GL_GetProcAddress("glDeleteFramebuffers"));
    const int width = picture.width, height = picture.height;
    std::vector<std::uint8_t> rows(std::size_t(width) * std::size_t(height) * 4);
    GLint bound = 0;
    GLuint own = 0;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &bound);
    make(1, &own);
    bind(GL_READ_FRAMEBUFFER, own);
    hang(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, picture.texture, 0);
    check(glIsTexture(picture.texture) && status(GL_READ_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, "the picture is a texture");
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rows.data());
    bind(GL_READ_FRAMEBUFFER, GLuint(bound));
    away(1, &own);
    check(glGetError() == GL_NO_ERROR, "reading a picture");
    const std::size_t row = std::size_t(width) * 4;
    for (int y = height - 1; y >= 0; --y) out.rgba.insert(out.rgba.end(), rows.begin() + std::ptrdiff_t(std::size_t(y) * row), rows.begin() + std::ptrdiff_t(std::size_t(y + 1) * row));
    return out;
}
// The backdrop alone, as the header describes it: a round glow.
std::array<float, 3> backdrop(const Image& image, int x, int y) {
    const float w = float(image.width), h = float(image.height);
    const float reach = std::hypot(w * 0.5f, h * 0.55f) * 0.8f;
    const float part = std::min(std::hypot(float(x) + 0.5f - w * 0.5f, float(y) + 0.5f - h * 0.55f) / reach, 1.0f);
    return {54 + (17 - 54) * part, 87 + (24 - 87) * part, 136 + (38 - 136) * part};
}
// Whether the figure is there: not the backdrop, and not its shadow, which is
// the backdrop darkened (all three colours by the same part).
bool figure_at(const Image& image, int x, int y, float tolerance) {
    const auto* p = image.at(x, y);
    const auto b = backdrop(image, x, y);
    const float part = std::min((float(p[0]) + float(p[1]) + float(p[2])) / (b[0] + b[1] + b[2]), 1.0f);
    for (int c = 0; c < 3; ++c)
        if (std::abs(float(p[c]) - b[std::size_t(c)] * part) > tolerance) return true;
    return false;
}
struct Shape {
    double share{}; // of the picture
    int left{}, right{}, top{}, bottom{}; // free pixels on each side
    std::size_t colours{};
};
Shape shape_of(const Image& image) {
    Shape s{0, image.width, image.width, image.height, image.height, 0};
    std::size_t count = 0;
    std::set<std::uint32_t> colours;
    bool opaque = true;
    for (int y = 0; y < image.height; ++y)
        for (int x = 0; x < image.width; ++x) {
            const auto* p = image.at(x, y);
            opaque &= p[3] == 255;
            if (!figure_at(image, x, y, 6)) continue;
            ++count;
            colours.insert(std::uint32_t(p[0]) >> 3 | std::uint32_t(p[1]) >> 3 << 8 | std::uint32_t(p[2]) >> 3 << 16);
            s.left = std::min(s.left, x);
            s.right = std::min(s.right, image.width - 1 - x);
            s.top = std::min(s.top, y);
            s.bottom = std::min(s.bottom, image.height - 1 - y);
        }
    check(opaque, "a picture is opaque");
    s.share = double(count) / double(image.width) / double(image.height);
    s.colours = colours.size();
    return s;
}
double difference(const Image& a, const Image& b) {
    double sum = 0;
    for (std::size_t i = 0; i < a.rgba.size(); ++i) sum += std::abs(int(a.rgba[i]) - int(b.rgba[i]));
    return sum / double(a.rgba.size());
}

// ------------------------------------------------------------------ the rig

struct Rig {
    std::string data;
    std::unique_ptr<Engine> engine;
    std::unique_ptr<GlRenderer> renderer;
    std::unique_ptr<LexiconPictures> pictures = std::make_unique<LexiconPictures>();
    fs::path folder = fs::temp_directory_path() / ("dw4_lexicon_pictures_tests_" + std::to_string(SDL_GetPerformanceCounter() % 1'000'000));
    double seconds = 100;
    std::vector<double> costs; // of each pass that made something, in ms

    explicit Rig(const std::string& from) : data(from), engine(std::make_unique<Engine>(from)), renderer(std::make_unique<GlRenderer>()) {}
    ~Rig() {
        pictures.reset();
        renderer.reset();
        engine.reset();
        std::error_code error;
        fs::remove_all(folder, error);
    }
    fs::path cache() const { return folder / "cache"; }
    void fresh(bool kept) {
        // (As at the next start: the renderer forgets with it.)
        pictures = std::make_unique<LexiconPictures>();
        renderer = std::make_unique<GlRenderer>();
        if (kept) pictures->configure(cache(), 0x1234abcdull);
        costs.clear();
    }
    void pass(double step = 1.0 / 60) {
        seconds += step;
        const auto before = pictures->work();
        const auto start = Clock::now();
        pictures->pass(*renderer, *engine, seconds);
        const double cost = ms_since(start);
        costs.push_back(cost);
        const auto after = pictures->work();
        check(after.made + after.read <= before.made + before.read + 1, "at most one small picture in a pass");
        check(glGetError() == GL_NO_ERROR, "no OpenGL error");
        renderer->end_picture();
    }
    // Passes until `ready`, with the worker's time between them.
    template <class Ready> void until(const std::string& what, Ready&& ready, double step = 1.0 / 60) {
        const auto start = Clock::now();
        while (!ready()) {
            if (ms_since(start) > 60'000) throw std::runtime_error(what + ": not within a minute");
            pass(step);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    Image small(int kind) {
        std::optional<LexiconPicture> picture;
        until("the picture of " + name_of(kind), [&] { return (picture = pictures->small(kind)).has_value(); });
        return image_of(*picture);
    }
    Image large(int kind, int width, int height) {
        std::optional<LexiconPicture> picture;
        until("the large picture of " + name_of(kind), [&] {
            picture = pictures->large(kind, width, height);
            return picture && picture->width == width && picture->height == height;
        });
        return image_of(*picture);
    }
    void rest() {
        until("the rest", [&] { return pictures->work().resting && pictures->work().small_there == 0; }, 0.5);
    }
    void start(const std::string& stage) {
        const auto cards = folder / "cards";
        for (const char* card : {"Card A", "Card B"}) fs::create_directories(cards / card);
        engine = std::make_unique<Engine>(data);
        engine->set_card_root(cards);
        CardSetting none;
        none.mode = CardSetting::Mode::none;
        engine->set_card_setting(0, none);
        engine->set_card_setting(1, none);
        engine->cheats() = Cheats{};
        engine->cheats().fast_loading = true;
        engine->set_port_events(false);
        auto& sys = *engine->get<GameSystem>();
        sys.direct_start = true;
        sys.players[0].digimon = "p_agumon";
        sys.players[0].joined = true;
        for (std::size_t slot = 1; slot < sys.players.size(); ++slot) sys.players[slot].joined = false;
        sys.ninzu = 1;
        engine->request_stage(stage);
    }
    std::vector<DrawItem> items;
    FrameCamera camera;
    Vec4f clear{};
    void step() {
        std::array<dw4::PadSample, 4> pads{};
        pads[0].connected = true;
        engine->step(pads);
        if (!engine->held()) engine->render(items, camera, clear);
    }
    // The scene into the window, as the game draws it after each pass.
    void draw() {
        const Viewport all{0, 0, Window::kWidth, Window::kHeight};
        renderer->render(items, camera, clear, all, all, Window::kWidth, Window::kHeight);
    }
    bool playing() const {
        const auto* self = engine->get<ModelCtrlManager>()->player(0);
        return !engine->loading() && engine->stage_active() && self && self->generated;
    }
    void into(const std::string& stage) {
        start(stage);
        int frames = 0;
        while (!playing() && ++frames < 6000) step();
        check(frames < 6000, stage + " is up");
    }
    std::size_t files() const {
        std::size_t count = 0;
        std::error_code error;
        for (fs::recursive_directory_iterator it(cache(), error), end; !error && it != end; it.increment(error)) count += it->is_regular_file();
        return count;
    }
};

double median(std::vector<double> values) {
    if (values.empty()) return 0;
    std::sort(values.begin(), values.end());
    return values[values.size() / 2];
}

// ------------------------------------------------------------------ the parts

std::map<int, Image> all(Rig& r) {
    r.fresh(true);
    std::map<int, Image> out;
    std::vector<double> longest;
    std::size_t nothing = 0;
    for (int kind = 1; kind <= kLexiconKinds; ++kind) {
        const std::size_t before = r.costs.size();
        const auto image = r.small(kind);
        longest.push_back(*std::max_element(r.costs.begin() + std::ptrdiff_t(before), r.costs.end()));
        const auto s = shape_of(image);
        const std::string who = name_of(kind) + ": ";
        check(image.width == LexiconPictures::kSmallSide && image.height == image.width, who + "the size");
        check(s.share > 0.08 && s.share < 0.85, who + "the figure covers " + std::to_string(int(s.share * 100)) + " % of its picture");
        check(s.colours > 40, who + "only " + std::to_string(s.colours) + " colours");
        const int free = std::min({s.left, s.right, s.top, s.bottom}), side = image.width;
        check(free >= side / 40, who + "it reaches the edge");
        // As large as it goes: one way or the other it fills the picture.
        check(std::min(s.left + s.right, s.top + s.bottom) <= side / 4, who + "it is small in its picture");
        for (const auto& [other, seen] : out) check(difference(image, seen) > 2, who + "looks like " + name_of(other));
        out.emplace(kind, image);
        nothing += s.share == 0;
    }
    check(nothing == 0, "no picture is empty");
    r.until("the files", [&] { return r.pictures->work().written == std::size_t(kLexiconKinds); });
    const auto work = r.pictures->work();
    check(work.made == std::size_t(kLexiconKinds) && work.read == 0 && work.failures == 0, "34 made, none read, none failed");
    check(work.loads == std::size_t(kLexiconKinds), "each model got ready once");
    std::cout << "  the longest pass of a picture: median " << median(longest) << " ms, at most " << *std::max_element(longest.begin(), longest.end())
              << " ms (" << work.longest_at << ")\n";
    // (A frame of the game is 16.7 ms. The median: another program's load is
    // not this one's.)
    check(median(longest) < 16.6, "a picture costs less than a frame");
    r.rest();
    check(r.renderer->texture_count() == 0, "no texture of a figure stays in the renderer");
    return out;
}

void kept(Rig& r, const std::map<int, Image>& before) {
    check(r.files() == std::size_t(kLexiconKinds), "34 files");
    r.fresh(true);
    for (int kind = 1; kind <= kLexiconKinds; ++kind) check(r.small(kind) == before.at(kind), name_of(kind) + ": the kept picture is the one that was made");
    auto work = r.pictures->work();
    check(work.read == std::size_t(kLexiconKinds) && work.made == 0 && work.loads == 0, "all read, none made, no file of the disc opened");
    // Unasked they go after a while, and come again.
    check(work.small_there >= 20, "those shown stay");
    r.rest();
    check(r.small(9) == before.at(9), "one let go comes again");
    check(r.pictures->work().made == 0, "... from its file");

    // Damaged in six ways: made again, the others read.
    const auto cut = [&](int kind, auto&& change) {
        const auto file = r.pictures->file(kind);
        std::ifstream in(file, std::ios::binary);
        std::vector<char> bytes((std::istreambuf_iterator<char>(in)), {});
        in.close();
        check(bytes.size() > 1000, "a file of some size");
        change(bytes);
        std::ofstream(file, std::ios::binary | std::ios::trunc).write(bytes.data(), std::streamsize(bytes.size()));
    };
    r.fresh(true);
    cut(1, [](auto& bytes) { bytes.resize(bytes.size() / 2); });
    cut(2, [](auto& bytes) { bytes.clear(); });
    cut(6, [](auto& bytes) { bytes.resize(bytes.size() - 40); });
    cut(3, [](auto& bytes) { std::fill(bytes.begin() + 100, bytes.end() - 100, char(0x5a)); });
    cut(4, [](auto& bytes) { bytes[16] = 0x7f; }); // (a picture of two billion pixels a row)
    const std::vector<std::uint8_t> dot(4, 0);
    check(TexturePack::write_png(r.pictures->file(5), dot.data(), 1, 1, 4), "a picture of another size");
    check(r.files() == std::size_t(kLexiconKinds), "still 34 files");
    for (int kind = 1; kind <= 7; ++kind) check(r.small(kind) == before.at(kind), name_of(kind) + ": the same picture again");
    r.until("the files", [&] { return r.pictures->work().written == 6; });
    work = r.pictures->work();
    check(work.made == 6 && work.read == 1 && work.failures == 0, "six made again, one read");
    r.fresh(true);
    for (int kind = 1; kind <= 5; ++kind) check(r.small(kind) == before.at(kind), name_of(kind) + ": and kept");
    check(r.pictures->work().read == 5, "all five read");
    // Another disc's pictures lie beside them.
    const auto file = r.pictures->file(1);
    r.pictures->configure(r.cache(), 0x1234abceull);
    check(r.pictures->file(1) != file && r.pictures->file(1).filename() == file.filename(), "another disc, another folder");

    // Without a folder: made, and nothing is written anywhere.
    const auto files = r.files();
    r.fresh(false);
    check(r.pictures->file(1).empty() && r.small(1) == before.at(1), "a picture without a folder");
    for (int i = 0; i < 40; ++i) r.pass(0.5);
    work = r.pictures->work();
    check(work.made == 1 && work.written == 0 && work.small_there == 1 && r.files() == files, "it stays in memory, no file is written");
    // No kind, no work.
    for (const int kind : {0, -1, kLexiconKinds + 1, 1'000'000}) {
        r.pictures->met(kind);
        check(!r.pictures->small(kind) && !r.pictures->large(kind, 300, 335), "no picture of no kind");
    }
    check(!r.pictures->large(2, 0, 335) && !r.pictures->large(2, 300, -1), "no picture without a size");
    for (int i = 0; i < 20; ++i) r.pass();
    check(r.pictures->work().loads == 1, "and nothing is loaded for it");
}

// Whether the stage's documents hold a model.
bool in_stage(const Engine& engine, const std::string& model) {
    for (const auto& file : engine.loaded_files())
        if (file.document && file.document->info_list_reference)
            for (const auto& element : file.document->object_list(*file.document->info_list_reference))
                if (element)
                    if (const ObjectView info(file.document.get(), *element); info.type() == "beAction2Info" && info.name() == model) return true;
    return false;
}

void stage(Rig& r) {
    r.fresh(false);
    r.into("stag0101");
    std::vector<int> here, away;
    for (int kind = 1; kind <= kLexiconKinds; ++kind) (in_stage(*r.engine, lexicon_model_source(kind)->model) ? here : away).push_back(kind);
    check(here.size() >= 2 && !away.empty(), "the stage has enemies");
    for (int i = 0; i < 1200; ++i) r.step(); // (past its black opening)
    for (int i = 0; i < 10; ++i) r.draw();
    for (const int kind : here) r.pictures->met(kind), r.pictures->met(kind);
    r.pictures->met(away.front());
    double last = -1;
    std::size_t made = 0;
    const auto start = Clock::now();
    for (int i = 0; ms_since(start) < 30'000 && (made < here.size() || i < 600); ++i) {
        r.step();
        r.pass();
        r.draw();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        if (const auto now = r.pictures->work().made; now != made) {
            check(now == made + 1 && (last < 0 || r.seconds - last >= LexiconPictures::kBetweenMet - 1e-6), "at most one a second");
            made = now;
            last = r.seconds;
        }
    }
    const auto work = r.pictures->work();
    check(work.made == here.size(), "each kind met has its picture (" + std::to_string(work.made) + " of " + std::to_string(here.size()) + ")");
    check(work.loads == here.size() && work.failures == 0, "from the stage alone; one that is not there waits for a page");
    for (const int kind : here) {
        const auto picture = r.pictures->small(kind);
        check(picture && shape_of(image_of(*picture)).share > 0.08, name_of(kind) + ": met, and its picture is there at once");
    }
    // (Asked for, it comes from its own file.)
    check(shape_of(r.small(away.front())).share > 0.08, name_of(away.front()) + ": from the disc when a page asks");
    std::cout << "  " << here.size() << " kinds met in stag0101, the longest pass " << work.longest_ms << " ms (" << work.longest_at << ")\n";

    // A boss's entrance: met in it, and nothing is made while its camera runs.
    r.fresh(false);
    r.start("dng101b2");
    int scene = 0;
    bool film = false;
    for (int i = 0; i < 9000 && (film || !scene); ++i) {
        r.step();
        const auto* cameras = r.engine->get<CameraManager>();
        film = r.playing() && cameras && cameras->demo_picture(r.engine->picture_slot());
        if (film && !scene) r.pictures->met(5);
        scene += film;
        r.pass();
        if (i % 4 == 0) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        check(!film || r.pictures->work().made == 0, "nothing is made at a boss's entrance");
    }
    std::cout << "  the boss's entrance: " << scene << " pictures\n";
    check(scene > 100 && !film, "the entrance ran");
    r.until("the boss's picture", [&] {
        r.step();
        return r.pictures->work().made == 1;
    });
    r.engine = std::make_unique<Engine>(r.data);
}

void turning(Rig& r) {
    r.fresh(false);
    std::vector<double> drawn;
    for (int kind = 1; kind <= kLexiconKinds; ++kind) {
        const std::string who = name_of(kind) + ", turning: ";
        auto first = r.large(kind, 150, 168);
        const auto s = shape_of(first);
        check(s.share > 0.03 && s.colours > 40, who + "the figure is there");
        double moved = 0;
        auto pictures = r.pictures->turning().pictures;
        for (int moment = 0; moment < 16; ++moment) {
            // (Sixteen places of the turn, and of the idle motion.)
            r.pictures->large(kind, 150, 168);
            const auto start = Clock::now();
            r.pass(7.39 / 16 + 0.11);
            drawn.push_back(ms_since(start));
            const auto now = *r.pictures->large(kind, 150, 168);
            // (The lower screen draws again only when this says there is a new one.)
            const auto told = r.pictures->turning();
            check(told.id == now.texture && told.pictures > pictures, who + "a new picture that nobody hears of");
            pictures = told.pictures;
            const auto image = image_of(now);
            const auto at = shape_of(image);
            check(std::min({at.left, at.right, at.top, at.bottom}) >= 2, who + "cut at the edge at moment " + std::to_string(moment));
            moved = std::max(moved, difference(first, image));
        }
        check(moved > 1.5, who + "it does not turn");
    }
    std::cout << "  a turning figure's picture: median " << median(drawn) << " ms\n";
    check(median(drawn) < 8, "a turning figure costs less than half a frame");
    // Any size, the next picture already.
    for (const auto& [width, height] : {std::pair{300, 335}, {600, 670}, {335, 90}, {61, 400}, {1, 1}, {900, 1005}}) {
        const auto image = r.large(3, width, height);
        if (width > 50 && height > 50) check(shape_of(image).share > 0.02, "a figure at " + std::to_string(width) + " x " + std::to_string(height));
    }
    r.pictures->large(3, 4096, 2048);
    r.pass();
    const auto huge = r.pictures->large(3, 4096, 2048);
    check(huge && huge->width == GlRenderer::kMaxFigureSide && huge->height == GlRenderer::kMaxFigureSide / 2, "never larger than the largest, the same shape");
    // Nobody asks: it goes after a few pictures, with everything it held.
    for (int i = 0; i < LexiconPictures::kLetGo - 1; ++i) r.pass();
    check(r.pictures->work().large_there, "a page that leaves it out for a moment keeps it");
    r.pictures->large(3, 300, 335);
    r.pass();
    check(r.pictures->large(3, 300, 335).has_value(), "and has it at once");
    for (int i = 0; i < 3 * LexiconPictures::kLetGo; ++i) r.pass();
    check(!r.pictures->work().large_there, "unasked it is let go");
    r.rest();
    check(r.renderer->texture_count() == 0, "with its textures");
    // From one to the next as fast as a thumb goes, and away while it loads.
    for (int i = 0; i < 40; ++i) {
        r.pictures->large(1 + i % kLexiconKinds, 300, 335);
        r.pass();
    }
    r.large(9, 300, 335);
    check(!r.pictures->large(10, 300, 335), "never one kind's picture for another");
    r.pass();
    check(!r.pictures->large(10, 300, 335) && !r.pictures->large(9, 300, 335), "nor while it loads");
    check(shape_of(r.large(30, 300, 335)).share > 0.02, "the last one asked for comes");
    r.pictures->large(12, 300, 335);
    r.pass();
    r.rest();
    check(r.pictures->work().failures == 0, "nothing failed");
}

// ---- the renderer as before

struct State {
    std::vector<int> values;
    bool operator==(const State&) const = default;
};
State state_now() {
    State s;
    static const auto active = reinterpret_cast<PFNGLACTIVETEXTUREPROC>(SDL_GL_GetProcAddress("glActiveTexture"));
    const auto add = [&](GLenum what, int count = 1) {
        GLint v[4]{};
        glGetIntegerv(what, v);
        s.values.insert(s.values.end(), v, v + count);
    };
    add(GL_VIEWPORT, 4), add(GL_SCISSOR_BOX, 4), add(GL_COLOR_WRITEMASK, 4), add(GL_COLOR_CLEAR_VALUE, 4);
    for (const GLenum what : {GL_DRAW_FRAMEBUFFER_BINDING, GL_READ_FRAMEBUFFER_BINDING, GL_CURRENT_PROGRAM, GL_VERTEX_ARRAY_BINDING, GL_ARRAY_BUFFER_BINDING,
                              GL_PIXEL_PACK_BUFFER_BINDING, GL_PIXEL_UNPACK_BUFFER_BINDING, GL_PACK_ALIGNMENT, GL_UNPACK_ALIGNMENT, GL_DEPTH_WRITEMASK,
                              GL_DEPTH_FUNC, GL_CULL_FACE_MODE, GL_FRONT_FACE, GL_BLEND_SRC_RGB, GL_BLEND_DST_RGB, GL_BLEND_SRC_ALPHA, GL_BLEND_DST_ALPHA,
                              GL_BLEND_EQUATION_RGB, GL_BLEND_EQUATION_ALPHA, GL_ACTIVE_TEXTURE, GL_READ_BUFFER})
        add(what);
    for (const GLenum what : {GL_SCISSOR_TEST, GL_BLEND, GL_DEPTH_TEST, GL_CULL_FACE, GL_DITHER, GL_STENCIL_TEST, GL_SAMPLE_ALPHA_TO_COVERAGE})
        s.values.push_back(glIsEnabled(what));
    if (!es) // (no switches of OpenGL ES 3.0)
        for (const GLenum what : {GL_DEPTH_CLAMP, GL_MULTISAMPLE, GL_FRAMEBUFFER_SRGB}) s.values.push_back(glIsEnabled(what));
    GLint unit = 0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &unit);
    for (int i = 0; i < 4; ++i) {
        active(GLenum(GL_TEXTURE0 + i));
        add(GL_TEXTURE_BINDING_2D), add(GL_SAMPLER_BINDING);
    }
    active(GLenum(unit));
    return s;
}
std::vector<std::uint8_t> window_now() {
    std::vector<std::uint8_t> out(std::size_t(Window::kWidth) * Window::kHeight * 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, Window::kWidth, Window::kHeight, GL_RGBA, GL_UNSIGNED_BYTE, out.data());
    return out;
}

// The same picture of the window. (Not to the bit: drawn again with nothing
// between, a driver gives a few pixels one step more or less, and the
// sharpening makes up to four of it.)
bool same_scene(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
    std::size_t other = 0;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (const int by = std::abs(int(a[i]) - int(b[i])); by > 8) return false;
        else other += by != 0;
    return other <= 100;
}

void renderer_as_before(Rig& r) {
    r.into("stag0101");
    for (int i = 0; i < 1200; ++i) r.step(); // (past its black opening)
    check(r.items.size() > 20, "a scene to draw (" + std::to_string(r.items.size()) + " items)");
    for (const bool dressed : {false, true}) {
        r.fresh(true);
        for (const int kind : {1, 17}) fs::remove(r.pictures->file(kind)); // (made in the middle of it)
        GraphicsOptions options;
        if (dressed) {
            options.texture_filter = TextureFilter::aniso4;
            options.lod_bias = -0.5f;
            options.sharpening = Sharpening::high;
        }
        r.renderer->set_graphics(options);
        const Viewport screen{80, 0, 480, 360}, wide{0, 0, Window::kWidth, Window::kHeight};
        const auto draw = [&] {
            r.renderer->render(r.items, r.camera, r.clear, screen, wide, Window::kWidth, Window::kHeight);
            return window_now();
        };
        draw();
        const auto before = draw();
        std::set<std::uint32_t> colours;
        for (std::size_t i = 0; i < before.size(); i += 4) colours.insert(std::uint32_t(before[i]) | std::uint32_t(before[i + 1]) << 8 | std::uint32_t(before[i + 2]) << 16);
        check(colours.size() > 500, "the scene is drawn");
        const auto textures = r.renderer->texture_count(), meshes = r.renderer->mesh_count();
        const auto bytes = r.renderer->texture_stats().original_bytes;
        r.pictures->met(1);
        int made = 0;
        for (int i = 0; i < 400; ++i) {
            r.pictures->large(28, 300 + i % 7, 335);
            if (i > 100) r.pictures->small(17);
            // (Whatever the menus, the second screen or the overlay left there.)
            if (i % 3 == 1) {
                glEnable(GL_SCISSOR_TEST);
                glScissor(3, 4, 50, 60);
                glEnable(GL_BLEND);
                glColorMask(GL_TRUE, GL_FALSE, GL_TRUE, GL_TRUE);
                glDepthFunc(GL_GREATER);
                glClearColor(0.25f, 0.5f, 0.75f, 0.5f);
                glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
                glViewport(1, 2, 3, 4);
            }
            const auto was = state_now();
            const auto shown = window_now();
            const auto done = r.pictures->work().made;
            r.pictures->pass(*r.renderer, *r.engine, r.seconds += 1.0 / 60);
            check(state_now() == was, "the OpenGL state stands as before (pass " + std::to_string(i) + ")");
            check(window_now() == shown, "the window's picture is not touched");
            made += int(r.pictures->work().made - done);
            check(same_scene(draw(), before), "the scene's picture is the same (pass " + std::to_string(i) + ")");
            if (i % 8 == 0) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            if (made == 2 && r.pictures->work().large_there && i > 200) break;
        }
        check(made == 2 && r.pictures->work().large_there, "two small pictures and a large one were made meanwhile");
        r.until("the rest", [&] {
            draw();
            return r.pictures->work().resting && r.pictures->work().small_there == 0;
        }, 0.5);
        for (int i = 0; i < 130; ++i) draw();
        check(r.renderer->texture_count() == textures && r.renderer->mesh_count() == meshes && r.renderer->texture_stats().original_bytes == bytes,
              "nothing of theirs stays in the renderer");
    }
    r.engine = std::make_unique<Engine>(r.data);
}

void lost(Rig& r, Window& window, const std::map<int, Image>& before) {
    // (The folder's was made with other graphics options meanwhile.)
    r.fresh(true);
    fs::remove(r.pictures->file(1));
    check(r.small(1) == before.at(1), "a picture to be kept");
    r.until("its file", [&] { return r.pictures->work().written == 1; });
    auto large = r.large(1, 300, 335);
    const auto look = [&](bool folder) {
        // The host's order: the renderer first, then the pictures.
        window.other_context();
        r.renderer->reset_context();
        r.pictures->context_lost(false);
        check(!r.pictures->small(1) && !r.pictures->large(1, 300, 335), "nothing of the lost context is handed out");
        check(r.small(1) == before.at(1), folder ? "read again" : "made again");
        check(shape_of(r.large(1, 300, 335)).share > 0.02, "and the turning figure is there again");
    };
    look(true);
    check(r.pictures->work().made == 1 && r.pictures->work().read == 1, "from its file");
    look(true);
    r.fresh(false);
    check(r.small(1) == before.at(1), "a picture in memory only");
    r.large(1, 300, 335);
    look(false);
    // In the middle of every step of the making.
    for (int steps = 1; steps < 14; ++steps) {
        r.fresh(true);
        fs::remove(r.pictures->file(8));
        r.pictures->small(8);
        for (int i = 0; i < steps; ++i) {
            r.pass();
            r.pictures->small(8);
            r.pictures->large(8, 120, 134);
            std::this_thread::sleep_for(std::chrono::milliseconds(i % 5 * 10));
        }
        window.other_context();
        r.renderer->reset_context();
        r.pictures->context_lost(false);
        check(r.small(8) == before.at(8), "lost after " + std::to_string(steps) + " passes: it comes all the same");
    }
    // Gone for good: no OpenGL call any more, whoever asks.
    r.large(1, 300, 335);
    r.renderer->forget_context();
    r.pictures->context_lost(true);
    SDL_GL_MakeCurrent(window.window, nullptr);
    for (int i = 0; i < 30; ++i) {
        check(!r.pictures->small(1) && !r.pictures->large(1, 300, 335), "no picture without a context");
        r.pictures->met(2);
        r.pictures->pass(*r.renderer, *r.engine, r.seconds += 0.5);
    }
    r.pictures = std::make_unique<LexiconPictures>();
    r.renderer.reset();
    SDL_GL_MakeCurrent(window.window, window.context);
    r.renderer = std::make_unique<GlRenderer>();
}

void damaged(Rig& r, const std::map<int, Image>& before) {
    // A mod's folder with a file cut in the middle, one of random bytes.
    const auto mod = r.folder / "mod";
    fs::create_directories(mod / "stag0202" / "separate");
    auto bytes = r.engine->resources().read("stag0202/separate/e_arachne.igb");
    std::ofstream(mod / "stag0202/separate/e_arachne.igb", std::ios::binary)
        .write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size() / 3));
    bytes = r.engine->resources().read("stag0202/separate/e_skulgrey.igb");
    for (std::size_t i = 4000; i < bytes.size(); i += 37) bytes[i] = std::uint8_t(i * 7);
    std::ofstream(mod / "stag0202/separate/e_skulgrey.igb", std::ios::binary)
        .write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    auto broken = std::make_unique<Engine>(r.data);
    broken->set_resource_overrides({mod});
    std::swap(r.engine, broken);
    r.fresh(false);
    for (int i = 0; i < 300; ++i) {
        r.pictures->small(15);
        r.pictures->small(14);
        r.pictures->large(15, 300, 335);
        r.pass();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    const auto work = r.pictures->work();
    check(!r.pictures->small(15) && !r.pictures->large(15, 300, 335), "a model that cannot be read has no picture");
    check(work.failures >= 2 && work.failures <= 3, "each is tried once");
    check(r.small(1) == before.at(1), "and the others come");
    std::swap(r.engine, broken);
}

void write_pictures(Rig& r, const fs::path& to) {
    fs::create_directories(to);
    const auto write = [&](const Image& image, const std::string& name) {
        check(TexturePack::write_png(to / name, image.rgba.data(), image.width, image.height, 4), name);
    };
    r.fresh(false);
    for (int kind = 1; kind <= kLexiconKinds; ++kind) {
        char name[64];
        std::snprintf(name, sizeof name, "small_%02d.png", kind);
        write(r.small(kind), name);
        r.large(kind, 600, 670);
        for (int turn = 0; turn < 4; ++turn) {
            std::snprintf(name, sizeof name, "large_%02d_%d.png", kind, turn);
            r.pictures->large(kind, 600, 670);
            r.pass(turn ? 7.39 / 4 : 0.001);
            write(image_of(*r.pictures->large(kind, 600, 670)), name);
        }
    }
    std::cout << "written to " << to.string() << '\n';
}
} // namespace

int main(int argc, char** argv) {
    try {
        std::string data, to, part;
        for (int i = 1; i < argc; ++i) {
            const std::string argument = argv[i];
            if (argument == "--pictures" && i + 1 < argc) to = argv[++i];
            else if (argument == "--only" && i + 1 < argc) part = argv[++i];
            else if (argument == "--gles") es = true;
            else data = argument;
        }
        if (const char* env = std::getenv("DW4_TEST_DATA"); data.empty() && env) data = env;
        sources();
        if (data.empty()) {
            std::cout << "(no game data: the pictures are skipped)\n" << checks << " lexicon picture checks passed\n";
            return 0;
        }
        if (!SDL_Init(SDL_INIT_VIDEO)) {
            std::cout << "(no video: the pictures are skipped: " << SDL_GetError() << ")\n" << checks << " lexicon picture checks passed\n";
            return 0;
        }
        {
            Window window(4);
            if (!window.context) {
                std::cout << "(no such OpenGL context: the pictures are skipped: " << SDL_GetError() << ")\n" << checks << " lexicon picture checks passed\n";
                SDL_Quit();
                return 0;
            }
            Rig r(data);
            if (!to.empty()) {
                write_pictures(r, to);
                SDL_Quit();
                return 0;
            }
            const auto wanted = [&](const char* name) { return part.empty() || part == name; };
            const auto timed = [&](const char* name, auto&& run) {
                const auto start = Clock::now();
                run();
                std::cout << name << ": " << int(ms_since(start)) << " ms" << std::endl;
            };
            std::map<int, Image> pictures;
            timed("all", [&] { pictures = all(r); });
            if (wanted("kept")) timed("kept", [&] { kept(r, pictures); });
            if (wanted("turning")) timed("turning", [&] { turning(r); });
            if (wanted("stage")) timed("stage", [&] { stage(r); });
            if (wanted("renderer")) timed("renderer", [&] { renderer_as_before(r); });
            if (wanted("damaged")) timed("damaged", [&] { damaged(r, pictures); });
            if (wanted("lost")) timed("lost", [&] { lost(r, window, pictures); });
        }
        SDL_Quit();
        std::cout << checks << " lexicon picture checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Lexicon pictures test failure: " << error.what() << '\n';
        return 1;
    }
}
