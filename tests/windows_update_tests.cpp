// Asset-free Windows client checks. Exercise the private ZIP reader and the
// normal-exit installer on a synthetic package in a private temporary folder.
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "../src/game/windows_update.cpp"

#include <fstream>
#include <iostream>
#include <map>

// The worker's step without its network.
namespace dw4::update {
struct WindowsUpdaterTest {
    static void installed(WindowsUpdater& u, const std::filesystem::path& root, std::string release) {
        u.root_ = root;
        u.release_ = std::move(release);
    }
    static void figure(WindowsUpdater& u, const game::FormFile& file, const std::function<std::string()>& download) { u.get_figure(file, download); }
    static void found_nothing(WindowsUpdater& u) { u.report("You have the latest version."); }
};
} // namespace dw4::update

namespace {
using namespace dw4::update;
int checks{};

void check(bool ok, const char* message) {
    ++checks;
    if (!ok) throw std::runtime_error(message);
}

template<class F>
void rejected(F operation, const char* message) {
    try {
        operation();
    } catch (const std::runtime_error&) {
        return check(true, message);
    }
    check(false, message);
}

void feed() {
    check(version("0.2.10") > version("0.2.9.9") && version("0.2.9.1") > version("0.2.9"), "numeric order");
    for (auto s : {"", ".1.2", "0.2", "1.02.3", "0.2.9.", "0.2.10-rc", "0.2.010", "../0.2.9", "0.2.+5", "1.2.3.4.5", "1.2.4294967296"})
        rejected([&] { version(s); }, "malformed versions never become paths");
    const std::string json = R"({"draft":false,"prerelease":false,"tag_name":"v0.2.10","assets":[{"name":"DW4_PC-0.2.10-android-arm64.apk"},)"
                             R"({"name":"DW4_PC-0.2.10-windows-x64.zip","state":"uploaded","size":3,)"
                             R"("digest":"sha256:ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",)"
                             R"("browser_download_url":"https://github.com/Dekirai/DW4_PC/releases/download/v0.2.10/DW4_PC-0.2.10-windows-x64.zip"}]})";
    auto asset = select_asset(json, "0.2.9");
    check(asset && asset->tag == "v0.2.10" && asset->digest == sha256("abc") && asset->bytes == 3, "official stable asset");
    check(!select_asset(json, "0.2.10") && !select_asset(json, "0.2.11"), "never reinstall or downgrade");
    for (const auto& [from, to] : Files{{"draft\":false", "draft\":true"}, {"prerelease\":false", "prerelease\":true"},
            {"github.com", "elsewhere.example"}, {"size\":3", "size\":999999999999"}, {"sha256:b", "sha256:g"},
            {"sha256:b", "sha256:"}, {"uploaded", "pending"}, {"windows-x64", "windows-arm"}, {"v0.2.10", "0.2.10"}}) {
        auto changed = json;
        changed.replace(changed.find(from), from.size(), to);
        rejected([&] { select_asset(changed, "0.2.9"); }, "invalid asset");
    }
    check(redirect(L"https://release-assets.githubusercontent.com/object?key=abc%2F123").second == L"/object?key=abc%2F123",
          "signed GitHub download path retained");
    for (auto url : {L"http://release-assets.githubusercontent.com/file", L"https://objects.githubusercontent.com@host/file",
                     L"https://release-assets.githubusercontent.com.evil.example/a", L"https://elsewhere.example/", L"/test",
                     L"https://objects.githubusercontent.com/a\r\nx-header: injected"})
        rejected([&] { redirect(url); }, "redirect refused");
}

void append16(std::string& data, std::uint32_t n) {
    data += char(n);
    data += char(n >> 8);
}

void append32(std::string& data, std::uint32_t n) {
    append16(data, n);
    append16(data, n >> 16);
}

std::string mock_exe() {
    IMAGE_DOS_HEADER dos{};
    dos.e_magic = IMAGE_DOS_SIGNATURE;
    dos.e_lfanew = sizeof(dos);
    IMAGE_NT_HEADERS64 nt{};
    nt.Signature = IMAGE_NT_SIGNATURE;
    nt.FileHeader.Machine = IMAGE_FILE_MACHINE_AMD64;
    nt.FileHeader.Characteristics = IMAGE_FILE_EXECUTABLE_IMAGE;
    nt.OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR64_MAGIC;
    return std::string(reinterpret_cast<char*>(&dos), sizeof(dos)) + std::string(reinterpret_cast<char*>(&nt), sizeof(nt));
}

std::string package(std::string_view alternate = "LICENSE") {
    std::string local, catalog;
    for (auto name : kLayout) {
        if (name == "LICENSE") name = alternate;
        const std::string content = name.ends_with(".exe") ? mock_exe() : std::string(name);
        // Raw deflate, a single uncompressed block.
        std::string encoded(1, char(1));
        append16(encoded, unsigned(content.size()));
        append16(encoded, ~unsigned(content.size()));
        encoded += content;
        std::string fields;
        append16(fields, 20);
        append16(fields, 0);
        append16(fields, 8);
        append32(fields, 0);
        append32(fields, crc32(content));
        append32(fields, unsigned(encoded.size()));
        append32(fields, unsigned(content.size()));
        append16(fields, unsigned(name.size()));
        append16(fields, 0);
        append32(catalog, 0x02014b50);
        append16(catalog, 20);
        catalog += fields;
        catalog.append(10, '\0');
        append32(catalog, unsigned(local.size()));
        catalog += name;
        append32(local, 0x04034b50);
        local += fields;
        local += name;
        local += encoded;
    }
    std::string zip = local + catalog;
    append32(zip, 0x06054b50);
    append32(zip, 0);
    append16(zip, std::size(kLayout));
    append16(zip, std::size(kLayout));
    append32(zip, unsigned(catalog.size()));
    append32(zip, unsigned(local.size()));
    append16(zip, 0);
    return zip;
}

Files unpack_fixture(const std::string& zip) {
    return unpack({"v0.2.10", {}, sha256(zip), zip.size()}, zip);
}

Files archive() {
    auto zip = package();
    auto files = unpack_fixture(zip);
    check(files.size() == std::size(kLayout) && files.back().first == kGame && files.back().second == mock_exe(), "game last");
    check(!windows_x64("MZ") && !windows_x64(mock_exe().substr(0, 100)), "malformed executables");
    check(crc32("123456789") == 0xcbf43926, "ZIP CRC");
    rejected([&] { unpack({"v0.2.10", {}, sha256("other"), zip.size()}, zip); }, "digest mismatch");
    rejected([&] { unpack({"v0.2.10", {}, sha256(zip), zip.size() - 1}, zip); }, "size mismatch");
    for (const auto* path : {"../saves/x", "settings.ini", "tools/surprise.exe", "DW4_PC.exe", "docs\\PLAYER_GUIDE.md", "C:/file"})
        rejected([&] { unpack_fixture(package(path)); }, "unsafe, duplicate or unrecognized file");
    for (const auto n : {std::size_t(0), std::size_t(20), zip.size() - 1})
        rejected([&] { unpack_fixture(zip.substr(0, n)); }, "truncated archive");
    for (const auto offset : {std::size_t(0), std::size_t(8), std::size_t(41), std::size_t(46), zip.size() - 6, zip.size() - 14}) {
        auto broken = zip;
        broken[offset] ^= 0x10;
        rejected([&] { unpack_fixture(broken); }, "inconsistent, damaged or oversized archive");
    }
    return files;
}

std::string read(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void write(const fs::path& path, const std::string& content) {
    std::ofstream(path, std::ios::binary) << content;
}

// A small installation with files of the player, removed again at the end.
struct Installation {
    fs::path root = fs::temp_directory_path() / (L"dw4 update \u00c4 " + std::to_wstring(GetCurrentProcessId()));
    fs::path updates = root / ".dw4-update";

    Installation() {
        check(fs::create_directory(root), "fresh test folder");
        for (const auto* folder : {"saves", "lang/de", "mods"}) fs::create_directories(root / folder);
        for (const auto* file : {"DW4_PC.exe", "README.md", "settings.ini", "saves/save", "mods/my-mod", "lang/de/game.tsv"})
            write(root / file, "original");
    }
    Installation(const Installation&) = delete;
    Installation& operator=(const Installation&) = delete;
    ~Installation() {
        std::error_code ignored;
        fs::remove_all(root, ignored);
    }

    void update(const Files& files) const { install(root, "0.2.9", image_id(root), files); }

    // The last file of the swap cannot be moved while the game is held.
    void update_while_locked(const Files& files) const {
        HANDLE game = CreateFileW((root / kGame).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        check(game != INVALID_HANDLE_VALUE, "lock game for rollback test");
        rejected([&] { update(files); }, "last file locked");
        CloseHandle(game);
    }
};

// Every file with its content, and every folder: for "nothing has changed".
std::map<std::wstring, std::string> tree(const fs::path& folder) {
    std::map<std::wstring, std::string> result;
    for (const auto& entry : fs::recursive_directory_iterator(folder))
        result[entry.path().lexically_relative(folder).native()] = entry.is_directory() ? "(folder)" : read(entry.path());
    return result;
}

void apply(const Files& files) {
    const Installation game;
    const auto& root = game.root;
    game.update_while_locked(files);
    check(read(root / kGame) == "original" && read(root / "README.md") == "original" && read(root / "lang/de/game.tsv") == "original" &&
          !fs::exists(root / "dw4_catalog.exe"), "files restored and additions undone");
    check(fs::is_empty(game.updates), "a failed update leaves no backup folder and no lock");
    const auto old_id = image_id(root);
    game.update(files);
    check(image_id(root) != old_id, "stale download can detect an installation change");
    check(read(root / "settings.ini") == "original" && read(root / "saves/save") == "original" && read(root / "mods/my-mod") == "original",
          "settings, saves and mods preserved");
    for (const auto& [name, content] : files) check(read(root / name) == content, "new package installed");
    const auto backup = game.updates / "previous-0.2.9";
    check(read(backup / kGame) == "original" && read(backup / "lang/de/game.tsv") == "original", "backup preserved");
    const auto before = tree(root);
    rejected([&] { install(root, "0.2.9", old_id, files); }, "the installation changed since the download");
    check(tree(root) == before, "a stale download changes nothing");
}

// What a kill or a power loss leaves: every new file staged, the first
// `moved` files swapped, the next one saved but its new file not in place.
void cut_off(const Installation& game, const fs::path& backup, const Files& files, std::size_t moved) {
    for (std::size_t i = 0; i < files.size(); ++i) {
        const auto target = game.root / files[i].first, previous = backup / files[i].first;
        const auto pending = backup / (std::to_string(i) + ".tmp");
        fs::create_directories(target.parent_path());
        fs::create_directories(previous.parent_path());
        write(pending, files[i].second);
        if (i <= moved && fs::exists(target)) fs::rename(target, previous);
        if (i < moved) fs::rename(pending, target);
    }
}

// A folder of an earlier update must not block the next one, and nothing in
// it may be touched: it can hold the only copy of a player's own file.
void leftovers(const Files& files) {
    const Installation game;
    const auto& root = game.root;
    const auto folder = [&](const char* name) { return game.updates / name; };
    const auto translation = std::find_if(files.begin(), files.end(), [](const auto& file) { return file.first == "lang/de/game.tsv"; });
    check(translation != files.end(), "translation in the package");
    cut_off(game, folder("previous-0.2.9"), files, std::size_t(translation - files.begin()));
    check(read(folder("previous-0.2.9/lang/de/game.tsv")) == "original" && !fs::exists(root / "lang/de/game.tsv") &&
          read(root / kGame) == "original", "swap cut off at the player's own translation");
    const auto first = tree(folder("previous-0.2.9"));

    const auto before = tree(root);
    game.update_while_locked(files);
    check(tree(root) == before, "a failed update beside a leftover folder changes nothing");

    game.update(files);
    for (const auto& [name, content] : files) check(read(root / name) == content, "update installed after a cut-off swap");
    check(tree(folder("previous-0.2.9")) == first, "leftover folder untouched");
    check(read(folder("previous-0.2.9-2") / kGame) == "original" && !fs::exists(folder("previous-0.2.9-2/lang/de/game.tsv")),
          "second backup beside the first");
    const auto second = tree(folder("previous-0.2.9-2"));

    // The player goes back to 0.2.9 by hand, then a swap stops at its first file.
    write(root / kGame, "original again");
    cut_off(game, folder("previous-0.2.9-3"), files, 0);
    write(folder("previous-0.2.9-4"), "a file, not a folder");
    const auto third = tree(folder("previous-0.2.9-3"));
    game.update(files);
    check(read(root / kGame) == mock_exe() && read(folder("previous-0.2.9-5") / kGame) == "original again", "next free name");
    check(tree(folder("previous-0.2.9")) == first && tree(folder("previous-0.2.9-2")) == second &&
          tree(folder("previous-0.2.9-3")) == third && read(folder("previous-0.2.9-4")) == "a file, not a folder", "all leftovers untouched");
    for (const auto* file : {"settings.ini", "saves/save", "mods/my-mod"})
        check(read(root / file) == "original", "settings, saves and mods preserved");
}

void two_copies(const Files& files) {
    const Installation game;
    const auto path = game.updates / "update.lock";
    fs::create_directory(game.updates);
    HANDLE other = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    check(other != INVALID_HANDLE_VALUE, "another copy is updating");
    const auto before = tree(game.root);
    rejected([&] { game.update(files); }, "one swap at a time");
    check(tree(game.root) == before, "the second copy changes nothing");
    CloseHandle(other);
    check(fs::exists(path), "lock file left by a power loss");
    game.update(files);
    check(read(game.root / kGame) == mock_exe() && !fs::exists(path), "a lock file left behind does not block");
}

// The extra form's model comes on its own, from the running program's release.
// Why the model did not come stays beside "You have the latest version.", which alone says that all is well.
void figure_status() {
    const Installation game;
    const dw4::game::FormFile file{"figure.dw4form", 3, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"};
    WindowsUpdater updater;
    WindowsUpdaterTest::installed(updater, game.root, "0.4.0");
    WindowsUpdaterTest::figure(updater, file, []() -> std::string { throw std::runtime_error("GitHub unavailable."); });
    WindowsUpdaterTest::found_nothing(updater);
    check(updater.status() == "You have the latest version. The model of Kuzuhamon Maid Mode could not be downloaded: GitHub unavailable." &&
              updater.take_figure().empty(), "the player reads the reason");
    WindowsUpdaterTest::figure(updater, file, [] { return std::string("xyz"); });
    check(updater.status().find("Update verification failed") != std::string::npos && !fs::exists(game.root / file.name), "another file, too");
    WindowsUpdaterTest::figure(updater, file, [] { return std::string("abc"); });
    check(updater.status() == "You have the latest version." && updater.take_figure().size() == 3 && read(game.root / file.name) == "abc",
          "the next check brought it");
}

void figure(const Files& files) {
    const dw4::game::FormFile file{"figure.dw4form", 3, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"};
    const auto asset = figure_asset("0.4.0", file);
    check(asset.tag == "v0.4.0" && asset.path == "/Dekirai/DW4_PC/releases/download/v0.4.0/figure.dw4form" && asset.bytes == 3,
          "the running release's own file");
    rejected([&] { figure_asset("0.4.0/../v9.9.9", file); }, "no foreign release");
    verify(asset, "abc");
    for (const auto* body : {"abd", "ab", "abcd", ""}) rejected([&] { verify(asset, body); }, "only the file the code names");

    // An update by an older game, whose package has no such file, then this game's download.
    const Installation game;
    game.update(files);
    check(!fs::exists(game.root / file.name), "no package carries the model");
    check(save_figure(game.root, file, "abc") && read(game.root / file.name) == "abc", "the model is in place");
    write(game.root / file.name, "damaged");
    check(save_figure(game.root, file, "abc") && read(game.root / file.name) == "abc" &&
          !fs::exists(game.root / "figure.dw4form.tmp"), "a wrong file is replaced");
    const auto before = tree(game.root);
    HANDLE held = CreateFileW((game.root / file.name).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    check(held != INVALID_HANDLE_VALUE && !save_figure(game.root, file, "xyz"), "a file in use stays");
    CloseHandle(held);
    check(tree(game.root) == before && !save_figure(game.root / "missing", file, "abc"), "a failed write leaves nothing behind");
    // The next update leaves it alone: it is no file of the package.
    install(game.root, "0.4.0", image_id(game.root), files);
    check(read(game.root / file.name) == "abc", "the model stays through later updates");
}

} // namespace

int main() {
    try {
        feed();
        const auto files = archive();
        apply(files);
        leftovers(files);
        two_copies(files);
        figure(files);
        figure_status();
        WindowsUpdater updater;
        updater.start("0.2.9");
        check(updater.status().find("DW4_PC.exe") != std::string::npos, "non-installed tools stay offline");
        updater.finish(false);
        check(!updater.ready() && updater.take_figure().empty(), "no update pending after cancellation");
        std::cout << checks << " Windows update checks passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Windows update test after " << checks << " checks: " << e.what() << '\n';
        return 1;
    }
}
