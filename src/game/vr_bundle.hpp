#pragma once

#include <windows.h>
#include <shlobj.h>

#include <cstring>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace dw4::game {

// OpenVR's loader needs a real DLL, and SteamVR Input resolves binding URLs
// relative to the action manifest. Keep one immutable copy per release build.
class VrBundle {
    using Path = std::filesystem::path;
    using Handle = std::unique_ptr<void, decltype(&CloseHandle)>;
    Path root_;
    std::vector<Handle> locks_;

    static void require(bool ok) {
        if (!ok) throw std::runtime_error(
            "Cannot prepare or verify the SteamVR files. Close the game and check the folder "
            "%LOCALAPPDATA%\\DW4_PC\\SteamVR\\" DW4_VR_CACHE_ID ".");
    }

    // Keep the directory chain in place and the verified files read-only
    // through DLL loading and the later reads by SteamVR Input.
    void directory(const Path& path) {
        require(CreateDirectoryW(path.c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS);
        const auto h = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                   nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        require(h != INVALID_HANDLE_VALUE);
        Handle lock(h, CloseHandle);
        BY_HANDLE_FILE_INFORMATION info{};
        require(GetFileInformationByHandle(h, &info) &&
                (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) == FILE_ATTRIBUTE_DIRECTORY);
        locks_.push_back(std::move(lock));
    }

    // Never truncate an existing cache entry. Two games may start together.
    // Each publishes a complete file or reads the other one's winning copy.
    static void publish(const Path& path, const void* data, DWORD size) {
        Path temp = path;
        temp += L"." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(GetTickCount64()) + L".tmp";
        const auto h = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        require(h != INVALID_HANDLE_VALUE);
        DWORD written{};
        const bool ok = WriteFile(h, data, size, &written, nullptr) && written == size;
        if (!CloseHandle(h) || !ok || !MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_WRITE_THROUGH))
            DeleteFileW(temp.c_str());
    }

    void file(const Path& path, const wchar_t* name) {
        const auto exe = GetModuleHandleW(nullptr);
        const auto resource = FindResourceW(exe, name, MAKEINTRESOURCEW(10)); // RT_RCDATA
        require(resource != nullptr);
        const auto size = SizeofResource(exe, resource);
        const auto bytes = LoadResource(exe, resource);
        const auto data = bytes ? LockResource(bytes) : nullptr;
        require(size && data);
        const auto open = [&] {
            return CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                               FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        };
        auto h = open();
        if (h == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_NOT_FOUND) {
            publish(path, data, size);
            h = open();
        }
        require(h != INVALID_HANDLE_VALUE);
        Handle lock(h, CloseHandle);
        BY_HANDLE_FILE_INFORMATION info{};
        require(GetFileInformationByHandle(h, &info) && info.nNumberOfLinks == 1 &&
                !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) &&
                info.nFileSizeHigh == 0 && info.nFileSizeLow == size);
        std::string contents(size, '\0');
        DWORD read{};
        require(ReadFile(h, contents.data(), size, &read, nullptr) && read == size &&
                std::memcmp(data, contents.data(), size) == 0);
        locks_.push_back(std::move(lock));
    }

public:
    VrBundle() {
        PWSTR local{};
        const auto result = SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_CREATE, nullptr, &local);
        const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> folder(local, CoTaskMemFree);
        require(SUCCEEDED(result) && local);
        root_ = local;
        require(root_.is_absolute());
        directory(root_ /= L"DW4_PC");
        directory(root_ /= L"SteamVR");
        directory(root_ /= DW4_VR_CACHE_ID);
        directory(root_ / L"input");
        file(dll(), L"DW4_OPENVR_RUNTIME");
        file(root_ / L"input/actions.json", L"DW4_OPENVR_ACTIONS");
        file(root_ / L"input/bindings_oculus_touch.json", L"DW4_OPENVR_TOUCH");
    }

    Path dll() const { return root_ / L"openvr_api.dll"; }
    std::string manifest() const {
        const auto path = (root_ / L"input" / L"actions.json").u8string();
        return {path.begin(), path.end()};
    }
};

} // namespace dw4::game
