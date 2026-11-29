#pragma once

namespace crashdiag {

// Installs an unhandled-exception filter that writes a mini dump and the last
// reported code stage. Returns true when the filter was installed.
bool install();

// Cheap, allocation-free stage marker. Call before risky operations.
void set_stage(const char* stage);

} // namespace crashdiag
