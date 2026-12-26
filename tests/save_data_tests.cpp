#include "dw4/card_timing.hpp"
#include "dw4/engine/extra_forms.hpp"
#include "dw4/save_data.hpp"

#include <algorithm>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
using namespace dw4;
int checks{};
void check(bool condition, const char* message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

save::Record sample() {
    save::Record r;
    r.blank = false;
    r.used = true;
    r.unique = 0x0C0D42D7;
    r.digimon = "p_dorumon";
    r.name = save::name_to_card("Tamer");
    r.level = 88;
    r.hp = r.max_hp = 13532;
    r.mp = r.max_mp = 12270;
    r.xdata = 530;
    r.bits = 2059734;
    r.devices.fill(-1);
    r.devices[0] = 0x10D;
    r.devices[1] = 0x141140A;
    r.disks.fill(-1);
    r.disks[0] = 0x24000;
    r.cards[5] = 1;
    r.bank.fill(-1);
    r.bank_bits = 7;
    r.power_socket = {1, 0, -1};
    r.power_pocket = {-1, -1, -1, -1, -1};
    r.main_slot = -1;
    r.main_pocket = {-1, -1, -1, -1, -1};
    r.sub_slot = -1;
    r.flags[0] = r.flags[1023] = 1;
    r.flag_folder[0] = 1;
    r.counters[1] = 6237962;
    r.base_isuse[3] = 1;
    r.base_level.fill(1);
    r.base_level[3] = 88;
    r.base_exp[3] = 1745778;
    for (auto& row : r.base_skill) row.fill(1);
    r.base_skill[3][3] = 1815;
    r.base_upcnt[3][2] = 2;
    return r;
}

bool same(const save::Record& a, const save::Record& b) { return save::encode(a) == save::encode(b); }

void records() {
    const auto r = sample();
    const auto bytes = save::encode(r);
    check(bytes[0] == 1 && bytes[4] == 0x0C && bytes[7] == 0xD7, "ISUSE and UNIQUE at 0 / 4");
    check(bytes[40] == 0xFF && bytes[41] == 0xFF && bytes[42] == 0xFF && bytes[43] == 0x34, "Name marker then full-width 'T'");
    check(bytes[75] == 88 && bytes[100 + 2] == 0x01 && bytes[100 + 3] == 0x0D, "LEVEL at 72, first device at 100");
    check(bytes[792] == 1 && bytes[1815] == 1 && bytes[1816] == 1, "BASE_FLAG spans 792..1815, folder at 1816");
    const auto back = save::decode(bytes);
    check(same(r, back) && back.digimon == "p_dorumon" && save::name_from_card(back.name) == "Tamer", "Record round trip");
    const auto zero = save::encode(save::Record{});
    check(std::all_of(zero.begin(), zero.end(), [](std::uint8_t b) { return b == 0; }) && save::decode(zero).blank,
          "A blank record stays all zero");
    bool threw = false;
    try { save::decode(std::span(bytes).first(100)); }
    catch (const std::runtime_error&) { threw = true; }
    check(threw, "Short record rejected");
}

// Record bytes 1-3 (0.2.6, the loot boxes): the boxes opened, 24 bits big
// endian; a record without boxes is byte for byte what it was before.
void boxes() {
    auto r = sample();
    const auto plain = save::encode(r);
    check(plain[1] == 0 && plain[2] == 0 && plain[3] == 0 && save::decode(plain).boxes_opened == 0, "No boxes: bytes 1-3 stay 0");
    r.boxes_opened = 0x123456;
    const auto bytes = save::encode(r);
    check(bytes[1] == 0x12 && bytes[2] == 0x34 && bytes[3] == 0x56, "The boxes opened at 1-3, big endian");
    bool only = true;
    for (std::size_t i = 0; i < bytes.size(); ++i)
        if ((i < 1 || i > 3) && bytes[i] != plain[i]) only = false;
    check(only && bytes[0] == 1 && bytes[4] == 0x0C, "The number changes bytes 1-3 only (ISUSE and UNIQUE stay)");
    const auto back = save::decode(bytes);
    check(back.boxes_opened == 0x123456 && save::encode(back) == bytes, "Boxes round trip byte-exact");
    r.boxes_opened = 0xFFFFFF;
    check(save::decode(save::encode(r)).boxes_opened == 0xFFFFFF, "0xFFFFFF fits");
    r.boxes_opened = 0x1000000;
    check(save::decode(save::encode(r)).boxes_opened == 0xFFFFFF, "Above 24 bits is written as 0xFFFFFF");
    // Any bytes 1-3 a record carries come back unchanged (the original game
    // carries them through its saves; so does the port, decode -> encode).
    auto foreign = plain;
    foreign[1] = 0x01, foreign[2] = 0x00, foreign[3] = 0xFE;
    check(save::encode(save::decode(foreign)) == foreign && save::decode(foreign).boxes_opened == 0x0100FE, "Foreign bytes 1-3 stay");
    // Through the file (both copies, the checksum over them).
    std::vector<std::uint8_t> header(save::kHeaderSize, 0);
    std::vector<save::Record> records(save::kRecordsPerCopy);
    records[0] = sample();
    records[2] = sample();
    records[2].unique = 77;
    records[2].boxes_opened = 3;
    const auto file = save::write_file(header, records);
    check(file[0x2000 + 8 + 2 * 0x2000 + 3] == 3 && file[0xC000 + 8 + 2 * 0x2000 + 3] == 3, "Both copies hold the number");
    const auto read = save::read_file(file);
    check(read && (*read)[2].boxes_opened == 3 && (*read)[0].boxes_opened == 0, "File round trip keeps each record's number");
    check(read && save::write_file(header, *read) == file, "File round trip byte-exact");
}

void files() {
    std::vector<std::uint8_t> header(save::kHeaderSize, 0);
    header[0] = 'D';
    std::vector<save::Record> records(save::kRecordsPerCopy);
    records[0] = sample();
    auto file = save::write_file(header, records);
    check(file.size() == save::kFileSize && file[0] == 'D', "File size and header");
    check(file[0x2004 + 3] == 4 && file[0xC004 + 3] == 4, "Both copies carry the version word");
    const auto read = save::read_file(file);
    check(read && read->size() == save::kRecordsPerCopy && same((*read)[0], records[0]) && !(*read)[1].used, "File round trip");
    file[0x2000 + 100] ^= 0x55; // spoil the first copy: the second one is read
    const auto fallback = save::read_file(file);
    check(fallback && same((*fallback)[0], records[0]), "A failed copy falls back to the other");
    file[0xC000 + 100] ^= 0x55;
    check(!save::read_file(file), "Both copies failing reads nothing");
}

void extra_forms() {
    auto active = sample();
    active.digimon = "p_agumon";
    active.base_level[0] = 4;
    const auto original = save::encode(active);
    const auto plain = save::encode_box(active);
    check(std::equal(original.begin(), original.end(), plain.begin()) &&
              std::all_of(plain.begin() + 3316, plain.end(), [](auto byte) { return byte == 0; }),
          "A regular character keeps the 3316-byte layout and zero padding");
    auto padded = plain;
    padded[3316] = 0xfe;
    check(save::decode_box(padded) && !save::decode_box(padded)->extra, "Old nonzero padding is not a form");

    active.extra = save::ExtraForm{true, active.level, 0x123456};
    active.extra->skill[8] = 1300;
    active.extra->upcnt[10] = 170;
    const auto extended = save::encode_box(active);
    check(save::encode(active) == original && std::equal(original.begin(), original.end(), extended.begin()),
          "The extension leaves the original record unchanged");
    check(extended[3316] == 'D' && extended[3321] == 1 && extended[3322] == 16 && extended[3323] == 1 &&
              extended[3333] == 0x12 && extended[3335] == 0x56,
          "The DW4F version, form ID, active flag and EXP are big endian");
    check(!save::decode_box(std::span(extended).first(save::kRecordStride - 1)), "Truncated card box refused");
    for (const int at : {3321, 3322, 3323, 3324, 3328, 3332, 3336, 3372}) {
        auto damaged = extended;
        damaged[std::size_t(at)] = 0xff;
        check(!save::decode_box(damaged), "Unknown or inconsistent form data refused");
    }

    std::array<save::Record, 4> records{};
    records[0] = sample();
    records[1] = records[3] = active;
    records[1].unique = 123;
    records[1].extra->active = false;
    records[1].level = records[1].base_level[0];
    for (auto& record : records) record.flags[engine::extra_forms::normal_finished_flag] = 1;
    auto file = save::write_file({}, records);
    const auto back = save::read_file(file);
    check(back && !(*back)[0].extra && (*back)[1].extra == records[1].extra && !(*back)[2].extra &&
              (*back)[3].extra == active.extra && (*back)[3].base_level[0] == 4 && save::write_file({}, *back) == file,
          "Mixed card preserves separate active and inactive progress in all boxes");
    // The online character's layout is strict: a box this version does not know stays closed.
    const auto online = save::encode_box(records[3]);
    const auto put = [&](std::size_t offset, std::uint8_t version) {
        auto copy = std::span(file).subspan(offset, save::kCopySize);
        std::copy(online.begin(), online.end(), copy.begin() + std::ptrdiff_t(8 + 3 * save::kRecordStride));
        copy[8 + 3 * save::kRecordStride + 3321] = version;
        const auto sum = save::checksum(copy);
        for (int i = 0; i < 4; ++i) copy[std::size_t(i)] = std::uint8_t(sum >> (24 - i * 8));
    };
    for (const auto offset : save::kCopyOffsets) put(offset, 1);
    check(save::read_file(file).has_value(), "The online character's layout reads");
    for (const auto offset : save::kCopyOffsets) {
        put(offset, 2); // unsupported version, even with a valid outer checksum
        if (offset == save::kCopyOffsets[0])
            check(save::checked_copy(file) == save::kCopyOffsets[1], "Malformed extension falls back to the second copy");
        else check(!save::read_file(file), "Two malformed copies are refused");
    }
}

void gci() {
    save::GciEntry entry;
    entry.modified = 0x324C22A2;
    const auto bytes = save::encode_gci_entry(entry);
    check(bytes[0] == 'G' && bytes[6] == 0xFF && bytes[45] == 0 && bytes[47] == 0x40 && bytes[57] == 11, "GCI entry layout");
    const auto back = save::decode_gci_entry(bytes);
    check(back.file_name == "NDMWSaveData" && back.modified == entry.modified && back.blocks == 11, "GCI entry round trip");

    // The console clock's calendar reading counted from 2000-01-01 (no zone).
    auto at = [](int y, int mo, int d, int h, int mi, int s) {
        std::tm t{};
        t.tm_year = y - 1900;
        t.tm_mon = mo - 1;
        t.tm_mday = d;
        t.tm_hour = h;
        t.tm_min = mi;
        t.tm_sec = s;
        return save::card_time(t);
    };
    check(at(2000, 1, 1, 0, 0, 0) == 0, "Card time epoch");
    check(at(2000, 2, 29, 23, 59, 59) == 5183999, "Card time leap day");
    check(at(2026, 9, 27, 18, 53, 22) == 0x324C22A2, "Card time of the research save (Dolphin's console clock)");
    check(at(2026, 10, 22, 13, 29, 0) == 0x326CCC1C, "Card time 13:29 local");
    check(at(1999, 12, 31, 23, 59, 59) == 0, "Card time before 2000 clamps");
    check(at(2136, 2, 7, 6, 28, 15) == 0xFFFFFFFFu && at(2136, 2, 7, 6, 28, 14) == 0xFFFFFFFEu &&
              at(2137, 1, 1, 0, 0, 0) == 0xFFFFFFFFu,
          "Card time end of range");
}

// One request stepped once per NTSC field; the updates until it is done.
int run(CardRequest& request, CardChannel& channel, CardSlot& card, std::int64_t& now) {
    for (int updates = 1; updates < 1000; ++updates) {
        if (request.update(channel, card, now)) return updates;
        now += 8108100;
    }
    return -1;
}

void card_timing() {
    check(card::kReadByteTicks == 926 && card::kWriteByteTicks == 4937, "Dolphin's memory card byte times");
    check(card::kSectorTicks == 40768904 && card::kMountTicks == 37928960, "Sector program and mount times");
    CardSlot empty;
    empty.present = true;
    empty.free_blocks = 2043;
    empty.free_files = 127;
    CardSlot saved = empty;
    saved.file = true;
    saved.free_blocks -= 11;
    saved.free_files -= 1;
    CardChannel channel;
    std::int64_t now = 0;
    // The empty card at the boot check: USE_CHECK, FILEFIND, GETFREESIZE end
    // in their 9th / 11th / 12th update (Dolphin: the window +32 fields
    // over one-update requests).
    auto measure = [&](CardRequest::Kind kind, CardSlot card, int& result) {
        CardRequest request(kind, 0);
        const int updates = run(request, channel, card, now);
        result = request.result();
        return updates;
    };
    int result = 0;
    check(measure(CardRequest::kUseCheck, empty, result) == 9 && result == 2, "USE_CHECK mounts in 9 updates");
    check(measure(CardRequest::kFileFind, empty, result) == 11 && result == 4, "FILEFIND without the file");
    check(measure(CardRequest::kFileFind, saved, result) == 12 && result == 2, "FILEFIND with the file unmounts");
    {
        CardRequest request(CardRequest::kGetFreeSize, 0);
        CardSlot card = empty;
        check(run(request, channel, card, now) == 12 && request.result() == 2 && request.free_bytes() == 2043u * 8192 &&
                  request.free_files() == 127,
              "GETFREESIZE");
    }
    // READ_MEDIA: the mount and both 40 KiB copies (Dolphin: +29 over one
    // update); a file whose copies fail their check reports 8.
    check(measure(CardRequest::kReadMedia, saved, result) == 29 && result == 2, "READ_MEDIA reads both copies");
    CardSlot broken_data = saved;
    broken_data.data_valid = false;
    check(measure(CardRequest::kReadMedia, broken_data, result) == 29 && result == 8, "READ_MEDIA of broken copies");
    // WRITE_MEDIA / FILEMAKE stay inside the menus' 3 s minimum.
    {
        CardRequest request(CardRequest::kWriteMedia, 0);
        CardSlot card = saved;
        const int updates = run(request, channel, card, now);
        check(updates > 80 && updates < 180 && request.result() == 2 && request.stalled() == card::kStatusTicks,
              "WRITE_MEDIA: copies, header and the synchronous status");
    }
    {
        CardRequest request(CardRequest::kFileMake, 0);
        CardSlot card = empty;
        const int updates = run(request, channel, card, now);
        check(updates > 90 && updates < 180 && request.result() == 2 && card.file && card.free_blocks == 2032, "FILEMAKE");
    }
    {
        CardRequest request(CardRequest::kFileMake, 0);
        CardSlot card = empty;
        card.free_blocks = 10;
        check(run(request, channel, card, now) > 0 && request.result() == 3 && !card.file, "FILEMAKE without room");
    }
    // No card: three probes; an unformatted card mounts broken (7) until a
    // format.
    CardSlot none;
    check(measure(CardRequest::kUseCheck, none, result) == 4 && result == 12, "USE_CHECK without a card");
    check(measure(CardRequest::kFileFind, none, result) == 5 && result == 12, "FILEFIND without a card");
    CardSlot unformatted = empty;
    unformatted.formatted = false;
    check(measure(CardRequest::kUseCheck, unformatted, result) == 9 && result == 7, "An unformatted card is broken");
    {
        CardRequest request(CardRequest::kFormat, 0);
        CardSlot card = unformatted;
        check(run(request, channel, card, now) > 0 && request.result() == 2 && card.formatted, "FORMAT");
    }
    check(!channel.attached, "Requests unmount");
}
} // namespace

int main() {
    try {
        records();
        boxes();
        files();
        extra_forms();
        gci();
        card_timing();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << "save_data: " << checks << " checks passed\n";
    return 0;
}
