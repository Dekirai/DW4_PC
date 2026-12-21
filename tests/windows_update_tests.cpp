// Asset-free Windows client checks. Exercise the private ZIP reader and the
// normal-exit installer on a synthetic package in a private temporary folder.
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "../src/game/windows_update.cpp"

#include <fstream>
#include <iostream>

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

void apply(const Files& files) {
    const auto root = fs::temp_directory_path() / (L"dw4 update \u00c4 " + std::to_wstring(GetCurrentProcessId()));
    check(fs::create_directory(root), "fresh test folder");
    fs::create_directories(root / "saves");
    fs::create_directories(root / "lang/de");
    fs::create_directories(root / "mods");
    for (const auto* file : {"DW4_PC.exe", "README.md", "settings.ini", "saves/save", "mods/my-mod", "lang/de/game.tsv"})
        std::ofstream(root / file) << "original";
    HANDLE game = CreateFileW((root / kGame).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    check(game != INVALID_HANDLE_VALUE, "lock game for rollback test");
    rejected([&] { install(root, "0.2.9", files); }, "last file locked");
    CloseHandle(game);
    check(read(root / kGame) == "original" && read(root / "README.md") == "original" && read(root / "lang/de/game.tsv") == "original" &&
          !fs::exists(root / "dw4_catalog.exe"), "files restored and additions undone");
    const auto old_id = image_id(root);
    install(root, "0.2.9", files);
    check(image_id(root) != old_id, "stale download can detect an installation change");
    check(read(root / "settings.ini") == "original" && read(root / "saves/save") == "original" && read(root / "mods/my-mod") == "original",
          "settings, saves and mods preserved");
    for (const auto& [name, content] : files) check(read(root / name) == content, "new package installed");
    const auto backup = root / ".dw4-update/previous-0.2.9";
    check(read(backup / kGame) == "original" && read(backup / "lang/de/game.tsv") == "original", "backup preserved");
    rejected([&] { install(root, "0.2.9", files); }, "cannot overwrite an existing backup");
    fs::remove_all(root);
}

} // namespace

int main() {
    try {
        feed();
        apply(archive());
        WindowsUpdater updater;
        updater.start("0.2.9");
        check(updater.status().find("DW4_PC.exe") != std::string::npos, "non-installed tools stay offline");
        updater.finish(false);
        check(!updater.ready(), "no update pending after cancellation");
        std::cout << checks << " Windows update checks passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Windows update test after " << checks << " checks: " << e.what() << '\n';
        return 1;
    }
}
