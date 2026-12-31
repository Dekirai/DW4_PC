#include "lexicon_pictures.hpp"

#include "gl_renderer.hpp"
#include "lexicon_data.hpp"
#include "texture_pack.hpp"
#include "turning_figure.hpp"

#include "dw4/engine/document_store.hpp"
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/igb_document.hpp"
#include "dw4/packages.hpp"
#include "dw4/textures.hpp"
#include "dw4/resources.hpp"

#include <stb_image_write.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <exception>
#include <fstream>
#include <iterator>
#include <mutex>
#include <numbers>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <sys/resource.h>
#endif

namespace dw4::game {

using engine::DrawItem;
using engine::GeometryData;
using engine::Mat4;
using engine::Vec3f;

namespace {

// The small pictures' look: another number when it changes, and the ones an
// older version kept are not read any more.
constexpr int kLook = 1;
constexpr int kSide = LexiconPictures::kSmallSide;
constexpr float kTurned = -0.35f;    // a small one's view, and where the large one's turn starts
constexpr std::size_t kMaxFile = 1u << 20; // a kept picture is a tenth of it

// A dungeon's package holds its enemies' models; four stand in files of their
// own. The smallest file with the model each time.
constexpr LexiconModelSource kSources[] = {
    {"e_goburi", "stag0001"},   {"e_nume", "stag0001"},     {"e_ogre", "stag0001"},
    {"e_scum", "dng102b1"},     {"e_blosso", "dng101b2"},   {"e_cockatri", "stag0001"},
    {"e_mammos", "dng102b3"},   {"e_mecha1", "dng103f1"},   {"f_apocaly", "stagbs01"},
    {"e_tyrano", "stag0202"},   {"e_mummy", "dng204b1"},    {"e_mecha2", "dng308b2"},
    {"e_minotaru", "dng205b1"}, {"e_skulgrey", "stag0202/separate/e_skulgrey.igb"},
    {"e_arachne", "stag0202/separate/e_arachne.igb"},
    {"e_pharaoh", "dng206f1"},  {"e_anomalo", "dng205b3"},  {"f_belvam", "stagbs02"},
    {"e_otama", "dng307b1"},    {"e_geko", "dng308b1"},     {"e_torta", "stag0302/separate/e_torta.igb"},
    {"e_tonogeko", "stag0302/separate/e_tonogeko.igb"},
    {"e_mecha3", "dng309b1"},   {"e_mecha4", "dng412b2"},   {"e_maridevi", "dng310f1"},
    {"e_diabolo", "dng309b4"},  {"f_luce", "stagbs03"},     {"e_infermo", "dng411b2"},
    {"e_megadra", "dng411b1"},  {"e_rare", "dng412b1"},     {"e_mecha5", "dng412b4"},
    {"e_ldknight", "dng412b4"}, {"e_impdra", "stag0404"},   {"f_devl1", "stagbs04"},
};
static_assert(std::size(kSources) == kLexiconKinds);

bool a_kind(int kind) { return kind >= 1 && kind <= kLexiconKinds; }

using Document = std::shared_ptr<const IgbDocument>;

// ------------------------------------------------------------------ the worker

// A kind's model with its idle motion read, ready for its nodes.
struct Model {
    Document document;
    std::unique_ptr<engine::AnimationDatabase> database;
    std::string clip;
    engine::ObjectView root;
};

struct Task {
    enum class What { read, model, write, drop, rest } what{};
    int kind{};
    std::vector<Document> stage;      // model: looked through first
    bool stage_only{};                // ... and nowhere else
    bool large{};                     // model: for the large figure
    std::filesystem::path file;       // read, write
    std::vector<std::uint8_t> pixels; // write: RGBA, the lowest row first
    Model old;                        // drop: a package takes milliseconds to end
};
struct Result {
    Task::What what{};
    int kind{};
    bool done{};
    bool large{};
    Model model;
    std::vector<std::uint8_t> pixels; // read: the same
};

std::optional<Model> model_in(const Document& document, const std::string& name) {
    const auto action = find_info(*document, "beAction2Info", name);
    if (!action) return std::nullopt;
    const auto records = action.list(6);
    const auto database = action.ref(8);
    if (records.empty() || !records.front() || !database) return std::nullopt;
    Model model;
    model.document = document;
    model.root = records.front().ref(11);
    if (!model.root) return std::nullopt;
    model.database = std::make_unique<engine::AnimationDatabase>(database);
    model.clip = idle_clip(find_info(*document, "beModelCtrlInfo", name), action);
    if (model.clip.empty() || !model.database->has_clip(model.clip)) model.clip = model.database->first_clip_name();
    if (!model.database->clip(model.clip)) return std::nullopt; // (decoded here, not in a picture)
    return model;
}

void turn_rows(std::vector<std::uint8_t>& pixels) {
    constexpr std::size_t row = std::size_t(kSide) * 4;
    for (std::size_t y = 0; y < std::size_t(kSide) / 2; ++y)
        std::swap_ranges(pixels.begin() + std::ptrdiff_t(y * row), pixels.begin() + std::ptrdiff_t((y + 1) * row),
                         pixels.end() - std::ptrdiff_t((y + 1) * row));
}

// Reads what is slow to read: the kept pictures, the disc's files. One thing
// at a time, below the game's own threads.
struct Worker {
    std::mutex mutex;
    std::condition_variable wake;
    std::unique_ptr<const MountedResources> resources; // set once, before the first task that reads the disc
    std::deque<Task> tasks;
    std::vector<Result> results;
    std::size_t loads{};
    bool stop{};
    // The package read last, for the next kind out of it (this thread's own).
    std::string file;
    Document document;
    std::thread thread;

