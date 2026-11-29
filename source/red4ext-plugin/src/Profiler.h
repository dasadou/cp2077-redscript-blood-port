#pragma once

#include <chrono>
#include <cstdint>

namespace bloodprof {

enum class Section : uint32_t {
    SimStep,
    LandingEffects,
    FluidRead,
    FluidCollision,
    DebugDraw,
    Count
};

// Data-only profiler state. All operations are free functions.
struct State {
    double accum[static_cast<uint32_t>(Section::Count)]{};
    uint32_t frames = 0;
    std::chrono::steady_clock::time_point frameStart{};
    std::chrono::steady_clock::time_point sectionStart{};
};

void begin_frame(State* state);
void begin_section(State* state, Section section);
void end_section(State* state, Section section);
void end_frame(State* state, bool enabled);

// Called once after a crash so the last partial frame is still reported.
void report_now(const State* state);

} // namespace bloodprof
