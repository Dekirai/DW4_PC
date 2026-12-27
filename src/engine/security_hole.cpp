#include "dw4/engine/security_hole.hpp"

namespace dw4::engine::hole {

// (Empty until the Security Hole's lane: opens the window on a pad that is on.)
bool press(Engine&, int) { return false; }

// (Empty with it: the hint shows where press() would open the window.)
bool offered(Engine&, int) { return false; }

} // namespace dw4::engine::hole