    ~Worker() {
        {
            std::lock_guard lock(mutex);
            stop = true;
        }
        wake.notify_all();
        if (thread.joinable()) thread.join();
    }
    void want(Task task, bool first = false) {
        std::lock_guard lock(mutex);
        if (first) tasks.push_front(std::move(task));
        else tasks.push_back(std::move(task));
        if (!thread.joinable()) thread = std::thread([this] { run(); });
        wake.notify_all();
    }
    std::vector<Result> take() {
        std::lock_guard lock(mutex);
        return std::exchange(results, {});
    }
    void run() {
#ifdef _WIN32
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#else
        (void)setpriority(PRIO_PROCESS, 0, 5); // (0: this thread alone, on Linux and Android)
#endif
        std::unique_lock lock(mutex);
        for (;;) {
            wake.wait(lock, [this] { return stop || !tasks.empty(); });
            // (What is being written is written to its end; more is not begun.)
            if (stop) return;
            Task task = std::move(tasks.front());
            tasks.pop_front();
            lock.unlock();
            Result result{task.what, task.kind, false, task.large};
            try {
                switch (task.what) {
                case Task::What::read: result.done = read(task.file, result.pixels); break;
                case Task::What::model: result.done = model(task, result.model); break;
                case Task::What::write: result.done = write(task.file, task.pixels); break;
                case Task::What::drop: break;
                case Task::What::rest:
                    file.clear();
                    document.reset();
                    break;
                }
            } catch (const std::exception& error) {
                std::fprintf(stderr, "lexicon pictures: kind %d: %s\n", task.kind, error.what());
            } catch (...) {
            }
            task = {}; // (its documents go on this thread)
            lock.lock();
            loads += result.what == Task::What::model && result.done;
            if (result.what != Task::What::rest && result.what != Task::What::drop) results.push_back(std::move(result));
        }
    }

    bool model(const Task& task, Model& out) {
        const auto& source = kSources[task.kind - 1];
        for (const auto& held : task.stage)
            if (held)
                if (auto found = model_in(held, source.model)) {
                    out = std::move(*found);
                    return true;
                }
        if (task.stage_only) return false;
        if (file != source.file || !document) {
            document.reset(); // (never two of them)
            document = package(source.file);
            file = source.file;
        }
        auto found = model_in(document, source.model);
        if (!found) throw std::runtime_error(std::string(source.file) + " has no " + source.model);
        out = std::move(*found);
        return true;
    }
    Document package(const std::string& name) const {
        if (name.ends_with(".igb")) return std::make_shared<const IgbDocument>(read_igb_document(resources->read(name)));
        const auto descriptor = load_package_descriptor(*resources, name + ".igb");
        for (const auto& member : descriptor.members)
            if (member.suffix != "/s") return std::make_shared<const IgbDocument>(read_package_member(*resources, member));
        throw std::runtime_error(name + " has no main file");
    }

