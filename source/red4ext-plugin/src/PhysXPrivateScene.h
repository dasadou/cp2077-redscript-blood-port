#pragma once

#include "PhysXTypes.h"

namespace physxscene {

// Data-only PxSceneDesc mirror (PhysX 3.4 layout). All systems are free functions.
struct Desc {
    unsigned char bytes[320];
};

struct State {
    void* scene = nullptr;
};

bool create(State* state, void* physics, const void* gameSceneDesc);
void step(State* state, float dt);
void release(State* state);
void release_active(State* state);

} // namespace physxscene
