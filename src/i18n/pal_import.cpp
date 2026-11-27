#include "dw4/i18n/pal_import.hpp"

#include "dw4/engine/managers.hpp" // decode_game_text: the game's Shift-JIS table
#include "dw4/i18n/game_text.hpp"
#include "dw4/i18n/language_pack.hpp"
#include "dw4/igb_document.hpp"
#include "dw4/resources.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <set>
#include <unordered_map>
#include <utility>

namespace dw4::i18n::pal {
namespace {

constexpr std::uint64_t kSector = 2048;
constexpr std::size_t kMaxMember = 64u << 20;
constexpr std::size_t kMaxMap = 32u << 20;

[[noreturn]] void damaged(const std::string& what) {
    throw ImportError("The disc image is damaged or incomplete (" + what + "). Check the copy, or make it again, and import once more.");
}

std::uint32_t le32(const std::uint8_t* p) {
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) | (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}

std::vector<std::uint8_t> read_bytes(const ImageReader& image, std::uint64_t offset, std::uint64_t size) {
    if (offset > image.size || size > image.size - offset) damaged("a read past the end of the image");
    std::vector<std::uint8_t> out(static_cast<std::size_t>(size));
    if (!out.empty()) image.read(offset, out);
    return out;
}

std::vector<std::string_view> split(std::string_view text, char separator) {
    std::vector<std::string_view> out;
    std::size_t start = 0;
    for (;;) {
        const auto end = text.find(separator, start);
        if (end == std::string_view::npos) {
            out.push_back(text.substr(start));
            return out;
        }
        out.push_back(text.substr(start, end - start));
        start = end + 1;
    }
}

std::vector<std::string_view> lines_of(std::string_view text) {
    std::vector<std::string_view> out;
    for (auto line : split(text, '\n')) {
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        out.push_back(line);
    }
    return out;
}

std::string upper(std::string text) {
    for (auto& c : text)
        if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
    return text;
}

bool parse_size(std::string_view text, std::size_t& out) {
    if (text.empty() || text.size() > 9) return false;
    out = 0;
    for (const char c : text) {
        if (c < '0' || c > '9') return false;
        out = out * 10 + std::size_t(c - '0');
    }
    return true;
}

std::u16string widen(std::string_view utf8) {
    auto wide = utf8_to_utf16(utf8);
    return wide ? std::move(*wide) : std::u16string();
}

// ---- ISO 9660

constexpr std::uint64_t kMaxDirectoryBytes = 32u << 20;

// One walk's bounds: every directory once, kMaxDirectoryBytes in all, the
// cancel at each directory (a crafted image of a few KB whose directories
// all point at the next level would otherwise multiply the work per level).
struct Walk {
    const ImageReader& image;
    const std::atomic<bool>* cancel = nullptr;
    std::set<std::uint64_t> seen;
    std::uint64_t bytes = 0;
    std::vector<IsoFile> out;
};

void walk(Walk& w, std::uint64_t lba, std::uint64_t size, const std::string& prefix, int depth) {
    if (w.cancel && w.cancel->load()) throw ImportError("Cancelled.");
    if (depth > 8 || size > (16u << 20) || lba * kSector + size > w.image.size) damaged("a bad ISO 9660 directory");
    if (!w.seen.insert(lba).second) damaged("a directory linked twice in the ISO 9660 file system");
    w.bytes += size;
    if (w.bytes > kMaxDirectoryBytes) damaged("ISO 9660 directories larger than a disc's");
    const auto& image = w.image;
    auto& out = w.out;
    const auto data = read_bytes(image, lba * kSector, size);
    std::size_t i = 0;
    while (i < data.size()) {
        const std::size_t n = data[i];
        if (n == 0) {
            i = (i / kSector + 1) * kSector;
            continue;
        }
        if (n < 34 || i + n > data.size()) damaged("a bad ISO 9660 directory record");
        const std::uint8_t* rec = data.data() + i;
        i += n;
        const std::uint32_t extent = le32(rec + 2), length = le32(rec + 10);
        const std::size_t name_length = rec[32];
        if (33 + name_length > n) damaged("a bad ISO 9660 file name");
        const std::string raw(reinterpret_cast<const char*>(rec + 33), name_length);
        if (raw == std::string(1, '\0') || raw == std::string(1, '\1')) continue;
        std::string name = raw.substr(0, raw.find(';'));
        while (!name.empty() && name.back() == '.') name.pop_back();
        name = upper(name);
        for (auto& c : name)
            if (static_cast<unsigned char>(c) >= 0x80) c = '?';
        if (name.empty() || name.find_first_of("/\\:") != std::string::npos) damaged("a bad ISO 9660 file name");
        if (rec[25] & 2) {
            walk(w, extent, length, prefix + name + "/", depth + 1);
        } else {
            if (std::uint64_t(extent) * kSector + length > image.size) damaged("a file outside the image: " + name);
            if (out.size() > 100000) damaged("too many files");
            out.push_back({prefix + name, std::uint64_t(extent) * kSector, length});
        }
    }
}

const IsoFile* find_file(const std::vector<IsoFile>& files, std::string_view path) {
    const auto wanted = upper(std::string(path));
    for (const auto& file : files)
        if (file.path == wanted) return &file;
    return nullptr;
}

// ---- AFS

struct Afs {
    std::uint64_t base = 0, size = 0;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> entries; // (offset, size) in the archive
};

Afs read_afs(const ImageReader& image, const IsoFile& file) {
    Afs afs;
    afs.base = file.offset;
    afs.size = file.size;
    if (file.size < 8) damaged(file.path + ": not an AFS archive");
    const auto head = read_bytes(image, file.offset, 8);
    if (std::memcmp(head.data(), "AFS\0", 4) != 0) damaged(file.path + ": not an AFS archive");
    const std::uint32_t count = le32(head.data() + 4);
    if (count > (1u << 20) || 8 + 8 * std::uint64_t(count) > file.size) damaged(file.path + ": an AFS entry count too large");
    const auto table = read_bytes(image, file.offset + 8, 8 * std::uint64_t(count));
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::uint32_t offset = le32(table.data() + 8 * i), size = le32(table.data() + 8 * i + 4);
        if (offset > file.size || size > file.size - offset) damaged(file.path + ": an AFS entry outside its archive");
        afs.entries.emplace_back(offset, size);
    }
    return afs;
}

std::vector<std::uint8_t> read_member(const ImageReader& image, const Afs& afs, std::size_t index) {
    if (index >= afs.entries.size()) damaged("a resource outside its archive");
    const auto [offset, size] = afs.entries[index];
    if (size > kMaxMember) damaged("an archive member too large");
    return read_bytes(image, afs.base + offset, size);
}

// ---- the map

struct MapRow {
    std::string id, english_hash, source, base_hash, edits, flags, result_hash, ps2_hash;
};
struct MapLanguage {
    std::string lang, code, name, variant, sha256;
    std::size_t declared_rows = 0;
    bool with_fan = false;
    std::vector<MapRow> rows;
};
struct Map {
    std::string revision, disc, dbstage;
    std::map<std::string, std::string> fan_sha; // lang -> SHA-256 of the fan file the map was made with
    std::vector<MapLanguage> languages;
};

[[noreturn]] void bad_map(const std::string& what) {
    throw ImportError("The game's PAL map (lang/pal_map.tsv) is broken (" + what + "): reinstall the game.");
}

Map parse_map(std::string_view text) {
    if (text.empty()) bad_map("missing or empty");
    if (text.size() > kMaxMap) bad_map("too large");
    Map map;
    std::map<std::string, std::size_t> index;
    std::size_t number = 0;
    for (const auto line : lines_of(text)) {
        ++number;
        if (line.empty() || line.front() == '#') continue;
        const auto cells = split(line, '\t');
        const auto kind = cells[0];
        const auto at = " (line " + std::to_string(number) + ")";
        if (kind == "revision" && cells.size() == 2) map.revision = std::string(cells[1]);
        else if (kind == "disc" && cells.size() == 2) map.disc = std::string(cells[1]);
        else if (kind == "dbstage" && cells.size() == 2) map.dbstage = std::string(cells[1]);
        else if (kind == "fan" && cells.size() == 3) map.fan_sha[std::string(cells[1])] = std::string(cells[2]);
        else if (kind == "language" && cells.size() == 7) {
            MapLanguage language;
            language.lang = std::string(cells[1]);
            language.code = std::string(cells[2]);
            language.name = std::string(cells[3]);
            language.variant = std::string(cells[4]);
            language.sha256 = std::string(cells[6]);
            if (!parse_size(cells[5], language.declared_rows) || language.variant.empty() || language.code.empty())
                bad_map("a bad language line" + at);
            index[language.lang] = map.languages.size();
            map.languages.push_back(std::move(language));
        } else if (kind == "row" && cells.size() == 10) {
            if (cells[1] == "lang") continue; // the header row
            const auto found = index.find(std::string(cells[1]));
            if (found == index.end()) bad_map("a row of an unknown language" + at);
            MapRow row{std::string(cells[2]), std::string(cells[3]), std::string(cells[4]), std::string(cells[5]),
                       std::string(cells[6]), std::string(cells[7]), std::string(cells[8]), std::string(cells[9])};
            if (row.english_hash.size() != 16 || row.source.empty() || row.result_hash.empty()) bad_map("a bad row" + at);
            map.languages[found->second].rows.push_back(std::move(row));
        } else {
            bad_map("an unknown line" + at);
        }
    }
    if (map.disc.empty() || map.dbstage.empty() || map.languages.empty()) bad_map("no disc, database stage or language");
    for (auto& language : map.languages) {
        if (language.rows.size() != language.declared_rows) bad_map(language.lang + ": another row count than its language line");
        language.with_fan = map.fan_sha.contains(language.lang);
    }
    return map;
}

// ---- the fan catalog (the shipped form, or a translator's full catalog in its place)

struct FanRow {
    std::string text, flags;
};
struct Fan {
    std::map<std::pair<std::string, std::string>, FanRow> rows; // (id, english_hash)
    std::vector<std::pair<std::string, std::string>> order;
};

Fan parse_fan(std::string_view text) {
    Fan fan;
    bool header = false, shipped = false;
    for (const auto line : lines_of(text)) {
        if (line.empty() || line.front() == '#') continue;
        const auto cells = split(line, '\t');
        if (!header && cells[0] == "id") {
            header = true;
            shipped = cells.size() > 1 && cells[1] == "english_hash";
            continue;
        }
        if (cells.size() < 3) continue;
        std::pair<std::string, std::string> key{std::string(cells[0]), shipped ? std::string(cells[1]) : hash16(cells[1])};
        FanRow row{std::string(cells[2]), cells.size() > 3 ? std::string(cells[3]) : std::string()};
        if (!fan.rows.contains(key)) fan.order.push_back(key);
        fan.rows[key] = std::move(row);
    }
    return fan;
}

// ---- the packs

using Texts = std::unordered_map<std::string, std::u16string>; // place -> token form

std::string type_name(const IgbDocument& doc, const IgbObject& object) {
    return object.type_index < doc.metadata.object_types.size() ? doc.metadata.object_types[object.type_index].name : std::string();
}

std::optional<std::uint32_t> ref_field(const IgbDocument& doc, const IgbObject& object, std::uint16_t slot) {
    if (!doc.field(object, slot)) return std::nullopt;
    return doc.field_reference(object, slot);
}

std::string string_field(const IgbDocument& doc, const IgbObject& object, std::uint16_t slot) {
    if (!doc.field(object, slot)) return {};
    return std::string(doc.field_string(object, slot));
}

std::vector<std::optional<std::uint32_t>> list_field(const IgbDocument& doc, const IgbObject& object, std::uint16_t slot) {
    const auto ref = ref_field(doc, object, slot);
    if (!ref || !doc.is_a(doc.object(*ref), "igObjectList")) return {};
    return doc.object_list(*ref);
}

// A language pack's strings (`<stage>/<name>`, the first of a name) and,
// for the database stage, its display cells (`db:<table>:<row>:<column>`).
void read_pack(const IgbDocument& doc, const std::string& stage, bool dot_slash, bool database, Texts& out) {
    for (const auto& reference : doc.references) {
        if (reference.kind != IgbReferenceKind::object || reference.value_index >= doc.objects.size()) continue;
        const auto& info = doc.objects[reference.value_index];
        const auto type = type_name(doc, info);
        if (type == "beFontInfo") {
            for (const auto& item : list_field(doc, info, 7)) {
                if (!item) continue;
                const auto& string = doc.object(*item);
                const auto name = string_field(doc, string, 2);
                std::u16string raw;
                if (const auto memory = ref_field(doc, string, 3)) {
                    const auto bytes = doc.memory(*memory);
                    for (std::size_t i = 0; i + 1 < bytes.size(); i += 2) {
                        const char16_t c = char16_t(bytes[i] | (bytes[i + 1] << 8));
                        if (c == 0) break;
                        raw.push_back(c);
                    }
                }
                out.emplace(stage + "/" + name, widen(pack_text(raw, dot_slash)));
            }
        } else if (type == "beDBManagerInfo" && database) {
            const auto table = string_field(doc, info, 2);
            const auto base = ref_field(doc, info, 7);
            if (!base) continue;
            const auto& data = doc.object(*base);
            std::vector<std::string> names;
            for (const auto& name : list_field(doc, data, 12)) names.push_back(name ? string_field(doc, doc.object(*name), 2) : "?");
            const auto values = list_field(doc, data, 13);
            if (names.empty()) continue;
            for (std::size_t row = 0; row < values.size() / names.size(); ++row)
                for (std::size_t column = 0; column < names.size(); ++column) {
                    const auto& name = names[column];
                    if (name != "NAME" && name != "TXT" && name != "EXPLANATION") continue;
                    const auto& value = values[row * names.size() + column];
                    const auto raw = value ? string_field(doc, doc.object(*value), 2) : std::string();
                    out["db:" + table + ":" + std::to_string(row) + ":" + name] = widen(encode_tokens(engine::decode_game_text(raw)));
                }
        }
    }
}

std::string stage_of(std::string_view place, const std::string& dbstage) {
    if (place.starts_with("db:")) return dbstage;
    const auto slash = place.find('/');
    return slash == std::string_view::npos ? std::string() : std::string(place.substr(0, slash));
}

std::string display_serial(std::string serial) {
    std::replace(serial.begin(), serial.end(), '_', '-');
    serial.erase(std::remove(serial.begin(), serial.end(), '.'), serial.end());
    return serial;
}

std::string language_title(const std::string& lang) {
    return lang == "de" ? "German" : lang == "es" ? "Spanish" : lang == "it" ? "Italian" : lang;
}

} // namespace

