// The sound banks and stream files in the host's stores (dw4/engine/sound_store.hpp, docs/ROLLBACK_D2.md).
//
// Without game data: several decoders on one stream file. With it (argument 1 or DW4_TEST_DATA, read only): which
// loads are one object and which are not, and an engine that never restores lets go at the end of the step.
#include "dw4/engine/sound_store.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/igb_document.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace dw4;
using namespace dw4::engine;

int g_checks = 0, g_failures = 0;
void check(bool ok, const std::string& what) {
    ++g_checks;
    if (ok) return;
    ++g_failures;
    std::cout << "FAIL " << what << std::endl;
}
void need(bool ok, const std::string& what) {
    check(ok, what);
    if (!ok) throw std::runtime_error("stopped after: " + what);
}

// ---------------------------------------------------------------- the decoders

void put16(std::vector<std::uint8_t>& d, std::size_t at, std::uint32_t v) {
    d[at] = std::uint8_t(v >> 8);
    d[at + 1] = std::uint8_t(v);
}
void put32(std::vector<std::uint8_t>& d, std::size_t at, std::uint32_t v) {
    put16(d, at, v >> 16);
    put16(d, at + 2, v & 0xffff);
}
// A stereo stream of `blocks` blocks a channel with a loop inside it, full of noise.
std::vector<std::uint8_t> noise(std::uint32_t blocks) {
    const std::uint32_t copyright = 0x3c;
    std::vector<std::uint8_t> d(copyright + 4 + blocks * 36, 0);
    std::uint32_t random = 1;
    for (std::size_t i = copyright + 4; i < d.size(); ++i) d[i] = std::uint8_t((random = random * 1103515245u + 12345u) >> 16);
    for (std::size_t i = copyright + 4; i < d.size(); i += 18) d[i] = 0, d[i + 1] = 0x7f; // (a small scale: nothing clips)
    put16(d, 0, 0x8000);
    put16(d, 2, copyright);
    d[4] = 3, d[5] = 18, d[6] = 4, d[7] = 2;
    put32(d, 8, 44100);
    put32(d, 12, blocks * 32);
    put16(d, 16, 500);
    d[18] = 4;
    put32(d, 0x24, 1);
    put32(d, 0x28, 5 * 32 + 7);
    put32(d, 0x30, blocks * 32 - 11);
    std::memcpy(&d[copyright - 2], "(c)CRI", 6);
    return d;
}
std::vector<std::int16_t> read(adx::Decoder& decoder, std::size_t frames, std::size_t chunk) {
    std::vector<std::int16_t> out(frames * 2);
    std::size_t done = 0;
    while (done < frames) {
        const std::size_t got = decoder.read(&out[done * 2], std::min(chunk, frames - done));
        if (!got) break;
        done += got;
    }
    out.resize(done * 2);
    return out;
}

// Fault: a position, a history or the block just decoded that the decoders share.
void decoders() {
    HostStore<adx::File> store;
    StoreMembership engine;
    StoreError error;
    const auto file = store.acquire(engine.client(), SourceKey{SourceKind::archive, 1, 0, 7}, [] { return std::make_unique<adx::File>(adx::File{noise(40)}); }, error);
    need(bool(file), "decoders: a file");
    constexpr std::size_t kFrames = 40 * 32 * 4; // (three rounds of the loop)
    adx::Decoder own(noise(40));
    const auto whole = read(own, kFrames, 1000);
    check(whole.size() == kFrames * 2 && std::ranges::count(whole, 0) < 200, "decoders: a loop goes on and is no silence");
    adx::Decoder a(file), b(file);
    check(!own.file() && a.file() == file && a.header().loop, "decoders: whose bytes they are");
    std::vector<std::int16_t> first, second;
    for (int round = 0; first.size() < whole.size(); ++round) {
        const auto x = read(a, std::min<std::size_t>(100 + std::size_t(round) * 7, kFrames - first.size() / 2), 33);
        first.insert(first.end(), x.begin(), x.end());
        if (round % 3 == 0 && second.size() < whole.size()) {
            const auto y = read(b, std::min<std::size_t>(61, kFrames - second.size() / 2), 61);
            second.insert(second.end(), y.begin(), y.end());
        }
    }
    check(first == whole, "decoders: one of two on a file plays it as if alone");
    check(!second.empty() && std::equal(second.begin(), second.end(), whole.begin()), "decoders: and so does the other, from its own place");
    // (A save state's stream is decoded up to its place, SoundManager::open_decoder.)
    adx::Decoder later(file);
    (void)read(later, 777, 128);
    const auto rest = read(later, 900, 900);
    check(std::equal(rest.begin(), rest.end(), whole.begin() + 777 * 2), "decoders: a third starts in the middle");
    adx::Decoder once(file);
    once.set_looping(false);
    check(read(once, kFrames, 512).size() == 40 * 32 * 2 && once.finished() && a.header().loop, "decoders: and one plays it once");
}

