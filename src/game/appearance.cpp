#include "appearance.hpp"

#include "dw4/card_store.hpp"
#include "dw4/engine/state_archive.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>

namespace dw4::game::appearance {
namespace {
using namespace engine;

bool valid(int record) { return record >= 0 && record < kWeaponCount; }

bool world(const DrawItem& item, const Node* owner) {
    return item.owner == owner && item.geometry && !item.state.projection && !item.state.viewport;
}

bool hand(const DrawItem& item, const Node* owner) {
    return world(item, owner) && !item.palette && item.attachment &&
           (item.attachment->name == "RArm04" || item.attachment->name == "LArm04");
}

bool fields(StateArchive& a, Book& b) {
    std::uint32_t magic = 0x32415744; // DWA2
    a.io(magic);
    if (magic != 0x32415744) return false;
    a.io(b.colors);
    for (auto& pose : b.poses) {
        a.io(pose.idle);
        a.io(pose.run);
        a.io(pose.victory);
        if (pose.idle > carry::Style::open || pose.run > carry::Style::open || pose.victory > carry::Style::open) return false;
    }
    a.io(b.learned);
    a.io(b.looks);
    a.io(b.finishes);
    for (auto color : b.colors) if (color > Tint::jade) return false;
    for (auto style : b.finishes) if (style > Finish::pulse) return false;
    for (std::size_t i = 0; i < b.looks.size(); ++i) {
        const auto n = b.looks[i];
        if (b.learned[i] > 1 || n > kWeaponCount || (n && (!b.learned[n - 1] || i == std::size_t(n - 1)))) return false;
    }
    return true;
}
} // namespace

bool owned(const Player& p, int record) {
    auto matches = [record](const engine::ItemDevice& d) { return d.type == 0 && d.record == record; };
    return valid(record) && (std::any_of(p.devices.begin(), p.devices.end(), matches) ||
                             std::any_of(p.bank_devices.begin(), p.bank_devices.end(), matches));
}

int equipped(const Player& p) {
    const auto* d = p.power_socket.empty() ? nullptr : p.device(p.power_socket[0]);
    return d && d->type == 0 && valid(d->record) && d->record == p.stats.weapon_record ? d->record : -1;
}

bool Book::learn(const Player& p, int record) {
    if (!owned(p, record) || learned[record]) return false;
    learned[record] = 1;
    return true;
}

int Book::design(int record) const {
    if (!valid(record)) return -1;
    const int row = int(looks[record]) - 1;
    return valid(row) && learned[row] ? row : -1;
}

engine::Vec4f tint(Tint color) {
    switch (color) {
    case Tint::dusk: return {.72f, .62f, 1, 1};
    case Tint::frost: return {.68f, .95f, 1, 1};
    case Tint::copper: return {1, .77f, .56f, 1};
    case Tint::jade: return {.65f, 1, .84f, 1};
    default: return {1, 1, 1, 1};
    }
}

engine::Vec4f finish(Finish style, std::uint64_t frame) {
    if (style == Finish::steel) return {.54f, .84f, 1, 1};
    if (style == Finish::brass) return {1, .72f, .38f, 1};
    if (style == Finish::pulse) {
        const float amount = .5f + .5f * std::cos(float(frame % 180) * (6.2831853f / 180));
        return {1 - .42f * amount, 1 - .16f * amount, 1, 1};
    }
    return {1, 1, 1, 1};
}

std::filesystem::path file(const std::filesystem::path& folder, const Player& p) {
    if (folder.empty() || !p.unique || p.name.size() > 8) return {};
    std::string name = std::to_string(p.unique) + "-";
    for (char16_t ch : p.name)
        for (int shift : {12, 8, 4, 0}) name += "0123456789abcdef"[(ch >> shift) & 15];
    return folder / (name + ".dw4a");
}

bool save(const std::filesystem::path& path, const Book& book) {
    auto copy = book;
    std::vector<std::uint8_t> bytes;
    engine::StateArchive a(bytes);
    return !path.empty() && fields(a, copy) && save::write_file_atomic(path, bytes, false);
}

bool load(const std::filesystem::path& path, Book& book) {
    std::array<std::uint8_t, 2048> bytes{};
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    in.read(reinterpret_cast<char*>(bytes.data()), bytes.size());
    if (!in.eof() || in.bad()) return false;
    try {
        engine::StateArchive a{std::span<const std::uint8_t>(bytes.data(), std::size_t(in.gcount()))};
        Book copy;
        if (!fields(a, copy) || !a.at_end()) return false;
        book = copy;
        return true;
    } catch (const std::runtime_error&) {
        return false;
    }
}

Book* Collection::profile(const Player& p) {
    const auto path = file(folder, p);
    if (path.empty()) return nullptr;
    auto [slot, fresh] = books_.try_emplace(path);
    auto& result = slot->second;
    if (fresh) {
        Book book;
        std::error_code ec;
        if (std::filesystem::exists(path, ec)) {
            if (load(path, book)) result = book;
        } else if (!ec) result = book;
    }
    return result ? &*result : nullptr;
}

// PLAYERARMS attaches each part to its own bone. Keep only the geometry
// and its placement in hand space. Never register the donor's commands,
// sequence labels, hitboxes or callbacks with the simulation.
struct Collection::Model {
    struct Hand {
        std::string joint;
        engine::Node* root{};
        std::uint32_t reference{};
        engine::Mat4 inverse;
        std::size_t count{};
    };
    IgbDocument document;
    engine::SceneCache cache;
    std::vector<Hand> hands;
    std::string family;

