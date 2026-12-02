// The PAL import's pieces (docs/L10N_PS2.md 8, dw4/i18n/pal_import.hpp) on
// made-up data: the text decoding, the map's edits, ISO 9660, the image
// checks, the refusals, the written packs. The whole import on synthetic
// ISO / AFS / IGB discs against tools/l10n/pal_map.py: tests/test_pal_map.py
// (DW4_L10N=<dw4_l10n>).
#include "dw4/i18n/game_text.hpp"
#include "dw4/i18n/language_pack.hpp"
#include "dw4/i18n/pal_import.hpp"

#include <atomic>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
namespace pal = dw4::i18n::pal;
using Bytes = std::vector<std::uint8_t>;

int failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) {
        ++failures;
        std::cerr << "FAIL: " << what << '\n';
    }
}

pal::ImageReader memory_reader(const Bytes& bytes) {
    pal::ImageReader reader;
    reader.size = bytes.size();
    reader.read = [&bytes](std::uint64_t offset, std::span<std::uint8_t> out) {
        if (offset + out.size() > bytes.size()) throw pal::ImportError("short read");
        std::memcpy(out.data(), bytes.data() + offset, out.size());
    };
    return reader;
}

void put32(Bytes& b, std::size_t at, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) b[at + i] = std::uint8_t(v >> (8 * i));
}
void put32be(Bytes& b, std::size_t at, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) b[at + i] = std::uint8_t(v >> (8 * (3 - i)));
}

// An ISO 9660 directory record.
Bytes record(const std::string& name, std::uint32_t lba, std::uint32_t size, bool dir) {
    Bytes rec(33 + name.size() + (name.size() % 2 == 0 ? 1 : 0), 0);
    rec[0] = std::uint8_t(rec.size());
    put32(rec, 2, lba);
    put32be(rec, 6, lba);
    put32(rec, 10, size);
    put32be(rec, 14, size);
    rec[25] = dir ? 2 : 0;
    rec[28] = 1;
    rec[31] = 1;
    rec[32] = std::uint8_t(name.size());
    std::memcpy(rec.data() + 33, name.data(), name.size());
    return rec;
}

// The system area, the primary volume descriptor (its root at LBA 18) and
// the terminator: an image's first 18 sectors.
Bytes iso_head() {
    Bytes image(16 * 2048, 0);
    Bytes pvd(2048, 0);
    std::memcpy(pvd.data(), "\x01" "CD001" "\x01", 7);
    const auto root_rec = record(std::string(1, '\0'), 18, 2048, true);
    std::memcpy(pvd.data() + 156, root_rec.data(), root_rec.size());
    image.insert(image.end(), pvd.begin(), pvd.end());
    Bytes terminator(2048, 0);
    std::memcpy(terminator.data(), "\xff" "CD001" "\x01", 7);
    image.insert(image.end(), terminator.begin(), terminator.end());
    return image;
}

// A crafted tree (the review's 57 KB image): `levels` directories at LBA
// 18.., each with `fan_out` records of the next one, so a walk that reads a
// directory per record does fan_out^levels reads; the last holds one file.
Bytes looped_tree(int levels, int fan_out) {
    Bytes image = iso_head();
    for (int level = 0; level < levels; ++level) {
        Bytes dir;
        for (const auto& rec : {record(std::string(1, '\0'), 18 + level, 2048, true), record(std::string(1, '\1'), 18, 2048, true)})
            dir.insert(dir.end(), rec.begin(), rec.end());
        for (int i = 0; i < (level + 1 < levels ? fan_out : 1); ++i) {
            const auto rec = level + 1 < levels ? record("D" + std::to_string(100 + i), std::uint32_t(18 + level + 1), 2048, true)
                                                : record("F100;1", 18, 1, false);
            dir.insert(dir.end(), rec.begin(), rec.end());
        }
        dir.resize(2048, 0);
        image.insert(image.end(), dir.begin(), dir.end());
    }
    return image;
}

