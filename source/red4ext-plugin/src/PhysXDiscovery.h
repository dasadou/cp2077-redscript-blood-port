#pragma once

#include <string>

namespace cp2077_blood {

// Gated Milestone 0 probe. Uses the game's own exported PxGetPhysics() to find
// the live PxPhysics instance, then dumps its vtable and probes safe getters.
// Returns a multi-line report; the caller logs each line.
std::string ProbeGamePhysX();

} // namespace cp2077_blood