    bool read(const MountedResources& resources, const std::string& name) {
        document = read_igb_document(resources.read("_common/" + name + ".igb"));
        if (!document.info_list_reference) return false;
        engine::ObjectView info;
        for (auto ref : document.object_list(*document.info_list_reference)) {
            if (!ref) continue;
            engine::ObjectView row(&document, *ref);
            if (row.type() == "beWeaponInfo" && row.name() == name) { info = row; break; }
        }
        if (!info) return false;
        const auto parts = info.list(7), joints = info.list(8), labels = info.list(9);
        if (parts.empty() || parts.size() > 2 || parts.size() != joints.size() || labels.empty() || !labels.front()) return false;
        family = labels.front().str(3);
        if (family.empty()) return false;
        for (std::size_t i = 0; i < parts.size(); ++i) {
            if (!joints[i] || !parts[i]) return false;
            Hand h;
            h.joint = joints[i].str(2);
            if (h.joint != (i == 0 ? "RArm04" : "LArm04")) return false;
            h.root = cache.node(parts[i]);
            if (!h.root) return false;
            std::vector<engine::DrawItem> draws;
            traverse_hand(h, draws, {}, {}, 0);
            if (draws.empty() || draws.size() > 8) return false;
            h.count = draws.size();
            // A plain or half-turned base part follows the grip. Other
            // submeshes can rotate or move around that base over time.
            for (const auto& draw : draws) {
                if (!draw.geometry || !draw.geometry->valid || !draw.node || !draw.node->object || draw.palette) return false;
                const auto& m = draw.model.m;
                const auto axis = [](float x, float y) { return std::abs(std::abs(x) - y) < 1e-5f; };
                if (std::equal(m.begin(), m.end(), engine::Mat4{}.m.begin(), axis) && engine::invert(draw.model, h.inverse)) {
                    h.reference = draw.node->object.reference();
                }
            }
            if (!h.reference) return false;
            hands.push_back(std::move(h));
        }
        return true;
    }

