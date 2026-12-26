#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string_view>
#include <vector>

namespace dw4::game {

// The model of Kuzuhamon Maid Mode as a file of its own. This repository has
// no model, so a program built from it alone (docs/RELEASE.md, "Built by
// GitHub") has none inside: the release carries the file beside the Windows
// zip, and the APK as an asset. Its size and SHA-256 stand here, so no other
// file is ever taken for it. scripts/release.ps1 reads this line too.
struct FormFile {
    const char* name;
    std::size_t bytes;
    std::string_view sha256;
};
inline constexpr FormFile kKuzuhamonFile{"kuzuhamon.dw4form", 8630238, "e4c79ee9872aab60fd74ffbb92e1a1b21a8ad03328fe772ebf2d36b512893e60"};

bool is_form_file(const FormFile& file, std::span<const std::uint8_t> bytes);

// From `folder` (the program's), on Android else from the APK. Empty when the
// file is missing or is another one, which leaves the game as a build without
// the model: it says so and plays on.
std::vector<std::uint8_t> read_form_file(const std::filesystem::path& folder, const FormFile& file = kKuzuhamonFile);

} // namespace dw4::game