// ---------------------------------------------------------------- pieces

ImageReader file_reader(const std::filesystem::path& path) {
    auto in = std::make_shared<std::ifstream>(path, std::ios::binary);
    if (!*in) throw ImportError("The chosen file cannot be opened.");
    in->seekg(0, std::ios::end);
    ImageReader reader;
    reader.size = std::uint64_t(in->tellg());
    reader.read = [in](std::uint64_t offset, std::span<std::uint8_t> out) {
        in->clear();
        in->seekg(std::streamoff(offset));
        if (!in->read(reinterpret_cast<char*>(out.data()), std::streamsize(out.size()))) damaged("a read failed");
    };
    return reader;
}

std::string hash16(std::string_view utf8) { return sha256_hex(utf8).substr(0, 16); }

char16_t slot_letter(char16_t c) {
    // The kanji of the Shift-JIS codes 0x88A2..0x88D9 (cp932), whose cells
    // the PAL font draws as the Latin letters of the game's table.
    static constexpr std::array<char16_t, 56> kKanji = {
        0x963F, 0x54C0, 0x611B, 0x6328, 0x59F6, 0x9022, 0x8475, 0x831C, 0x7A50, 0x60AA, 0x63E1, 0x6E25, 0x65ED, 0x8466,
        0x82A6, 0x9BF5, 0x6893, 0x5727, 0x65A1, 0x6271, 0x5B9B, 0x59D0, 0x867B, 0x98F4, 0x7D62, 0x7DBE, 0x9B8E, 0x6216,
        0x7C9F, 0x88B7, 0x5B89, 0x5EB5, 0x6309, 0x6697, 0x6848, 0x95C7, 0x978D, 0x674F, 0x4EE5, 0x4F0A, 0x4F4D, 0x4F9D,
        0x5049, 0x56F2, 0x5937, 0x59D4, 0x5A01, 0x5C09, 0x60DF, 0x610F, 0x6170, 0x6613, 0x6905, 0x70BA, 0x754F, 0x7570};
    if (c < 0x3400) return 0;
    for (std::size_t i = 0; i < kKanji.size(); ++i) {
        if (kKanji[i] != c) continue;
        const unsigned code = 0x88A2u + unsigned(i);
        const char sjis[2] = {char(code >> 8), char(code & 0xFF)};
        const auto letter = engine::decode_game_text(std::string_view(sjis, 2));
        return letter.size() == 1 ? letter[0] : char16_t(0);
    }
    return 0;
}

