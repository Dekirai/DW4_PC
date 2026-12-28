// Staff-only packages in a running field. The reader has no engine or
// message access. A sealed event and a checkpoint use the same installer.
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/randomizer.hpp"
#include "dw4/packages.hpp"

#include <algorithm>
#include <chrono>
#include <future>
#include <stdexcept>

namespace dw4::engine {
namespace {
// The worker owns its input, including a pin for any installed document
// that it reads. The store itself belongs to the main thread.
using Pins = std::map<std::string, std::shared_ptr<const IgbDocument>, std::less<>>;
struct ReadPart {
    std::string logical_path;
    SourceKey key;
    std::unique_ptr<StoredDocument> fresh;
    std::shared_ptr<const IgbDocument> pin;

    const IgbDocument* document() const { return fresh ? &fresh->document() : pin.get(); }
};
struct Bundle {
    ReadPart main, sound, separate;
};
struct Installed {
    LoadedFile main, sound, separate;
};

std::string donor_stage(int kind) {
    constexpr std::string_view extra[] = {
        "dng101b2", "dng102b3", "dng204b2", "stag0202", "dng205b3",
        "dng307b2", "dng309b4", "dng412b4", "stag0404",
    };
    static_assert(std::size(extra) + 21 == kSpawnModels.size());
    if (kind >= 21) return std::string(extra[kind - 21]);
    const auto* family = randomizer::family(kSpawnModels[std::size_t(kind)]);
    if (!family || !family->donor) throw std::runtime_error("unknown monster");
    return family->donor;
}

std::vector<ObjectView> neutral_scripts(const IgbDocument& doc, const std::string& model) {
    std::vector<ObjectView> scripts;
    if (doc.info_list_reference)
        for (const auto& element : doc.object_list(*doc.info_list_reference)) {
            if (!element) continue;
            const ObjectView info(&doc, *element);
            if (info.type() != "beLuaInfo") continue;
            for (const auto& data : info.list(7))
                if (data && !data.str(2).starts_with("ded_") && data.str(2).ends_with("_" + model + ".lua"))
                    scripts.push_back(data);
        }
    return scripts;
}

Pins pin_files(const std::vector<LoadedFile>& files, int kind) {
    Pins pins;
    const auto stage = donor_stage(kind);
    for (const auto& file : files)
        if (file.logical_path.starts_with(stage) || file.logical_path == "stag0202/separate/e_arachne.igb")
            if (auto pin = pin_document(file.document)) pins.emplace(file.logical_path, std::move(pin));
    return pins;
}

// AfsArchive and override reads open a private stream per read. Never
// access a store or an engine from a worker, even during a restore.
Bundle read_bundle(const MountedResources& resources, int kind, const Pins& files) {
    Bundle out;
    const auto stage = donor_stage(kind);
    const auto name = kSpawnModels[std::size_t(kind)];
    const auto descriptor = load_package_descriptor(resources, stage + ".igb");
    const auto reuse = [&](ReadPart& part) {
        part.key.mount = resources.mount();
        const auto it = files.find(part.logical_path);
        if (it == files.end()) return false;
        part.pin = it->second;
        return true;
    };
    for (const auto& part : descriptor.members) {
        auto& dst = part.suffix == "/s" ? out.sound : out.main;
        if (dst.document()) continue;
        dst.logical_path = stage + part.specifier;
        if (reuse(dst)) continue;
        dst.fresh = std::make_unique<StoredDocument>(read_package_member(resources, part));
        dst.key.kind = SourceKind::archive;
        dst.key.archive = part.location->archive_index;
        dst.key.entry = part.location->entry_index;
    }
    if (!out.main.document() || !out.sound.document()) throw std::runtime_error("missing enemy package member");
    if (name == "e_arachne") {
        auto& dst = out.separate;
        dst.logical_path = "stag0202/separate/e_arachne.igb";
        if (!reuse(dst)) {
            if (resources.override_for(dst.logical_path)) {
                dst.key.kind = SourceKind::override_file;
                dst.key.path = dst.logical_path;
            } else {
                const auto* file = resources.catalog().find(dst.logical_path);
                if (!file || !file->location) throw std::runtime_error("missing enemy model file");
                dst.key.kind = SourceKind::archive;
                dst.key.archive = file->location->archive_index;
                dst.key.entry = file->location->entry_index;
            }
            dst.fresh = std::make_unique<StoredDocument>(read_igb_document(resources.read(dst.logical_path)));
        }
    }
    // Parsed files can still be incomplete. Reject them before reporting
    // ready to the other members, never half way through registration.
    const std::string model(name);
    const auto scripts = neutral_scripts(*out.main.document(), model);
    if (std::none_of(scripts.begin(), scripts.end(), [&](const auto& s) { return s.str(2) == "hit_" + model + ".lua"; }))
        throw std::runtime_error("missing enemy hit script");
    const auto* art = out.separate.document() ? out.separate.document() : out.main.document();
    if (art->info_list_reference)
        for (const auto& element : art->object_list(*art->info_list_reference)) {
            if (!element) continue;
            const ObjectView info(art, *element);
            if (info.type() == "beModelCtrlInfo" && info.str(2) == model && !info.list(6).empty()) return out;
        }
    throw std::runtime_error("missing enemy model");
}

bool has_model(const ModelCtrlManager& models, std::string_view name) {
    return std::any_of(models.rams().begin(), models.rams().end(),
                       [&](const auto& ram) { return ram->category == "ENEMY" && ram->info_name == name; });
}

// At most one speculative package per client.
struct SpawnCache {
    int kind;
    std::future<Bundle> pending;
    std::optional<Bundle> ready;
};
} // namespace

// The engine's only reference to these services is stable between
// construction and destruction. Neither points into the arena.
struct Engine::HostServices {
    travel::PlayersLink* travel_players{};
    std::unique_ptr<SpawnCache> spawn;
};

std::unique_ptr<Engine::HostServices, Engine::EndServices> Engine::make_services() {
    DW4_HOST_HEAP_SCOPE();
    return std::unique_ptr<HostServices, EndServices>(new HostServices);
}

void Engine::EndServices::operator()(HostServices* services) const {
    DW4_HOST_HEAP_SCOPE();
    delete services;
}

void Engine::set_travel_players(travel::PlayersLink* link) { services_->travel_players = link; }
travel::PlayersLink* Engine::travel_players() const { return services_->travel_players; }

void Engine::clear_spawn_cache() {
    DW4_HOST_HEAP_SCOPE();
    services_->spawn.reset();
}

bool Engine::staff_caller() {
    if (spawn_generating_) return true;
    const auto* context = model_context();
    auto* models = get<ModelCtrlManager>();
    const auto* caller = context && models ? models->find(context->name, context->index) : nullptr;
    return caller && caller->staff_spawned;
}

bool Engine::needs_spawn_donor(int monster) const {
    if (monster < 0 || monster >= int(kSpawnModels.size())) return false;
    const auto model = kSpawnModels[std::size_t(monster)];
    if (spawn_scripts_loaded_.contains(model)) return false;
    const auto* models = get<ModelCtrlManager>();
    // Quest scripts can give credit on a kill. Even a resident model needs
    // the neutral script in these stages.
    return models && (!has_model(*models, model) || stage_name_.starts_with("dngq2") ||
                      !has_script("hit_" + std::string(model) + ".lua"));
}

SpawnRead Engine::prepare_spawn(int monster) {
    DW4_HOST_HEAP_SCOPE();
    auto& cache = services_->spawn;
    if (monster < 0 || monster >= int(kSpawnModels.size())) return SpawnRead::failed;
    if (!needs_spawn_donor(monster) || !(spawnable_monsters() & (1u << monster))) return SpawnRead::present;
    try {
        if (!cache || cache->kind != monster) {
            // Back-to-back hints are advisory. Finish a previous read before
            // starting another rather than blocking a frame on its destructor.
            if (cache && cache->pending.valid() &&
                cache->pending.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return SpawnRead::pending;
            auto next = std::make_unique<SpawnCache>();
            next->kind = monster;
            next->pending = std::async(std::launch::async, read_bundle, resources_, monster, pin_files(files_, monster));
            cache = std::move(next);
        }
        if (!cache->ready) {
            auto& work = cache->pending;
            if (work.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return SpawnRead::pending;
            cache->ready = work.get();
        }
        return SpawnRead::ready;
    } catch (const std::exception& e) {
        cache.reset();
        log("staff: cannot read donor: " + std::string(e.what()));
        return SpawnRead::failed;
    }
}

bool Engine::load_spawn_donor(int monster) {
    if (!needs_spawn_donor(monster)) return true;
    if (!(spawnable_monsters() & (1u << monster))) return false;
    // Keep the worker's result and all temporary file names on the host,
    // including their destruction when the registration below ends.
    DW4_HOST_HEAP_SCOPE();
    const std::string model(kSpawnModels[std::size_t(monster)]);
    const bool borrow = !has_model(*get<ModelCtrlManager>(), model);
    if (borrow && spawn_donors_.size() >= kSpawnMaxBorrowed) return false;
    Installed package;
    try {
        Bundle read;
        if (services_->spawn && services_->spawn->kind == monster) {
            auto work = std::move(services_->spawn);
            read = work->ready ? std::move(*work->ready) : work->pending.get();
        } else {
            read = read_bundle(resources_, monster, pin_files(files_, monster));
        }
        // A different family can have been installed between hint and seal.
        // Match live files first. Otherwise give the store the worker's
        // document, with the same key as a normal load (document_store.cpp).
        const auto install = [&](ReadPart& part) -> LoadedFile {
            if (!part.document()) return {};
            for (const auto& live : files_)
                if (live.logical_path == part.logical_path) return live;
            auto& key = part.key;
            if (part.pin) {
                // A restore can leave the pinned document outside files_.
                const auto* source = document_source(part.pin.get());
                if (!source) throw std::runtime_error("missing donor source");
                key = *source;
            } else {
                for (;; ++key.instance) {
                    if (document_named(key)) continue;
                    if (key.kind != SourceKind::override_file) break;
                    const auto known = document_store().find(key);
                    if (!known || std::ranges::equal(known->document().bytes(), part.document()->bytes())) break;
                }
            }
            const auto stored = document_store().adopt(stores_.client(), key, std::move(part.fresh));
            if (!stored) throw std::runtime_error("missing donor document");
            return {part.logical_path, DocumentRef(&stored->document()), false};
        };
        package.main = install(read.main);
        if (borrow) {
            package.sound = install(read.sound);
            package.separate = install(read.separate);
        }
    } catch (const std::exception& error) {
        log("staff: cannot load donor: " + std::string(error.what()));
        return false;
    }
    // From here the state takes its own copies of names and store references.
    DW4_ENGINE_ENTRY(write);
    const auto& art = package.separate.document ? package.separate : package.main;
    auto keep = [&](const LoadedFile& part) {
        if (!part.document) return;
        for (const auto& file : files_)
            if (file.document == part.document) return;
        files_.push_back(part);
    };
    keep(package.main);
    if (!borrow || package.separate.document) {
        const auto scripts = neutral_scripts(*package.main.document, model);
        spawn_scripts_.insert(spawn_scripts_.end(), scripts.begin(), scripts.end());
    }
    if (borrow) {
        keep(package.separate);
        keep(package.sound);
        struct Register {
            bool& active;
            ~Register() { active = false; }
        } scope{spawn_registering_};
        spawn_registering_ = true;
        const auto targets = route_donor(*art.document, {model});
        if (auto* sound = get<SoundManager>()) sound->add_donor_sounds(*this, *package.sound.document, targets);
        for (const auto& info : donor_infos_) register_info(info);
        donor_infos_.clear();
        for (const auto& [info, allowed] : donor_starters_)
            if (auto* starters = get<ActionStarterManager>(); starters && !starters->extend_target_filter(info, allowed)) {
                register_info(info);
                starters->set_target_filter(info, allowed);
            }
        donor_starters_.clear();
        spawn_donors_.insert(model);
    }
    spawn_scripts_loaded_.insert(model);
    journal({0, TopologyEntry::spawn_donor, model, {}, monster});
    log("staff: " + model + (borrow ? " installed from " : " uses scripts of ") + donor_stage(monster));
    return true;
}
} // namespace dw4::engine
