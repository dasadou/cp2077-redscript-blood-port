// BloodSim - data-oriented ballistic droplet simulation.
//
// All state lives in POD containers. Systems are free functions that take a
// pointer to that state; there are no classes with methods and no virtual
// interfaces. Collision is supplied as a function pointer + context so the
// same systems run in the console tests and in the game.

#pragma once

#include <cmath>
#include <cstdint>
#include <vector>

namespace bloodsim {

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

inline Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 operator*(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline Vec3 operator*(float s, Vec3 a) { return a * s; }
inline float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline float length(Vec3 a) { return std::sqrt(dot(a, a)); }
inline Vec3 normalize(Vec3 a) {
    const float len = length(a);
    return len > 0.0f ? a * (1.0f / len) : Vec3{};
}
inline Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

struct Hit {
    bool     hit       = false;
    Vec3     point;
    Vec3     normal{0.0f, 1.0f, 0.0f};
    float    distance  = 0.0f;
    uint32_t surfaceId = 0;
    // Extra data from the game's physicsTraceResult, kept for diagnostics.
    uint32_t proxyId       = 0;
    uint32_t actorIndex    = 0;
    uint32_t shapeIndex    = 0;
    uint8_t  proxyType     = 0;
    uint8_t  simulationType = 0;
    uint8_t  traceFlags    = 0;
};

using RaycastFn = Hit (*)(Vec3 origin, Vec3 dir, float maxDistance, void* context);

struct World {
    RaycastFn raycast = nullptr;
    void* context = nullptr;
};

inline Hit world_raycast(const World& world, Vec3 origin, Vec3 dir, float maxDistance) {
    return world.raycast ? world.raycast(origin, dir, maxDistance, world.context) : Hit{};
}

struct Config {
    Vec3     gravity{0.0f, -9.81f, 0.0f};
    float    airDragPerSecond = 0.0f;
    float    substepSeconds   = 1.0f / 240.0f;
    uint32_t maxParticles     = 4096;
    float    defaultRadius    = 0.004f;
};

struct Spawn {
    Vec3  position;
    Vec3  velocity;
    float radius   = 0.004f;
    float lifetime = 6.0f;
};

struct Landing {
    Vec3     position;
    Vec3     normal;
    float    speed = 0.0f;
    float    age = 0.0f;
    uint32_t surfaceId = 0;
};

struct RngState {
    uint32_t state = 1;
};

void rng_reseed(RngState* rng, uint32_t seed);
uint32_t rng_next(RngState* rng);
float rng_uniform(RngState* rng);
float rng_uniform(RngState* rng, float lo, float hi);

struct Particle {
    Vec3  position;
    Vec3  velocity;
    float radius = 0.0f;
    float age = 0.0f;
    float lifetime = 0.0f;
};

struct SimState {
    Config                config;
    std::vector<Particle> active;
    std::vector<Landing>  landed;
    RngState              rng;
    float                 accumulator = 0.0f;
    uint32_t              landedTotal = 0;
    uint32_t              expiredTotal = 0;
};

void sim_init(SimState* sim, Config config);
void sim_reset(SimState* sim, uint32_t seed);
bool sim_spawn(SimState* sim, const Spawn& spawn);
uint32_t sim_spawnCone(SimState* sim, Vec3 origin, Vec3 dir, float spreadRad,
                       uint32_t count, float speedMin, float speedMax,
                       float radius = 0.004f, float lifetime = 6.0f);
void sim_step(SimState* sim, float dt, const World& world);
void sim_drainLanded(SimState* sim, std::vector<Landing>& out);

inline uint32_t sim_alive(const SimState* sim) {
    return static_cast<uint32_t>(sim->active.size());
}
inline uint32_t sim_landedTotal(const SimState* sim) { return sim->landedTotal; }
inline uint32_t sim_expiredTotal(const SimState* sim) { return sim->expiredTotal; }
inline const Config& sim_config(const SimState* sim) { return sim->config; }

} // namespace bloodsim