    void traverse_hand(const Hand& h, std::vector<engine::DrawItem>& draws, const engine::Mat4& grip,
                       const engine::RenderState& base, std::int64_t time) {
        engine::TraversalContext context;
        context.cache = &cache;
        context.output = &draws;
        context.time = time;
        context.simulate = false;
        context.picture_cull = false;
        engine::traverse(h.root, context, grip, base, time);
    }
};

Collection::Collection() = default;
Collection::~Collection() = default;

Collection::Model* Collection::model(engine::Engine& e, int record) {
    const auto* db = e.get<engine::DatabaseManager>();
    if (!db || !valid(record) || record >= db->rows("weapon")) return nullptr;
    const auto name = db->text("weapon", record, "MODEL");
    if (name.size() < 3 || name.size() > 24 || !name.starts_with("w_") || !std::all_of(name.begin(), name.end(), [](char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
        })) return nullptr;
    if (const auto found = models_.find(name); found != models_.end()) return found->second.get();
    auto& stored = models_[std::string(name)];
    try {
        auto package = std::make_unique<Model>();
        if (package->read(e.resources(), std::string(name))) stored = std::move(package);
    } catch (const std::exception&) {
        // A missing or unreadable local package leaves the equipped weapon visible.
    }
    return stored.get();
}

bool Collection::compatible(engine::Engine& e, int actual, int design) {
    const auto* db = e.get<engine::DatabaseManager>();
    if (!db || !valid(actual) || !valid(design) || actual == design) return false;
    const int skill = db->number("weapon", actual, "SKILL").value_or(-1);
    if (skill < 0 || skill >= 6 || db->number("weapon", design, "SKILL") != skill) return false;
    const auto* from = model(e, actual);
    const auto* to = model(e, design);
    return from && to && from != to && from->family == to->family && from->hands.size() == to->hands.size();
}

bool Collection::substitute(engine::Engine& e, const engine::Node* owner, int actual, int design,
                            std::vector<engine::DrawItem>& items) {
    if (!compatible(e, actual, design)) return false;
    const auto& from = *model(e, actual);
    auto& to = *model(e, design);
    std::vector<engine::DrawItem> replacement;
    std::vector<std::size_t> indices;
    for (std::size_t i = 0; i < items.size(); ++i)
        if (hand(items[i], owner)) indices.push_back(i);
    if (indices.size() != from.hands[0].count + (from.hands.size() == 2 ? from.hands[1].count : 0)) return false;
    // Both hands must resolve before changing either one. A weapon switch
    // can update the folder before the new PLAYERARMS part is on screen.
    for (std::size_t i = 0; i < from.hands.size(); ++i) {
        const auto& source = from.hands[i];
        const engine::DrawItem* anchor = nullptr;
        std::size_t count = 0;
        for (auto index : indices) {
            const auto& item = items[index];
            if (item.attachment->name != source.joint) continue;
            ++count;
            if (item.node && item.node->object && item.node->object.reference() == source.reference) anchor = &item;
        }
        if (!anchor || count != source.count) return false;
        const auto first = replacement.size();
        engine::RenderState base;
        base.lights = anchor->state.lights;
        base.fog = anchor->state.fog;
        base.fog_params = anchor->state.fog_params;
        base.modulate = anchor->state.modulate;
        to.traverse_hand(to.hands[i], replacement, source.inverse * anchor->model, base, e.time());
        if (replacement.size() != first + to.hands[i].count) return false;
        for (std::size_t j = first; j < replacement.size(); ++j) {
            auto& item = replacement[j];
            item.attachment = anchor->attachment;
            item.owner = anchor->owner;
            item.instance ^= anchor->instance;
            item.layer = anchor->layer;
            item.order = anchor->order;
        }
    }
    const auto n = std::min(indices.size(), replacement.size());
    for (std::size_t i = 0; i < n; ++i) items[indices[i]] = std::move(replacement[i]);
    for (std::size_t i = indices.size(); i > n; --i) items.erase(items.begin() + indices[i - 1]);
    if (replacement.size() > n)
        items.insert(items.begin() + indices.back() + 1, replacement.begin() + n, replacement.end());
    return true;
}

carry::Choice pose(const Style& s) {
    if (!online::wire::valid_style(s)) return {};
    return {carry::Style(s.idle), carry::Style(s.run), carry::Style(s.victory)};
}

bool matches(const Style& s, int form, int row) {
    return online::wire::valid_style(s) && form == s.form && row == int(s.weapon) - 1;
}

std::optional<Style> Collection::local_style(const Player& p) {
    if (!p.joined || !p.stats.ready || p.stats.species < 0 || p.stats.species >= engine::extra_forms::count) return {};
    static const Book preview = [] {
        Book sample;
        sample.colors.fill(Tint::jade);
        sample.finishes.fill(Finish::brass);
        return sample;
    }();
    const auto* book = test_colors ? &preview : profile(p);
    Style style{};
    style.form = std::uint8_t(p.stats.species);
    const int row = equipped(p);
    if (valid(row)) style.weapon = std::uint16_t(row + 1);
    if (!book) return style;
    style.tint = std::uint8_t(book->colors[style.form]);
    if (style.form < book->poses.size()) {
        const auto& c = book->poses[style.form];
        style.idle = std::uint8_t(c.idle);
        style.run = std::uint8_t(c.run);
        style.victory = std::uint8_t(c.victory);
    }
    if (valid(row)) {
        style.design = std::uint16_t(book->design(row) + 1);
        style.finish = std::uint8_t(book->finishes[row]);
    }
    return style;
}

void Collection::apply(engine::Engine& e, std::vector<engine::DrawItem>& items, bool remote, const Seats* styles) {
    if ((!styles && (remote || e.online().enabled || (folder.empty() && !test_colors))) ||
        items.empty() || e.lan_session() || e.replay() || e.loading() ||
        !e.stage_active() || !e.presenting() || e.demo().running()) return;
    const auto* sys = e.get<engine::GameSystem>();
    const auto* models = e.get<engine::ModelCtrlManager>();
    const auto* windows = e.get<engine::SubWindowManager>();
    if (!sys || !models || (windows && windows->window_open())) return;
    for (int slot = 0; slot < 4; ++slot) {
        const auto& p = sys->players[slot];
        if (!p.joined || !p.stats.ready || p.stats.species < 0 || p.stats.species >= engine::extra_forms::count) continue;
        const auto* actor = models->player(slot);
        if (!actor || !actor->generated || !actor->node) continue;
        const int row = equipped(p);
        const auto look = styles ? (*styles)[slot] : local_style(p);
        if (!look || look->form != p.stats.species || !online::wire::valid_style(*look)) continue;
        const bool current = valid(row) && matches(*look, p.stats.species, row);
        const int design = current ? int(look->design) - 1 : -1;
        const auto color = Tint(look->tint);
        const auto style = current ? Finish(look->finish) : Finish::original;
        if (design >= 0) substitute(e, actor->node, row, design, items);
        if (color == Tint::original && style == Finish::original) continue;
        for (auto& item : items) {
            if (!world(item, actor->node) || item.state.modulate || item.state.blend_enabled) continue;
            if (color != Tint::original && !item.attachment && item.palette) item.state.modulate = tint(color);
            if (style != Finish::original && hand(item, actor->node)) item.state.modulate = finish(style, e.frame());
        }
    }
}

} // namespace dw4::game::appearance
