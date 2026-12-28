// The documents' store and what is decoded from a stored document (dw4/engine/document_store.hpp,
// docs/ROLLBACK_D2.md), in every build: an engine outside the state arena. The arena's half (restores over loads and
// stage changes) is in rollback_store_tests.cpp.
//
// Without game data: serials, copies and moves, a foreign document. With it (argument 1 or DW4_TEST_DATA; read only):
// the engine's loads, a mod's file that changes, one stage three times, a thread that reads while documents go.
#include "dw4/engine/document_store.hpp"
#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/packages.hpp"

#include <algorithm>
#include <array>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {
using namespace dw4;
using namespace dw4::engine;

int checks = 0, failures = 0;
void check(bool ok, const std::string& what) {
    ++checks;
    if (ok) return;
    ++failures;
    std::cout << "  FAIL " << what << std::endl;
}
void need(bool ok, const std::string& what) {
    check(ok, what);
    if (!ok) throw std::runtime_error("stopped after: " + what);
}
std::size_t entries() { return document_store().counts().entries; }

// ---------------------------------------------------------------- without data
void serials() {
    IgbDocument a, b;
    check(a.serial() && b.serial() && a.serial() != b.serial(), "two documents, two numbers");
    const auto first = a.serial();
    const IgbDocument copy = a;
    check(copy.serial() != first && a.serial() == first, "a copy is a document of its own");
    IgbDocument moved = std::move(a);
    check(moved.serial() == first && a.serial() != first, "a move takes the number along");
    b = moved;
    check(b.serial() != first && b.serial() != copy.serial(), "an assigned copy gets a new number");
    b = std::move(moved);
    check(b.serial() == first, "an assigned move takes it along");

    const StoredDocument stored(std::move(b));
    check(stored.document().serial() == first && stored.document().stored() == &stored && StoredDocument::of(&stored.document()) == &stored,
          "a stored document knows its entry");
    const IgbDocument outside = stored.document();
    check(!outside.stored() && !StoredDocument::of(&outside) && !StoredDocument::of(nullptr), "a copy of it is nobody's");
    check(!document_source(&stored.document()) && !pin_document(DocumentRef(&outside)) && !pin_document({}), "what is not in the store has no source and no pin");
}

// ---------------------------------------------------------------- with data
void write_file(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    if (!out) throw std::runtime_error("cannot write " + path.string());
}
bool same_bytes(const DocumentRef& document, const std::vector<std::uint8_t>& bytes) { return std::ranges::equal(document->bytes(), bytes); }

constexpr const char* kPackage = "_common/w_common07.igb";

void loads(const std::filesystem::path& data) {
    const std::size_t before = entries();
    {
        Engine engine(MountedResources::open(data));
        const auto bytes = engine.resources().read(kPackage);
        const DocumentRef a = engine.acquire_document(kPackage);
        need(a && same_bytes(a, bytes), "loads: the package is read");
        const auto made = document_store().counts().made;
        check(engine.acquire_document(kPackage) == a && document_store().counts().made == made, "loads: a load nobody names yet is found again");
        const auto* source = document_source(a.get());
        const auto* record = engine.resources().catalog().find(kPackage);
        need(source && record && record->location, "loads: its source");
        check(source->kind == SourceKind::archive && source->mount == engine.resources().mount() && source->archive == record->location->archive_index &&
                  source->entry == record->location->entry_index && source->instance == 0,
              "loads: the key is the archive's entry");

        // Named by the state now: the next load of the same file is another document.
        need(engine.load_common_now(kPackage) && !engine.loaded_files().empty(), "loads: a common package loads");
        const DocumentRef named = engine.loaded_files().back().document;
        check(named == a, "loads: it is the document read before");
        const DocumentRef second = engine.acquire_document(kPackage);
        check(second && second != a && second->serial() != a->serial() && same_bytes(second, bytes), "loads: the same file twice is two documents");
        check(document_source(second.get()) && document_source(second.get())->instance == 1, "loads: the second one is the second instance");

        bool thrown = false;
        try {
            (void)engine.acquire_document("no/such/file.igb");
        } catch (const std::runtime_error& e) {
            thrown = std::string(e.what()).find("no/such/file.igb") != std::string::npos;
        }
        check(thrown, "loads: a path that is not there is an error that names it");

        // Another engine on the same disc shares them, one that opened it itself does not.
        {
            Engine sharing(engine.resources());
            check(sharing.acquire_document(kPackage) == a, "loads: two engines on one disc share a document");
        }
        {
            Engine other(MountedResources::open(data));
            check(other.acquire_document(kPackage) != a, "loads: another opened disc is another source");
        }
        check(same_bytes(a, bytes), "loads: it outlives the other engines");

        // A step lets go of what was read and never named.
        const std::size_t held = entries();
        engine.step({});
        check(entries() == held - 1 && !document_store().unsettled(engine.store_client()) && engine.loaded_files().back().document == a,
              "loads: a step lets go of what the state does not name");
    }
    check(entries() == before, "loads: an engine's end lets go of everything");
}

