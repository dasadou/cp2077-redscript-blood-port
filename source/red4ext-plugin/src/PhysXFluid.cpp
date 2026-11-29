#include "PhysXFluid.h"

#include "PhysXExt.h"

#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>

namespace physxfluid {
namespace {

void step_log(const char* text);

constexpr uint32_t kMaxParticles = 4096;

void** vtable(void* object) {
    return object ? *reinterpret_cast<void***>(object) : nullptr;
}

#pragma warning(push)
#pragma warning(disable : 4100)

uint64_t call(void* fn, uint64_t a0, uint64_t a1, uint64_t a2,
              uint64_t a3, uint64_t a4, uint64_t a5) {
    __try {
        using Fn = uint64_t(__cdecl*)(uint64_t, uint64_t, uint64_t,
                                      uint64_t, uint64_t, uint64_t);
        return reinterpret_cast<Fn>(fn)(a0, a1, a2, a3, a4, a5);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        static uint32_t failures = 0;
        if (++failures <= 16) {
            step_log("vtable call fault");
        }
        return 0;
    }
}

float call_float(void* object, void* fn) {
    __try {
        return reinterpret_cast<float (__cdecl*)(void*)>(fn)(object);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        static uint32_t failures = 0;
        if (++failures <= 16) {
            step_log("float getter fault");
        }
        return -1.0f;
    }
}

void call_void_float(void* object, void* fn, float value) {
    __try {
        reinterpret_cast<void (__cdecl*)(void*, float)>(fn)(object, value);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        static uint32_t failures = 0;
        if (++failures <= 16) {
            step_log("float setter fault");
        }
    }
}

#pragma warning(pop)

void set_float(void* fluid, int slot, float value) {
    void** table = vtable(fluid);
    if (!table) {
        return;
    }
    call_void_float(fluid, table[slot], value);
}

#pragma warning(push)
#pragma warning(disable : 4100)

uint32_t read_raw(void* data, physxext::Vec3* positions,
                  physxext::Vec3* velocities, uint32_t* indices, uint32_t max,
                  uint32_t* flags, physxext::Vec3* normals) {
    uint32_t count = 0;
    __try {
        auto* readData = static_cast<physxext::ParticleReadData*>(data);
        const uint32_t range = readData->validParticleRange;
        const auto* positionPtr = static_cast<const physxext::Vec3*>(readData->positionBuffer.ptr);
        const auto* velocityPtr = static_cast<const physxext::Vec3*>(readData->velocityBuffer.ptr);
        if (positionPtr && velocityPtr) {
            for (uint32_t i = 0; i < range && count < max; ++i) {
                if (readData->validParticleBitmap
                    && (readData->validParticleBitmap[i >> 5] & (1u << (i & 31))) == 0) {
                    continue;
                }
                positions[count] = *reinterpret_cast<const physxext::Vec3*>(
                    reinterpret_cast<const uint8_t*>(positionPtr) + i * readData->positionBuffer.stride);
                velocities[count] = *reinterpret_cast<const physxext::Vec3*>(
                    reinterpret_cast<const uint8_t*>(velocityPtr) + i * readData->velocityBuffer.stride);
                indices[count] = i;
                if (flags && readData->flagsBuffer.ptr) {
                    flags[count] = *reinterpret_cast<const uint32_t*>(
                        reinterpret_cast<const uint8_t*>(readData->flagsBuffer.ptr)
                        + i * readData->flagsBuffer.stride);
                } else if (flags) {
                    flags[count] = 0;
                }
                if (normals && readData->collisionNormalBuffer.ptr) {
                    normals[count] = *reinterpret_cast<const physxext::Vec3*>(
                        reinterpret_cast<const uint8_t*>(readData->collisionNormalBuffer.ptr)
                        + i * readData->collisionNormalBuffer.stride);
                } else if (normals) {
                    normals[count] = {0.0f, 0.0f, 0.0f};
                }
                ++count;
            }
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return count;
    }
    return count;
}

#pragma warning(pop)

float jitter01() {
    static uint32_t seed = 0x9E3779B9u;
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return static_cast<float>(seed & 0xFFFFu) / 65535.0f;
}

void step_log(const char* text) {
    FILE* file = nullptr;
    if (fopen_s(&file, "C:\\Games\\Cyberpunk_2077\\red4ext\\logs\\fluid_steps.log", "a") == 0 && file) {
        std::fprintf(file, "%s\n", text);
        std::fclose(file);
    }
}

} // namespace

bool init(State* state, void* physics, void* scene, bool realCollision, float damping) {
    if (!physics || !scene || state->fluid) {
        return state->fluid != nullptr;
    }
    void** physicsTable = vtable(physics);
    void** sceneTable = vtable(scene);
    if (!physicsTable || !sceneTable) {
        return false;
    }

    step_log("fluid init: calling createParticleFluid");
    void* fluid = reinterpret_cast<void*>(call(
        physicsTable[physxext::slot::kCreateParticleFluid],
        reinterpret_cast<uint64_t>(physics), kMaxParticles, 0, 0, 0, 0));
    step_log(fluid ? "fluid init: createParticleFluid ok" : "fluid init: createParticleFluid FAILED");
    if (!fluid) {
        return false;
    }

    // Slot 57 is verified by disassembly: setParticleReadDataFlag(enum, bool).
    // Enable position, velocity and flags buffers before the actor enters the scene.
    void** fluidTable = vtable(fluid);
    if (fluidTable) {
        for (uint64_t flag : {1ull, 2ull, 8ull, 16ull}) {
            call(fluidTable[physxext::slot::kParticleSetReadDataFlag],
                 reinterpret_cast<uint64_t>(fluid), flag, 1, 0, 0, 0);
        }
        step_log("fluid init: read data flags enabled");
    }

    // SPH tuning from verified vtable slots (must be set before addActor:
    // several particle parameters are immutable once in a scene).
    set_float(fluid, 61, 8.0f);   // stiffness
    set_float(fluid, 63, 0.5f);   // viscosity
    set_float(fluid, 65, 0.035f); // rest particle distance
    set_float(fluid, 36, 0.02f);  // particle mass
    set_float(fluid, 30, damping); // damping
    step_log("fluid init: SPH parameters set");

    if (fluidTable) {
        char buffer[128];
        std::snprintf(buffer, sizeof(buffer), "readback: contactOffset(52)=%.4f",
                      call_float(fluid, fluidTable[52]));
        step_log(buffer);
    }

    if (realCollision) {
        // PhysX 3.4 PxParticleBaseFlag: eCOLLISION_TWOWAY(1) |
        // eCOLLISION_WITH_DYNAMIC_ACTORS(2) | eENABLED(4). Particles then
        // resolve contact against the scene's static geometry themselves.
        call(fluidTable[physxext::slot::kParticleSetBaseFlag],
             reinterpret_cast<uint64_t>(fluid), 7, 1, 0, 0, 0);
        set_float(fluid, 53, 0.02f); // contact offset
        char buffer[160];
        std::snprintf(buffer, sizeof(buffer),
                      "readback: contactOffset(52)=%.4f (baseFlags getter unverified)",
                      call_float(fluid, fluidTable[52]));
        step_log(buffer);
        step_log("fluid init: real collision flags enabled");
    }

    step_log("fluid init: calling addActor");
    call(sceneTable[physxext::slot::kSceneAddActor],
         reinterpret_cast<uint64_t>(scene), reinterpret_cast<uint64_t>(fluid), 0, 0, 0, 0);
    step_log("fluid init: addActor done");

    state->fluid = fluid;
    state->scene = scene;
    state->nextIndex = 0;
    return true;
}

bool emit(State* state, physxext::Vec3 origin, physxext::Vec3 direction,
          uint32_t count, float speedMin, float speedMax, float sideSpeed) {
    if (!state->fluid || count == 0) {
        return false;
    }
    void** table = vtable(state->fluid);
    if (!table) {
        return false;
    }

    const float length = std::sqrtf(direction.x * direction.x
                                 + direction.y * direction.y
                                 + direction.z * direction.z);
    if (length < 1e-4f) {
        return false;
    }
    direction.x /= length;
    direction.y /= length;
    direction.z /= length;

    std::vector<uint32_t> indices(count);
    std::vector<physxext::Vec3> positions(count);
    std::vector<physxext::Vec3> velocities(count);
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t index = state->nextIndex++ % kMaxParticles;
        indices[i] = index;
        const float spread = 0.012f;
        positions[i] = {
            origin.x + (jitter01() - 0.5f) * spread,
            origin.y + (jitter01() - 0.5f) * spread,
            origin.z + (jitter01() - 0.5f) * spread,
        };
        const float t = count > 1 ? static_cast<float>(i) / static_cast<float>(count - 1) : 0.0f;
        const float speed = speedMin + (speedMax - speedMin) * t;
        // A separate lateral speed makes the bounce visible as an arc while
        // the vertical component stays slow enough to follow.
        const float lateral = sideSpeed > 0.0f ? sideSpeed : speed;
        velocities[i] = {
            (direction.x + (jitter01() - 0.5f) * 0.15f) * lateral,
            (direction.y + (jitter01() - 0.5f) * 0.15f) * lateral,
            (direction.z + (jitter01() - 0.5f) * 0.15f) * speed,
        };
    }

