#include "form_asset.hpp"

#include <bit>
#include <cstddef>

namespace dw4::game {
#ifdef DW4_EMBEDDED_KUZUHAMON
namespace {
#include "kuzuhamon_data.inc"
static_assert(std::endian::native == std::endian::little);
static_assert(sizeof(pack) >= pack_size && sizeof(pack) - pack_size < sizeof(pack[0]));
} // namespace
#endif

std::span<const std::uint8_t> embedded_kuzuhamon() {
#ifdef DW4_EMBEDDED_KUZUHAMON
    return {reinterpret_cast<const std::uint8_t*>(pack), pack_size};
#else
    return {};
#endif
}
} // namespace dw4::game
