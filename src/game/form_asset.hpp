#pragma once

#include <cstdint>
#include <span>

namespace dw4::game {
// The model compiled in (cmake/kuzuhamon.cmake: a local build input), else
// empty: then the game reads the file its release carries (form_file.hpp).
std::span<const std::uint8_t> embedded_kuzuhamon();
} // namespace dw4::game