    physxext::ParticleCreationData data;
    data.numParticles = count;
    data.indexBuffer = {indices.data(), sizeof(uint32_t), 0};
    data.positionBuffer = {positions.data(), sizeof(physxext::Vec3), 0};
    data.velocityBuffer = {velocities.data(), sizeof(physxext::Vec3), 0};
    data.restOffsetBuffer = {nullptr, 0, 0};
    data.flagBuffer = {nullptr, 0, 0};

    const uint64_t ok = call(table[physxext::slot::kParticleCreate],
        reinterpret_cast<uint64_t>(state->fluid),
        reinterpret_cast<uint64_t>(&data), 0, 0, 0, 0);
    if (ok == 0) {
        static bool logged = false;
        if (!logged) {
            logged = true;
            step_log("fluid emit: createParticles FAILED");
        }
    }
    return ok != 0;
}

uint32_t last_emitted_index(const State* state) {
    return state ? (state->nextIndex + kMaxParticles - 1) % kMaxParticles : 0;
}

uint32_t read(State* state, std::vector<physxext::Vec3>& positions,
              std::vector<physxext::Vec3>& velocities,
              std::vector<uint32_t>& indices,
              std::vector<uint32_t>* flags,
              std::vector<physxext::Vec3>* normals) {
    positions.clear();
    velocities.clear();
    indices.clear();
    if (flags) { flags->clear(); }
    if (normals) { normals->clear(); }
    if (!state->fluid) {
        return 0;
    }
    void** table = vtable(state->fluid);
    if (!table) {
        return 0;
    }
    auto* data = reinterpret_cast<physxext::ParticleReadData*>(
        call(table[physxext::slot::kParticleLockRead],
             reinterpret_cast<uint64_t>(state->fluid), 0, 0, 0, 0, 0));
    if (!data) {
        static bool logged = false;
        if (!logged) {
            logged = true;
            step_log("fluid read: lockParticleReadData returned null");
        }
        return 0;
    }
    static uint32_t logCounter = 0;
    if (++logCounter % 120 == 0) {
        char buffer[256];
        std::snprintf(buffer, sizeof(buffer),
                      "fluid read: nbValid=%u range=%u bitmap=%p positions=%p velocities=%p",
                      data->nbValidParticles, data->validParticleRange,
                      data->validParticleBitmap,
                      data->positionBuffer.ptr, data->velocityBuffer.ptr);
        step_log(buffer);
    }
    const uint32_t range = data->validParticleRange;
    positions.resize(range);
    velocities.resize(range);
    indices.resize(range);
    if (flags) { flags->resize(range); }
    if (normals) { normals->resize(range); }
    const uint32_t count = read_raw(data, positions.data(), velocities.data(),
                                    indices.data(), range,
                                    flags ? flags->data() : nullptr,
                                    normals ? normals->data() : nullptr);
    positions.resize(count);
    velocities.resize(count);
    indices.resize(count);
    if (flags) { flags->resize(count); }
    if (normals) { normals->resize(count); }
    void** dataTable = *reinterpret_cast<void***>(data);
    if (dataTable) {
        call(dataTable[1], reinterpret_cast<uint64_t>(data), 0, 0, 0, 0, 0);
    }
    return static_cast<uint32_t>(positions.size());
}

void clear(State* state) {
    if (!state->fluid) {
        return;
    }
    void** table = vtable(state->fluid);
    if (table) {
        call(table[physxext::slot::kParticleReleaseAll],
             reinterpret_cast<uint64_t>(state->fluid), 0, 0, 0, 0, 0);
    }
}

void shutdown(State* state) {
    // Do not touch PhysX during teardown. Drop references only.
    state->fluid = nullptr;
    state->scene = nullptr;
}

void set_positions(State* state, const uint32_t* indices,
                   const physxext::Vec3* positions, uint32_t count) {
    if (!state->fluid || !indices || !positions || count == 0) {
        return;
    }
    void** table = vtable(state->fluid);
    if (!table) {
        return;
    }
    physxext::StrideIterator indexIterator{indices, sizeof(uint32_t), 0};
    physxext::StrideIterator positionIterator{positions, sizeof(physxext::Vec3), 0};
    call(table[25], reinterpret_cast<uint64_t>(state->fluid), count,
         reinterpret_cast<uint64_t>(&indexIterator),
         reinterpret_cast<uint64_t>(&positionIterator), 0, 0);
}

void set_velocities(State* state, const uint32_t* indices,
                    const physxext::Vec3* velocities, uint32_t count) {
    if (!state->fluid || !indices || !velocities || count == 0) {
        return;
    }
    void** table = vtable(state->fluid);
    if (!table) {
        return;
    }
    physxext::StrideIterator indexIterator{indices, sizeof(uint32_t), 0};
    physxext::StrideIterator velocityIterator{velocities, sizeof(physxext::Vec3), 0};
    call(table[26], reinterpret_cast<uint64_t>(state->fluid), count,
         reinterpret_cast<uint64_t>(&indexIterator),
         reinterpret_cast<uint64_t>(&velocityIterator), 0, 0);
}

void release_indices(State* state, const uint32_t* indices, uint32_t count) {
    if (!state->fluid || !indices || count == 0) {
        return;
    }
    void** table = vtable(state->fluid);
    if (!table) {
        return;
    }
    physxext::StrideIterator iterator{indices, sizeof(uint32_t), 0};
    call(table[physxext::slot::kParticleReleaseIndexed],
         reinterpret_cast<uint64_t>(state->fluid), count,
         reinterpret_cast<uint64_t>(&iterator), 0, 0, 0);
}

void release_active(State* state) {
    if (!state->fluid) {
        return;
    }
    void** table = vtable(state->fluid);
    if (table) {
        call(table[physxext::slot::kParticleReleaseAll],
             reinterpret_cast<uint64_t>(state->fluid), 0, 0, 0, 0, 0);
    }
    state->fluid = nullptr;
    state->scene = nullptr;
}

} // namespace physxfluid
