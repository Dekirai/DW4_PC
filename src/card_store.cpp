#include "dw4/card_store.hpp"

#include "dw4/save_data.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <iterator>
#include <system_error>
#if defined(_WIN32)
#include <io.h>
#else
#include <unistd.h>
#endif

namespace dw4::save {
namespace {

std::size_t slot_index(int slot) { return std::size_t(slot & 1); }

std::string path_text(const std::filesystem::path& path) {
    const auto text = path.generic_u8string();
    return std::string(text.begin(), text.end());
}

// The block count of a GCI directory entry (+0x38).
std::uint32_t gci_blocks(std::span<const std::uint8_t> head) {
    return head.size() >= kGciEntrySize ? std::uint32_t(head[0x38] << 8 | head[0x39]) : 0;
}

} // namespace

CardStore CardStore::folder(std::filesystem::path root) {
    CardStore store;
    store.kind_ = Kind::folder;
    store.root_ = std::move(root);
    return store;
}

CardStore CardStore::single_file(std::filesystem::path slot_a, std::filesystem::path slot_b) {
    CardStore store;
    store.kind_ = Kind::single_file;
    store.root_ = slot_a.parent_path();
    store.files_ = {std::move(slot_a), std::move(slot_b)};
    return store;
}

CardStore CardStore::memory(std::shared_ptr<MemoryCard> card) {
    CardStore store;
    store.kind_ = Kind::memory;
    if (!card) card = std::make_shared<MemoryCard>();
    store.root_ = card->mirror[0].parent_path();
    store.files_ = card->mirror;
    store.memory_ = std::move(card);
    return store;
}

CardStore CardStore::for_replay() const {
    auto store = *this;
    store.replay_ = std::make_shared<MemoryCard>();
    return store;
}

std::optional<std::vector<std::uint8_t>> CardStore::replayed(int slot) const {
    if (!replay_) return std::nullopt;
    const std::lock_guard hold(replay_->lock);
    return replay_->slots[slot_index(slot)];
}

std::filesystem::path CardStore::slot_folder(int slot) const {
    if (kind_ == Kind::folder) return root_ / (slot_index(slot) == 0 ? "Card A" : "Card B");
    return files_[slot_index(slot)].parent_path();
}

std::filesystem::path CardStore::save_path(int slot) const {
    if (kind_ == Kind::folder) return slot_folder(slot) / std::string(kSaveFileName);
    return files_[slot_index(slot)];
}

bool CardStore::slot_exists(int slot) const {
    if (replayed(slot)) return true;
    std::error_code error;
    if (kind_ == Kind::memory) {
        const std::lock_guard hold(memory_->lock);
        return memory_->slots[slot_index(slot)].has_value();
    }
    if (kind_ == Kind::folder) return std::filesystem::is_directory(slot_folder(slot), error);
    return std::filesystem::is_regular_file(files_[slot_index(slot)], error);
}

std::optional<std::vector<std::uint8_t>> CardStore::read(int slot) const {
    if (auto bytes = replayed(slot)) return bytes->size() < kGciEntrySize + kFileSize ? std::nullopt : std::move(bytes);
    if (kind_ == Kind::memory) {
        const std::lock_guard hold(memory_->lock);
        const auto& bytes = memory_->slots[slot_index(slot)];
        if (!bytes || bytes->size() < kGciEntrySize + kFileSize) return std::nullopt;
        return *bytes;
    }
    std::ifstream in(save_path(slot), std::ios::binary);
    if (!in) return std::nullopt;
    std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), {});
    if (bytes.size() < kGciEntrySize + kFileSize) return std::nullopt;
    return bytes;
}

bool CardStore::write(int slot, std::span<const std::uint8_t> gci, std::string* error) const {
    if (replay_) {
        auto bytes = story_override_ ? with_story(gci, *story_override_) : std::vector<std::uint8_t>(gci.begin(), gci.end());
        const std::lock_guard hold(replay_->lock);
        replay_->slots[slot_index(slot)] = std::move(bytes);
        return true;
    }
    if (kind_ == Kind::memory) {
        auto bytes = story_override_ ? with_story(gci, *story_override_) : std::vector<std::uint8_t>(gci.begin(), gci.end());
        const std::lock_guard hold(memory_->lock);
        // (The mirror first: a failed write leaves the memory as it was, as a failed file write leaves the file.)
        if (const auto& mirror = memory_->mirror[slot_index(slot)]; !mirror.empty() && !write_file_atomic(mirror, bytes, false, error))
            return false;
        memory_->slots[slot_index(slot)] = std::move(bytes);
        return true;
    }
    if (kind_ == Kind::folder) {
        std::error_code ec;
        std::filesystem::create_directories(slot_folder(slot), ec);
    }
    if (story_override_) {
        const auto bytes = with_story(gci, *story_override_);
        return write_file_atomic(save_path(slot), bytes, kind_ == Kind::single_file, error, valid_save_gci);
    }
    return write_file_atomic(save_path(slot), gci, kind_ == Kind::single_file, error, valid_save_gci);
}