    // A kept picture; one of another size, a cut or a damaged one is none.
    static bool read(const std::filesystem::path& path, std::vector<std::uint8_t>& pixels) {
        std::error_code error;
        const auto size = std::filesystem::file_size(path, error);
        if (error || size == 0 || size > kMaxFile) return false;
        std::ifstream in(path, std::ios::binary);
        std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
        if (!in.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(bytes.size()))) return false;
        // (The size first: a damaged header asks for no large picture.)
        const auto number = [&](std::size_t at) {
            return std::uint32_t(bytes[at]) << 24 | std::uint32_t(bytes[at + 1]) << 16 | std::uint32_t(bytes[at + 2]) << 8 | bytes[at + 3];
        };
        if (bytes.size() < 24 || number(16) != std::uint32_t(kSide) || number(20) != std::uint32_t(kSide)) return false;
        auto image = TexturePack::read_png(bytes);
        if (!image || image->width != kSide || image->height != kSide) return false;
        pixels = std::move(image->rgba);
        turn_rows(pixels);
        return true;
    }
    static bool write(const std::filesystem::path& path, std::vector<std::uint8_t>& pixels) {
        turn_rows(pixels);
        std::vector<char> bytes;
        const auto add = [](void* out, void* data, int size) {
            auto& to = *static_cast<std::vector<char>*>(out);
            to.insert(to.end(), static_cast<const char*>(data), static_cast<const char*>(data) + size);
        };
        if (!stbi_write_png_to_func(add, &bytes, kSide, kSide, 4, pixels.data(), kSide * 4)) return false;
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        auto partial = path;
        partial += ".tmp";
        {
            std::ofstream out(partial, std::ios::binary | std::ios::trunc);
            if (!out.write(bytes.data(), std::streamsize(bytes.size())) || !out.flush()) {
                out.close();
                std::filesystem::remove(partial, error);
                return false;
            }
        }
        std::filesystem::rename(partial, path, error);
        if (!error) return true;
        std::filesystem::remove(partial, error);
        return false;
    }
};

// ------------------------------------------------------------------ the look

constexpr engine::Vec4f colour(int r, int g, int b) { return {float(r) / 255.0f, float(g) / 255.0f, float(b) / 255.0f, 1.0f}; }
// The backdrop: a glow behind the figure on the dark blue of the menus.
constexpr engine::Vec4f kEdge = colour(17, 24, 38);
constexpr int kGlow[3] = {54, 87, 136};
constexpr float kGlowDown = 0.55f;  // its middle, from the top
constexpr float kGlowReach = 0.8f;  // of the way to the furthest corner

std::uint32_t packed(int r, int g, int b, int a) { return std::uint32_t(r) | std::uint32_t(g) << 8 | std::uint32_t(b) << 16 | std::uint32_t(a) << 24; }

// Circles about the middle in the plane of x and `up` (0: y, 1: z), each with
// its colour; between two of them the colour goes over evenly.
GeometryData rings(std::initializer_list<std::pair<float, std::uint32_t>> circles, bool lying) {
    constexpr int kSteps = 64;
    GeometryData g;
    for (const auto& [radius, own] : circles)
        for (int i = 0; i < kSteps; ++i) {
            const float angle = 2 * std::numbers::pi_v<float> * float(i) / float(kSteps);
            const float x = radius * std::cos(angle), y = radius * std::sin(angle);
            g.positions.push_back(lying ? Vec3f{x, 0, y} : Vec3f{x, y, 0});
            g.colors.push_back(own);
        }
    for (std::uint32_t ring = 0; ring + 1 < circles.size(); ++ring)
        for (std::uint32_t i = 0; i < std::uint32_t(kSteps); ++i) {
            const std::uint32_t next = (i + 1) % std::uint32_t(kSteps), a = ring * std::uint32_t(kSteps), b = a + std::uint32_t(kSteps);
            g.indices.insert(g.indices.end(), {a + i, b + i, b + next, a + i, b + next, a + next});
        }
    g.valid = true;
    return g;
}

void plain(DrawItem& item) {
    auto& s = item.state;
    s.depth_test = s.depth_write = false;
    s.cull_enabled = s.lighting = s.fog = false;
    s.alpha_test = false;
    s.texture_enabled = false;
}

// Where the corners of a figure's skin stand (as the renderer's shader puts them).
void corners(const DrawItem& item, std::vector<Vec3f>& out) {
    const auto& g = *item.geometry;
    for (std::size_t i = 0; i < g.positions.size(); ++i) {
        Vec3f p = g.positions[i];
        if (skinned(item)) {
            Vec3f sum{};
            for (std::size_t k = 0; k < g.weight_count; ++k) {
                const std::size_t at = i * g.weight_count + k;
                if (at >= g.weights.size() || at >= g.blend_indices.size() || g.weights[at] == 0) break;
                if (g.blend_indices[at] < item.palette->size())
                    sum = sum + engine::transform_point(p, (*item.palette)[g.blend_indices[at]]) * g.weights[at];
            }
            p = sum;
        }
        add_point(out, engine::transform_point(p, item.model));
    }
}

// The shadow under a figure: a round one where its feet stand.
struct Ground {
    Vec3f middle{};
    float radius{};
};
Ground ground_of(const std::vector<Vec3f>& points) {
    float low = 1e9f, high = -1e9f;
    for (const auto& p : points) low = std::min(low, p.y), high = std::max(high, p.y);
    std::vector<Vec3f> feet;
    for (const auto& p : points)
        if (p.y <= low + (high - low) * 0.15f) feet.push_back(p);
    Ground ground;
    Vec3f middle;
    const float all = turning_body(points, Mat4{}, middle).radius, stand = turning_body(feet, Mat4{}, ground.middle).radius;
    ground.radius = std::clamp(stand * 1.25f, all * 0.4f, all);
    // (No feet: the tip of a tail or of a claw of one that flies.)
    if (stand < all * 0.25f) {
        ground.middle = middle;
        ground.radius = all * 0.7f;
    }
    ground.middle.y = low;
    return ground;
}
// (Its edge is soft: only the inner part asks for room.)
void add_ground(const Ground& ground, std::vector<Vec3f>& points) {
    const float radius = ground.radius * 0.7f;
    for (int i = 0; i < 24; ++i) {
        const float angle = 2 * std::numbers::pi_v<float> * float(i) / 24.0f;
        points.push_back(ground.middle + Vec3f{radius * std::cos(angle), 0, radius * std::sin(angle)});
    }
}

// ------------------------------------------------------------------ a figure

struct Figure {
    int kind{};
    Model model;
    std::unique_ptr<engine::SceneCache> cache;
    engine::Node* root{};
    // What it reaches over its whole idle motion (the large one's).
    FigureSkin skin;
    std::vector<Vec3f> points;
    int moments{};
    TurningBody body;
    Vec3f middle{};
    Ground ground;

