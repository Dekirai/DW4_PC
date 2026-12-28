#pragma once

// A host property. It must survive rewinding the engine it describes.
namespace dw4::engine {
#if defined(DW4_ROLLBACK)
inline thread_local bool previewing = false;
#else
inline constexpr bool previewing = false;
#endif
} // namespace dw4::engine