std::vector<std::uint8_t> with_story(std::span<const std::uint8_t> gci, const StoryBytes& story) {
    std::vector<std::uint8_t> out(gci.begin(), gci.end());
    if (out.size() < kGciEntrySize + kFileSize) return out;
    const auto be32 = [](std::span<const std::uint8_t> b, std::size_t at) {
        return std::uint32_t(b[at]) << 24 | std::uint32_t(b[at + 1]) << 16 | std::uint32_t(b[at + 2]) << 8 | b[at + 3];
    };
    for (const auto offset : kCopyOffsets) {
        const auto at = kGciEntrySize + offset;
        std::span<std::uint8_t> copy(out.data() + at, kCopySize);
        if (be32(copy, 4) != kCopyVersion || be32(copy, 0) != checksum(copy)) continue; // a damaged copy stays as it is
        bool changed = false;
        for (std::size_t box = 0; box < kRecordsPerCopy; ++box) {
            const std::size_t record = 8 + box * kRecordStride;
            if (record + kRecordSize > kCopySize || copy[record] == 0) continue; // ISUSE 0: an empty box
            auto* bytes = copy.data() + record + kStoryOffset;
            if (!std::equal(story.begin(), story.end(), bytes)) {
                std::copy(story.begin(), story.end(), bytes);
                changed = true;
            }
        }
        if (!changed) continue;
        const auto sum = checksum(copy);
        for (int i = 0; i < 4; ++i) copy[std::size_t(i)] = std::uint8_t(sum >> (24 - 8 * i));
    }
    return out;
}

CardUsage CardStore::usage(int slot) const {
    CardUsage usage;
    std::error_code error;
    const auto own = replayed(slot); // (in place of the slot's save, beside a folder's other files)
    if (own && own->size() >= kGciEntrySize) {
        usage.blocks = gci_blocks(*own);
        usage.files = 1;
    }
    if (own && kind_ != Kind::folder) return usage;
    if (kind_ == Kind::memory) {
        const std::lock_guard hold(memory_->lock);
        if (const auto& bytes = memory_->slots[slot_index(slot)]; bytes && bytes->size() >= kGciEntrySize) {
            usage.blocks = gci_blocks(*bytes);
            usage.files = 1;
        }
        return usage;
    }
    if (kind_ == Kind::single_file) {
        std::ifstream in(save_path(slot), std::ios::binary);
        std::array<std::uint8_t, kGciEntrySize> head{};
        if (in && in.read(reinterpret_cast<char*>(head.data()), std::streamsize(head.size()))) {
            usage.blocks = gci_blocks(head);
            usage.files = 1;
        }
        return usage;
    }
    // Dolphin's GCI folder card: every *.gci is a file.
    for (std::filesystem::directory_iterator it(slot_folder(slot), error), end; !error && it != end; it.increment(error)) {
        if (!it->is_regular_file(error)) continue;
        auto extension = it->path().extension().string();
        for (auto& c : extension) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (extension != ".gci" || (own && it->path().filename() == std::filesystem::path(std::string(kSaveFileName)))) continue;
        std::ifstream in(it->path(), std::ios::binary);
        std::array<std::uint8_t, kGciEntrySize> head{};
        if (!in.read(reinterpret_cast<char*>(head.data()), std::streamsize(head.size()))) continue;
        usage.blocks += gci_blocks(head);
        ++usage.files;
    }
    return usage;
}

std::string CardStore::describe(int slot) const {
    if (kind_ == Kind::folder) return path_text(slot_folder(slot)) + " (GCI folder)";
    if (kind_ == Kind::memory) return save_path(slot).empty() ? std::string("memory") : "memory (crash copy " + path_text(save_path(slot)) + ")";
    return path_text(save_path(slot));
}

std::optional<std::vector<std::uint8_t>> read_whole_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(in)), {});
}

// Writes the whole file, flushes the C library's buffer and the system's
// cache to the disk (FlushFileBuffers / fsync) and closes it; false when any
// step fails (a full disk shows at the flush or the close).
static bool write_durable(const std::filesystem::path& path, std::span<const std::uint8_t> bytes) {
#if defined(_WIN32)
    std::FILE* file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"wb") != 0) file = nullptr;
#else
    std::FILE* file = std::fopen(path.c_str(), "wb");
#endif
    if (!file) return false;
    bool ok = bytes.empty() || std::fwrite(bytes.data(), 1, bytes.size(), file) == bytes.size();
    ok = std::fflush(file) == 0 && ok;
#if defined(_WIN32)
    ok = _commit(_fileno(file)) == 0 && ok;
#else
    ok = fsync(fileno(file)) == 0 && ok;
#endif
    ok = std::fclose(file) == 0 && ok;
    return ok;
}