    explicit Figure(int id, Model&& ready) : kind(id), model(std::move(ready)) {}
    void build() {
        cache = std::make_unique<engine::SceneCache>();
        root = cache->node(model.root);
        if (!root || root->kind != engine::NodeKind::model_node) throw std::runtime_error("it has no figure");
        check_nodes(root);
    }
    std::vector<DrawItem> pose(std::int64_t time) {
        std::vector<DrawItem> items;
        engine::ActorPose bones;
        Mat4 actor;
        draw_figure(root, *cache, *model.database, model.clip, time, bones, actor, items);
        if (items.empty()) throw std::runtime_error("it has no shape");
        return items;
    }
    // A part of the measuring; it is whole after kIdleMoments.
    void measure() {
        const auto* clip = model.database->clip(model.clip);
        for (int left = kIdlePart; left > 0 && moments < kIdleMoments; --left, ++moments)
            add_reach(skin, pose(std::int64_t(double(clip->duration) * moments / double(kIdleMoments))), points);
        if (moments < kIdleMoments) return;
        points = outermost(points);
        if (points.empty()) throw std::runtime_error("it has no shape");
        ground = ground_of(points);
        add_ground(ground, points);
        body = turning_body(points, Mat4{}, middle);
        widen(body, kBetweenMoments);
        skin.clear();
        points.clear();
    }
};

// Whether the picture is a scene's: its own camera, or the 3D windows away as
// during a film (a boss's entrance is both).
bool in_scene(const engine::Engine& engine) {
    if (const auto* cameras = engine.get<engine::CameraManager>(); cameras && cameras->demo_picture(engine.picture_slot())) return true;
    const auto* layers = engine.get<engine::LayerManager>();
    if (!layers) return false;
    for (const char* name : {"WN00", "WN01"})
        if (layers->group(name) && !layers->shown(name)) return true;
    return false;
}

LexiconPicture shown(const GlRenderer::FigureTexture& texture) { return {texture.id, 0, 1, 1, 0, texture.width, texture.height}; }

} // namespace

const LexiconModelSource* lexicon_model_source(int kind) { return a_kind(kind) ? &kSources[kind - 1] : nullptr; }

// ------------------------------------------------------------------ the pictures

struct LexiconPictures::Impl {
    Worker worker;
    std::array<GlRenderer::FigureTexture, 4> partners{};
    bool farm_asked{}, farm_loaded{};
    void load_farm(GlRenderer& renderer, const engine::Engine& engine) {
        if (!farm_asked || farm_loaded) return;
        farm_loaded = true;
        constexpr std::array names{"agumon.png", "vmon.png", "girumon.png", "dorumon.png"};
        const auto& resources = engine.resources();
        // The same bottom-up RGBA renders used by the partner selection window.
        for (const char* path : {"stagis20/separate/aus_pack.igb", "stagis20/separate/usa_pack.igb"}) {
            const auto* record = resources.catalog().find(path);
            if (!record || !record->location) continue;
            try {
                const auto doc = read_igb_document(resources.read(path));
                for (const auto& texture : list_igb_textures(doc)) {
                    const auto it = std::find(names.begin(), names.end(), texture.name);
                    if (it == names.end() || !texture.supported) continue;
                    auto& target = partners[std::size_t(it - names.begin())];
                    if (target.id) continue;
                    auto im = decode_igb_texture(doc, texture.reference_index);
                    int peak = 0;
                    for (std::size_t n = 0; n + 3 < im.rgba.size(); n += 4)
                        if (im.rgba[n + 3]) peak = std::max({peak, int(im.rgba[n]), int(im.rgba[n + 1]), int(im.rgba[n + 2])});
                    if (peak == 0) continue;
                    for (std::size_t n = 0; n < im.rgba.size(); ++n)
                        if (n % 4 != 3) im.rgba[n] = std::uint8_t(std::min(255, (int(im.rgba[n]) * 255 + peak / 2) / peak));
                    renderer.load_figure(im.rgba.data(), int(im.width), int(im.height), target);
                }
            } catch (const std::exception&) {
                // Optional artwork. A damaged or modified pack still leaves a usable text menu.
            }
        }
    }

    std::filesystem::path folder; // empty: nothing is kept
    bool gone{};                  // no OpenGL call any more
    std::uint64_t passes = 1;
    double now{};
    Work work;
    std::string worked; // what this pass did

