#include "dw4/engine/picture_cache.hpp"

namespace dw4::engine {

GeometryData& PictureCache::particles(const Node* node, std::size_t index) {
    DW4_HOST_HEAP_SCOPE();
    return particles_[{node, index}];
}

ActionPeek& PictureCache::peek(const void* action) {
    DW4_HOST_HEAP_SCOPE();
    return peeks_[action];
}

void PictureCache::new_stage() {
    DW4_HOST_HEAP_SCOPE();
    particles_.clear();
    peeks_.clear();
}

void PictureCacheEnd::operator()(PictureCache* cache) const noexcept {
    DW4_ON_HOST_HEAP(delete cache)
}

std::unique_ptr<PictureCache, PictureCacheEnd> make_picture_cache() {
    DW4_HOST_HEAP_SCOPE();
    return std::unique_ptr<PictureCache, PictureCacheEnd>(new PictureCache());
}

} // namespace dw4::engine