// Fault: the old bytes come back, or a document that is still named changes.
void mod_file(const std::filesystem::path& data) {
    const auto root = std::filesystem::temp_directory_path() / "dw4_document_store_tests";
    std::filesystem::remove_all(root);
    {
        Engine engine(MountedResources::open(data));
        const auto one = engine.resources().read("_common/w_common05.igb"), two = engine.resources().read("_common/w_common03.igb");
        need(one != two, "mod file: two files to work with");
        write_file(root / kPackage, one);
        engine.set_resource_overrides({root});
        const DocumentRef a = engine.acquire_document(kPackage);
        check(a && same_bytes(a, one) && document_source(a.get())->kind == SourceKind::override_file && document_source(a.get())->path == kPackage,
              "mod file: the mod's file is taken");
        check(engine.acquire_document(kPackage) == a, "mod file: unchanged, it is found again");
        write_file(root / kPackage, two);
        const DocumentRef b = engine.acquire_document(kPackage);
        check(b && b != a && same_bytes(b, two) && same_bytes(a, one), "mod file: changed on the disc, it is read again");
        write_file(root / kPackage, one);
        check(engine.acquire_document(kPackage) == a, "mod file: changed back");
        write_file(root / kPackage, {1, 2, 3});
        bool thrown = false;
        try {
            (void)engine.acquire_document(kPackage);
        } catch (const std::runtime_error&) {
            thrown = true;
        }
        check(thrown, "mod file: a broken one is an error");
        engine.set_resource_overrides({});
        const DocumentRef own = engine.acquire_document(kPackage);
        check(own && own != a && own != b && document_source(own.get())->kind == SourceKind::archive, "mod file: without the mod the disc's file");
    }
    std::filesystem::remove_all(root);
}

PadSample pad_for(std::uint64_t frame) {
    PadSample p;
    p.connected = true;
    static const int dirs[8][2] = {{0, 60}, {42, 42}, {60, 0}, {42, -42}, {0, -60}, {-42, -42}, {-60, 0}, {-42, 42}};
    const auto& dir = dirs[(frame / 150) % 8];
    p.left.x = float(dir[0]) / 74.0f;
    p.left.y = float(dir[1]) / 74.0f;
    if (frame % 37 < 2) p.buttons |= pad_button::a;
    return p;
}

// What a stored document decoded is what a fresh decode gives: nobody wrote into it. Returns how many were looked at.
int untouched(const Engine& engine, const std::string& at) {
    int looked = 0;
    for (const auto& file : engine.loaded_files()) {
        const auto* stored = StoredDocument::of(file.document.get());
        need(stored != nullptr, at + "a loaded file is a stored document");
        for (const auto& object : file.document->objects) {
            const ObjectView view(file.document.get(), object.reference_index);
            if (!view.is_a("igGeometryAttr1_5")) continue;
            const GeometryData fresh = decode_geometry(view);
            const GeometryData& kept = *stored->geometry(object.reference_index);
            ++looked;
            const auto equal = [](const auto& a, const auto& b) {
                return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size() * sizeof(a[0])) == 0);
            };
            if (!equal(fresh.positions, kept.positions) || !equal(fresh.normals, kept.normals) || !equal(fresh.indices, kept.indices))
                check(false, at + file.logical_path + "#" + std::to_string(object.reference_index) + " was changed after it was decoded");
        }
    }
    return looked;
}

