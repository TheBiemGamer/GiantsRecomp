// Test harness: drives the game from a scripted controller, captures frames and dumps guest
// memory, so runs can be repeated and compared against other implementations.

#pragma once

namespace rex {
class Runtime;
}

namespace giantsrecomp::harness {

// Starts the harness when any harness option is set. Call once the runtime is set up.
void Install(rex::Runtime* runtime);

}  // namespace giantsrecomp::harness
