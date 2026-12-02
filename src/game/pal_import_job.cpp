#include "pal_import_job.hpp"

#include "dw4/i18n/language_pack.hpp"

#include <SDL3/SDL.h>

#include <fstream>
#include <sstream>

namespace dw4::game {
namespace pal = i18n::pal;

namespace {

std::string read_text(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

} // namespace

pal::ImageReader sdl_image_reader(const std::string& source) {
    // (A folder: SDL's own message would be the system's, in its language.)
    bool folder = false;
    try {
        std::error_code error;
        folder = std::filesystem::is_directory(i18n::path_from_utf8(source), error);
    } catch (const std::exception&) {
        // (A name the file system cannot take: SDL's open says why.)
    }
    if (folder) throw pal::ImportError("This is a folder: choose the disc image file itself (.iso).");
    SDL_IOStream* opened = SDL_IOFromFile(source.c_str(), "rb");
    if (!opened) throw pal::ImportError(std::string("The chosen file cannot be read: ") + SDL_GetError());
    std::shared_ptr<SDL_IOStream> io(opened, [](SDL_IOStream* stream) { SDL_CloseIO(stream); });
    const Sint64 size = SDL_GetIOSize(io.get());
    if (size <= 0) throw pal::ImportError("The chosen file cannot be read from any place (a stream without a size); copy the image to the device first.");
    pal::ImageReader reader;
    reader.size = std::uint64_t(size);
    reader.read = [io](std::uint64_t offset, std::span<std::uint8_t> out) {
        if (SDL_SeekIO(io.get(), Sint64(offset), SDL_IO_SEEK_SET) != Sint64(offset))
            throw pal::ImportError("The disc image is damaged or incomplete (a seek failed). Check the copy and import once more.");
        std::size_t got = 0;
        while (got < out.size()) {
            const std::size_t n = SDL_ReadIO(io.get(), out.data() + got, out.size() - got);
            if (n == 0) throw pal::ImportError("The disc image is damaged or incomplete (a read failed). Check the copy and import once more.");
            got += n;
        }
    };
    return reader;
}

pal::ImportResult run_pal_import(const std::string& source, const PalImportPaths& paths, std::atomic<float>* progress,
                                 const std::atomic<bool>* cancel) {
    const auto map = read_text(paths.lang_root / "pal_map.tsv");
    if (map.empty()) throw pal::ImportError("The game's PAL map (lang/pal_map.tsv) is missing: reinstall the game.");
    const auto fan = read_text(paths.lang_root / "de" / "game.tsv");
    const auto image = sdl_image_reader(source);
    pal::ImportOptions options;
    options.map_tsv = map;
    options.fan_tsv = fan;
    options.progress = progress;
    options.cancel = cancel;
    auto result = pal::import_disc(image, options);
    std::error_code error;
    const auto textures = paths.lang_root / "de" / "textures.tsv";
    pal::write_languages(result, paths.out_root, std::filesystem::is_regular_file(textures, error) ? textures : std::filesystem::path());
    return result;
}

std::string describe_pal_import(const pal::ImportResult& result) {
    std::string names;
    std::size_t failed = 0, changed = 0;
    for (const auto& language : result.languages) {
        if (!names.empty()) names += ", ";
        names += language.name;
        failed += language.failed;
        changed += language.fan_changed;
    }
    std::string text = "Imported " + names + ": choose one under Language.";
    if (failed)
        text += " " + std::to_string(failed) + " texts on the disc were not the ones the game expects: they show the fan translation "
                "(German) or English instead.";
    if (changed)
        text += " " + std::to_string(changed) + " rows of lang/de/game.tsv are not the game's own (an edited file): they show as "
                "written there.";
    return text;
}

struct PalImportJob::Mailbox {
    std::mutex mutex;
    std::optional<std::string> chosen;
    bool open = false;
    PalImportPaths paths;
};

PalImportJob::PalImportJob() : mailbox_(std::make_shared<Mailbox>()) {}

PalImportJob::~PalImportJob() {
    cancel_.store(true);
    join();
}

void PalImportJob::join() {
    if (worker_.joinable()) worker_.join();
}

void PalImportJob::choose(SDL_Window* window, PalImportPaths paths) {
    if (running()) return;
    {
        std::lock_guard lock(mailbox_->mutex);
        if (mailbox_->open) return;
        mailbox_->open = true;
        mailbox_->paths = std::move(paths);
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
    // ("*": Android's picker knows no MIME type for .iso and would hide it.)
    static const SDL_DialogFileFilter filters[] = {{"All files", "*"}};
    SDL_ShowOpenFileDialog(callback, new std::shared_ptr<Mailbox>(mailbox_), window, filters, 1, nullptr, false);
#else
    static const SDL_DialogFileFilter filters[] = {{"PlayStation 2 disc image", "iso"}, {"All files", "*"}};
    SDL_ShowOpenFileDialog(callback, new std::shared_ptr<Mailbox>(mailbox_), window, filters, 2, nullptr, false);
#endif
}

void PalImportJob::start(std::string source, PalImportPaths paths) {
    if (running()) return;
    join();
    running_.store(true);
    finished_.store(false);
    cancel_.store(false);
    progress_.store(0.0f);
    worker_ = std::thread([this, source = std::move(source), paths = std::move(paths)] {
        Outcome outcome;
        try {
            const auto result = run_pal_import(source, paths, &progress_, &cancel_);
            outcome.ok = true;
            outcome.message = describe_pal_import(result);
            outcome.notes = result.notes;
            outcome.notes.push_back("written into " + i18n::path_to_utf8(paths.out_root));
        } catch (const pal::ImportError& error) {
            outcome.message = error.what();
        } catch (const std::exception& error) {
            outcome.message = std::string("The import failed: ") + error.what();
        }
        {
            std::lock_guard lock(mutex_);
            outcome_ = std::move(outcome);
        }
        finished_.store(true);
        running_.store(false);
    });
}

std::optional<PalImportJob::Outcome> PalImportJob::poll() {
    std::optional<std::string> chosen;
    PalImportPaths paths;
    {
        std::lock_guard lock(mailbox_->mutex);
        chosen.swap(mailbox_->chosen);
        paths = mailbox_->paths;
    }
    if (chosen && !running()) start(std::move(*chosen), std::move(paths));
    if (!finished_.load() || running()) return std::nullopt;
    finished_.store(false);
    join();
    std::lock_guard lock(mutex_);
    shown_ = outcome_;
    has_shown_ = true;
    return shown_;
}

std::string PalImportJob::status(bool* failed) const {
    if (failed) *failed = false;
    if (running()) return "Reading the PAL disc's text... " + std::to_string(int(progress() * 100.0f)) + " %";
    if (!has_shown_) return {};
    if (failed) *failed = !shown_.ok;
    return shown_.message;
}

} // namespace dw4::game
