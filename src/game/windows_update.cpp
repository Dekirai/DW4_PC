#include "windows_update.hpp"

#include "online/json.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <bcrypt.h>
#include <winhttp.h>

#include <stb_image.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <tuple>

namespace dw4::update {
namespace {
namespace fs = std::filesystem;
using Files = std::vector<std::pair<std::string, std::string>>;
constexpr std::size_t kMaxZip = 32u << 20;
constexpr std::size_t kMaxContents = 96u << 20;
constexpr char kGame[] = "DW4_PC.exe";
constexpr char kInvalidRelease[] = "No compatible Windows package. Check GitHub Releases.";
constexpr char kInvalidZip[] = "Invalid update package. Please update manually.";
constexpr char kInstallError[] = "Could not install the update. Check your game folder.";

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

// Compare distribution versions, not the CMake game version. A fourth
// component is allowed for patches. Never consume a branch or preview tag.
std::array<unsigned, 4> version(std::string_view text) {
    std::array<unsigned, 4> parts{};
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const auto dot = text.find('.');
        const auto part = text.substr(0, dot);
        require(!part.empty() && (part.size() == 1 || part.front() != '0'), kInvalidRelease);
        const auto end = part.data() + part.size();
        const auto [pos, error] = std::from_chars(part.data(), end, parts[i]);
        require(error == std::errc{} && pos == end, kInvalidRelease);
        if (dot == text.npos) {
            require(i >= 2, kInvalidRelease);
            return parts;
        }
        text.remove_prefix(dot + 1);
    }
    throw std::runtime_error(kInvalidRelease);
}

struct Asset {
    std::string tag, path, digest;
    std::size_t bytes{};
};

std::optional<Asset> select_asset(std::string_view json, std::string_view release) {
    const auto doc = game::online::json::parse(json);
    require(doc && (*doc)["draft"].flag() == false && (*doc)["prerelease"].flag() == false, kInvalidRelease);
    const auto tag = (*doc)["tag_name"].str().value_or("");
    require(tag.starts_with('v'), kInvalidRelease);
    const auto number = tag.substr(1);
    if (version(number) <= version(release)) return {};
    const auto filename = "DW4_PC-" + number + "-windows-x64.zip";
    const auto path = "/Dekirai/DW4_PC/releases/download/" + tag + "/" + filename;
    std::optional<Asset> result;
    for (const auto& entry : (*doc)["assets"].items) {
        if (entry["name"].str() != filename) continue;
        const auto digest = entry["digest"].str().value_or("");
        const auto size = entry["size"].u64().value_or(0);
        require(!result && entry["state"].str() == "uploaded" && entry["browser_download_url"].str() == "https://github.com" + path &&
                    size > 0 && size <= kMaxZip && digest.starts_with("sha256:") && digest.size() == 71 &&
                    digest.find_first_not_of("0123456789abcdef", 7) == digest.npos,
                kInvalidRelease);
        result = Asset{tag, path, digest.substr(7), std::size_t(size)};
    }
    require(result.has_value(), kInvalidRelease);
    return result;
}

std::string sha256(const std::string& data) {
    std::array<unsigned char, 32> hash{};
    require(BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0,
                       reinterpret_cast<PUCHAR>(const_cast<char*>(data.data())), ULONG(data.size()),
                       hash.data(), ULONG(hash.size())) == 0, "Could not verify the update.");
    constexpr char digits[] = "0123456789abcdef";
    std::string out;
    for (const auto byte : hash) {
        out += digits[byte >> 4];
        out += digits[byte & 15];
    }
    return out;
}

// Disable WinHTTP's automatic redirects. Only the download request can
// follow one hop from github.com to GitHub's HTTPS release asset storage.
std::pair<std::wstring, std::wstring> redirect(std::wstring_view url) {
    constexpr wchar_t prefix[] = L"https://";
    require(url.starts_with(prefix) && url.find_first_of(L"\\#") == url.npos &&
                std::all_of(url.begin(), url.end(), [](wchar_t c) { return c > 32 && c < 127; }), kInvalidRelease);
    url.remove_prefix(std::size(prefix) - 1);
    const auto slash = url.find('/');
    const auto host = url.substr(0, slash);
    require(slash != url.npos && (host == L"release-assets.githubusercontent.com" || host == L"objects.githubusercontent.com"),
            kInvalidRelease);
    return {std::wstring(host), std::wstring(url.substr(slash))};
}

using Internet = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;

