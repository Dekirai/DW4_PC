// The GC save import read through SDL (src/game/save_import_page.hpp): the
// stream Android's picker gives (a content:// URI opened by SDL_IOFromFile;
// here a memory stream and a file), the size limit, a GCI folder, the
// page's box choice and the names it shows. Synthetic saves built with the
// port's own save writer (save::write_file), never real saves.
// --write-sample FILE: writes the synthetic save (boxes 1 and 3 used) for
// the console menu's import check.
#include "../src/game/save_import_page.hpp"

#include "dw4/card_store.hpp"
#include "dw4/save_data.hpp"
#include "dw4/save_import.hpp"

#include <SDL3/SDL_iostream.h>

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace dw4;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

save::Record character(const char* name, const char* digimon, int level, int bits) {
    save::Record r;
    r.blank = false;
    r.used = true;
    r.unique = 0x2000u + std::uint32_t(level);
    r.digimon = digimon;
    r.name = save::name_to_card(name);
    r.level = level;
    r.hp = r.max_hp = 100 * level;
    r.mp = r.max_mp = 50 * level;
    r.bits = bits;
    r.devices.fill(-1);
    r.disks.fill(-1);
    r.bank.fill(-1);
    r.power_socket.fill(-1);
    r.power_pocket.fill(-1);
    r.main_slot = r.sub_slot = -1;
    r.main_pocket.fill(-1);
    r.flags[960] = 1;
    r.flags[2] = 1; // story phase 2
    r.base_isuse[0] = 1;
    return r;
}

// Dolphin's entry + the file, boxes 1 and 3 used.
std::vector<std::uint8_t> sample_gci() {
    std::vector<save::Record> boxes(4);
    boxes[0] = character("Tamer", "p_dorumon", 12, 3400);
    boxes[2] = character("Rival", "p_agumon", 5, 90);
    std::vector<std::uint8_t> header(save::kHeaderSize, 0);
    header[0] = 'H';
    save::GciEntry entry;
    entry.modified = 0x324C22A2;
    const auto head = save::encode_gci_entry(entry);
    const auto file = save::write_file(header, boxes);
    std::vector<std::uint8_t> gci(head.begin(), head.end());
    gci.insert(gci.end(), file.begin(), file.end());
    return gci;
}

void write(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    check(bool(out), "write " + path.string());
}

void streams() {
    const auto gci = sample_gci();
    std::string error;
    // A memory stream (what SDL_IOFromFile gives for a content:// URI).
    SDL_IOStream* in = SDL_IOFromConstMem(gci.data(), gci.size());
    auto source = game::read_import_stream(in, error);
    SDL_CloseIO(in);
    check(source && source->container == "GCI" && source->gci == gci, "a GCI from a stream: " + error);
    const auto boxes = save::summarize_save(source->gci);
    check(boxes && (*boxes)[0].used && !(*boxes)[1].used && (*boxes)[2].used && (*boxes)[0].level == 12, "its boxes");
    // A GameShark container from a stream.
    std::vector<std::uint8_t> gcs(0x110, 0);
    std::memcpy(gcs.data(), "GCSAVE", 6);
    gcs.insert(gcs.end(), gci.begin(), gci.end());
    in = SDL_IOFromConstMem(gcs.data(), gcs.size());
    source = game::read_import_stream(in, error);
    SDL_CloseIO(in);
    check(source && source->container == "GCS", "a GCS from a stream: " + error);
    // Not a save.
    const std::vector<std::uint8_t> junk(1000, 0x5A);
    in = SDL_IOFromConstMem(junk.data(), junk.size());
    check(!game::read_import_stream(in, error) && error.find("not a GameCube save") != std::string::npos, "junk refused: " + error);
    SDL_CloseIO(in);
    // No stream (the picker's file could not be opened).
    check(!game::read_import_stream(nullptr, error) && error.find("cannot read") != std::string::npos, "no stream: " + error);
    // Larger than any card image.
    std::vector<std::uint8_t> huge(game::kMaxImportBytes + 1, 0);
    in = SDL_IOFromConstMem(huge.data(), huge.size());
    check(!game::read_import_stream(in, error) && error.find("too large") != std::string::npos, "a huge file refused: " + error);
    SDL_CloseIO(in);
}

void files(const std::filesystem::path& dir) {
    const auto gci = sample_gci();
    std::string error;
    // A file whose name SDL gets as UTF-8 (an umlaut: the ANSI code page would lose it).
    const std::filesystem::path file = dir / std::filesystem::path(u8"J\u00fcrgen.gci");
    write(file, gci);
    const auto utf8 = file.u8string();
    const std::string name(utf8.begin(), utf8.end());
    auto source = game::read_import_source(name, error);
    check(source && source->gci == gci, "a file with an umlaut: " + error);
    // A GCI folder (Dolphin's Card A).
    std::filesystem::create_directories(dir / "GC" / "Card A");
    write(dir / "GC" / "Card A" / std::string(save::kSaveFileName), gci);
    const auto folder = (dir / "GC").u8string();
    source = game::read_import_source(std::string(folder.begin(), folder.end()), error);
    check(source && source->container == "GCI folder", "a GCI folder: " + error);
    check(!game::read_import_source((dir / "missing.gci").string(), error), "a missing file refused");
    check(!game::read_import_source("", error), "no name refused");

    // The page: every used box into the same box, the moves, a clash.
    game::SaveImportPage page;
    page.load(name);
    check(page.source() && page.message.empty() && page.name() == std::string(reinterpret_cast<const char*>(u8"J\u00fcrgen.gci")),
          "the page's file: " + page.message);
    check(page.into == std::array<int, 4>{0, -1, 2, -1}, "the used boxes into the same boxes");
    check(page.moves() == std::vector<save::BoxMove>{{0, 0}, {2, 2}} && !page.clash(), "the moves");
    page.into[2] = 0;
    check(page.clash(), "two boxes into box 1 clash");
    page.load((dir / "missing.gci").string());
    check(!page.source() && page.message.rfind("Cannot import missing.gci: ", 0) == 0 && page.into == std::array<int, 4>{-1, -1, -1, -1},
          "a failed read: " + page.message);
}

void names() {
    check(game::import_display_name("C:\\Saves\\Card A\\save.gci") == "save.gci", "a Windows path");
    check(game::import_display_name("/storage/emulated/0/Download/x.raw") == "x.raw", "a plain path");
    check(game::import_display_name("content://com.android.externalstorage.documents/document/primary%3ADW4%2Fsave.gci") == "primary:DW4/save.gci",
          "a document URI");
    check(game::import_display_name("content://com.android.providers.downloads.documents/document/msf%3A1000001234") == "msf:1000001234",
          "a downloads URI");
    check(game::import_display_name("C:\\GC\\USA\\") == "USA", "a folder");
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 3 && std::string(argv[1]) == "--write-sample") {
        try {
            write(argv[2], sample_gci());
        } catch (const std::exception& error) {
            std::cerr << "FAIL: " << error.what() << '\n';
            return 1;
        }
        std::cout << "wrote " << argv[2] << '\n';
        return 0;
    }
    const auto dir = std::filesystem::temp_directory_path() / "dw4_save_import_page_tests";
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir);
    try {
        streams();
        files(dir);
        names();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        std::filesystem::remove_all(dir, ec);
        return 1;
    }
    std::filesystem::remove_all(dir, ec);
    std::cout << "save_import_page: " << checks << " checks passed\n";
    return 0;
}