// The meshes that are changed while a stage runs (water): copies in the state, not the document's.
int own_meshes(Engine& engine, const Node* node, int depth = 0) {
    if (!node || depth > 64) return 0;
    int own = 0;
    for (const auto* attribute : node->geometries) {
        const auto* const stored = StoredDocument::of(attribute->object.document());
        if (stored && engine.scenes().geometry(attribute) != stored->geometry(attribute->object.reference())) ++own;
    }
    for (const auto* child : node->children) own += own_meshes(engine, child, depth + 1);
    return own;
}

// The same stage again and again. Fault: an address key that outlives the stage (a pin keeps the documents, so the
// next visit gets them at the same address), or a write into what a document shares.
void visits(const std::filesystem::path& data, const std::string& stage, bool fast, bool pinned, std::vector<std::uint64_t>& prints) {
    const std::string at = "visits of " + stage + (fast ? ", fast" : "") + (pinned ? ", kept" : "") + ": ";
    Engine engine(MountedResources::open(data));
    engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_document_store_tests_cards");
    engine.cheats().fast_loading = fast;
    auto* sys = engine.get<GameSystem>();
    sys->direct_start = true;
    sys->players[0].joined = true;
    sys->players[0].digimon = "p_agumon";
    std::vector<std::shared_ptr<const IgbDocument>> pins;
    std::vector<std::size_t> held;
    std::vector<std::set<std::uint64_t>> serials(3);
    for (int visit = 0; visit < 3; ++visit) {
        engine.request_stage(stage);
        const auto* old = engine.stage_snapshot();
        const std::uint64_t serial = old ? old->serial : 0;
        const auto step = [&] {
            engine.step({pad_for(engine.frame()), {}, {}, {}});
            if (!engine.held()) engine.traverse_scene();
        };
        int steps = 0;
        for (; steps < 3000 && !(engine.stage_snapshot() && engine.stage_snapshot()->serial != serial); ++steps) step();
        for (; steps < 3000 && engine.loading(); ++steps) step();
        need(!engine.loading() && engine.stage_name() == stage && !engine.loaded_files().empty(), at + "the stage loads");
        for (int i = 0; i < 400; ++i) step();
        prints.push_back(engine.net_fingerprint());
        check(untouched(engine, at) > 0, at + "it has geometry");
        check((own_meshes(engine, engine.global_root()) > 0) == (stage == "dng309b1"), at + "water has a mesh of its own, nothing else");
        held.push_back(entries());
        for (const auto& file : engine.loaded_files()) serials[std::size_t(visit)].insert(file.document->serial());
        if (pinned) {
            std::vector<std::shared_ptr<const IgbDocument>> now;
            for (const auto& file : engine.loaded_files()) now.push_back(pin_document(file.document));
            pins = std::move(now);
        }
    }
    check(held[1] == held[0] && held[2] == held[0], at + "the store is no larger after the third visit (" + std::to_string(held[0]) + ", " + std::to_string(held[1]) +
                                                       ", " + std::to_string(held[2]) + " documents)");
    std::vector<std::uint64_t> both;
    std::ranges::set_intersection(serials[0], serials[2], std::back_inserter(both));
    check(both.empty() != pinned, at + (pinned ? "a kept document comes back as itself" : "a document that went is read again"));
}

