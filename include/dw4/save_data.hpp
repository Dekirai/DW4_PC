#pragma once

// Digimon World 4 memory card data (docs/SAVES.md): the NDMWSaveData file is
// an 8 KB header (comment, banner, icon) and two redundant 40960-byte copies
// of the game data; each copy holds a checksum, the word 4 and four
// character records (80364AEC) in 8 KB beNDMWDegiData buffers (80345CD8), of
// which the original uses the first 3316 bytes. Big-endian throughout.
#include <array>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace dw4::save {

constexpr std::size_t kRecordSize = 3316;
constexpr std::size_t kRecordStride = 0x2000; // beNDMWDegiData buffer
constexpr std::size_t kCopySize = 40960;
constexpr std::size_t kHeaderSize = 0x2000;
constexpr std::size_t kFileSize = 90112; // 11 blocks of 8192
constexpr std::array<std::size_t, 2> kCopyOffsets{0x2000, 0xC000};
constexpr std::size_t kRecordsPerCopy = 4; // the four save boxes (80363A64)
constexpr std::uint32_t kCopyVersion = 4;
constexpr std::size_t kGciEntrySize = 64;

// Optional progress of the additional form. Its presence means the player
// has unlocked it. DIGIMONNAME still identifies the base actor.
struct ExtraForm {
    bool active{};
    std::int32_t level = 1, exp{};
    std::array<std::int32_t, 9> skill{};
    std::array<std::int32_t, 11> upcnt{};
    bool operator==(const ExtraForm&) const = default;
};

// What an offline box shows a program without the form while she is the one
// in use: the character as one of its original forms (save_forms.cpp).
struct OriginalForm {
    std::string digimon;
    std::int32_t level = 1, hp{}, max_hp{}, mp{}, max_mp{};
    std::array<std::int32_t, 3> power_socket{};
    std::uint64_t equipped{}; // bit n: devices[n] is equipped
    bool operator==(const OriginalForm&) const = default;
};

// One character (the GAMERAM player fields the save writes).
struct Record {
    bool blank = true;                // never written: stays all zero on the card
    bool used{};                      // ISUSE
    // Record bytes 1-3 (0.2.6, the loot boxes): the boxes this character has
    // opened, 24 bits big endian (encode writes at most 0xFFFFFF). The
    // original neither reads nor writes these bytes and carries them through
    // its own saves (docs/SAVES.md); every record before 0.2.6 holds 0.
    std::uint32_t boxes_opened{};
    std::uint32_t unique{};           // UNIQUE
    std::string digimon;              // DIGIMONNAME, e.g. p_agumon
    std::u16string name;              // PLAYERNAME as stored (full-width), at most 8
    std::int32_t level{}, hp{}, max_hp{}, mp{}, max_mp{}, xdata{}, bits{};
    std::array<std::int32_t, 36> devices{};  // DEVICEFOLDER packed words, -1 empty
    std::array<std::int32_t, 12> disks{};    // DISKFOLDER packed words, -1 empty
    std::array<std::uint8_t, 52> cards{};    // CARDLIST
    std::array<std::int32_t, 96> bank{};     // BANKDEVICE packed words, -1 empty
    std::int32_t bank_bits{};                // BANKBIT
    std::array<std::int32_t, 3> power_socket{}; // DEVICEFOLDER indices, -1 none
    std::array<std::int32_t, 5> power_pocket{};
    std::int32_t main_slot{};
    std::array<std::int32_t, 5> main_pocket{};
    std::int32_t sub_slot{};
    std::array<std::uint8_t, 1024> flags{};      // BASE_FLAG
    std::array<std::uint8_t, 12> flag_folder{};  // BASE_FLAGFOLDER
    std::array<std::int32_t, 16> counters{};     // BASE_COUNTER
    std::array<std::uint8_t, 16> base_isuse{};
    std::array<std::int32_t, 16> base_level{}, base_exp{};
    std::array<std::array<std::int32_t, 9>, 16> base_skill{};
    std::array<std::array<std::int32_t, 11>, 16> base_upcnt{};
    std::optional<ExtraForm> extra;
    // Offline, while `extra` is the form in use: the fields above are hers.
    std::optional<OriginalForm> original;
};