    struct Small {
        GlRenderer::FigureTexture texture;
        std::uint64_t asked{}; // the pass it was asked for after
        double wanted_at{};    // the clock then, or when it was made
        enum class File { unknown, there, missing } file = File::unknown;
        bool failed{};
    };
    std::array<Small, std::size_t(kLexiconKinds) + 1> small;
    std::deque<int> met;
    double last_met = -1e9;
    bool told{}; // the worker may still hold a package

    // The one small picture on its way.
    enum class Step { idle, reading, loading, building, drawing, waiting };
    struct {
        Step step{};
        int kind{};
        bool of_stage{}; // met: from the running stage alone, never while a scene runs
        std::unique_ptr<Figure> figure;
    } making;

    // The large one.
    struct {
        int kind{}, width{}, height{};
        std::uint64_t asked{};
    } wish;
    struct {
        int kind{};
        bool loading{}, failed{};
        bool drawn{}; // the texture shows this kind already
        std::unique_ptr<Figure> figure;
        GlRenderer::FigureTexture texture;
        double start{}; // of the turn
        std::uint64_t pictures{}; // drawn into the texture (turning())
    } large;
    bool target{}; // the renderer keeps something for the figures
    std::uint64_t target_used{};

    const GeometryData glow = rings({{0.0f, packed(kGlow[0], kGlow[1], kGlow[2], 255)}, {1.0f, packed(17, 24, 38, 255)}}, false);
    const GeometryData shadow = rings({{0.0f, packed(0, 0, 0, 150)}, {0.55f, packed(0, 0, 0, 120)}, {1.0f, packed(0, 0, 0, 0)}}, true);
    const std::array<engine::Attribute, 3> lights = preview_lights();

    std::filesystem::path file(int kind) const {
        char name[16];
        std::snprintf(name, sizeof name, "%02d.png", kind);
        return folder.empty() || !a_kind(kind) ? std::filesystem::path{} : folder / name;
    }
    void failed(int kind, const char* why) {
        ++work.failures;
        std::fprintf(stderr, "lexicon pictures: %s: %s\n", kSources[kind - 1].model, why);
    }
    bool wish_open() const { return wish.kind && wish.asked + 1 >= passes; } // a page shows the large one

    void want_model(const engine::Engine& engine, int kind, bool stage_only, bool for_large) {
        if (!worker.resources) worker.resources = std::make_unique<const MountedResources>(engine.resources());
        Task task{Task::What::model, kind};
        for (const auto& held : engine.loaded_files())
            if (held.document) task.stage.push_back(engine::pin_document(held.document));
        task.stage_only = stage_only;
        task.large = for_large;
        worker.want(std::move(task), for_large);
        told = true;
        if (worked.empty()) worked = "model asked for";
    }

    // ---- drawing