std::string pack_text(std::u16string_view raw, bool dot_slash) {
    std::u16string text;
    text.reserve(raw.size());
    for (const char16_t c : raw) {
        if (c == 0) break;
        if (const char16_t letter = slot_letter(c)) text.push_back(letter);
        else if (dot_slash && c == 0x30FB) text.push_back(0x3042); // the slash cell of the Italian and Spanish packs
        else text.push_back(c);
    }
    return encode_tokens(text);
}

std::optional<std::u16string> apply_edits(std::u16string_view base, std::string_view edits,
                                          const std::function<const std::u16string*(std::string_view place)>& place) {
    std::u16string out;
    std::size_t at = 0;
    if (!edits.empty())
        for (const auto item : split(edits, ' ')) {
            const auto cells = split(item, ',');
            std::size_t position = 0, length = 0;
            if (cells.size() < 3 || !parse_size(cells[0], position) || !parse_size(cells[1], length)) return std::nullopt;
            if (position < at || position > base.size() || length > base.size() - position) return std::nullopt;
            out.append(base.substr(at, position - at));
            for (std::size_t p = 2; p < cells.size(); ++p) {
                const auto part = cells[p];
                if (part.empty()) return std::nullopt;
                if (part[0] == 'w') {
                    for (const char c : part.substr(1)) {
                        if (c == 's') out.push_back(u' ');
                        else if (c == 'b') out.append(u"{BR}");
                        else return std::nullopt;
                    }
                } else if (part[0] == 'd') {
                    const auto at_sign = part.find('@'), dot = part.find('.');
                    std::size_t from = 0, size = 0;
                    if (at_sign == std::string_view::npos || dot == std::string_view::npos || dot > at_sign ||
                        !parse_size(part.substr(1, dot - 1), from) || !parse_size(part.substr(dot + 1, at_sign - dot - 1), size))
                        return std::nullopt;
                    const std::u16string* text = place ? place(part.substr(at_sign + 1)) : nullptr;
                    if (!text || from > text->size() || size > text->size() - from) return std::nullopt;
                    out.append(text->substr(from, size));
                } else {
                    return std::nullopt;
                }
            }
            at = position + length;
        }
    out.append(base.substr(at));
    return out;
}