std::string fetch(std::stop_token stop, const Asset* asset = nullptr) {
    constexpr char error[] = "GitHub unavailable. Check your connection and try again.";
    auto until = std::chrono::steady_clock::now() + std::chrono::minutes(2);
    Internet session(WinHttpOpen(L"DW4_PC/Updater", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0), WinHttpCloseHandle);
    require(session && WinHttpSetTimeouts(session.get(), 3000, 4000, 4000, 5000), error);
    std::wstring host = L"api.github.com", path = L"/repos/Dekirai/DW4_PC/releases/latest";
    if (asset) {
        host = L"github.com";
        path.assign(asset->path.begin(), asset->path.end());
    }
    for (int hop = 0; ; ++hop) {
        require(!stop.stop_requested(), error);
        Internet connection(WinHttpConnect(session.get(), host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0), WinHttpCloseHandle);
        require(bool(connection), error);
        Internet request(WinHttpOpenRequest(connection.get(), L"GET", path.c_str(), nullptr, nullptr, nullptr, WINHTTP_FLAG_SECURE),
                         WinHttpCloseHandle);
        DWORD flags = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
        require(request && WinHttpSetOption(request.get(), WINHTTP_OPTION_DISABLE_FEATURE, &flags, sizeof(flags)) &&
                    WinHttpSendRequest(request.get(), nullptr, 0, nullptr, 0, 0, 0) && !stop.stop_requested() &&
                    WinHttpReceiveResponse(request.get(), nullptr), error);
        DWORD code{}, size = sizeof(code);
        require(WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &size, nullptr), error);
        if (asset && !hop && (code == 302 || code == 307)) {
            std::array<wchar_t, 8192> location{};
            size = sizeof(location);
            require(WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_LOCATION, nullptr, location.data(), &size, nullptr), error);
            std::tie(host, path) = redirect({location.data(), size / sizeof(wchar_t)});
            continue;
        }
        require(code == 200, error);
        const auto limit = asset ? asset->bytes : 512u << 10;
        std::string body;
        body.reserve(limit);
        std::array<char, 32768> chunk{};
        for (;;) {
            DWORD read{};
            require(!stop.stop_requested() && std::chrono::steady_clock::now() < until &&
                        WinHttpReadData(request.get(), chunk.data(), DWORD(chunk.size()), &read) && read <= limit - body.size(), error);
            if (!read) return body;
            body.append(chunk.data(), read);
        }
    }
}

// scripts/package_windows.ps1 writes this small, flat set of regular files
// as ZIP32, without data descriptors, comments or extra fields. Accept only
// these destinations, exactly once. No filename is taken on trust from the
// archive. A future layout change requires a manual update on old clients.
constexpr std::string_view kLayout[] = {
    kGame, "dw4_catalog.exe", "README.md", "LICENSE", "THIRD_PARTY_NOTICES.md",
    "licenses/SDL.txt", "licenses/imgui.txt", "licenses/stb.txt", "licenses/zstd.txt",
    "licenses/enbrip-MIT.txt", "licenses/pl_mpeg-MIT.txt", "docs/PLAYER_GUIDE.md",
    "tools/verify_game.py", "lang/de/game.tsv", "lang/de/language.ini", "lang/de/textures.tsv", "lang/pal_map.tsv"
};

std::uint32_t crc32(std::string_view data) {
    std::uint32_t crc = ~0u;
    for (const unsigned char byte : data) {
        crc ^= byte;
        for (int i = 0; i < 8; ++i) crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0u);
    }
    return ~crc;
}

bool windows_x64(std::string_view file) {
    if (file.size() < sizeof(IMAGE_DOS_HEADER)) return false;
    IMAGE_DOS_HEADER dos{};
    std::memcpy(&dos, file.data(), sizeof(dos));
    if (dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew < LONG(sizeof(dos)) ||
        std::size_t(dos.e_lfanew) > file.size() || file.size() - dos.e_lfanew < sizeof(IMAGE_NT_HEADERS64)) return false;
    IMAGE_NT_HEADERS64 nt{};
    std::memcpy(&nt, file.data() + dos.e_lfanew, sizeof(nt));
    return nt.Signature == IMAGE_NT_SIGNATURE && nt.FileHeader.Machine == IMAGE_FILE_MACHINE_AMD64 &&
           (nt.FileHeader.Characteristics & (IMAGE_FILE_EXECUTABLE_IMAGE | IMAGE_FILE_DLL)) == IMAGE_FILE_EXECUTABLE_IMAGE &&
           nt.OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC;
}