    DrawItem backdrop(int width, int height) const {
        // (A round glow whatever the picture's shape.)
        const float w = float(width), h = float(height), down = std::max(kGlowDown, 1 - kGlowDown);
        const float reach = std::hypot(w * 0.5f, h * down) * kGlowReach;
        DrawItem item;
        item.geometry = &glow;
        item.model(0, 0) = reach / (w * 0.5f);
        item.model(1, 1) = reach / (h * 0.5f);
        item.model(3, 1) = 1 - 2 * kGlowDown;
        plain(item);
        item.state.view = Mat4{};
        item.state.projection = Mat4{};
        item.state.viewport = std::array<std::int32_t, 4>{0, 0, 640, 480};
        return item;
    }
    // The figure's items (in its own space, `world` puts them into the room)
    // with the shadow and the backdrop.
    bool draw(GlRenderer& renderer, const Figure& figure, std::vector<DrawItem> items, const Mat4& world, const Ground& ground, const RoomView& room,
              int width, int height, bool pack, GlRenderer::FigureTexture& out) {
        for (auto& item : items) item.model = item.model * world;
        place_in_room(items, room, lights);
        std::vector<DrawItem> all{backdrop(width, height)}, under(1);
        auto& disc = under.front();
        disc.geometry = &shadow;
        disc.model(0, 0) = disc.model(1, 1) = disc.model(2, 2) = ground.radius;
        disc.model = disc.model * engine::translation(ground.middle.x, ground.middle.y, ground.middle.z) * world;
        place_in_room(under, room, lights);
        plain(disc);
        disc.state.blend_enabled = true;
        all.push_back(disc);
        all.insert(all.end(), std::make_move_iterator(items.begin()), std::make_move_iterator(items.end()));
        GlRenderer::Figure picture;
        picture.items = &all;
        picture.owner = AddressKey(figure.cache.get());
        picture.width = width;
        picture.height = height;
        picture.clear = kEdge;
        picture.pack = pack;
        target = true;
        target_used = passes;
        return renderer.draw_figure(picture, out);
    }
    // A small picture: the figure stands still, as large as it goes.
    bool draw_still(GlRenderer& renderer, Figure& figure, GlRenderer::FigureTexture& out) {
        auto items = figure.pose(0);
        std::vector<Vec3f> points;
        for (const auto& item : items) {
            check_texture(item);
            corners(item, points);
        }
        const auto ground = ground_of(points);
        add_ground(ground, points);
        Vec3f middle;
        const auto body = turning_body(points, Mat4{}, middle);
        const Mat4 world = engine::translation(-middle.x, -middle.y, -middle.z) * turn_y(kTurned);
        RoomView room;
        room.distance = 3.5f * std::max({2 * body.radius, 2 * body.half_height, 1.0f});
        float left = 1e9f, right = -1e9f, bottom = 1e9f, top = -1e9f;
        const Mat4 seen = world * preview_view(room.distance);
        for (const auto& p : points) {
            const Vec3f q = engine::transform_point(p, seen);
            const float x = q.x * room.distance / -q.z, y = q.y * room.distance / -q.z;
            left = std::min(left, x), right = std::max(right, x);
            bottom = std::min(bottom, y), top = std::max(top, y);
        }
        constexpr float kFree = 0.05f; // on each side
        room.width = room.height = 1;
        room.scale = (1 - 2 * kFree) / std::max({right - left, top - bottom, 1e-3f});
        room.off_x = (left + right) * -0.5f * room.scale;
        // (A low one stands on the ground, not in the middle of the air.)
        const float spare = 1 - 2 * kFree - (top - bottom) * room.scale;
        room.off_y = (bottom + top) * -0.5f * room.scale - spare * 0.25f;
        return draw(renderer, figure, std::move(items), world, ground, room, kSide, kSide, false, out);
    }
    bool draw_turning(GlRenderer& renderer, Figure& figure, int width, int height, double seconds) {
        constexpr float kFree = 0.05f;
        const auto layout = layout_bodies({figure.body}, float(width) * (1 - 2 * kFree), float(height) * (1 - 2 * kFree), false);
        RoomView room;
        room.width = float(width);
        room.height = float(height);
        room.scale = layout.scale;
        room.distance = layout.distance;
        room.off_x = layout.shift_x;
        room.off_y = layout.shift_y - (room.height * (1 - 2 * kFree) - layout.height) * 0.25f;
        const auto& middle = figure.middle;
        const Mat4 world = engine::translation(-middle.x, -middle.y, -middle.z) * turn_y(kTurned + float(std::fmod(seconds * kPreviewTurn, 2 * std::numbers::pi)));
        return draw(renderer, figure, figure.pose(std::int64_t(seconds * 1e9)), world, figure.ground, room, width, height, true, large.texture);
    }

    // ---- letting go

    void drop(Model&& model) {
        Task task{Task::What::drop};
        task.old = std::move(model);
        worker.want(std::move(task));
    }
    void drop(GlRenderer& renderer, std::unique_ptr<Figure>& figure) {
        if (!figure) return;
        if (figure->cache) renderer.forget_document(AddressKey(figure->cache.get()));
        auto model = std::move(figure->model);
        figure.reset();
        drop(std::move(model));
    }
    // (The texture stays for the kind that follows: a driver may wait for the
    // GPU before it deletes one that was drawn a moment ago.)
    void drop_large(GlRenderer& renderer, int next) {
        drop(renderer, large.figure);
        if (!next) renderer.delete_figure(large.texture);
        large.kind = next;
        large.failed = large.drawn = false; // (what the worker still brings is thrown away)
    }

    // ---- a pass

    void results(GlRenderer& renderer) {
        for (auto& result : worker.take()) {
            auto& picture = small[std::size_t(result.kind)];
            if (result.what == Task::What::write) {
                picture.file = result.done ? Small::File::there : Small::File::missing;
                if (result.done) ++work.written;
                else failed(result.kind, "its picture could not be kept");
            } else if (result.what == Task::What::read) {
                making.step = Step::idle;
                picture.file = result.done ? Small::File::there : Small::File::missing;
                if (!result.done && making.of_stage) {
                    making.step = Step::loading; // (step() asks for its model)
                    making.kind = result.kind;
                } else if (result.done && !making.of_stage && !picture.texture.id) {
                    ++work.read;
                    picture.wanted_at = now;
                    worked = "kept picture";
                    if (!renderer.load_figure(result.pixels.data(), kSide, kSide, picture.texture)) picture.failed = true;
                }
            } else if (result.large) {
                large.loading = false;
                if (large.kind != result.kind) { // (another one is open now, or none)
                    drop(std::move(result.model));
                    continue;
                }
                if (result.done) large.figure = std::make_unique<Figure>(result.kind, std::move(result.model));
                else {
                    large.failed = true;
                    failed(result.kind, "its model could not be read");
                }
            } else if (making.step == Step::loading && result.kind == making.kind) {
                making.step = Step::idle;
                if (result.done) {
                    making.figure = std::make_unique<Figure>(result.kind, std::move(result.model));
                    making.step = Step::building;
                } else if (!making.of_stage) {
                    picture.failed = true;
                    failed(result.kind, "its model could not be read");
                }
            }
        }
    }