// A one-directory ISO 9660 image of {NAME: bytes} (as the Python tests' iso()).
Bytes iso(const std::map<std::string, Bytes>& files) {
    std::uint32_t lba = 19;
    std::vector<std::pair<std::string, std::uint32_t>> placed;
    for (const auto& [name, data] : files) {
        placed.emplace_back(name, lba);
        lba += std::uint32_t((data.size() + 2047) / 2048);
    }
    Bytes root;
    for (const auto& rec : {record(std::string(1, '\0'), 18, 2048, true), record(std::string(1, '\1'), 18, 2048, true)})
        root.insert(root.end(), rec.begin(), rec.end());
    for (const auto& [name, at] : placed) {
        const auto rec = record(name + ";1", at, std::uint32_t(files.at(name).size()), false);
        root.insert(root.end(), rec.begin(), rec.end());
    }
    root.resize(2048, 0);
    Bytes image = iso_head();
    image.insert(image.end(), root.begin(), root.end());
    for (const auto& [name, at] : placed) {
        const auto& data = files.at(name);
        image.insert(image.end(), data.begin(), data.end());
        image.resize((image.size() + 2047) / 2048 * 2048, 0);
    }
    return image;
}

Bytes text(const std::string& s) { return Bytes(s.begin(), s.end()); }

std::map<std::string, Bytes> dw4_files(const std::string& serial) {
    return {{"SYSTEM.CNF", text("BOOT2 = cdrom0:\\" + serial + ";1\r\nVER = 1.00\r\n")},
            {"NDMW.IGB", text("not an IGB document at all, but long enough to be read as one")},
            {"NDMW.AFS", text("AFS")},
            {"AREA.AFS", text("AFS")}};
}

} // namespace