void verify(const Asset& asset, const std::string& body) {
    require(body.size() == asset.bytes && body.size() <= kMaxZip && sha256(body) == asset.digest,
            "Update verification failed. Please try again later.");
}

Files unpack(const Asset& asset, const std::string& body) {
    verify(asset, body);
    const std::string_view zip = body;
    auto word = [&](std::size_t at) -> std::uint32_t {
        require(at + 2 <= zip.size(), kInvalidZip);
        return std::uint8_t(zip[at]) | (std::uint32_t(std::uint8_t(zip[at + 1])) << 8);
    };
    auto dword = [&](std::size_t at) { return word(at) | (word(at + 2) << 16); };
    require(zip.size() >= 22, kInvalidZip);
    const auto end = zip.size() - 22;
    require(dword(end) == 0x06054b50 && dword(end + 4) == 0 && word(end + 8) == std::size(kLayout) &&
                word(end + 10) == std::size(kLayout) && word(end + 20) == 0, kInvalidZip);
    const std::size_t directory = dword(end + 16);
    require(directory + dword(end + 12) == end, kInvalidZip);
    std::size_t local = 0, record = directory, capacity = kMaxContents;
    Files files;
    for (const auto name : kLayout) {
        require(record + 46 + name.size() <= end && dword(record) == 0x02014b50 && word(record + 8) == 0 &&
                    word(record + 28) == name.size() && dword(record + 30) == 0 && word(record + 34) == 0 &&
                    dword(record + 42) == local && zip.substr(record + 46, name.size()) == name, kInvalidZip);
        const std::size_t start = local + 30 + name.size();
        const std::size_t packed = dword(record + 20), bytes = dword(record + 24);
        require(bytes && bytes <= capacity && packed && start + packed <= directory && dword(local) == 0x04034b50 &&
                    zip.substr(local + 6, 24) == zip.substr(record + 8, 24) && zip.substr(local + 30, name.size()) == name, kInvalidZip);
        const auto method = word(record + 10);
        std::string content(bytes, '\0');
        if (method == 0 && packed == bytes) {
            content.assign(zip.substr(start, bytes));
        } else {
            // Fixed destination buffer, supplied by the game's PNG decoder.
            require(method == 8 && stbi_zlib_decode_noheader_buffer(content.data(), int(bytes), zip.data() + start, int(packed)) == int(bytes),
                    kInvalidZip);
        }
        require(crc32(content) == dword(record + 16), kInvalidZip);
        if (name.ends_with(".exe")) require(windows_x64(content), kInvalidZip);
        files.emplace_back(name, std::move(content));
        capacity -= bytes;
        local = start + packed;
        record += 46 + name.size();
    }
    require(local == directory && record == end, kInvalidZip);
    std::rotate(files.begin(), files.begin() + 1, files.end()); // swap the running game last
    return files;
}

// Same-volume renames work for a running Windows image. Stage every file
// first, keep the old files for manual recovery and custom translations,
// and undo the moves in reverse order if any destination is locked.
void directory(const fs::path& path) {
    if (CreateDirectoryW(path.c_str(), nullptr)) return;
    const auto flags = GetFileAttributesW(path.c_str());
    require(flags != INVALID_FILE_ATTRIBUTES && (flags & FILE_ATTRIBUTE_DIRECTORY) && !(flags & FILE_ATTRIBUTE_REPARSE_POINT),
            kInstallError);
}

struct Replacement {
    fs::path target, previous, pending;
    bool created{}, saved{}, installed{};
};

// If the player manually changed the installation while the game was
// running, never install an older pending download on top of it.
std::array<std::uint32_t, 5> image_id(const fs::path& root) {
    const auto flags = GetFileAttributesW(root.c_str());
    require(flags != INVALID_FILE_ATTRIBUTES && (flags & FILE_ATTRIBUTE_DIRECTORY) && !(flags & FILE_ATTRIBUTE_REPARSE_POINT),
            kInstallError);
    HANDLE file = CreateFileW((root / kGame).c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    require(file != INVALID_HANDLE_VALUE, kInstallError);
    BY_HANDLE_FILE_INFORMATION info{};
    const bool ok = GetFileInformationByHandle(file, &info);
    CloseHandle(file);
    require(ok && !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)), kInstallError);
    return {info.dwVolumeSerialNumber, info.nFileIndexHigh, info.nFileIndexLow,
            info.ftLastWriteTime.dwHighDateTime, info.ftLastWriteTime.dwLowDateTime};
}

