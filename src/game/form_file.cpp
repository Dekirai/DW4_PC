#include "form_file.hpp"

#include "online/cloud_save.hpp"

#if defined(__ANDROID__) && !defined(DW4_ANDROID_DET)
#define DW4_FORM_IN_APK
#include <SDL3/SDL.h>
#endif

#include <fstream>
#include <iostream>

namespace dw4::game {

bool is_form_file(const FormFile& file, std::span<const std::uint8_t> bytes) {
    return bytes.size() == file.bytes && online::sha256_hex(bytes) == file.sha256;
}

std::vector<std::uint8_t> read_form_file(const std::filesystem::path& folder, const FormFile& file) {
    std::vector<std::uint8_t> bytes;
    const auto path = folder / file.name;
    std::error_code error;
    // (The size first: a wrong file is not read at all.)
    if (std::filesystem::is_regular_file(path, error)) {
        if (std::filesystem::file_size(path, error) == file.bytes && !error) {
            bytes.resize(file.bytes);
            std::ifstream in(path, std::ios::binary);
            if (!in.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(bytes.size()))) bytes.clear();
        }
        if (is_form_file(file, bytes)) return bytes;
        std::cerr << file.name << " is damaged or belongs to another release: not used\n";
        bytes.clear();
    }
#ifdef DW4_FORM_IN_APK
    std::size_t size = 0;
    if (void* data = SDL_LoadFile(file.name, &size)) {
        const auto* first = static_cast<const std::uint8_t*>(data);
        if (is_form_file(file, {first, size})) bytes.assign(first, first + size);
        else std::cerr << file.name << " in the app is not this release's: not used\n";
        SDL_free(data);
    }
#endif
    return bytes;
}

} // namespace dw4::game
