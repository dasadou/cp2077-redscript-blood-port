#include "Profiler.h"

#include <cstdio>

namespace bloodprof {
namespace {

const char* section_name(Section section) {
    switch (section) {
    case Section::SimStep:       return "sim_step";
    case Section::LandingEffects:return "landing_fx";
    case Section::FluidRead:     return "fluid_read";
    case Section::FluidCollision:return "fluid_collision";
    case Section::DebugDraw:     return "debug_draw";
    default:                     return "?";
    }
}

double ms_since(std::chrono::steady_clock::time_point from) {
    return std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - from).count();
}

} // namespace

void begin_frame(State* state) {
    if (!state) {
        return;
    }
    state->frameStart = std::chrono::steady_clock::now();
}

void begin_section(State* state, Section section) {
    if (!state) {
        return;
    }
    state->sectionStart = std::chrono::steady_clock::now();
}

void end_section(State* state, Section section) {
    if (!state) {
        return;
    }
    const uint32_t index = static_cast<uint32_t>(section);
    if (index < static_cast<uint32_t>(Section::Count)) {
        state->accum[index] += ms_since(state->sectionStart);
    }
}

void end_frame(State* state, bool enabled) {
    if (!state) {
        return;
    }
    const double frameMs = ms_since(state->frameStart);
    ++state->frames;
    if (enabled && state->frames % 120 == 0) {
        FILE* file = nullptr;
        if (fopen_s(&file,
                    "C:\\Games\\Cyberpunk_2077\\red4ext\\logs\\blood_profiler.log", "a") == 0
            && file) {
            std::fprintf(file, "tick=%u frame=%.3fms", state->frames, frameMs);
            for (uint32_t i = 0; i < static_cast<uint32_t>(Section::Count); ++i) {
                std::fprintf(file, " %s=%.3f", section_name(static_cast<Section>(i)),
                             state->accum[i] / 120.0);
            }
            std::fprintf(file, "\n");
            std::fclose(file);
        }
        for (uint32_t i = 0; i < static_cast<uint32_t>(Section::Count); ++i) {
            state->accum[i] = 0.0;
        }
    }
}

void report_now(const State* state) {
    if (!state) {
        return;
    }
    FILE* file = nullptr;
    if (fopen_s(&file,
                "C:\\Games\\Cyberpunk_2077\\red4ext\\logs\\blood_profiler.log", "a") == 0
        && file) {
        std::fprintf(file, "frames=%u (last partial frame)\n", state->frames);
        std::fclose(file);
    }
}

} // namespace bloodprof
