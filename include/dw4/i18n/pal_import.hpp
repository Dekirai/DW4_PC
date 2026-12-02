#pragma once

// The official text of the PAL PlayStation 2 release (SLES-53405: German,
// Spanish, Italian) imported from the player's own disc image
// (docs/L10N_PS2.md 8). The repository holds only a map (data/lang/
// pal_map.tsv, tools/l10n/pal_map.py): for every catalog row the place of the
// official line on the disc (a stage pack string or a database cell), the
// edits as positions (moved line breaks; a glossary term of a fan row as a
// place on the disc), the flags and hashes. The import reads the image in
// place (ISO 9660, the CRI AFS archives, the IGB language packs), decodes the
// text (glyph-slot kanji to letters, CR LF to {BR}, the button and icon
// tokens), applies the map, checks every row against its hashes and gives
// one catalog per language in the shipped form (dw4/i18n/game_text.hpp),
// which the host writes into the player's own folder as the language packs
// "Deutsch (PAL)", "Español (PAL)" and "Italiano (PAL)". Nothing of the disc
// is ever written next to the program or into a package.
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace dw4::i18n {
struct LanguageInfo;
}

namespace dw4::i18n::pal {

// Random access to a disc image: its size and reads at an offset. `read`
// fills the whole span or throws (a short read is a damaged image).
struct ImageReader {
    std::uint64_t size = 0;
    std::function<void(std::uint64_t offset, std::span<std::uint8_t> out)> read;
};
// A local file (the PC, tools and tests; Android goes through SDL_IOStream).
ImageReader file_reader(const std::filesystem::path& path);

// Why an import stopped: one or two sentences for the player.
class ImportError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// What a picked file is (the import's first look, the first start's picker).
enum class ImageKind : std::uint8_t {
    unknown,    // no ISO 9660 file system (or unreadable)
    gamecube,   // a GameCube disc image (ISO / GCM) or a Dolphin RVZ
    ps2_pal,    // Digimon World 4, the European PlayStation 2 release (the serial the map names)
    ps2_other,  // another PlayStation 2 disc (the US release of the game, another game)
};
struct Identified {
    ImageKind kind = ImageKind::unknown;
    std::string serial;  // SYSTEM.CNF's executable ("SLES_534.05"), if any
    bool dw4 = false;    // the game's files are there (NDMW.IGB and its archives)
    std::string message; // for the player, empty for ps2_pal
};
// (`cancel`: stops a long directory walk with ImportError("Cancelled.").)
Identified identify(const ImageReader& image, std::string_view expected_serial = "SLES_534.05", const std::atomic<bool>* cancel = nullptr);

// One imported language.
struct LanguageOutput {
    std::string lang;     // "de"
    std::string code;     // "de-pal": the pack's folder and settings.ini code
    std::string name;     // "Deutsch (PAL)"
    std::string game_tsv; // the catalog in the shipped form
    std::size_t rows = 0, official = 0, fan = 0;
    std::size_t failed = 0;      // official texts whose disc text did not match the map (the fan row or English instead)
    std::size_t fan_changed = 0; // fan rows that are not the ones the map was made with (kept as written, no glossary term)
    bool reference = false; // byte for byte the catalog the map was made with
};
struct ImportResult {
    std::vector<LanguageOutput> languages;
    std::string revision;           // the English corpus the map was made for
    std::string map_hash;           // hash16 of the map (language.ini's pal_map: a later map asks for a new import)
    std::vector<std::string> notes; // for the log
};
struct ImportOptions {
    std::string_view map_tsv; // data/lang/pal_map.tsv
    std::string_view fan_tsv; // the shipped German fan translation (lang/de/game.tsv); empty: none
    std::atomic<float>* progress = nullptr;    // 0..1 while it reads
    const std::atomic<bool>* cancel = nullptr; // stops with ImportError("Cancelled.")
};
// Reads the disc and builds every language the map names. Throws ImportError
// (not the PAL disc, the US disc, a damaged image, texts whose hashes do not
// match the map, a cancel); never writes anything.
ImportResult import_disc(const ImageReader& image, const ImportOptions& options);

// The language packs into root/<code>/ (game.tsv, language.ini and, for
// German, a copy of the fan pack's textures.tsv when `textures` names one):
// each file written beside and renamed over the old one. Throws ImportError.
void write_languages(const ImportResult& result, const std::filesystem::path& root,
                     const std::filesystem::path& german_textures = {});
// A pack's language.ini (`map_hash`: its pal_map key).
std::string language_ini(const LanguageOutput& output, std::string_view revision, bool textures, std::string_view map_hash = {});
// An imported pack that an update's map (lang/pal_map.tsv) no longer made:
// its language.ini names another map (or none: a build before the key).
// Its rows may be stale (changed fan rows, changed English texts): the
// player is asked to import the disc again. False for packs of other origin.
bool import_outdated(const LanguageInfo& info, std::string_view map_tsv);

// ---- Pieces (tests)
struct IsoFile {
    std::string path; // upper case, "DIR/NAME" below the root, without ";1"
    std::uint64_t offset = 0, size = 0;
};
// The image's files. The walk reads each directory once (a directory linked
// twice is a damaged image) and at most 32 MB of directories in all, so a
// crafted image cannot keep it busy; `cancel` is checked at every directory.
std::vector<IsoFile> iso_files(const ImageReader& image, const std::atomic<bool>* cancel = nullptr);
// A PS2 pack string (UTF-16 up to its first NUL) in the catalog's token
// form: glyph-slot kanji to their letters, the PAL slash cells to '/'
// (`dot_slash`: the Spanish and Italian packs' U+30FB too).
std::string pack_text(std::u16string_view raw, bool dot_slash);
// The Latin letter a PAL glyph-slot kanji draws (its Shift-JIS code in the
// game table's 0x88A2..0x88D9), or 0.
char16_t slot_letter(char16_t c);
// The map's edits ("pos,len,part,..." items) applied to a token-form text;
// `place` gives another place's token-form text for a "d" part. nullopt
// when an edit does not fit.
std::optional<std::u16string> apply_edits(std::u16string_view base, std::string_view edits,
                                          const std::function<const std::u16string*(std::string_view place)>& place);
// The first 16 hex digits of the SHA-256 of a text's UTF-8 (english_hash's rule).
std::string hash16(std::string_view utf8);

} // namespace dw4::i18n::pal