void nothing() {
    StoreMembership engine;
    StoreError error;
    const auto before = adx_store().counts();
    check(!acquire_adx(engine.client(), MountedResources{}, 3, 4, error) && std::string(error.text) == "no archive 3", "no archive: said, and nothing is made");
    check(adx_store().counts().entries == before.entries && adx_store().counts().made == before.made, "no archive: nothing is kept");
}

// ---------------------------------------------------------------- with game data

PadSample pad_for(std::uint64_t frame) {
    PadSample p;
    p.connected = true;
    static const int dirs[8][2] = {{0, 60}, {42, 42}, {60, 0}, {42, -42}, {0, -60}, {-42, -42}, {-60, 0}, {-42, 42}};
    const auto& dir = dirs[(frame / 150) % 8];
    p.left.x = float(dir[0]) / 74.0f;
    p.left.y = float(dir[1]) / 74.0f;
    if (frame % 37 < 2) p.buttons |= pad_button::a;
    if (frame % 211 < 2) p.buttons |= pad_button::x;
    return p;
}

void begin(Engine& engine, const char* stage) {
    engine.set_card_root(std::filesystem::temp_directory_path() / "dw4_sound_store_tests_cards");
    auto* system = engine.get<GameSystem>();
    system->direct_start = true;
    system->players[0].joined = true;
    system->players[0].digimon = "p_agumon";
    engine.request_stage(stage);
}
SoundManager& sound_of(Engine& engine) { return *engine.get<SoundManager>(); }

struct Named {
    std::set<const sndf::BankData*> banks;
    std::set<const adx::File*> files;
    bool settled = true;
};
Named named(Engine& engine) {
    StoreRoots roots;
    sound_of(engine).store_roots(roots);
    return {{roots.banks.begin(), roots.banks.end()}, {roots.files.begin(), roots.files.end()}, roots.sound_settled};
}

// What a run met.
struct Met {
    std::size_t banks = 0, files = 0, held = 0; // the most at a time; steps with a bank outside the list
    std::uint64_t wrong = 0;                    // steps after which a store held something else than the engine names
    std::uint64_t twice = 0;                    // steps in which the engine names two banks with the same bytes
    bool sound = false;
};
// `after` steps of the stage's play, with the sound a host would take.
void run(Engine& engine, std::uint64_t after, Met& met) {
    std::vector<std::int16_t> out(2 * 801);
    const std::uint64_t from = engine.frame();
    for (int i = 0; i < 9000; ++i) {
        if (!engine.pending_stage() && engine.load_end_frame() && engine.frame() >= engine.load_end_frame() + after && engine.frame() > from + 2) return;
        std::array<PadSample, 4> pads{};
        pads[0] = pad_for(engine.frame());
        engine.step(pads);
        if (!engine.held()) engine.traverse_scene();
        // Faults: nobody looks after a stream stopped or a voice ran out; what is still named goes.
        const Named now = named(engine);
        met.wrong += bank_store().counts().entries != now.banks.size() || adx_store().counts().entries != now.files.size();
        met.banks = std::max(met.banks, now.banks.size());
        met.files = std::max(met.files, now.files.size());
        met.held += !now.settled;
        for (auto p = now.banks.begin(); !now.settled && p != now.banks.end(); ++p)
            if (std::any_of(std::next(p), now.banks.end(), [&](const auto* q) { return std::ranges::equal((*p)->bank->bytes(), q->bank->bytes()); })) {
                ++met.twice;
                break;
            }
        sound_of(engine).render(out.data(), out.size() / 2);
        met.sound = met.sound || std::ranges::any_of(out, [](std::int16_t x) { return x != 0; });
    }
    throw std::runtime_error("the stage does not run: " + engine.stage_name());
}

