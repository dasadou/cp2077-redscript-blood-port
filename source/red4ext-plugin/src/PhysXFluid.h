#pragma once

#include "PhysXTypes.h"

#include <cstdint>
#include <vector>

namespace physxfluid {

// Data-only container. All operations are free functions.
struct State {
    void* fluid = nullptr;
    void* scene = nullptr;
    uint32_t nextIndex = 0;
};

bool init(State* state, void* physics, void* scene, bool realCollision = false,
          float damping = 0.05f);
bool emit(State* state, physxext::Vec3 origin, physxext::Vec3 direction,
          uint32_t count, float speedMin, float speedMax, float sideSpeed = 0.0f);
uint32_t last_emitted_index(const State* state);
uint32_t read(State* state, std::vector<physxext::Vec3>& positions,
              std::vector<physxext::Vec3>& velocities,
               std::vector<uint32_t>& indices,
               std::vector<uint32_t>* flags = nullptr,
               std::vector<physxext::Vec3>* normals = nullptr);
void clear(State* state);
void shutdown(State* state);
void release_active(State* state);
void release_indices(State* state, const uint32_t* indices, uint32_t count);
void set_positions(State* state, const uint32_t* indices,
                   const physxext::Vec3* positions, uint32_t count);
void set_velocities(State* state, const uint32_t* indices,
                    const physxext::Vec3* velocities, uint32_t count);

} // namespace physxfluid
