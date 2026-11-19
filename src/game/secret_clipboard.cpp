// online_ui.hpp copy_secret: an account's recovery code into the clipboard,
// kept out of the system's clipboard history (its own file: windows.h stays
// out of the UI's sources).
#include "online_ui.hpp"

#include "app_paths.hpp"

#include <imgui.h>

#include <cstring>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace dw4::game {

namespace {
#ifdef _WIN32
// The text as CF_UNICODETEXT with the formats that keep it out of Windows'
// clipboard history (Win+V) and its cloud clipboard: the documented
// "ExcludeClipboardContentFromMonitorProcessing" (any data) and
// "CanIncludeInClipboardHistory" / "CanUploadToCloudClipboard" as a DWORD 0.
HGLOBAL global_copy(const void* data, std::size_t size) {
    HGLOBAL handle = GlobalAlloc(GMEM_MOVEABLE, size ? size : 1);
    if (!handle) return nullptr;
    if (void* p = GlobalLock(handle)) {
        if (size) std::memcpy(p, data, size);
        GlobalUnlock(handle);
        return handle;
    }
    GlobalFree(handle);
    return nullptr;
}

bool set_data(UINT format, HGLOBAL handle) {
    if (!format || !handle) return false;
    if (SetClipboardData(format, handle)) return true;
    GlobalFree(handle); // (not the clipboard's on a failure)
    return false;
}

bool windows_copy_secret(const std::string& text) {
    const int wide = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
    if (wide <= 0) return false;
    std::wstring buffer(std::size_t(wide), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, buffer.data(), wide);
    if (!OpenClipboard(nullptr)) return false;
    bool ok = false;
    if (EmptyClipboard()) {
        ok = set_data(CF_UNICODETEXT, global_copy(buffer.data(), buffer.size() * sizeof(wchar_t)));
        if (ok) {
            const DWORD no = 0;
            set_data(RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing"), global_copy(&no, sizeof no));
            set_data(RegisterClipboardFormatW(L"CanIncludeInClipboardHistory"), global_copy(&no, sizeof no));
            set_data(RegisterClipboardFormatW(L"CanUploadToCloudClipboard"), global_copy(&no, sizeof no));
        }
    }
    CloseClipboard();
    SecureZeroMemory(buffer.data(), buffer.size() * sizeof(wchar_t));
    return ok;
}
#endif
} // namespace

void copy_secret(const std::string& text) {
#if defined(SDL_PLATFORM_ANDROID)
    if (android_copy_secret(text)) return;
#elif defined(_WIN32)
    if (windows_copy_secret(text)) return;
#endif
    ImGui::SetClipboardText(text.c_str());
}

} // namespace dw4::game
