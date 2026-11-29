#include "PhysXPrivateScene.h"

#include <Windows.h>

#include <cstdio>
#include <cstring>
#include <cstdint>

namespace physxscene {
namespace {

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
        return 0;
    }
}

void call_simulate(void* fn, void* scene, float dt) {
    // No SEH here: swallowing an exception inside PhysX leaves locks/tasks in
    // an undefined state.
    using Fn = void (__cdecl*)(void*, float, void*, void*, uint32_t, uint32_t);
    reinterpret_cast<Fn>(fn)(scene, dt, nullptr, nullptr, 0, 1);
}

bool call_fetch_results(void* fn, void* scene) {
    using Fn = bool (__cdecl*)(void*, uint32_t, void*);
    return reinterpret_cast<Fn>(fn)(scene, 1, nullptr); // block until ready
}

#pragma warning(pop)

template <typename T>
void put(Desc* desc, size_t offset, T value) {
    std::memcpy(desc->bytes + offset, &value, sizeof(T));
}

void scene_log(const char* text) {
    FILE* file = nullptr;
    if (fopen_s(&file, "C:\\Games\\Cyberpunk_2077\\red4ext\\logs\\private_scene_steps.log", "a") == 0 && file) {
        std::fprintf(file, "%s\n", text);
        std::fclose(file);
    }
}

// Minimal synchronous PxCpuDispatcher. PhysX only needs submitTask,
// getWorkerCount and a destructor; tasks are run inline on our thread.
void* gDispatcherVtable[3] = {};
struct DispatcherObject { void** vtable; } gDispatcher{gDispatcherVtable};

void dispatcher_destructor(void*) {}

uint32_t dispatcher_worker_count(void*) {
    return 1;
}

void dispatcher_submit(void*, void* task) {
    void** taskTable = task ? *reinterpret_cast<void***>(task) : nullptr;
    if (!taskTable) {
        return;
    }
    // PxBaseTask: slot 0 destructor, slot 1 run, slot 6 release.
    using Fn = void (__cdecl*)(void*);
    reinterpret_cast<Fn>(taskTable[1])(task);
    reinterpret_cast<Fn>(taskTable[6])(task);
}

bool in_module(void* pointer) {
    HMODULE module = GetModuleHandleW(L"PhysX3_x64.dll");
    if (!module) {
        return false;
    }
    const auto base = reinterpret_cast<uintptr_t>(module);
    const auto address = reinterpret_cast<uintptr_t>(pointer);
    return address >= base && address < base + 0x300000;
}

} // namespace

bool create(State* state, void* physics, const void* gameSceneDesc) {
    if (!physics || !gameSceneDesc || state->scene) {
        return state->scene != nullptr;
    }
    void** physicsTable = vtable(physics);
    if (!physicsTable) {
        return false;
    }

    gDispatcherVtable[0] = reinterpret_cast<void*>(&dispatcher_submit);
    gDispatcherVtable[1] = reinterpret_cast<void*>(&dispatcher_worker_count);
    gDispatcherVtable[2] = reinterpret_cast<void*>(&dispatcher_destructor);

    // Clone the descriptor the game itself used. This avoids guessing any
    // PxSceneDesc offsets or filter shader pointers. Replace only the CPU
    // dispatcher with our own so we never share the game's worker tasks.
    Desc desc;
    __try {
        std::memcpy(desc.bytes, gameSceneDesc, sizeof(desc.bytes));
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    put(&desc, 160, &gDispatcher);
    scene_log("private scene: cloned game PxSceneDesc with own dispatcher");

    void* scene = reinterpret_cast<void*>(call(physicsTable[physxext::slot::kCreateScene],
        reinterpret_cast<uint64_t>(physics), reinterpret_cast<uint64_t>(&desc),
        0, 0, 0, 0));
    if (!scene) {
        scene_log("private scene: createScene FAILED");
        return false;
    }
    scene_log("private scene: createScene ok");
    state->scene = scene;
    return true;
}

void step(State* state, float dt) {
    if (!state->scene) {
        return;
    }
    void** table = vtable(state->scene);
    if (!table) {
        return;
    }
    // Verified from vtable disassembly: 56 = simulate, 61 = fetchResults.
    // Slots 58/63 are collide/processCallbacks and corrupt the scene.
    call_simulate(table[56], state->scene, dt);
    call_fetch_results(table[61], state->scene);
}

void release(State* state) {
    // Releasing our scene during game teardown faults. The pinned DLL and the
    // game's own shutdown will reclaim it.
    state->scene = nullptr;
}

void release_active(State* state) {
    // Only call this while the game is alive (session change, not quit).
    if (!state->scene) {
        return;
    }
    void** table = vtable(state->scene);
    if (table) {
        call(table[1], reinterpret_cast<uint64_t>(state->scene), 0, 0, 0, 0, 0);
    }
    state->scene = nullptr;
}

} // namespace physxscene
