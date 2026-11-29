#include "bloodsim/BloodSim.h"

#include <algorithm>

namespace bloodsim {

void rng_reseed(RngState* rng, uint32_t seed) {
    rng->state = seed != 0u ? seed : 0x9E3779B9u;
}

uint32_t rng_next(RngState* rng) {
    uint32_t x = rng->state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rng->state = x;
    return x;
}

float rng_uniform(RngState* rng) {
    return static_cast<float>(rng_next(rng) >> 8) * (1.0f / 16777216.0f);
}

float rng_uniform(RngState* rng, float lo, float hi) {
    return lo + (hi - lo) * rng_uniform(rng);
}

void sim_init(SimState* sim, Config config) {
    sim->config = config;
    sim->active.reserve(config.maxParticles);
    sim->landed.reserve(256);
    sim_reset(sim, 1);
}

void sim_reset(SimState* sim, uint32_t seed) {
    sim->active.clear();
    sim->landed.clear();
    sim->accumulator = 0.0f;
    sim->landedTotal = 0;
    sim->expiredTotal = 0;
    rng_reseed(&sim->rng, seed);
}

bool sim_spawn(SimState* sim, const Spawn& spawn) {
    if (sim->active.size() >= sim->config.maxParticles) {
        return false;
    }
    Particle p;
    p.position = spawn.position;
    p.velocity = spawn.velocity;
    p.radius   = spawn.radius > 0.0f ? spawn.radius : sim->config.defaultRadius;
    p.age      = 0.0f;
    p.lifetime = spawn.lifetime;
    sim->active.push_back(p);
    return true;
}

uint32_t sim_spawnCone(SimState* sim, Vec3 origin, Vec3 dir, float spreadRad,
                       uint32_t count, float speedMin, float speedMax,
                       float radius, float lifetime) {
    const Vec3 n = normalize(dir);
    if (length(n) == 0.0f) {
        return 0;
    }

    const Vec3 axis = (std::fabs(n.y) < 0.9f) ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f};
    const Vec3 u = normalize(cross(axis, n));
    const Vec3 v = cross(n, u);

    const float cosMax = std::cos(spreadRad);
    uint32_t made = 0;
    for (uint32_t i = 0; i < count; ++i) {
        const float cosTheta = rng_uniform(&sim->rng, cosMax, 1.0f);
        const float sinTheta = std::sqrt(std::fmax(0.0f, 1.0f - cosTheta * cosTheta));
        const float phi      = rng_uniform(&sim->rng, 0.0f, 6.28318530718f);
        const Vec3 local{sinTheta * std::cos(phi), sinTheta * std::sin(phi), cosTheta};
        const Vec3 d = u * local.x + v * local.y + n * local.z;

        Spawn spawn;
        spawn.position = origin;
        spawn.velocity = d * rng_uniform(&sim->rng, speedMin, speedMax);
        spawn.radius   = radius;
        spawn.lifetime = lifetime;

        if (!sim_spawn(sim, spawn)) {
            break;
        }
        ++made;
    }
    return made;
}

namespace {

void substep(SimState* sim, float h, const World& world) {
    const Vec3  g = sim->config.gravity;
    const float half_h2 = 0.5f * h * h;
    const float drag = sim->config.airDragPerSecond;

    for (std::size_t i = 0; i < sim->active.size();) {
        Particle& p = sim->active[i];

        const Vec3 delta = p.velocity * h + g * half_h2;
        p.velocity = p.velocity + g * h;
        if (drag > 0.0f) {
            p.velocity = p.velocity * std::exp(-drag * h);
        }

        const float distance = length(delta);
        if (distance > 0.0f) {
            const Hit hit = world_raycast(world, p.position, delta * (1.0f / distance), distance);
            if (hit.hit) {
                Landing landing;
                landing.position  = hit.point;
                landing.normal    = hit.normal;
                landing.speed     = length(p.velocity);
                landing.age       = p.age + h;
                landing.surfaceId = hit.surfaceId;
                sim->landed.push_back(landing);
                ++sim->landedTotal;

                sim->active[i] = sim->active.back();
                sim->active.pop_back();
                continue;
            }
        }

        p.position = p.position + delta;
        p.age += h;

        if (p.age >= p.lifetime) {
            ++sim->expiredTotal;
            sim->active[i] = sim->active.back();
            sim->active.pop_back();
            continue;
        }

        ++i;
    }
}

} // namespace

void sim_step(SimState* sim, float dt, const World& world) {
    if (dt <= 0.0f) {
        return;
    }
    const float h = sim->config.substepSeconds > 0.0f ? sim->config.substepSeconds : (1.0f / 60.0f);
    sim->accumulator += dt;

    uint32_t guard = 0;
    while (sim->accumulator >= h && guard < 64) {
        substep(sim, h, world);
        sim->accumulator -= h;
        ++guard;
    }
    if (guard == 64) {
        sim->accumulator = 0.0f;
    }
}

void sim_drainLanded(SimState* sim, std::vector<Landing>& out) {
    out.insert(out.end(), sim->landed.begin(), sim->landed.end());
    sim->landed.clear();
}

} // namespace bloodsim