// One swap at a time: two running copies of the game may quit together.
// Windows lets go of the file and removes it even when the game is killed.
// One left over by a power loss is opened again, so it never blocks.
using SwapLock = std::unique_ptr<void, decltype(&CloseHandle)>;

SwapLock lock_swap(const fs::path& updates) {
    HANDLE file = CreateFileW((updates / "update.lock").c_str(), GENERIC_WRITE | DELETE, 0, nullptr, OPEN_ALWAYS,
                              FILE_FLAG_DELETE_ON_CLOSE | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    require(file != INVALID_HANDLE_VALUE, kInstallError);
    return SwapLock(file, CloseHandle);
}

// The folder of this version can be there already: the player went back to
// it after an update, or a swap was cut off. It may hold the only copy of a
// player's own file, so never reuse, change or delete it. Take a free name:
// previous-0.2.9, then previous-0.2.9-2, previous-0.2.9-3 and so on.
fs::path backup_folder(const fs::path& updates, const std::string& release) {
    const auto name = "previous-" + release;
    for (int n = 1; n < 1000; ++n) {
        const auto folder = updates / (n == 1 ? name : name + "-" + std::to_string(n));
        if (CreateDirectoryW(folder.c_str(), nullptr)) return folder;
        if (GetLastError() != ERROR_ALREADY_EXISTS) break;
    }
    throw std::runtime_error(kInstallError);
}

void install(const fs::path& root, const std::string& release, const std::array<std::uint32_t, 5>& image, const Files& files) {
    version(release);
    const auto updates = root / ".dw4-update";
    directory(updates);
    const auto lock = lock_swap(updates);
    // Under the lock: another copy may have finished its update just now.
    require(image_id(root) == image, kInstallError);
    const auto backup = backup_folder(updates, release);
    std::vector<Replacement> moves;
    for (const auto& [name, contents] : files) {
        moves.push_back({root / name, backup / name, backup / (std::to_string(moves.size()) + ".tmp")});
    }
    try {
        for (const auto* folder : {"licenses", "docs", "tools", "lang", "lang/de"}) {
            directory(root / folder);
            directory(backup / folder);
        }
        for (std::size_t i = 0; i < moves.size(); ++i) {
            auto& m = moves[i];
            const auto flags = GetFileAttributesW(m.target.c_str());
            if (flags != INVALID_FILE_ATTRIBUTES)
                require(!(flags & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_READONLY)), kInstallError);
            else
                require(GetLastError() == ERROR_FILE_NOT_FOUND, kInstallError);
            HANDLE f = CreateFileW(m.pending.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
            require(f != INVALID_HANDLE_VALUE, kInstallError);
            m.created = true;
            const auto& content = files[i].second;
            DWORD written{};
            const bool ok = WriteFile(f, content.data(), DWORD(content.size()), &written, nullptr) && written == content.size() && FlushFileBuffers(f);
            require(CloseHandle(f) && ok, kInstallError);
        }
        for (auto& m : moves) {
            m.saved = MoveFileExW(m.target.c_str(), m.previous.c_str(), MOVEFILE_WRITE_THROUGH);
            if (!m.saved) require(GetLastError() == ERROR_FILE_NOT_FOUND, kInstallError);
            require(MoveFileExW(m.pending.c_str(), m.target.c_str(), MOVEFILE_WRITE_THROUGH), kInstallError);
            m.installed = true;
        }
    } catch (...) {
        for (auto it = moves.rbegin(); it != moves.rend(); ++it) {
            if (it->saved)
                MoveFileExW(it->previous.c_str(), it->target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
            else if (it->installed)
                DeleteFileW(it->target.c_str());
            if (it->created && !it->installed) DeleteFileW(it->pending.c_str());
        }
        // Never remove non-empty folders. Any file we could not restore
        // remains available in the backup.
        for (const auto* folder : {"lang/de", "lang", "tools", "docs", "licenses"}) RemoveDirectoryW((backup / folder).c_str());
        RemoveDirectoryW(backup.c_str());
        throw;
    }
}

// The zip never holds the extra form's model: it is built from the public
// code alone, and the updaters up to 0.3.2 refuse a zip with one more file.
// So whoever has it not yet, after such an update or a first install, gets it
// from the running program's own release. The code names its size and hash.
Asset figure_asset(const std::string& release, const game::FormFile& file) {
    version(release);
    const auto tag = "v" + release;
    return {tag, "/Dekirai/DW4_PC/releases/download/" + tag + "/" + file.name, std::string(file.sha256), file.bytes};
}

// For the next starts. In a folder without write access this run still plays
// with the bytes it has.
bool save_figure(const fs::path& root, const game::FormFile& file, const std::string& body) {
    const auto target = root / file.name, pending = root / (std::string(file.name) + ".tmp");
    HANDLE f = CreateFileW(pending.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD written{};
    const bool ok = WriteFile(f, body.data(), DWORD(body.size()), &written, nullptr) && written == body.size() && FlushFileBuffers(f);
    if (CloseHandle(f) && ok && MoveFileExW(pending.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
    DeleteFileW(pending.c_str());
    return false;
}

fs::path game_folder() {
    std::wstring name(32768, L'\0');
    const auto n = GetModuleFileNameW(nullptr, name.data(), DWORD(name.size()));
    if (!n || n >= name.size()) return {};
    name.resize(n);
    const fs::path exe(name);
    if (_wcsicmp(exe.filename().c_str(), L"DW4_PC.exe") != 0) return {};
    return exe.parent_path();
}

} // namespace

WindowsUpdater::~WindowsUpdater() {
    finish(false);
}

void WindowsUpdater::report(std::string message) {
    std::lock_guard lock(mutex_);
    message_ = std::move(message);
}

std::string WindowsUpdater::status() const {
    std::lock_guard lock(mutex_);
    return figure_problem_.empty() ? message_ : message_ + " " + figure_problem_;
}

// On its own: without it the game plays on, and the next check asks again.
void WindowsUpdater::get_figure(const game::FormFile& figure, const std::function<std::string()>& download) {
    std::string problem;
    try {
        const auto body = download();
        verify(figure_asset(release_, figure), body);
        const bool saved = save_figure(root_, figure, body);
        std::fprintf(stderr, "%s downloaded%s\n", figure.name, saved ? "" : " (it could not be saved in the game folder)");
        figure_.assign(body.begin(), body.end());
        figure_ready_.store(true);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s: %s\n", figure.name, error.what());
        problem = std::string("The model of Kuzuhamon Maid Mode could not be downloaded: ") + error.what();
    }
    std::lock_guard lock(mutex_);
    figure_problem_ = std::move(problem);
}

bool WindowsUpdater::ready() const {
    // The host thread may inspect the worker's result once it publishes
    // completion. Only start() and finish() on the host can reset it.
    return !checking_.load() && !files_.empty();
}

std::vector<std::uint8_t> WindowsUpdater::take_figure() {
    if (!figure_ready_.load()) return {};
    auto bytes = std::move(figure_);
    figure_.clear();
    figure_ready_.store(false);
    return bytes;
}

void WindowsUpdater::start(std::string release, const game::FormFile* figure) {
    if (checking_.load() || !files_.empty()) return;
    try {
        root_ = game_folder();
        if (root_.empty()) return report("Updates are available in the installed DW4_PC.exe.");
        image_ = image_id(root_);
        release_ = std::move(release);
        checking_.store(true);
        report("Checking GitHub for updates...");
        {
            std::lock_guard lock(mutex_);
            figure_problem_.clear();
        }
        if (figure_ready_.load()) figure = nullptr; // (here already, not taken yet)
        worker_ = std::jthread([this, figure](std::stop_token stop) {
            if (figure) get_figure(*figure, [&] {
                const auto asset = figure_asset(release_, *figure);
                return fetch(stop, &asset);
            });
            try {
                const auto asset = select_asset(fetch(stop), release_);
                if (asset) {
                    report("Downloading " + asset->tag + "...");
                    auto content = fetch(stop, &*asset);
                    report("Verifying " + asset->tag + "...");
                    files_ = unpack(*asset, content);
                    report(asset->tag + " ready. Close the game normally to install.");
                } else {
                    report("You have the latest version.");
                }
            } catch (const std::runtime_error& error) {
                report(error.what());
            } catch (...) {
                report("Could not check for updates.");
            }
            checking_.store(false);
        });
    } catch (...) {
        checking_.store(false);
        report("Could not start the update check.");
    }
}

void WindowsUpdater::finish(bool apply) {
    if (worker_.joinable()) {
        worker_.request_stop();
        worker_.join();
    }
    if (apply && !files_.empty()) {
        try {
            install(root_, release_, image_, files_);
            report("Update installed.");
        } catch (...) {
            report(kInstallError);
            std::fprintf(stderr, "%s\n", kInstallError);
        }
    }
    files_.clear();
}

} // namespace dw4::update
