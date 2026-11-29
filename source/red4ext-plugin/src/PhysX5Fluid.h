#pragma once

#include "PhysXTypes.h"

#include <cstdint>
#include <vector>

// Minimal PhysX 5 GPU fluid probe. State is POD; all operations are free
// functions. Typed SDK objects are held as void* so the rest of the plugin
// does not need PhysX headers.
namespace physx5 {

struct State {
    void* foundation = nullptr;
    void* physics = nullptr;
    void* scene = nullptr;
    void* cuda = nullptr;
    void* system = nullptr;
    void* material = nullptr;
    void* shapeMaterial = nullptr;
    void* extractor = nullptr;
    void* isoCallback = nullptr;
    void* smoothing = nullptr;
    void* devSmoothed = nullptr;
    void* buffer = nullptr;
    uint32_t phase = 0;
    uint32_t capacity = 0;
    uint32_t active = 0;
    uint32_t writeHead = 0;
    float spacing = 0.02f;
    void*    proxies[8] = {};
    uint32_t proxyNext = 0;
    uint32_t proxyWallNext = 0;
};

bool init(State* state, uint32_t capacity, float spacing);
void step(State* state, float dt);
bool add_proxy(State* state, const physxext::Vec3& point,
               const physxext::Vec3& normal, float halfSize, bool wall = false);
bool emit(State* state, const physxext::Vec3* positions,
          const physxext::Vec3* velocities, uint32_t count);
uint32_t read(State* state, std::vector<physxext::Vec3>& positions);
uint32_t read_surface(State* state, std::vector<physxext::Vec3>& vertices,
                      uint32_t maxVertices);
uint32_t read_triangles(State* state, std::vector<physxext::Vec3>& corners,
                        uint32_t maxTriangles);
void reset_dynamic(State* state);
void shutdown(State* state);

} // namespace physx5