bool write_file_atomic(const std::filesystem::path& path, std::span<const std::uint8_t> bytes, bool keep_backup, std::string* error,
                       FileCheck backup_check) {
    auto fail = [&](const std::string& text) {
        if (error) *error = text;
        return false;
    };
    std::error_code ec;
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), ec);
    auto temporary = path;
    temporary += ".tmp";
    auto drop_temporary = [&] {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
    };
    if (!write_durable(temporary, bytes)) {
        drop_temporary();
        return fail("cannot write " + path_text(temporary) + " (is the disk full?)");
    }
    // What reached the disk is what was meant (size and bytes).
    if (const auto back = read_whole_file(temporary); !back || back->size() != bytes.size() || !std::equal(back->begin(), back->end(), bytes.begin())) {
        drop_temporary();
        return fail("cannot write " + path_text(temporary) + ": the file reads back differently");
    }
    if (keep_backup && std::filesystem::is_regular_file(path, ec)) {
        auto backup = path;
        backup += ".bak";
        const auto current = backup_check ? read_whole_file(path) : std::nullopt;
        if (!backup_check || (current && backup_check(*current))) {
            std::filesystem::copy_file(path, backup, std::filesystem::copy_options::overwrite_existing, ec);
            if (ec) {
                drop_temporary();
                return fail("cannot keep the old save as " + path_text(backup));
            }
        }
    }
    std::filesystem::rename(temporary, path, ec);
    if (ec) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        return fail("cannot replace " + path_text(path) + ": " + ec.message());
    }
    return true;
}

bool valid_save_gci(std::span<const std::uint8_t> gci) {
    return gci.size() >= kGciEntrySize + kFileSize && read_file(gci.subspan(kGciEntrySize, kFileSize)).has_value();
}

Migration migrate_gci(const std::filesystem::path& legacy_gci, const std::filesystem::path& target, std::string* error) {
    std::error_code ec;
    if (std::filesystem::exists(target, ec)) return Migration::target_exists;
    if (!std::filesystem::is_regular_file(legacy_gci, ec)) return Migration::no_source;
    const auto bytes = read_whole_file(legacy_gci);
    if (!bytes) {
        // Not damaged, only unreadable now (locked by another program, no
        // permission): worth another try.
        if (error) *error = "cannot read " + path_text(legacy_gci);
        return Migration::failed;
    }
    if (!valid_save_gci(*bytes)) return Migration::invalid_source;
    if (!write_file_atomic(target, *bytes, false, error)) return Migration::failed;
    return Migration::copied;
}

const char* migration_text(Migration result) {
    switch (result) {
    case Migration::copied: return "copied";
    case Migration::target_exists: return "the save file already exists";
    case Migration::no_source: return "no old save";
    case Migration::invalid_source: return "the old save is damaged";
    case Migration::failed: return "the copy failed";
    }
    return "?";
}

std::filesystem::path backup_folder(const CardStore& store) {
    if (store.kind() == CardStore::Kind::folder) return store.root() / "backups";
    return store.save_path(0).parent_path() / "backups";
}

std::optional<std::filesystem::path> backup_save(const CardStore& store, int slot, const std::filesystem::path& folder, std::string* error) {
    const auto source = store.save_path(slot);
    std::error_code ec;
    // (A memory store's save is its memory, never its mirror file.)
    const auto held = store.kind() == CardStore::Kind::memory ? store.read(slot) : std::nullopt;
    if (store.kind() == CardStore::Kind::memory ? !held : !std::filesystem::is_regular_file(source, ec)) {
        if (error) *error = "no save to back up";
        return std::nullopt;
    }
    std::filesystem::create_directories(folder, ec);
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#if defined(_WIN32)
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char stamp[32];
    std::snprintf(stamp, sizeof stamp, "-%04d%02d%02d-%02d%02d%02d", local.tm_year + 1900, local.tm_mon + 1, local.tm_mday, local.tm_hour,
                  local.tm_min, local.tm_sec);
    const auto stem = source.stem().string() + (slot_index(slot) == 1 && store.kind() == CardStore::Kind::folder ? "-B" : "");
    const auto extension = source.extension().string();
    auto target = folder / (stem + stamp + extension);
    for (int n = 2; std::filesystem::exists(target, ec) && n < 100; ++n) target = folder / (stem + stamp + "-" + std::to_string(n) + extension);
    if (held) {
        std::string problem;
        if (!write_file_atomic(target, *held, false, &problem)) {
            if (error) *error = "cannot write " + path_text(target) + ": " + problem;
            return std::nullopt;
        }
        return target;
    }
    std::filesystem::copy_file(source, target, std::filesystem::copy_options::none, ec);
    if (ec) {
        if (error) *error = "cannot write " + path_text(target) + ": " + ec.message();
        return std::nullopt;
    }
    return target;
}

} // namespace dw4::save
