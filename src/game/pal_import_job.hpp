#pragma once

// The import of the official PAL PlayStation 2 text (docs/L10N_PS2.md 8,
// dw4/i18n/pal_import.hpp) as the game runs it: the player picks the disc
// image (SDL's file dialog; Android: the system picker, a content:// URI),
// a worker thread reads it in place and writes the packs "Deutsch (PAL)",
// "Español (PAL)" and "Italiano (PAL)" into data/lang/ of the game's own
// folder (app_root(): never the program's lang/, which an update replaces).
// The game keeps running meanwhile; the F1 menus show the progress and the
// result. Host presentation state only, like the languages themselves.
#include "dw4/i18n/pal_import.hpp"

#include <atomic>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

struct SDL_Window;

namespace dw4::game {

// A disc image by its path or an Android content:// URI, through
// SDL_IOStream (the reads of one thread). Throws ImportError when it cannot
// be opened.
i18n::pal::ImageReader sdl_image_reader(const std::string& source);

// Where the import reads its map and the fan translation and where it
// writes: lang_root is the program's lang/ (pal_map.tsv, de/game.tsv,
// de/textures.tsv), out_root data/lang of the game's folder.
struct PalImportPaths {
    std::filesystem::path lang_root, out_root;
};
// The whole import of one image on the calling thread, the files written;
// throws ImportError with the player's message.
i18n::pal::ImportResult run_pal_import(const std::string& source, const PalImportPaths& paths, std::atomic<float>* progress,
                                       const std::atomic<bool>* cancel);
// The player's sentence for a finished import ("Imported Deutsch (PAL), ...").
std::string describe_pal_import(const i18n::pal::ImportResult& result);

class PalImportJob {
public:
    PalImportJob();
    ~PalImportJob();
    PalImportJob(const PalImportJob&) = delete;
    PalImportJob& operator=(const PalImportJob&) = delete;
    // The file dialog (asynchronous: the choice starts the worker at the
    // next poll). Nothing while one runs or a dialog is open.
    void choose(SDL_Window* window, PalImportPaths paths);
    // Starts the worker on an image (also test runs: DW4_PAL_IMPORT).
    void start(std::string source, PalImportPaths paths);
    bool running() const { return running_.load(); }
    float progress() const { return progress_.load(); }
    void cancel() { cancel_.store(true); }
    // Each frame: starts a chosen image; once the worker finished, its
    // outcome (the caller reads the languages again).
    struct Outcome {
        bool ok = false;
        std::string message;            // the player's sentence
        std::vector<std::string> notes; // the log's lines
    };
    std::optional<Outcome> poll();
    // What the menus show under the language: the progress, else the last
    // outcome of this run (empty before the first); `failed` the outcome's tone.
    std::string status(bool* failed = nullptr) const;

private:
    struct Mailbox; // the dialog's answer (its callback may come on any thread, even after this job)
    void join();
    std::shared_ptr<Mailbox> mailbox_;
    std::thread worker_;
    std::atomic<bool> running_{false}, finished_{false}, cancel_{false};
    std::atomic<float> progress_{0.0f};
    mutable std::mutex mutex_;
    Outcome outcome_;  // the worker's (under mutex_)
    Outcome shown_;    // the last one poll() handed out
    bool has_shown_ = false;
};

} // namespace dw4::game