// A container the game does not read (PCSX2's compressed formats, a raw
// BIN dump): its name and how to make the plain .iso, else empty.
std::string container_hint(const ImageReader& image) {
    if (image.size < 0x20) return {};
    const auto head = read_bytes(image, 0, 0x20);
    const auto starts = [&head](std::string_view magic) { return std::memcmp(head.data(), magic.data(), magic.size()) == 0; };
    using namespace std::string_view_literals;
    std::string kind;
    if (starts("MComprHD"sv)) kind = "a CHD image";
    else if (starts("CISO"sv) && le32(head.data() + 4) <= 0x18) kind = "a CSO image";
    else if (starts("ZISO"sv)) kind = "a ZSO image";
    else if (starts("\x1F\x8B"sv)) kind = "a gzip-compressed image";
    else if (starts("\x00\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\x00"sv)) kind = "a raw BIN image (2352-byte sectors)";
    if (kind.empty()) return {};
    return "This is " + kind + ", which the game does not read: convert it to a plain .iso first (for example with chdman "
           "extractdvd for CHD, maxcso --decompress for CSO / ZSO, an unpacker for gzip, a BIN to ISO converter for BIN) and "
           "choose that.";
}

std::vector<IsoFile> iso_files(const ImageReader& image, const std::atomic<bool>* cancel) {
    if (auto hint = container_hint(image); !hint.empty()) throw ImportError(hint);
    if (image.size < 17 * kSector) throw ImportError("This file is not a disc image the game can read (too small for a disc).");
    const auto pvd = read_bytes(image, 16 * kSector, kSector);
    if (pvd[0] != 1 || std::memcmp(pvd.data() + 1, "CD001", 5) != 0)
        throw ImportError("This file is not a disc image the game can read (no ISO 9660 file system). Choose a plain .iso of the disc.");
    Walk w{image, cancel};
    walk(w, le32(pvd.data() + 156 + 2), le32(pvd.data() + 156 + 10), "", 0);
    return std::move(w.out);
}

