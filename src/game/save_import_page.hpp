#pragma once

// Importing a GameCube save through the system's file picker (F1 > Saves >
// "Import a GameCube save", the console menu: docs/CONSOLE_MENU.md,
// docs/PLAYER_GUIDE.md "Saves"). Android's picker answers with a content://
// URI that no std::ifstream opens; SDL_IOFromFile opens it (the disc import's
// way, game_main.cpp import_disc) as it opens a plain path, so the file is
// read through SDL into memory and parsed there
// (save::parse_import: GCI, GCS, SAV, memory card images). A GCI folder (a
// plain path only: the PC's typed path) goes through save::load_import.
#include "dw4/save_import.hpp"

#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_video.h>

#include <array>
#include <cstddef>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace dw4::game {

// The largest file read (a memory card image of 2043 blocks is 16 MiB).
inline constexpr std::size_t kMaxImportBytes = std::size_t(64) << 20;

// The save in a stream (read to its end, at most kMaxImportBytes).
std::optional<save::ImportSource> read_import_stream(SDL_IOStream* in, std::string& error);
// The save in the file at `path_or_uri` (a path, a GCI folder or a content://
// URI); `ImportSource::file` keeps what was given.
std::optional<save::ImportSource> read_import_source(const std::string& path_or_uri, std::string& error);
// What the page calls the chosen file: a path's file name, a URI's last
// segment with its %XX escapes decoded ("msf:1000001234", "primary:DW4/x.gci").
std::string import_display_name(const std::string& path_or_uri);

// The page's state: the picker's answer, the preview, the boxes chosen, the
// slot, the last outcome. The picker answers on another thread (a mailbox).
class SaveImportPage {
public:
    SaveImportPage();
    // Opens the system's file picker (all files: Android knows no MIME type
    // for .gci / .gcs / .sav / .raw / .gcp and would hide them).
    void choose(SDL_Window* window);
    bool picking() const;
    // A finished pick: reads it (the page calls this before it builds);
    // true when there was one (the page logs it).
    bool poll();
    // Reads and previews a file (the picker's answer; test runs:
    // DW4_MENU_IMPORT).
    void load(const std::string& path_or_uri);

    const std::optional<save::ImportSource>& source() const { return source_; }
    const std::string& name() const { return name_; }
    // Per box of the source: -1 left out, else the box it goes into (0..3).
    std::array<int, 4> into{-1, -1, -1, -1};
    int slot = 0;          // 0 slot A, 1 slot B
    std::string message;   // the last read's or import's outcome
    bool message_ok = false;
    // The chosen boxes as moves; clash(): two boxes go into the same box.
    std::vector<save::BoxMove> moves() const;
    bool clash() const;

private:
    struct Mailbox {
        std::mutex mutex;
        bool open = false;
        std::optional<std::string> chosen;
    };
    std::shared_ptr<Mailbox> mailbox_;
    std::optional<save::ImportSource> source_;
    std::string name_;
};

} // namespace dw4::game
