#include "save_import_page.hpp"

#include <SDL3/SDL_dialog.h>
#include <SDL3/SDL_error.h>

#include <cstdint>
#include <filesystem>
#include <string_view>
#include <system_error>
#include <utility>

namespace dw4::game {

std::optional<save::ImportSource> read_import_stream(SDL_IOStream* in, std::string& error) {
    if (!in) {
        error = std::string("cannot read the file (") + SDL_GetError() + ")";
        return std::nullopt;
    }
    std::vector<std::uint8_t> bytes;
    // (A provider that streams through a pipe has no size: read to the end.)
    const Sint64 size = SDL_GetIOSize(in);
    if (size > Sint64(kMaxImportBytes)) {
        error = "the file is too large for a GameCube save (" + std::to_string(size >> 20) + " MiB)";
        return std::nullopt;
    }
    if (size > 0) bytes.reserve(std::size_t(size));
    std::uint8_t chunk[65536];
    for (;;) {
        const std::size_t got = SDL_ReadIO(in, chunk, sizeof chunk);
        if (got == 0) break;
        if (bytes.size() + got > kMaxImportBytes) {
            error = "the file is too large for a GameCube save";
            return std::nullopt;
        }
        bytes.insert(bytes.end(), chunk, chunk + got);
    }
    if (SDL_GetIOStatus(in) == SDL_IO_STATUS_ERROR) {
        error = std::string("cannot read the file (") + SDL_GetError() + ")";
        return std::nullopt;
    }
    return save::parse_import(bytes, error);
}

std::optional<save::ImportSource> read_import_source(const std::string& path_or_uri, std::string& error) {
    if (path_or_uri.empty()) {
        error = "no file chosen";
        return std::nullopt;
    }
    // A GCI folder (a plain path): Dolphin's Card A / Card B or the GC/USA root.
    if (path_or_uri.rfind("content://", 0) != 0) {
        const std::filesystem::path path(std::u8string(reinterpret_cast<const char8_t*>(path_or_uri.data()), path_or_uri.size()));
        std::error_code ec;
        if (std::filesystem::is_directory(path, ec)) return save::load_import(path, error);
    }
    SDL_IOStream* in = SDL_IOFromFile(path_or_uri.c_str(), "rb");
    auto source = read_import_stream(in, error);
    if (in) SDL_CloseIO(in);
    if (source) source->file = std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(path_or_uri.data()), path_or_uri.size()));
    return source;
}

std::string import_display_name(const std::string& path_or_uri) {
    std::string_view text = path_or_uri;
    while (!text.empty() && (text.back() == '/' || text.back() == '\\')) text.remove_suffix(1);
    const auto cut = text.find_last_of("/\\");
    if (cut != std::string_view::npos) text.remove_prefix(cut + 1);
    std::string name;
    for (std::size_t i = 0; i < text.size(); ++i) {
        auto hex = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; };
        if (text[i] == '%' && i + 2 < text.size() && hex(text[i + 1]) >= 0 && hex(text[i + 2]) >= 0) {
            name.push_back(char(hex(text[i + 1]) * 16 + hex(text[i + 2])));
            i += 2;
        } else {
            name.push_back(text[i]);
        }
    }
    return name;
}

SaveImportPage::SaveImportPage() : mailbox_(std::make_shared<Mailbox>()) {}

void SaveImportPage::choose(SDL_Window* window) {
    {
        std::lock_guard lock(mailbox_->mutex);
        if (mailbox_->open) return;
        mailbox_->open = true;
    }
    const SDL_DialogFileCallback callback = [](void* user, const char* const* files, int) {
        auto* box = static_cast<std::shared_ptr<Mailbox>*>(user);
        {
            std::lock_guard lock((*box)->mutex);
            (*box)->open = false;
            if (files && files[0]) (*box)->chosen = std::string(files[0]);
        }
        delete box;
    };
#ifdef SDL_PLATFORM_ANDROID
    static const SDL_DialogFileFilter filters[] = {{"All files", "*"}};
    SDL_ShowOpenFileDialog(callback, new std::shared_ptr<Mailbox>(mailbox_), window, filters, 1, nullptr, false);
#else
    static const SDL_DialogFileFilter filters[] = {{"GameCube saves", "gci;gcs;sav;raw;gcp"}, {"All files", "*"}};
    SDL_ShowOpenFileDialog(callback, new std::shared_ptr<Mailbox>(mailbox_), window, filters, 2, nullptr, false);
#endif
}

bool SaveImportPage::picking() const {
    std::lock_guard lock(mailbox_->mutex);
    return mailbox_->open;
}

bool SaveImportPage::poll() {
    std::optional<std::string> chosen;
    {
        std::lock_guard lock(mailbox_->mutex);
        chosen = std::exchange(mailbox_->chosen, std::nullopt);
    }
    if (chosen) load(*chosen);
    return chosen.has_value();
}

void SaveImportPage::load(const std::string& path_or_uri) {
    std::string error;
    source_ = read_import_source(path_or_uri, error);
    name_ = import_display_name(path_or_uri);
    into = {-1, -1, -1, -1};
    message.clear();
    message_ok = false;
    if (!source_) {
        message = "Cannot import " + name_ + ": " + error + ".";
        return;
    }
    // Every box the save uses into the same box.
    if (const auto boxes = save::summarize_save(source_->gci))
        for (std::size_t i = 0; i < boxes->size(); ++i)
            if ((*boxes)[i].used) into[i] = int(i);
}

std::vector<save::BoxMove> SaveImportPage::moves() const {
    std::vector<save::BoxMove> list;
    for (int i = 0; i < 4; ++i)
        if (into[std::size_t(i)] >= 0) list.push_back({i, into[std::size_t(i)]});
    return list;
}

bool SaveImportPage::clash() const {
    const auto list = moves();
    for (std::size_t a = 0; a < list.size(); ++a)
        for (std::size_t b = a + 1; b < list.size(); ++b)
            if (list[a].to == list[b].to) return true;
    return false;
}

} // namespace dw4::game