// Fault: a document goes while the reader's thread has it, or the hashes are filed under another document.
void reader(const std::filesystem::path& data) {
    const auto resources = MountedResources::open(data);
    const auto bytes = resources.read(kPackage);
    const std::size_t before = entries();
    struct Work {
        std::shared_ptr<const IgbDocument> document;
        std::uint64_t serial = 0;
    };
    std::mutex mutex;
    std::condition_variable wake, room;
    std::deque<Work> queue;
    bool stop = false;
    int read = 0, wrong = 0;
    std::uint64_t sum = 0;
    for (const auto b : bytes) sum = sum * 31 + b;
    std::thread worker([&] {
        for (;;) {
            Work work;
            {
                std::unique_lock lock(mutex);
                wake.wait(lock, [&] { return stop || !queue.empty(); });
                if (queue.empty()) return;
                work = std::move(queue.front());
                queue.pop_front();
            }
            room.notify_one();
            if (read % 16 == 0) std::this_thread::sleep_for(std::chrono::microseconds(300));
            std::uint64_t mine = 0;
            for (const auto b : work.document->bytes()) mine = mine * 31 + b;
            ++read;
            if (mine != sum || work.document->serial() != work.serial || work.document->objects.empty()) ++wrong;
        }
    });
    std::size_t most = 0;
    {
        StoreMembership member;
        for (int round = 0; round < 2000; ++round) {
            SourceKey key;
            key.kind = SourceKind::archive;
            key.mount = 0xFFFFFFFFu; // (nobody's disc)
            key.entry = std::uint32_t(round % 7);
            StoreError error;
            const auto entry = document_store().acquire(
                member.client(), key, [&] { return std::make_unique<StoredDocument>(read_igb_document(bytes)); }, error);
            need(bool(entry), "reader: a document is made");
            const DocumentRef document(&entry->document());
            {
                std::unique_lock lock(mutex);
                room.wait(lock, [&] { return queue.size() < 40; });
                queue.push_back({pin_document(document), document->serial()});
            }
            wake.notify_one();
            // (Nobody names it: it goes with this sweep unless the thread still has it.)
            document_store().sweep(member.client(), [](const auto&) {}, SweepRule::at_once, [] {});
            most = std::max(most, entries());
        }
    }
    {
        const std::lock_guard lock(mutex);
        stop = true;
    }
    wake.notify_one();
    worker.join();
    {
        StoreMembership last;
        document_store().sweep(last.client(), [](const auto&) {}, SweepRule::at_once, [] {});
    }
    check(read == 2000 && wrong == 0, "reader: " + std::to_string(read) + " documents read, " + std::to_string(wrong) + " wrong");
    check(entries() == before && most <= before + 7, "reader: nothing is left, and never more than the seven (" + std::to_string(most - before) + ")");
}

void part(const char* name, const std::function<void()>& run) {
    std::cout << name << std::endl;
    try {
        run();
    } catch (const std::exception& e) {
        ++failures;
        std::cout << "  FAIL " << name << ": " << e.what() << std::endl;
    }
}
} // namespace

int main(int argc, char** argv) {
    // (Every entry of the disc that is found is read again and compared, DW4_STORE_CHECK.)
#if defined(_WIN32)
    _putenv_s("DW4_STORE_CHECK", "1");
#else
    setenv("DW4_STORE_CHECK", "1", 1);
#endif
    std::filesystem::path data = argc > 1 ? argv[1] : "";
    if (data.empty())
        if (const char* env = std::getenv("DW4_TEST_DATA")) data = env;
    part("serials", serials);
    if (data.empty() || !std::filesystem::exists(data)) {
        std::cout << "(no game data: the engine's loads are skipped)" << std::endl;
    } else {
        part("the engine's loads", [&] { loads(data); });
        part("a mod's file", [&] { mod_file(data); });
        part("a reading thread", [&] { reader(data); });
        // (dng309b1 has water, the only thing that changes a decoded mesh.)
        for (const std::string stage : {"stag0101", "dng101b1", "dng309b1"})
            for (const bool fast : {true, false}) {
                part((stage + (fast ? ", fast loading" : ", the original's loading")).c_str(), [&] {
                    std::vector<std::uint64_t> gone, kept;
                    visits(data, stage, fast, false, gone);
                    visits(data, stage, fast, true, kept);
                    check(gone == kept, "visits of " + stage + ": the same whether the documents are the old ones or new ones");
                });
            }
        check(entries() == 0, "nothing is left in the store");
    }
    std::cout << checks << " checks, " << failures << " failures" << std::endl;
    return failures ? 1 : 0;
}