// Original record only, also used by the online character protocol.
std::array<std::uint8_t, kRecordSize> encode(const Record& record);
// Throws std::runtime_error when fewer than kRecordSize bytes are given.
Record decode(std::span<const std::uint8_t> bytes);

// The full card box, including any PC extension after the original record.
// Reject an incomplete box or a recognized extension with invalid contents.
std::array<std::uint8_t, kRecordStride> encode_box(const Record& record);
std::optional<Record> decode_box(std::span<const std::uint8_t> bytes);

// Offline boxes (save_forms.cpp, docs/SAVES.md). The record is always one the
// original and older versions of the port can play; the additional form is a
// block of its own behind it, and only a character whose own story has
// finished Normal has one.
bool normal_finished(const Record& record);
// The record without the additional form: the original form of the same
// character, never with her level or gear.
Record without_extra(const Record& record);
std::array<std::uint8_t, kRecordStride> encode_offline_box(const Record& record);
std::optional<Record> decode_offline_box(std::span<const std::uint8_t> bytes);
// Whether a box carries the offline block. Online refuses such a box.
bool has_offline_block(std::span<const std::uint8_t> box);
// Puts back the blocks an older version of the port left out of its boxes and
// brings the copy of all four, which the unused end of the file's header
// keeps for that, up to date. `file`: kFileSize bytes. True when it changed.
bool settle_forms(std::span<std::uint8_t> file);

// PLAYERNAME uses the full-width forms (U+FF01..U+FF5E for '!'..'~').
std::u16string name_to_card(std::string_view ascii);
std::string name_from_card(std::u16string_view card);

// Sum of the big-endian words after the first (8031FB98).
std::uint32_t checksum(std::span<const std::uint8_t> copy);
// Offset of the first copy whose checksum, version and extensions are valid.
std::optional<std::size_t> checked_copy(std::span<const std::uint8_t> file, std::uint32_t version = kCopyVersion);

// The whole file of an offline save from its 8 KB header and up to
// kRecordsPerCopy records.
std::vector<std::uint8_t> write_file(std::span<const std::uint8_t> header, std::span<const Record> records);
// The records of the first copy whose checksum and version hold.
std::optional<std::vector<Record>> read_file(std::span<const std::uint8_t> file);

// Dolphin's GCI folder format: a 64-byte directory entry before the file.
struct GciEntry {
    std::array<char, 4> game{'G', 'D', 'J', 'E'};
    std::array<char, 2> maker{'B', '2'};
    std::uint8_t banner_format = 1;
    std::string file_name = "NDMWSaveData";
    std::uint32_t modified{}; // seconds since 2000-01-01
    std::uint32_t image_offset = 0x40;
    std::uint16_t icon_format = 1, icon_speed = 2;
    std::uint8_t permissions = 4, copies{};
    std::uint16_t first_block = 5, blocks = 11;
    std::uint32_t comment_offset{};
};
std::array<std::uint8_t, kGciEntrySize> encode_gci_entry(const GciEntry& entry);
GciEntry decode_gci_entry(std::span<const std::uint8_t> bytes);

// The card's file time: the seconds since 2000-01-01 00:00 on the console
// clock (CARDCreate / CARDWrite / CARDSetStatus store OSGetTime() / (bus
// clock / 4) in the directory entry, 0x8024B480 / 0x8024BBAC / 0x8024C43C).
// That clock has no time zone: it shows what the IPL was set to, normally the
// local time. `calendar` is that clock's reading (std::tm fields, seconds
// 0..60); results outside 0..2^32-1 are clamped.
std::uint32_t card_time(const std::tm& calendar);

} // namespace dw4::save