Identified identify(const ImageReader& image, std::string_view expected_serial, const std::atomic<bool>* cancel) {
    Identified result;
    const std::string wanted = display_serial(std::string(expected_serial));
    try {
        if (image.size >= 0x20) {
            const auto head = read_bytes(image, 0, 0x20);
            // (Dolphin's containers too: RVZ, WIA, GCZ and its CISO, whose
            // block size at 4 tells it from a PlayStation CSO's header size.)
            const bool dolphin = std::memcmp(head.data(), "RVZ\x01", 4) == 0 || std::memcmp(head.data(), "WIA\x01", 4) == 0 ||
                                 le32(head.data()) == 0xB10BC001u || (std::memcmp(head.data(), "CISO", 4) == 0 && le32(head.data() + 4) > 0x18);
            const std::uint32_t magic = (std::uint32_t(head[0x1C]) << 24) | (std::uint32_t(head[0x1D]) << 16) |
                                        (std::uint32_t(head[0x1E]) << 8) | head[0x1F];
            if (dolphin || magic == 0xC2339F3Du) {
                result.kind = ImageKind::gamecube;
                result.message = "This is a GameCube disc image. The official German, Spanish and Italian text is on the European "
                                 "PlayStation 2 disc (" + wanted + "): choose that one's image (.iso).";
                return result;
            }
        }
        const auto files = iso_files(image, cancel);
        result.dw4 = find_file(files, "NDMW.IGB") && find_file(files, "NDMW.AFS") && find_file(files, "AREA.AFS");
        if (const auto* cnf = find_file(files, "SYSTEM.CNF"); cnf && cnf->size <= 4096) {
            const auto bytes = read_bytes(image, cnf->offset, cnf->size);
            const std::string text(bytes.begin(), bytes.end());
            if (const auto boot = text.find("BOOT2"); boot != std::string::npos) {
                const auto colon = text.find(":\\", boot);
                if (colon != std::string::npos) {
                    const auto end = text.find_first_of(";\r\n", colon + 2);
                    result.serial = upper(text.substr(colon + 2, end == std::string::npos ? std::string::npos : end - colon - 2));
                }
            }
        }
        if (result.serial.empty()) {
            result.message = "This disc image is not a PlayStation 2 game disc (no SYSTEM.CNF naming its program). Choose the "
                             "European PlayStation 2 disc of Digimon World 4 (" + wanted + ").";
            return result;
        }
        if (result.serial == upper(std::string(expected_serial)) && result.dw4) {
            result.kind = ImageKind::ps2_pal;
            return result;
        }
        result.kind = ImageKind::ps2_other;
        const auto shown = display_serial(result.serial);
        if (!result.dw4)
            result.message = "This is a PlayStation 2 disc of another game (" + shown + "). Choose the European PlayStation 2 disc of "
                             "Digimon World 4 (" + wanted + ").";
        else if (result.serial.starts_with("SLUS") || result.serial.starts_with("SCUS"))
            result.message = "This is the North American PlayStation 2 release (" + shown + "): its text is English only. The "
                             "official German, Spanish and Italian text is on the European release (" + wanted + ").";
        else
            result.message = "This PlayStation 2 disc (" + shown + ") is not the European release the game knows (" + wanted + ").";
    } catch (const ImportError& error) {
        result.kind = ImageKind::unknown;
        result.message = error.what();
    } catch (const std::exception&) {
        result.kind = ImageKind::unknown;
        result.message = "This file is not a disc image the game can read.";
    }
    return result;
}