    void step_large(GlRenderer& renderer, const engine::Engine& engine) {
        if (!wish_open()) {
            if (large.kind && passes > wish.asked + std::uint64_t(kLetGo)) drop_large(renderer, 0);
            return;
        }
        if (large.kind != wish.kind) drop_large(renderer, wish.kind);
        if (large.failed || large.loading) return;
        if (!large.figure) {
            large.loading = true;
            want_model(engine, large.kind, false, true);
            return;
        }
        auto& figure = *large.figure;
        try {
            if (!figure.cache) {
                worked = "large figure built";
                figure.build();
                return;
            }
            if (figure.moments < kIdleMoments) {
                worked = "large figure measured";
                figure.measure();
                large.start = now; // (it starts to turn with its first picture)
                return;
            }
            // (Within the renderer's largest: the same shape.)
            const double fit = std::min(1.0, double(GlRenderer::kMaxFigureSide) / double(std::max(wish.width, wish.height)));
            const int width = std::max(int(std::lround(wish.width * fit)), 1), height = std::max(int(std::lround(wish.height * fit)), 1);
            if (worked.empty()) worked = "large figure drawn";
            if (draw_turning(renderer, figure, width, height, std::max(now - large.start, 0.0))) {
                large.drawn = true;
                ++large.pictures;
                return;
            }
            throw std::runtime_error("the driver refuses its picture");
        } catch (const std::exception& error) {
            failed(large.kind, error.what());
        }
        drop(renderer, large.figure);
        renderer.delete_figure(large.texture);
        large.drawn = false;
        large.failed = true;
    }

    // The next small picture: one a page shows (the kept ones first), else one
    // of the kinds just met.
    void next_small(const engine::Engine& engine, bool quiet) {
        const auto wanted = [&](const Small& s) { return !s.texture.id && !s.failed && s.asked + 1 >= passes; };
        int kind = 0;
        for (int id = 1; id <= kLexiconKinds; ++id) {
            const auto& s = small[std::size_t(id)];
            if (!wanted(s)) continue;
            if (!kind) kind = id;
            if (s.file != Small::File::missing && !folder.empty()) {
                kind = id;
                break;
            }
        }
        making.of_stage = !kind;
        if (!kind) {
            const auto over = [&](const Small& s) { return s.failed || s.texture.id || s.file == Small::File::there; };
            while (!met.empty() && over(small[std::size_t(met.front())])) met.pop_front();
            if (met.empty()) {
                if (!large.loading && std::exchange(told, false)) worker.want(Task{Task::What::rest});
                return;
            }
            if (!quiet || (now >= last_met && now < last_met + kBetweenMet)) return;
            last_met = now;
            kind = met.front();
            met.pop_front();
        }
        making.kind = kind;
        making.step = Step::loading;
        if (!folder.empty() && small[std::size_t(kind)].file != Small::File::missing) {
            making.step = Step::reading;
            Task task{Task::What::read, kind};
            task.file = file(kind);
            worker.want(std::move(task));
            return;
        }
        want_model(engine, kind, making.of_stage, false);
    }

    void step_small(GlRenderer& renderer, const engine::Engine& engine) {
        const bool quiet = engine.presenting() && !engine.loading() && !in_scene(engine);
        if (making.step == Step::idle) return next_small(engine, quiet);
        // (Whoever has a page open does not look at the scene.)
        if (making.of_stage && !quiet && !wish_open() &&
            std::none_of(small.begin(), small.end(), [this](const Small& s) { return s.asked + 1 >= passes; }))
            return;
        auto& picture = small[std::size_t(making.kind)];
        try {
            switch (making.step) {
            case Step::building:
                worked = "small figure built";
                making.figure->build();
                making.step = Step::drawing;
                return;
            case Step::drawing:
                worked = "small picture drawn";
                if (!draw_still(renderer, *making.figure, picture.texture)) throw std::runtime_error("the driver refuses its picture");
                ++work.made;
                picture.wanted_at = now;
                if (making.of_stage) last_met = now;
                drop(renderer, making.figure);
                making.step = Step::idle;
                if (folder.empty()) return;
                renderer.read_figure(picture.texture);
                making.step = Step::waiting;
                return;
            case Step::waiting:
                if (auto pixels = renderer.figure_pixels()) {
                    worked = "small picture read back";
                    making.step = Step::idle;
                    target_used = passes;
                    // (Not to be read: this run shows it all the same.)
                    picture.file = Small::File::missing;
                    if (pixels->size() != std::size_t(kSide) * std::size_t(kSide) * 4) return;
                    Task task{Task::What::write, making.kind};
                    task.file = file(making.kind);
                    task.pixels = std::move(*pixels);
                    worker.want(std::move(task));
                }
                return;
            default: return; // (the worker is at it)
            }
        } catch (const std::exception& error) {
            failed(making.kind, error.what());
        }
        drop(renderer, making.figure);
        making.step = Step::idle;
        picture.failed = true;
    }