// The banks of the documents an engine has loaded.
std::vector<ObjectView> bank_objects(const Engine& engine) {
    std::vector<ObjectView> out;
    for (const auto& file : engine.loaded_files())
        for (const auto& object : file.document->objects)
            if (file.document->metadata.object_types[object.type_index].name == "beCriSfpData") out.emplace_back(file.document.get(), object.reference_index);
    return out;
}

// Starts a sound of a stage's own bank that rings on for a second: false when the stage has none.
bool ring(Engine& engine) {
    for (std::size_t f = 0; f < engine.loaded_files().size(); ++f) {
        const auto& document = *engine.loaded_files()[f].document;
        for (const auto& object : document.objects) {
            if (document.metadata.object_types[object.type_index].name != "beSoundData") continue;
            const ObjectView data(&document, object.reference_index);
            if (data.i32(6) == -1) continue; // (a stream)
            int type = 0;
            if (!sound_of(engine).play_model_sound(engine, std::string(data.str(2)), type)) continue;
            for (int i = 0; i < 4; ++i) {
                engine.step({});
                if (!engine.held()) engine.traverse_scene();
            }
            for (const auto& voice : sound_of(engine).driver().voices())
                if (voice.used && !voice.loop && voice.bank->bank->id() != 0 && voice.end - voice.start > 250 && voice.end < voice.start + 5000) {
                    std::cout << "a one-shot of the stage's bank: " << data.str(2) << ", " << voice.end - voice.start << " AX frames" << std::endl;
                    return true;
                }
        }
    }
    return false;
}

