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
using Document = std::shared_ptr<const IgbDocument>;
struct Bundle {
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

// AfsArchive and override reads open a private stream per read. Never use
// the engine's object caches on this thread. Files already installed can
// supply the very same document to a second family from the same package.
Bundle read_bundle(const MountedResources& resources, int kind, const std::vector<LoadedFile>& files) {
    Bundle out;
    const auto stage = donor_stage(kind);
    const auto name = kSpawnModels[std::size_t(kind)];
    const auto descriptor = load_package_descriptor(resources, stage + ".igb");
    const auto reuse = [&](const std::string& path) -> Document {
        for (const auto& file : files)
            if (file.logical_path == path) return file.document;
        return {};
    };
    for (const auto& part : descriptor.members) {
        auto& dst = part.suffix == "/s" ? out.sound : out.main;
        if (dst.document) continue;
        dst.logical_path = stage + part.specifier;
        dst.document = reuse(dst.logical_path);
        if (!dst.document) dst.document = std::make_shared<const IgbDocument>(read_package_member(resources, part));
    }
    if (!out.main.document || !out.sound.document) throw std::runtime_error("missing enemy package member");
    if (name == "e_arachne") {
        out.separate.logical_path = "stag0202/separate/e_arachne.igb";
        out.separate.document = reuse(out.separate.logical_path);
        if (!out.separate.document)
            out.separate.document = std::make_shared<const IgbDocument>(read_igb_document(resources.read(out.separate.logical_path)));
    }
    // Parsed files can still be incomplete. Reject them before reporting
    // ready to the other members, never half way through registration.
    const std::string model(name);
    const auto scripts = neutral_scripts(*out.main.document, model);
    if (std::none_of(scripts.begin(), scripts.end(), [&](const auto& s) { return s.str(2) == "hit_" + model + ".lua"; }))
        throw std::runtime_error("missing enemy hit script");
    const auto& art = out.separate.document ? out.separate : out.main;
    if (art.document->info_list_reference)
        for (const auto& element : art.document->object_list(*art.document->info_list_reference)) {
            if (!element) continue;
            const ObjectView info(art.document.get(), *element);
            if (info.type() == "beModelCtrlInfo" && info.str(2) == model && !info.list(6).empty()) return out;
        }
    throw std::runtime_error("missing enemy model");
}

bool has_model(const ModelCtrlManager& models, std::string_view name) {
    return std::any_of(models.rams().begin(), models.rams().end(),
                       [&](const auto& ram) { return ram->category == "ENEMY" && ram->info_name == name; });
}

} // namespace

// At most one speculative package per client. The future is joined before
// resources_ is destroyed. Neither its timing nor its existence is state.
struct Engine::SpawnCache {
    int kind;
    std::future<Bundle> pending;
    std::optional<Bundle> ready;
};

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
    if (monster < 0 || monster >= int(kSpawnModels.size())) return SpawnRead::failed;
    if (!needs_spawn_donor(monster) || !(spawnable_monsters() & (1u << monster))) return SpawnRead::present;
    try {
        if (!spawn_cache_ || spawn_cache_->kind != monster) {
            // Back-to-back hints are advisory. Finish a previous read before
            // starting another rather than blocking a frame on its destructor.
            if (spawn_cache_ && spawn_cache_->pending.valid() &&
                spawn_cache_->pending.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return SpawnRead::pending;
            auto next = std::make_shared<SpawnCache>();
            next->kind = monster;
            next->pending = std::async(std::launch::async, read_bundle, std::cref(resources_), monster, files_);
            spawn_cache_ = std::move(next);
        }
        if (!spawn_cache_->ready) {
            auto& work = spawn_cache_->pending;
            if (work.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return SpawnRead::pending;
            spawn_cache_->ready = work.get();
        }
        return SpawnRead::ready;
    } catch (const std::exception& e) {
        spawn_cache_.reset();
        log("staff: cannot read donor: " + std::string(e.what()));
        return SpawnRead::failed;
    }
}

bool Engine::load_spawn_donor(int monster) {
    if (!needs_spawn_donor(monster)) return true;
    if (!(spawnable_monsters() & (1u << monster))) return false;
    const std::string model(kSpawnModels[std::size_t(monster)]);
    const bool borrow = !has_model(*get<ModelCtrlManager>(), model);
    if (borrow && spawn_donors_.size() >= kSpawnMaxBorrowed) return false;
    Bundle package;
    try {
        if (spawn_cache_ && spawn_cache_->kind == monster) {
            auto work = std::move(spawn_cache_);
            package = work->ready ? std::move(*work->ready) : work->pending.get();
        } else {
            package = read_bundle(resources_, monster, files_);
        }
    } catch (const std::exception& error) {
        log("staff: cannot load donor: " + std::string(error.what()));
        return false;
    }
    // A different family can have been installed between prefetch and
    // seal. Recheck document identity here, before taking any ObjectView.
    auto reuse = [&](LoadedFile& part) {
        if (!part.document) return;
        for (const auto& live : files_)
            if (live.logical_path == part.logical_path) {
                part.document = live.document;
                return;
            }
    };
    reuse(package.main);
    reuse(package.sound);
    reuse(package.separate);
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
        const auto targets = route_donor(art.document, {model});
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