    void pass(GlRenderer& renderer, const engine::Engine& engine, double seconds) {
        ++passes;
        now = seconds;
        worked.clear();
        const auto started = std::chrono::steady_clock::now();
        const bool was_loading = making.step == Step::reading && making.of_stage;
        results(renderer);
        if (was_loading && making.step == Step::loading) want_model(engine, making.kind, true, false);
        step_large(renderer, engine);
        // (One thing at a time: nothing else beside the large one's making.)
        if (worked.empty() || worked == "large figure drawn") step_small(renderer, engine);
        for (auto& picture : small)
            if (picture.texture.id && picture.file == Small::File::there && picture.asked + 1 < passes &&
                (now > picture.wanted_at + kKeepSeconds || now < picture.wanted_at))
                renderer.delete_figure(picture.texture);
        if (target && !large.kind && making.step == Step::idle && passes > target_used + std::uint64_t(kLetGo)) {
            renderer.rest_figures();
            target = false;
        }
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
        if (ms > work.longest_ms) {
            work.longest_ms = ms;
            work.longest_at = worked.empty() ? "nothing" : worked;
        }
    }
};

LexiconPictures::LexiconPictures() : impl_(std::make_unique<Impl>()) {}
// (The textures go with their context: nothing here calls OpenGL.)
LexiconPictures::~LexiconPictures() = default;

void LexiconPictures::configure(std::filesystem::path cache_folder, std::uint64_t disc_hash) {
    if (!cache_folder.empty()) {
        char name[32];
        std::snprintf(name, sizeof name, "%016llx-%d", static_cast<unsigned long long>(disc_hash), kLook);
        cache_folder /= name;
    }
    impl_->folder = std::move(cache_folder);
    for (auto& picture : impl_->small) picture.file = Impl::Small::File::unknown;
}

void LexiconPictures::met(int kind) {
    auto& met = impl_->met;
    if (a_kind(kind) && std::find(met.begin(), met.end(), kind) == met.end()) met.push_back(kind);
}

void LexiconPictures::pass(GlRenderer& renderer, const engine::Engine& engine, double seconds) {
    if (!impl_->gone) {
        impl_->load_farm(renderer, engine);
        impl_->pass(renderer, engine, seconds);
    }
}

std::optional<LexiconPicture> LexiconPictures::partner(int pen) {
    if (impl_->gone || pen < 0 || pen >= 4) return std::nullopt;
    impl_->farm_asked = true;
    const auto& pic = impl_->partners[std::size_t(pen)];
    if (!pic.id) return std::nullopt;
    return shown(pic);
}

std::optional<LexiconPicture> LexiconPictures::small(int kind) {
    if (!a_kind(kind) || impl_->gone) return std::nullopt;
    auto& picture = impl_->small[std::size_t(kind)];
    picture.asked = impl_->passes;
    picture.wanted_at = impl_->now;
    if (!picture.texture.id) return std::nullopt;
    return shown(picture.texture);
}

std::optional<LexiconPicture> LexiconPictures::large(int kind, int width, int height) {
    if (!a_kind(kind) || width <= 0 || height <= 0 || impl_->gone) return std::nullopt;
    impl_->wish = {kind, width, height, impl_->passes};
    if (impl_->large.kind != kind || !impl_->large.drawn) return std::nullopt;
    return shown(impl_->large.texture);
}

ChangingTexture LexiconPictures::turning() const { return {impl_->large.texture.id, impl_->large.pictures}; }

void LexiconPictures::context_lost(bool for_good) {
    // (Every texture went with the context, the renderer has forgotten its
    // own; what is asked for is made or read again.)
    impl_->gone = for_good;
    impl_->farm_loaded = false;
    impl_->partners = {};
    for (auto& picture : impl_->small) picture.texture = {}, picture.failed = false;
    impl_->large.texture = {};
    impl_->large.drawn = false;
    impl_->large.failed = false;
    impl_->target = false;
    auto& making = impl_->making;
    if (making.step == Impl::Step::waiting) making.step = Impl::Step::idle;
}

std::filesystem::path LexiconPictures::file(int kind) const { return impl_->file(kind); }

LexiconPictures::Work LexiconPictures::work() const {
    auto work = impl_->work;
    {
        std::lock_guard lock(impl_->worker.mutex);
        work.loads = impl_->worker.loads;
    }
    for (const auto& picture : impl_->small) work.small_there += picture.texture.id != 0;
    work.large_there = impl_->large.drawn;
    work.resting = !impl_->large.kind && !impl_->large.loading && impl_->making.step == Impl::Step::idle && !impl_->target && !impl_->told &&
                   impl_->met.empty();
    return work;
}

} // namespace dw4::game