// ---------------------------------------------------------------- the import

ImportResult import_disc(const ImageReader& image, const ImportOptions& options) {
    const Map map = parse_map(options.map_tsv);
    const auto cancelled = [&] {
        if (options.cancel && options.cancel->load()) throw ImportError("Cancelled.");
    };
    const auto identified = identify(image, map.disc, options.cancel);
    cancelled();
    if (identified.kind != ImageKind::ps2_pal) throw ImportError(identified.message);
    ImportResult result;
    result.revision = map.revision;
    result.map_hash = hash16(options.map_tsv);

    // The catalog (NDMW.IGB) and its archives, by offset in the image.
    const auto files = iso_files(image, options.cancel);
    const auto* catalog_file = find_file(files, "NDMW.IGB");
    if (!catalog_file || catalog_file->size > kMaxMember) damaged("no usable NDMW.IGB");
    ResourceCatalog catalog;
    try {
        catalog = read_resource_catalog(read_igb_document(read_bytes(image, catalog_file->offset, catalog_file->size)));
    } catch (const ImportError&) {
        throw;
    } catch (const std::exception& error) {
        damaged(std::string("NDMW.IGB: ") + error.what());
    }
    std::vector<Afs> archives;
    for (const auto& archive : catalog.archives) {
        const auto* file = find_file(files, archive.filename);
        if (!file) damaged("no " + upper(archive.filename));
        archives.push_back(read_afs(image, *file));
        if (archives.back().entries.size() != archive.declared_entries) damaged(upper(archive.filename) + ": another entry count than the catalog's");
    }

    // The packs the map needs: the language's for its places, the English
    // one for the PS2 English check.
    std::set<std::pair<std::string, std::string>> wanted; // (stage, variant)
    for (const auto& language : map.languages)
        for (const auto& row : language.rows) {
            if (row.source != "fan") {
                wanted.insert({stage_of(row.source, map.dbstage), language.variant});
                if (row.ps2_hash != "-") wanted.insert({stage_of(row.source, map.dbstage), "eng"});
            }
            for (const auto item : split(row.edits, ' '))
                for (const auto part : split(item, ','))
                    if (part.starts_with("d"))
                        if (const auto at = part.find('@'); at != std::string_view::npos)
                            wanted.insert({stage_of(part.substr(at + 1), map.dbstage), language.variant});
        }
    std::map<std::string, Texts> texts; // variant -> place -> token form
    std::size_t done = 0, missing = 0;
    for (const auto& [stage, variant] : wanted) {
        cancelled();
        if (options.progress) options.progress->store(float(done) / float(wanted.size() + 1));
        ++done;
        if (stage.empty()) continue;
        const auto* resource = catalog.find(stage + "/separate/" + variant + "_pack.igb");
        if (!resource || !resource->location || resource->location->archive_index >= archives.size()) {
            ++missing;
            continue;
        }
        try {
            const auto document = read_igb_document(read_member(image, archives[resource->location->archive_index], resource->location->entry_index));
            read_pack(document, stage, variant == "spn" || variant == "ita", stage == map.dbstage, texts[variant]);
        } catch (const ImportError&) {
            throw;
        } catch (const std::exception& error) {
            damaged(stage + "/separate/" + variant + "_pack.igb: " + error.what());
        }
    }
    if (missing) result.notes.push_back(std::to_string(missing) + " language packs the map names are not on the disc");
    cancelled();

    Fan fan;
    if (!options.fan_tsv.empty()) fan = parse_fan(options.fan_tsv);
    const auto fan_sha = options.fan_tsv.empty() ? std::string() : sha256_hex(options.fan_tsv);
    for (const auto& language : map.languages) {
        const auto& own = texts[language.variant];
        const auto& eng = texts["eng"];
        const auto place = [&own](std::string_view name) -> const std::u16string* {
            const auto found = own.find(std::string(name));
            return found == own.end() ? nullptr : &found->second;
        };
        const Fan* fan_rows = language.with_fan && !fan.rows.empty() ? &fan : nullptr;
        if (language.with_fan && fan_sha != map.fan_sha.at(language.lang))
            result.notes.push_back(language.code + ": the fan translation is not the one the map was made with (" +
                                   (fan.rows.empty() ? std::string("none") : std::string("another")) +
                                   "): its rows are taken as they are, a fan row whose text changed keeps no glossary term");
        LanguageOutput output;
        output.lang = language.lang;
        output.code = language.code;
        output.name = language.name;
        std::string& tsv = output.game_tsv;
        tsv = "# DW4_PC: the official " + language_title(language.lang) +
              " text of the PAL PlayStation 2 release, imported from the player's own disc (docs/L10N_PS2.md), " +
              (language.with_fan ? "the DW4_PC fan translation" : "English") +
              " where the disc has none. Derived from the game: local only, never share it.\n";
        if (!map.revision.empty()) tsv += "# revision=" + map.revision + "\n";
        tsv += "id\tenglish_hash\ttranslation\tflags\n";
        const auto emit = [&](const std::string& id, const std::string& hash, std::string_view text, std::string_view flags) {
            tsv += id;
            tsv += '\t';
            tsv += hash;
            tsv += '\t';
            tsv += text;
            tsv += '\t';
            tsv += flags;
            tsv += '\n';
            ++output.rows;
        };
        std::set<std::pair<std::string, std::string>> named;
        std::set<std::string> covered;
        for (const auto& row : language.rows) {
            named.insert({row.id, row.english_hash});
            covered.insert(row.english_hash);
            const FanRow* fan_row = nullptr;
            if (fan_rows)
                if (const auto found = fan_rows->rows.find({row.id, row.english_hash}); found != fan_rows->rows.end()) fan_row = &found->second;
            if (row.source == "fan") {
                if (!fan_row) continue;
                ++output.fan;
                if (row.base_hash == "-") {
                    emit(row.id, row.english_hash, fan_row->text, fan_row->flags);
                    continue;
                }
                std::optional<std::u16string> text;
                const bool same_fan = hash16(fan_row->text) == row.base_hash;
                if (same_fan) text = apply_edits(widen(fan_row->text), row.edits, place);
                const auto utf8 = text ? utf16_to_utf8(*text) : std::string();
                if (!text || hash16(utf8) != row.result_hash) {
                    // (Another fan text than the map's keeps its own wording;
                    // the map's fan text whose glossary term does not fit: the disc's.)
                    ++(same_fan ? output.failed : output.fan_changed);
                    emit(row.id, row.english_hash, fan_row->text, fan_row->flags);
                } else {
                    emit(row.id, row.english_hash, utf8, row.flags);
                }
                continue;
            }
            const auto base = own.find(row.source);
            const std::string want_eng = row.ps2_hash == "=" ? row.english_hash : row.ps2_hash;
            std::optional<std::u16string> text;
            if (base != own.end() && (row.base_hash == "-" || hash16(utf16_to_utf8(base->second)) == row.base_hash)) {
                const auto english = eng.find(row.source);
                const bool english_ok = want_eng == "-" || hash16(english == eng.end() ? std::string() : utf16_to_utf8(english->second)) == want_eng;
                if (english_ok) text = apply_edits(base->second, row.edits, place);
            }
            const auto utf8 = text ? utf16_to_utf8(*text) : std::string();
            if (!text || hash16(utf8) != row.result_hash) {
                ++output.failed;
                if (fan_row) {
                    ++output.fan;
                    emit(row.id, row.english_hash, fan_row->text, fan_row->flags);
                }
                continue;
            }
            ++output.official;
            emit(row.id, row.english_hash, utf8, row.flags);
        }
        if (fan_rows)
            for (const auto& key : fan_rows->order)
                if (!named.contains(key) && !covered.contains(key.second)) {
                    const auto& row = fan_rows->rows.at(key);
                    ++output.fan;
                    emit(key.first, key.second, row.text, row.flags);
                }
        const std::size_t official_rows = std::size_t(std::count_if(language.rows.begin(), language.rows.end(), [](const MapRow& row) { return row.source != "fan"; }));
        if (output.failed * 20 > official_rows + 20)
            throw ImportError("The text on this disc does not match the PAL release the game knows: " + std::to_string(output.failed) + " of " +
                              std::to_string(official_rows) + " " + language_title(language.lang) +
                              " texts differ from the map (a hash mismatch). Is it a modified copy or another version of the disc?");
        output.reference = sha256_hex(tsv) == language.sha256;
        result.notes.push_back(output.code + ": " + std::to_string(output.rows) + " rows (" + std::to_string(output.official) + " official, " +
                               std::to_string(output.fan) + " fan), " + std::to_string(output.failed) + " failed their hashes; " +
                               (output.fan_changed ? std::to_string(output.fan_changed) + " fan rows not the map's (no glossary term); " : std::string()) +
                               (output.reference ? "the map's reference file byte for byte" : "not the map's reference file"));
        result.languages.push_back(std::move(output));
    }
    if (options.progress) options.progress->store(1.0f);
    return result;
}

