// The PAL import's host side (src/game/pal_import_job.cpp, docs/L10N_PS2.md
// 8) without a disc: the image reader takes UTF-8 (the first start's picker
// hands it dw4::i18n::path_to_utf8 of its path, never path::string(), which
// is the ANSI code page on Windows), a folder is named in the game's own
// words, and the outcome's sentence counts the disc's misses and the edited
// fan rows apart.
#include "pal_import_job.hpp"

#include "dw4/i18n/language_pack.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {
namespace pal = dw4::i18n::pal;

int failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) {
        ++failures;
        std::cerr << "FAIL: " << what << '\n';
    }
}

std::string error_of(const std::string& source) {
    try {
        dw4::game::sdl_image_reader(source);
    } catch (const pal::ImportError& error) {
        return error.what();
    }
    return {};
}

} // namespace

int main() {
    const auto folder = std::filesystem::temp_directory_path() / "dw4_pal_import_job_test";
    std::error_code error;
    std::filesystem::remove_all(folder, error);
    const auto user = folder / dw4::i18n::path_from_utf8("J\xC3\xBCrgen \xE6\x97\xA5\xE6\x9C\xAC");
    std::filesystem::create_directories(user, error);
    const auto image = user / "disc.iso";
    {
        std::ofstream out(image, std::ios::binary);
        out << std::string(4096, 'x');
    }

    // The path as the first start's picker passes it now (UTF-8), read back.
    try {
        const auto reader = dw4::game::sdl_image_reader(dw4::i18n::path_to_utf8(image));
        std::vector<std::uint8_t> bytes(4);
        reader.read(4092, bytes);
        check(reader.size == 4096 && bytes[0] == 'x', "a UTF-8 path with an umlaut and kanji opens through SDL");
    } catch (const std::exception& failure) {
        check(false, std::string("a UTF-8 path with an umlaut and kanji opens through SDL: ") + failure.what());
    }
    check(error_of(dw4::i18n::path_to_utf8(user)).find("This is a folder") == 0, "a folder is named in the game's words");
    check(error_of(dw4::i18n::path_to_utf8(user / "missing.iso")).find("cannot be read") != std::string::npos, "a missing file");

    // The outcome's sentence.
    pal::ImportResult result;
    pal::LanguageOutput de, es;
    de.name = "Deutsch (PAL)";
    es.name = "Espa\xC3\xB1ol (PAL)";
    result.languages = {de, es};
    check(dw4::game::describe_pal_import(result) == "Imported Deutsch (PAL), Espa\xC3\xB1ol (PAL): choose one under Language.",
          "a clean import");
    result.languages[0].failed = 2;
    result.languages[1].failed = 1;
    result.languages[0].fan_changed = 3;
    const auto text = dw4::game::describe_pal_import(result);
    check(text.find("3 texts on the disc were not the ones the game expects") != std::string::npos &&
              text.find("3 rows of lang/de/game.tsv are not the game's own") != std::string::npos &&
              text.find("stay as before") == std::string::npos,
          "the disc's misses and the edited fan rows are counted apart: " + text);

    std::filesystem::remove_all(folder, error);
    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "pal_import_job: all checks passed\n";
    return 0;
}