int main() {
    // ---- the text
    check(pal::slot_letter(0x6893) == u'ä' && pal::slot_letter(0x6328) == u'Ä' && pal::slot_letter(0x65ED) == u'ß', "glyph-slot kanji give letters");
    check(pal::slot_letter(0x4E9C) == 0 && pal::slot_letter(u'a') == 0 && pal::slot_letter(0x4E00) == 0, "other characters are no glyph slots");
    check(pal::pack_text(u"Dr按cke ≪\r\njaあい", false) == "Drücke {A}{BR}ja/;", "a pack string in the token form");
    check(pal::pack_text(u"x・y", true) == "x/y" && pal::pack_text(u"x・y", false) == "x・y" && pal::pack_text(std::u16string(u"ab\0cd", 5), false) == "ab",
          "the Spanish / Italian slash cell, the end at a NUL");
    check(pal::hash16("Stay here.") == dw4::i18n::english_hash(u"Stay here."), "hash16 is english_hash's rule");

    // ---- the map's edits
    {
        const std::u16string base = u"Eins zwei{BR}drei";
        const auto none = [](std::string_view) -> const std::u16string* { return nullptr; };
        const auto moved = pal::apply_edits(base, "4,1,wb 9,4,ws", none);
        check(moved && *moved == u"Eins{BR}zwei drei", "w parts move line breaks");
        check(pal::apply_edits(base, "", none) == base, "no edits: the text as it is");
        const std::u16string term = u"Ausrüst. Skill Hieb";
        const auto place = [&term](std::string_view name) -> const std::u16string* { return name == "stg01/mswk1" ? &term : nullptr; };
        const auto spliced = pal::apply_edits(u"Ab Hieb-Skill 3", "0,14,d0.19@stg01/mswk1,ws", place);
        check(spliced && *spliced == u"Ausrüst. Skill Hieb 3", "d parts take a piece of a disc text");
        for (const char* bad : {"15,4,ws", "4,1,wb 2,1,ws", "4,1,wx", "4,1,d0.99@stg01/mswk1", "4,1,d0.1@stg01/other", "4,1", "a,1,ws", "4,1,q"})
            check(!pal::apply_edits(base, bad, place), std::string("a bad edit is refused: ") + bad);
    }

    // ---- ISO 9660 and the image checks
    {
        const auto image = iso(dw4_files("SLES_534.05"));
        const auto reader = memory_reader(image);
        const auto files = pal::iso_files(reader);
        check(files.size() == 4 && files[0].path == "AREA.AFS" && files[3].path == "SYSTEM.CNF", "the root's files, upper case, without ;1");
        auto id = pal::identify(reader);
        check(id.kind == pal::ImageKind::ps2_pal && id.serial == "SLES_534.05" && id.dw4 && id.message.empty(), "the PAL disc is recognised");

        const auto us_image = iso(dw4_files("SLUS_211.65"));
        id = pal::identify(memory_reader(us_image));
        check(id.kind == pal::ImageKind::ps2_other && id.message.find("North American") != std::string::npos &&
                  id.message.find("SLUS-21165") != std::string::npos,
              "the US release is named");
        const auto other = iso({{"SYSTEM.CNF", text("BOOT2 = cdrom0:\\SLES_999.99;1\r\n")}});
        id = pal::identify(memory_reader(other));
        check(id.kind == pal::ImageKind::ps2_other && id.message.find("another game") != std::string::npos, "another game is named");
        const auto plain = iso({{"README.TXT", text("hello")}});
        id = pal::identify(memory_reader(plain));
        check(id.kind == pal::ImageKind::unknown && id.message.find("SYSTEM.CNF") != std::string::npos, "an ISO without SYSTEM.CNF");
        Bytes gc(0x10000, 0);
        std::memcpy(gc.data(), "GDJEB2", 6);
        put32be(gc, 0x1C, 0xC2339F3Du);
        id = pal::identify(memory_reader(gc));
        check(id.kind == pal::ImageKind::gamecube && id.message.find("GameCube") != std::string::npos, "a GameCube image is named");
        const Bytes junk(70000, 0x11);
        id = pal::identify(memory_reader(junk));
        check(id.kind == pal::ImageKind::unknown && id.message.find("ISO 9660") != std::string::npos, "no file system");
        // PCSX2's containers and a raw BIN are named with the way to a plain .iso; Dolphin's are GameCube images.
        for (const auto& [magic, words] : std::vector<std::pair<std::string, std::string>>{
                 {"MComprHD", "CHD"}, {std::string("CISO\x18\0\0\0", 8), "CSO"}, {"ZISO", "ZSO"}, {"\x1F\x8B", "gzip"},
                 {std::string("\0\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\0", 12), "BIN"}}) {
            Bytes bytes(70000, 0);
            std::memcpy(bytes.data(), magic.data(), magic.size());
            id = pal::identify(memory_reader(bytes));
            check(id.kind == pal::ImageKind::unknown && id.message.find(words) != std::string::npos &&
                      id.message.find("plain .iso") != std::string::npos,
                  "a " + words + " image is named with the way to a plain .iso");
        }
        for (const auto& magic : {std::string("CISO\0\0\x20\0", 8), std::string("WIA\x01", 4), std::string("\x01\xC0\x0B\xB1", 4)}) {
            Bytes bytes(70000, 0);
            std::memcpy(bytes.data(), magic.data(), magic.size());
            id = pal::identify(memory_reader(bytes));
            check(id.kind == pal::ImageKind::gamecube, "Dolphin's CISO, WIA and GCZ are GameCube images");
        }
        // The crafted tree: every directory read once, so it ends at once
        // (as damaged); a cancel stops a walk.
        {
            const auto tree = looped_tree(8, 50);
            auto counted = memory_reader(tree);
            int reads = 0;
            const auto inner = counted.read;
            counted.read = [&reads, inner](std::uint64_t offset, std::span<std::uint8_t> out) {
                ++reads;
                inner(offset, out);
            };
            std::string what;
            try {
                pal::iso_files(counted);
            } catch (const pal::ImportError& error) {
                what = error.what();
            }
            check(what.find("linked twice") != std::string::npos && reads < 20,
                  "a directory linked twice is refused after a few reads (" + what + ", " + std::to_string(reads) + " reads)");
            id = pal::identify(counted);
            check(id.kind == pal::ImageKind::unknown && id.message.find("damaged") != std::string::npos, "the first look names it damaged");
            const auto one = looped_tree(3, 1);
            check(pal::iso_files(memory_reader(one)).size() == 1, "a tree of distinct directories is read");
            std::atomic<bool> stop{true};
            what.clear();
            try {
                pal::iso_files(memory_reader(one), &stop);
            } catch (const pal::ImportError& error) {
                what = error.what();
            }
            check(what == "Cancelled.", "a cancel stops the walk");
        }

        // The import's refusals: a broken map, another disc than the map's, a damaged one.
        const std::string map = "revision\tabc\ndisc\tSLES_534.05\ndbstage\tstg01\nlanguage\tde\tde-pal\tDeutsch (PAL)\tger\t0\t" +
                                std::string(64, '0') + "\n";
        const auto refused = [&](const Bytes& bytes, std::string_view map_text, const std::string& words) {
            pal::ImportOptions options;
            options.map_tsv = map_text;
            try {
                pal::import_disc(memory_reader(bytes), options);
            } catch (const pal::ImportError& error) {
                return std::string(error.what()).find(words) != std::string::npos;
            }
            return false;
        };
        check(refused(image, "", "map"), "no map");
        check(refused(image, "nonsense\n", "map"), "a broken map");
        check(refused(us_image, map, "North American"), "the US disc is refused with its name");
        check(refused(image, map, "damaged"), "a damaged catalog is refused");
        Bytes cut(image.begin(), image.begin() + 18 * 2048);
        check(refused(cut, map, "damaged"), "a cut image is refused");
        std::atomic<bool> cancel{true};
        pal::ImportOptions options;
        options.map_tsv = map;
        options.cancel = &cancel;
        bool cancelled = false;
        try {
            pal::import_disc(memory_reader(image), options);
        } catch (const pal::ImportError& error) {
            cancelled = std::string(error.what()).find("damaged") != std::string::npos || std::string(error.what()) == "Cancelled.";
        }
        check(cancelled, "a cancel (or the damage before it) stops the import");
    }

    // ---- the written packs
    {
        pal::ImportResult result;
        result.revision = "44d775ae";
        pal::LanguageOutput de;
        de.lang = "de";
        de.code = "de-pal";
        de.name = "Deutsch (PAL)";
        de.game_tsv = "# test\nid\tenglish_hash\ttranslation\tflags\n\t9dd19e0497f279de\tKamera\t\n";
        result.languages.push_back(de);
        const auto folder = std::filesystem::temp_directory_path() / "dw4_pal_import_test";
        std::error_code error;
        std::filesystem::remove_all(folder, error);
        std::filesystem::create_directories(folder / "src", error);
        {
            std::ofstream textures(folder / "src" / "textures.tsv", std::ios::binary);
            textures << "# pictures\n";
        }
        pal::write_languages(result, folder / "lang", folder / "src" / "textures.tsv");
        std::vector<std::string> problems;
        const auto found = dw4::i18n::discover_languages(folder / "lang", &problems);
        check(found.size() == 1 && found[0].code == "de-pal" && found[0].name == "Deutsch (PAL)" && found[0].revision == "44d775ae" &&
                  found[0].textures_file == "textures.tsv",
              "the written pack is a language pack");
        check(std::filesystem::is_regular_file(folder / "lang" / "de-pal" / "textures.tsv") &&
                  !std::filesystem::exists(folder / "lang" / "de-pal" / "game.tsv.part"),
              "game.tsv, textures.tsv and language.ini, no part file left");
        const auto parsed = dw4::i18n::GameTextCatalog::parse(de.game_tsv);
        check(parsed.shipped && parsed.accepted == 1, "the catalog reads in the shipped form");

        // The map the import used (language.ini's pal_map): an update's other map asks for a new import.
        const std::string map_text = "revision\t44d775ae\n";
        result.map_hash = pal::hash16(map_text);
        pal::write_languages(result, folder / "lang", folder / "src" / "textures.tsv");
        const auto again = dw4::i18n::discover_languages(folder / "lang", &problems);
        check(again.size() == 1 && again[0].pal_map == pal::hash16(map_text), "language.ini names the import's map");
        check(!pal::import_outdated(again[0], map_text), "an import of this map is up to date");
        check(pal::import_outdated(again[0], map_text + "row\n") && pal::import_outdated(again[0], ""), "another map (or none) asks for a new import");
        dw4::i18n::LanguageInfo older;
        older.code = "de-pal";
        check(pal::import_outdated(older, map_text), "an import without the key (an earlier build's) asks for a new one");
        older.code = "de";
        check(!pal::import_outdated(older, map_text), "a pack of other origin is never outdated");

        // A write that fails leaves the good file and no part file.
        std::filesystem::create_directories(folder / "bad" / "de-pal" / "game.tsv", error);
        std::string what;
        try {
            pal::write_languages(result, folder / "bad");
        } catch (const pal::ImportError& failure) {
            what = failure.what();
        }
        check(what.find("Writing") != std::string::npos && !std::filesystem::exists(folder / "bad" / "de-pal" / "game.tsv.part"),
              "a failed write is an ImportError and leaves no part file");
        std::filesystem::remove_all(folder, error);
    }

    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "pal_import: all checks passed\n";
    return 0;
}