std::string language_ini(const LanguageOutput& output, std::string_view revision, bool textures, std::string_view map_hash) {
    std::string text = "; Written by the game's PAL import (F1 > Settings > Language, docs/L10N_PS2.md 8): game.tsv holds\n"
                       "; the official " + language_title(output.lang) +
                       " text of the player's own PAL PlayStation 2 disc. Derived from the game:\n"
                       "; local only, never share it. Import the disc again to rebuild it.\n"
                       "[language]\ncode=" + output.code + "\nname=" + output.name + "\n";
    if (!revision.empty()) text += "revision=" + std::string(revision) + "\n";
    if (!map_hash.empty()) text += "pal_map=" + std::string(map_hash) + "\n";
    text += "token_format=1\n\n[files]\ngame=game.tsv\n";
    if (textures) text += "textures=textures.tsv\n";
    return text;
}

void write_languages(const ImportResult& result, const std::filesystem::path& root, const std::filesystem::path& german_textures) {
    const auto write = [](const std::filesystem::path& path, std::string_view text) {
        const auto part = std::filesystem::path(path).concat(".part");
        std::error_code error;
        {
            // (Checked after the close: its last flush may be the one that
            // fails on a full disk, and the rename would put that part over
            // the good file.)
            std::ofstream out(part, std::ios::binary | std::ios::trunc);
            out.write(text.data(), std::streamsize(text.size()));
            out.close();
            if (!out) {
                std::filesystem::remove(part, error);
                throw ImportError("Writing " + path_to_utf8(path) + " failed (is there enough free space?).");
            }
        }
        std::filesystem::rename(part, path, error);
        if (error) {
            std::filesystem::remove(part, error);
            throw ImportError("Writing " + path_to_utf8(path) + " failed.");
        }
    };
    std::string textures;
    if (!german_textures.empty()) {
        std::ifstream in(german_textures, std::ios::binary);
        if (in) textures.assign(std::istreambuf_iterator<char>(in), {});
    }
    for (const auto& output : result.languages) {
        const auto folder = root / path_from_utf8(output.code);
        std::error_code error;
        std::filesystem::create_directories(folder, error);
        if (error) throw ImportError("The folder " + path_to_utf8(folder) + " cannot be made.");
        const bool with_textures = output.lang == "de" && !textures.empty();
        write(folder / "game.tsv", output.game_tsv);
        if (with_textures) write(folder / "textures.tsv", textures);
        write(folder / "language.ini", language_ini(output, result.revision, with_textures, result.map_hash));
    }
}

bool import_outdated(const LanguageInfo& info, std::string_view map_tsv) {
    if (info.pal_map.empty()) return info.code.ends_with("-pal");
    return map_tsv.empty() || info.pal_map != hash16(map_tsv);
}

} // namespace dw4::i18n::pal