void game(const std::filesystem::path& data) {
    check(bank_store().counts().entries == 0 && adx_store().counts().entries == 0, "game: the stores are empty");
    const MountedResources resources = MountedResources::open(data);
    {
        Engine engine(resources);
        begin(engine, "stag0101");
        Met met;
        run(engine, 400, met);
        check(met.wrong == 0, "town: after every step the stores hold what the engine names (" + std::to_string(met.wrong) + " other)");
        check(met.banks >= 2 && met.files >= 1 && met.sound, "town: a stage bank, the common one and music");

        // ---- which loads are one object. Faults: a common and a stage bank become one (the common one's loops end with the
        // stage), a bank that still sounds and the one that is loaded now become one.
        const auto objects = bank_objects(engine);
        need(!objects.empty(), "town: a bank in the stage's files");
        const ObjectView& object = objects.front();
        const SourceKey file = document_file(object.document());
        check(file.kind == SourceKind::archive && file.mount == resources.mount(), "files: a document of a package has a place on the disc");
        const SourceKey packed = resource_file(resources, "_common/sbiallse.igb");
        check(packed.kind == SourceKind::archive && packed.mount == resources.mount() && packed.mount != 0 && packed.path.empty(), "files: one of the catalog has a place on the disc");
        check(resource_file(resources, "no/such.igb").kind == SourceKind::none, "files: and an unknown one has not");
        Engine other{MountedResources{}}; // (it names nothing)
        StoreError error;
        const Named now = named(engine);
        const auto stage = acquire_bank(other.store_client(), file, object, false, sound_of(other), error);
        const auto common = acquire_bank(other.store_client(), file, object, true, sound_of(other), error);
        const auto again = acquire_bank(other.store_client(), file, object, false, sound_of(engine), error);
        need(stage && common && again, std::string("banks: they are made ") + error.text);
        check(now.banks.contains(stage.get()), "banks: another engine gets the one the stage has");
        check(stage != common, "banks: a stage's and a common one are two");
        check(again != stage && !now.banks.contains(again.get()), "banks: one that is named is not given again");
        check(std::ranges::equal(stage->bank->bytes(), again->bank->bytes()) && stage->pcm == again->pcm, "banks: and still they are equal");
        // (A document from nowhere, as a test's: by its bytes.)
        const auto loose = acquire_bank(other.store_client(), SourceKey{}, object, false, sound_of(other), error);
        check(loose && loose != stage && bank_store().source(loose.get())->kind == SourceKind::none, "banks: a document without a source is one of its own");
        if (objects.size() > 1) {
            const auto next = acquire_bank(other.store_client(), SourceKey{}, objects[1], false, sound_of(other), error);
            check(next && next != loose, "banks: other bytes, another bank");
        }
        // Two streams of one file.
        const SourceKey* music = adx_store().source(*now.files.begin());
        need(music != nullptr, "files: the music has a source");
        const auto before = adx_store().counts();
        const auto x = acquire_adx(other.store_client(), resources, music->archive, music->entry, error);
        const auto y = acquire_adx(other.store_client(), resources, music->archive, music->entry, error);
        check(x && x == y && now.files.contains(x.get()) && adx_store().counts().made == before.made && adx_store().counts().found == before.found + 2, "files: read once");
        other.sweep_stores(SweepRule::at_once, nullptr);
        check(bank_store().counts().entries == now.banks.size() && adx_store().counts().entries == now.files.size(), "files: what the other never named goes with its sweep");

        // ---- the same stage again and others after it.
        // A one-shot rings on over it: its bank and the one the load brings are two with the same bytes, until it is over.
        engine.cheats().fast_loading = true;
        met = {};
        check(ring(engine), "again: a sound to ring on");
        engine.request_stage("stag0101");
        run(engine, 300, met);
        std::cout << "the same stage again: at most " << met.banks << " banks, " << met.held << " steps with one outside the list, " << met.twice << " with two equal ones" << std::endl;
        check(met.twice >= 10, "again: the bank that sounds and the new one are two");
        check(met.wrong == 0, "again: after every step the stores hold what the engine names (" + std::to_string(met.wrong) + " other)");
        for (const char* next : {"dng101b1", "stag0102", "dng101b1"}) {
            met = {};
            engine.request_stage(next);
            run(engine, 400, met);
            std::cout << next << ": at most " << met.banks << " banks and " << met.files << " files, " << met.held << " steps with a bank outside the list" << std::endl;
            check(met.wrong == 0, std::string(next) + ": after every step the stores hold what the engine names (" + std::to_string(met.wrong) + " other)");
        }
    }
    check(bank_store().counts().entries == 0 && adx_store().counts().entries == 0, "game: an engine takes its names with it");
}

} // namespace

int main(int argc, char** argv) {
    try {
        decoders();
        nothing();
        std::filesystem::path data;
        if (argc > 1) data = argv[1];
        if (data.empty())
            if (const char* env = std::getenv("DW4_TEST_DATA")) data = env;
        if (!data.empty() && std::filesystem::exists(data)) game(data);
        else std::cout << "sound store: no game data (DW4_TEST_DATA), the engine's part is skipped" << std::endl;
    } catch (const std::exception& e) {
        std::cout << "FAIL " << e.what() << std::endl;
        return 1;
    }
    std::cout << "sound store tests: " << g_checks << " checks, " << g_failures << " failures" << std::endl;
    return g_failures ? 1 : 0;
}
