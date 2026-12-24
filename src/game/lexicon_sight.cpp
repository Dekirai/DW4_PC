#include "lexicon_sight.hpp"

namespace dw4::game {

// (Lane "count".)
std::vector<int> LexiconSight::look(const engine::Engine&, const LocalSlots&, bool, std::uint64_t visit) {
    if (visit != visit_) {
        visit_ = visit;
        steps_ = 0;
    }
    return {};
}

} // namespace dw4::game
