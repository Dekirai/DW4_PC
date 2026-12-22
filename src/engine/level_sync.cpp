// The level sync's arithmetic (dw4/engine/level_sync.hpp).
#include "dw4/engine/level_sync.hpp"

namespace dw4::engine {

// (The contract's neutral bodies: every item counts as it is.)
ItemDevice played_weapon(const DatabaseManager&, const ItemDevice& weapon, int) { return weapon; }
ItemDevice played_core(const DatabaseManager&, const ItemDevice& core, int, int) { return core; }
ItemDevice played_board(const DatabaseManager&, const ItemDevice& board, int, int) { return board; }

int played_chip(const DatabaseManager& db, int record, std::string_view column, int) {
    return db.number("abChip", record, column).value_or(0);
}

} // namespace dw4::engine
