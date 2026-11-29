// Self-checking tests for the droplet simulation.
// No framework, no dependencies: build and run, exit code 0 means all passed.

#include "bloodsim/BloodSim.h"

#include <cmath>
#include <cstdio>
#include <vector>

using namespace bloodsim;

namespace {

int g_failures = 0;

void expect(bool ok, const char* what, const char* detail = "") {
    std::printf("%s  %s%s%s\n", ok ? "PASS" : "FAIL", what,
                detail[0] != '\0' ? "  " : "", detail);
    if (!ok) {
        ++g_failures;
    }
}

bool near(float a, float b, float tolerance) { return std::fabs(a - b) <= tolerance; }

// Infinite horizontal plane at planeY, normal +Y.
Hit plane_raycast(Vec3 origin, Vec3 dir, float maxDistance, void* context) {
    const float planeY = *static_cast<const float*>(context);
    Hit h;
    if (dir.y >= -1e-6f) {
        return h;
    }
    const float t = (planeY - origin.y) / dir.y;
    if (t < 0.0f || t > maxDistance) {
        return h;
    }
    h.hit       = true;
    h.point     = origin + dir * t;
    h.normal    = {0.0f, 1.0f, 0.0f};
    h.distance  = t;
    h.surfaceId = 7;
    return h;
}

Hit void_raycast(Vec3, Vec3, float, void*) { return Hit{}; }

void testAnalyticBallistic() {
    Config cfg;
    cfg.gravity          = {0.0f, -9.81f, 0.0f};
    cfg.substepSeconds   = 1.0f / 1000.0f;
    cfg.airDragPerSecond = 0.0f;

    SimState sim;
    sim_init(&sim, cfg);

    const float startHeight = 1.0f;
    const float vx = 4.0f;
    const float vy = 3.0f;

    Spawn s;
    s.position = {0.0f, startHeight, 0.0f};
    s.velocity = {vx, vy, 0.0f};
    s.lifetime = 10.0f;
    expect(sim_spawn(&sim, s), "analytic: spawn");

    float planeY = 0.0f;
    const World world{&plane_raycast, &planeY};
    const float h = cfg.substepSeconds;
    int steps = 0;
    while (sim_alive(&sim) > 0 && steps < 5000) {
        sim_step(&sim, h, world);
        ++steps;
    }

    std::vector<Landing> landings;
    sim_drainLanded(&sim, landings);
    expect(landings.size() == 1, "analytic: exactly one landing");
    if (landings.size() != 1) {
        return;
    }

    const float g = 9.81f;
    const float t = (vy + std::sqrt(vy * vy + 2.0f * g * startHeight)) / g;
    const float expectedX     = vx * t;
    const float expectedSpeed = std::sqrt(vx * vx + (vy - g * t) * (vy - g * t));

    char buf[256];

    std::snprintf(buf, sizeof buf, "x=%.5f expected=%.5f diff=%.6f",
                  landings[0].position.x, expectedX, landings[0].position.x - expectedX);
    expect(near(landings[0].position.x, expectedX, 1e-3f), "analytic: landing x", buf);

    std::snprintf(buf, sizeof buf, "speed=%.4f expected=%.4f",
                  landings[0].speed, expectedSpeed);
    expect(near(landings[0].speed, expectedSpeed, 2e-2f), "analytic: impact speed", buf);

    std::snprintf(buf, sizeof buf, "y=%.6f", landings[0].position.y);
    expect(near(landings[0].position.y, 0.0f, 1e-4f), "analytic: lands on the plane", buf);

    expect(landings[0].surfaceId == 7, "analytic: surface id passed through");
    expect(sim_landedTotal(&sim) == 1 && sim_alive(&sim) == 0, "analytic: accounting");
}

void testDeterminism() {
    auto run = [] {
        Config cfg;
        cfg.substepSeconds = 1.0f / 120.0f;
        SimState sim;
        sim_init(&sim, cfg);
        sim_reset(&sim, 1234);
        sim_spawnCone(&sim, {0.0f, 1.5f, 0.0f}, {0.0f, -1.0f, 0.0f}, 0.6f, 500, 1.0f, 5.0f);
        float planeY = 0.0f;
        const World world{&plane_raycast, &planeY};
        for (int i = 0; i < 600; ++i) {
            sim_step(&sim, 1.0f / 120.0f, world);
        }
        std::vector<Landing> landings;
        sim_drainLanded(&sim, landings);
        return landings;
    };

    const std::vector<Landing> a = run();
    const std::vector<Landing> b = run();

    bool same = a.size() == b.size() && !a.empty();
    if (same) {
        for (std::size_t i = 0; i < a.size(); ++i) {
            if (a[i].position.x != b[i].position.x || a[i].position.z != b[i].position.z) {
                same = false;
                break;
            }
        }
    }

    char buf[128];
    std::snprintf(buf, sizeof buf, "landings=%zu", a.size());
    expect(same, "determinism: same seed reproduces the spray", buf);
}

void testCone() {
    Config cfg;
    cfg.maxParticles   = 4096;
    cfg.substepSeconds = 1.0f / 240.0f;

    SimState sim;
    sim_init(&sim, cfg);
    const uint32_t made = sim_spawnCone(&sim, {0.0f, 1.5f, 0.0f}, {0.0f, -1.0f, 0.0f},
                                        0.52f, 2000, 1.0f, 5.0f);
    char buf[128];
    std::snprintf(buf, sizeof buf, "made=%u", made);
    expect(made == 2000, "cone: spawned 2000 droplets", buf);

    float planeY = 0.0f;
    const World world{&plane_raycast, &planeY};
    for (int i = 0; i < 2400; ++i) {
        sim_step(&sim, 1.0f / 240.0f, world);
    }

    std::vector<Landing> landings;
    sim_drainLanded(&sim, landings);
    std::snprintf(buf, sizeof buf, "landed=%zu alive=%u", landings.size(), sim_alive(&sim));
    expect(landings.size() == 2000 && sim_alive(&sim) == 0, "cone: every droplet landed", buf);

    bool  finite = true;
    float maxRadius = 0.0f;
    float maxSpeed  = 0.0f;
    for (const Landing& l : landings) {
        if (!std::isfinite(l.position.x) || !std::isfinite(l.position.z)) {
            finite = false;
        }
        maxRadius = std::fmax(maxRadius, std::sqrt(l.position.x * l.position.x +
                                                  l.position.z * l.position.z));
        maxSpeed  = std::fmax(maxSpeed, l.speed);
    }
    expect(finite, "cone: all positions finite");

    std::snprintf(buf, sizeof buf, "maxRadius=%.3f m", maxRadius);
    expect(maxRadius < 6.0f, "cone: spread stays inside the bound", buf);

    std::snprintf(buf, sizeof buf, "maxSpeed=%.3f m/s", maxSpeed);
    expect(maxSpeed < 10.0f, "cone: impact speeds are sane", buf);
}

void testCapacity() {
    Config cfg;
    cfg.maxParticles = 8;

    SimState sim;
    sim_init(&sim, cfg);
    Spawn s;
    s.position = {0.0f, 2.0f, 0.0f};
    s.velocity = {0.0f, 0.0f, 0.0f};
    s.lifetime = 10.0f;

    uint32_t accepted = 0;
    for (int i = 0; i < 9; ++i) {
        if (sim_spawn(&sim, s)) {
            ++accepted;
        }
    }

    char buf[64];
    std::snprintf(buf, sizeof buf, "accepted=%u alive=%u", accepted, sim_alive(&sim));
    expect(accepted == 8 && sim_alive(&sim) == 8, "capacity: pool stops at maxParticles", buf);
}

void testExpiry() {
    Config cfg;
    cfg.substepSeconds = 1.0f / 60.0f;

    SimState sim;
    sim_init(&sim, cfg);
    Spawn s;
    s.position = {0.0f, 10.0f, 0.0f};
    s.velocity = {0.0f, 0.0f, 0.0f};
    s.lifetime = 0.5f;
    sim_spawn(&sim, s);

    const World world{&void_raycast, nullptr};
    for (int i = 0; i < 60; ++i) {
        sim_step(&sim, 1.0f / 60.0f, world);
    }

    char buf[64];
    std::snprintf(buf, sizeof buf, "expired=%u", sim_expiredTotal(&sim));
    expect(sim_alive(&sim) == 0 && sim_expiredTotal(&sim) == 1,
           "lifetime: droplet expires without a hit", buf);
}

void testNoHitKeepsFalling() {
    Config cfg;
    cfg.substepSeconds = 1.0f / 60.0f;

    SimState sim;
    sim_init(&sim, cfg);
    Spawn s;
    s.position = {0.0f, 10.0f, 0.0f};
    s.velocity = {0.0f, 0.0f, 0.0f};
    s.lifetime = 10.0f;
    sim_spawn(&sim, s);

    const World world{&void_raycast, nullptr};
    for (int i = 0; i < 60; ++i) {
        sim_step(&sim, 1.0f / 60.0f, world);
    }

    expect(sim_alive(&sim) == 1 && sim_landedTotal(&sim) == 0,
           "freefall: no hit, no landing");
}

} // namespace

int main() {
    std::printf("BloodSim tests\n\n");

    testAnalyticBallistic();
    testDeterminism();
    testCone();
    testCapacity();
    testExpiry();
    testNoHitKeepsFalling();

    std::printf("\n%s (%d failure%s)\n", g_failures == 0 ? "ALL PASSED" : "FAILED",
                g_failures, g_failures == 1 ? "" : "s");
    return g_failures == 0 ? 0 : 1;
}
