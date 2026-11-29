#include "PhysXExt.h"

#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <mutex>
#include <string>
#include <unordered_map>

namespace physxext {
namespace {

struct Context {
    HMODULE module = nullptr;
    uintptr_t moduleBase = 0;
    size_t moduleSize = 0;
    void* physics = nullptr;
    void* scene = nullptr;
    bool initialized = false;
    std::string status;
};

Context& Ctx() {
    static Context ctx;
    return ctx;
}

struct BodyRecord {
    void* actor = nullptr;
    void* shape = nullptr;
    void* material = nullptr;
    void* scene = nullptr;
};

std::mutex& RegistryMutex() {
    static std::mutex mtx;
    return mtx;
}

std::unordered_map<uint64_t, BodyRecord>& Registry() {
    static std::unordered_map<uint64_t, BodyRecord> bodies;
    return bodies;
}

uint64_t nextHandle = 1;

bool gDebugSteps = false;

void DebugStep(const char* text) {
    if (!gDebugSteps) {
        return;
    }
    FILE* file = nullptr;
    if (fopen_s(&file,
                "C:\\Games\\Cyberpunk_2077\\red4ext\\logs\\physxext_steps.log",
                "a") == 0 && file) {
        std::fprintf(file, "%s\n", text);
        std::fflush(file);
        std::fclose(file);
    }
}

std::atomic<bool> gHooksPassThrough{false};
alignas(16) unsigned char gSceneDescSnapshot[512] = {};
bool gSceneDescCaptured = false;

void* volatile gCapturedScene = nullptr;
void* volatile gCapturedActor = nullptr;
void* gOriginalCreateScene = nullptr;
void* gOriginalCreateRigidDynamic = nullptr;
void* gOriginalCreateRigidStatic = nullptr;

void* __cdecl CreateSceneDetour(void* self, const void* desc) {
    using Fn = void* (__cdecl*)(void*, const void*);
    void* original = gOriginalCreateScene;
    if (!gSceneDescCaptured && desc) {
        __try {
            std::memcpy(gSceneDescSnapshot, desc, sizeof(gSceneDescSnapshot));
            gSceneDescCaptured = true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
    if (gHooksPassThrough.load()) {
        return original ? reinterpret_cast<Fn>(original)(self, desc) : nullptr;
    }
    void* scene = original ? reinterpret_cast<Fn>(original)(self, desc) : nullptr;
    if (scene) {
        InterlockedExchangePointer(reinterpret_cast<void* volatile*>(&gCapturedScene), scene);
    }
    return scene;
}

void* __cdecl CreateActorDetour(void* self, const void* pose, void* original) {
    using Fn = void* (__cdecl*)(void*, const void*);
    void* actor = original ? reinterpret_cast<Fn>(original)(self, pose) : nullptr;
    if (gHooksPassThrough.load()) {
        return actor;
    }
    if (actor) {
        InterlockedExchangePointer(reinterpret_cast<void* volatile*>(&gCapturedActor), actor);
    }
    return actor;
}

void* __cdecl CreateRigidDynamicDetour(void* self, const void* pose) {
    return CreateActorDetour(self, pose, gOriginalCreateRigidDynamic);
}

void* __cdecl CreateRigidStaticDetour(void* self, const void* pose) {
    return CreateActorDetour(self, pose, gOriginalCreateRigidStatic);
}

size_t ModuleImageSize(uintptr_t base) {
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
        return 0;
    }
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(
        base + static_cast<size_t>(dos->e_lfanew));
    return nt->OptionalHeader.SizeOfImage;
}

int vtable_length(void** table, uintptr_t base, size_t size, int maxSlots) {
    if (!table) {
        return 0;
    }
    for (int i = 0; i < maxSlots; ++i) {
        const uintptr_t address = reinterpret_cast<uintptr_t>(table[i]);
        if (address < base || address >= base + size) {
            return i;
        }
    }
    return maxSlots;
}

bool InModule(void* pointer) {
    const auto address = reinterpret_cast<uintptr_t>(pointer);
    const Context& ctx = Ctx();
    return ctx.moduleBase != 0 && address >= ctx.moduleBase
        && address < ctx.moduleBase + ctx.moduleSize;
}

void** VTable(void* object) {
    return object ? *reinterpret_cast<void***>(object) : nullptr;
}

bool HasSlot(void* object, int index) {
    void** table = VTable(object);
    return table && InModule(table[index]);
}

// __try helpers must not contain objects with destructors.
#pragma warning(push)
#pragma warning(disable : 4100)

void* CallGetPhysics(void* fn) {
    __try {
        return reinterpret_cast<void* (__cdecl*)()>(fn)();
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

uint64_t CallRaw(void* fn, uint64_t a0, uint64_t a1, uint64_t a2,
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

void* CallCreateMaterial(void* object, void* fn, float a, float b, float c) {
    __try {
        using Fn = void* (__cdecl*)(void*, float, float, float);
        return reinterpret_cast<Fn>(fn)(object, a, b, c);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

void CallSetMass(void* object, void* fn, float mass) {
    __try {
        using Fn = void (__cdecl*)(void*, float);
        reinterpret_cast<Fn>(fn)(object, mass);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

#pragma warning(pop)

void SetStatus(const char* format, ...) {
    char buffer[512];
    va_list args;
    va_start(args, format);
    vsnprintf_s(buffer, sizeof(buffer), _TRUNCATE, format, args);
    va_end(args);
    Ctx().status = buffer;
}

void AppendStatus(const char* format, ...) {
    char buffer[512];
    va_list args;
    va_start(args, format);
    vsnprintf_s(buffer, sizeof(buffer), _TRUNCATE, format, args);
    va_end(args);
    Ctx().status += buffer;
}

} // namespace

void SetDebugSteps(bool enable) {
    gDebugSteps = enable;
}

bool PatchSlot(void** slotAddress, void* expected, void* detour, void** originalOut) {
    if (*slotAddress != expected) {
        return false;
    }
    DWORD oldProtect = 0;
    if (!VirtualProtect(slotAddress, sizeof(void*), PAGE_READWRITE, &oldProtect)) {
        return false;
    }
    *originalOut = *slotAddress;
    *slotAddress = detour;
    DWORD ignored = 0;
    VirtualProtect(slotAddress, sizeof(void*), oldProtect, &ignored);
    FlushInstructionCache(GetCurrentProcess(), slotAddress, sizeof(void*));
    return true;
}

void SetHooksPassThrough(bool enable) {
    gHooksPassThrough.store(enable);
}

void ClearSceneForRecapture() {
    Context& ctx = Ctx();
    ctx.scene = nullptr;
    InterlockedExchangePointer(reinterpret_cast<void* volatile*>(&gCapturedScene), nullptr);
    InterlockedExchangePointer(reinterpret_cast<void* volatile*>(&gCapturedActor), nullptr);
    gSceneDescCaptured = false;
    gHooksPassThrough.store(false);
}

const void* CapturedSceneDesc() {
    return gSceneDescCaptured ? gSceneDescSnapshot : nullptr;
}

std::string InstallSceneHook() {
    HMODULE module = nullptr;
    // Pin PhysX3 so our detours stay valid if RED4ext unloads our DLL while a
    // game thread is inside a hook.
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                            reinterpret_cast<LPCWSTR>(&InstallSceneHook), &module)) {
        return "scene hook: could not pin module";
    }
    module = GetModuleHandleW(L"PhysX3_x64.dll");
    if (!module) {
        return "scene hook: PhysX3_x64.dll not loaded at plugin load";
    }
    Context& ctx = Ctx();
    const uintptr_t base = reinterpret_cast<uintptr_t>(module);
    ctx.module = module;
    ctx.moduleBase = base;
    ctx.moduleSize = ModuleImageSize(base);
    const uintptr_t vtable = base + rva::kPhysicsVtable;
    void** slots = reinterpret_cast<void**>(vtable);

    int installed = 0;
    if (PatchSlot(slots + slot::kCreateScene,
                  reinterpret_cast<void*>(base + rva::kCreateScene),
                  reinterpret_cast<void*>(&CreateSceneDetour), &gOriginalCreateScene)) {
        ++installed;
    }
    if (PatchSlot(slots + slot::kCreateRigidDynamic,
                  reinterpret_cast<void*>(base + rva::kCreateRigidDynamic),
                  reinterpret_cast<void*>(&CreateRigidDynamicDetour), &gOriginalCreateRigidDynamic)) {
        ++installed;
    }
    if (PatchSlot(slots + slot::kCreateRigidStatic,
                  reinterpret_cast<void*>(base + rva::kCreateRigidStatic),
                  reinterpret_cast<void*>(&CreateRigidStaticDetour), &gOriginalCreateRigidStatic)) {
        ++installed;
    }
    char buffer[256];
    std::snprintf(buffer, sizeof(buffer), "scene hooks installed: %d/3", installed);
    return buffer;
}

void RestoreSceneHooks() {
    HMODULE module = GetModuleHandleW(L"PhysX3_x64.dll");
    if (!module) {
        return;
    }
    void** slots = reinterpret_cast<void**>(
        reinterpret_cast<uintptr_t>(module) + rva::kPhysicsVtable);
    auto restore = [slots](int index, void*& original) {
        if (!original) {
            return;
        }
        void** slot = slots + index;
        // Another mod may have chained after us; never overwrite its detour.
        void* installed = index == slot::kCreateScene
            ? reinterpret_cast<void*>(&CreateSceneDetour)
            : (index == slot::kCreateRigidDynamic
                ? reinterpret_cast<void*>(&CreateRigidDynamicDetour)
                : reinterpret_cast<void*>(&CreateRigidStaticDetour));
        if (*slot != installed) {
            original = nullptr;
            return;
        }
        DWORD oldProtect = 0;
        if (VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &oldProtect)) {
            *slot = original;
            DWORD ignored = 0;
            VirtualProtect(slot, sizeof(void*), oldProtect, &ignored);
            FlushInstructionCache(GetCurrentProcess(), slot, sizeof(void*));
        }
        original = nullptr;
    };
    restore(slot::kCreateScene, gOriginalCreateScene);
    restore(slot::kCreateRigidDynamic, gOriginalCreateRigidDynamic);
    restore(slot::kCreateRigidStatic, gOriginalCreateRigidStatic);
}

std::string ProbeSceneActors() {
    std::string report;
    auto append = [&report](const char* fmt, ...) {
        char buffer[256];
        va_list args;
        va_start(args, fmt);
        vsnprintf_s(buffer, sizeof(buffer), _TRUNCATE, fmt, args);
        va_end(args);
        report += buffer;
        report += '\n';
    };
    Context& ctx = Ctx();
    if (!ctx.scene) {
        append("actors: no PxScene");
        return report;
    }
    void** table = VTable(ctx.scene);
    if (!table || !InModule(table[18]) || !InModule(table[19])) {
        append("actors: bad scene vtable");
        return report;
    }
    const uint64_t scene = reinterpret_cast<uint64_t>(ctx.scene);
    append("actors: static=%llu dynamic=%llu particle=%llu all=%llu",
           static_cast<unsigned long long>(CallRaw(table[18], scene, 1, 0, 0, 0, 0)),
           static_cast<unsigned long long>(CallRaw(table[18], scene, 2, 0, 0, 0, 0)),
           static_cast<unsigned long long>(CallRaw(table[18], scene, 4, 0, 0, 0, 0)),
           static_cast<unsigned long long>(CallRaw(table[18], scene, 7, 0, 0, 0, 0)));

    void* actors[128] = {};
    const uint64_t got = CallRaw(table[19], scene, 7,
                                 reinterpret_cast<uint64_t>(actors),
                                 128, 0, 0);
    append("actors: getActors returned %llu", static_cast<unsigned long long>(got));
    const uint32_t limit = static_cast<uint32_t>(std::min<uint64_t>(got, 16));
    for (uint32_t i = 0; i < limit; ++i) {
        void** actorTable = VTable(actors[i]);
        const uint64_t type = actorTable && InModule(actorTable[5])
            ? CallRaw(actorTable[5], reinterpret_cast<uint64_t>(actors[i]), 0, 0, 0, 0, 0)
            : 0xFFFFull;
        append("  actor[%u]=%p type=%llu", i, actors[i],
               static_cast<unsigned long long>(type));
    }
    return report;
}

std::string ProbeGpuSupport() {
    std::string report;
    auto append = [&report](const char* fmt, ...) {
        char buffer[512];
        va_list args;
        va_start(args, fmt);
        vsnprintf_s(buffer, sizeof(buffer), _TRUNCATE, fmt, args);
        va_end(args);
        report += buffer;
        report += '\n';
    };
    Context& ctx = Ctx();
    if (!ctx.physics) {
        append("gpu probe: no PxPhysics");
        return report;
    }
    void** table = VTable(ctx.physics);
    if (!table) {
        append("gpu probe: bad physics vtable");
        return report;
    }
    void* foundation = reinterpret_cast<void*>(CallRaw(table[2],
        reinterpret_cast<uint64_t>(ctx.physics), 0, 0, 0, 0, 0));
    append("gpu probe: foundation=%p", foundation);
    auto* create = GetProcAddress(ctx.module, "PxCreateCudaContextManager");
    append("gpu probe: PxCreateCudaContextManager=%p", create);
    if (!create || !foundation) {
        return report;
    }
    alignas(16) unsigned char desc[128] = {};
    using Fn2 = void* (__cdecl*)(void*, void*);
    void* manager = reinterpret_cast<Fn2>(create)(foundation, desc);
    append("gpu probe: context manager=%p", manager);
    return report;
}

std::string ProbeFluidSupport() {
    Context& ctx = Ctx();
    std::string report;
    auto append = [&report](const char* fmt, ...) {
        char buffer[512];
        va_list args;
        va_start(args, fmt);
        vsnprintf_s(buffer, sizeof(buffer), _TRUNCATE, fmt, args);
        va_end(args);
        report += buffer;
        report += '\n';
    };

    if (!ctx.physics) {
        append("fluid probe: no PxPhysics (enable PhysXExt first)");
        return report;
    }
    void** physicsTable = VTable(ctx.physics);
    if (!physicsTable || !InModule(physicsTable[slot::kCreateParticleFluid])) {
        append("fluid probe: createParticleFluid vtable slot invalid");
        return report;
    }

    auto* registerProc = GetProcAddress(ctx.module, "PxRegisterParticles");
    append("fluid probe: PxRegisterParticles export=%p",
           registerProc ? registerProc : nullptr);

    auto tryCreate = [&]() -> void* {
        return reinterpret_cast<void*>(CallRaw(
            physicsTable[slot::kCreateParticleFluid],
            reinterpret_cast<uint64_t>(ctx.physics), 2048, 0, 0, 0, 0));
    };

    void* fluid = tryCreate();
    append("fluid probe: createParticleFluid first try=%p", fluid);
    if (!fluid && registerProc) {
        using RegisterFn = void(__cdecl*)(void*);
        reinterpret_cast<RegisterFn>(registerProc)(ctx.physics);
        fluid = tryCreate();
        append("fluid probe: createParticleFluid after register=%p", fluid);
    }
    if (!fluid) {
        return report;
    }

    void** table = VTable(fluid);
    if (table) {
        const int count = vtable_length(table, ctx.moduleBase, ctx.moduleSize, 96);
        append("fluid probe: vtable slots=%d", count);
        for (int i = 0; i < count; ++i) {
            const uintptr_t address = reinterpret_cast<uintptr_t>(table[i]);
            append("  slot[%02d] = 0x%llx (RVA +0x%llx)", i,
                   static_cast<unsigned long long>(address),
                   static_cast<unsigned long long>(address - ctx.moduleBase));
        }
    }
    // Do not add it to the scene; just release the probe instance.
    CallRaw(table[0], reinterpret_cast<uint64_t>(fluid), 0, 0, 0, 0, 0);
    return report;
}

void TryCaptureScene() {
    Context& ctx = Ctx();
    if (ctx.scene) {
        return;
    }
    void* actor = InterlockedCompareExchangePointer(
        reinterpret_cast<void* volatile*>(&gCapturedActor), nullptr, nullptr);
    if (!actor || !HasSlot(actor, slot::kActorGetScene)) {
        return;
    }
    void* scene = reinterpret_cast<void*>(CallRaw(
        VTable(actor)[slot::kActorGetScene], reinterpret_cast<uint64_t>(actor),
        0, 0, 0, 0, 0));
    if (scene && HasSlot(scene, slot::kSceneGetNbActors)) {
        ctx.scene = scene;
        AppendStatus("actor getScene captured PxScene=0x%llx\n",
                     static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(scene)));
    }
}

bool Initialize() {
    Context& ctx = Ctx();
    if (ctx.initialized) {
        return ctx.physics != nullptr && ctx.scene != nullptr;
    }
    ctx.initialized = true;
    SetStatus("");

    ctx.module = GetModuleHandleW(L"PhysX3_x64.dll");
    if (!ctx.module) {
        SetStatus("PhysX3_x64.dll not loaded");
        return false;
    }
    ctx.moduleBase = reinterpret_cast<uintptr_t>(ctx.module);
    ctx.moduleSize = ModuleImageSize(ctx.moduleBase);

    const auto* getPhysicsProc = GetProcAddress(ctx.module, "PxGetPhysics");
    if (!getPhysicsProc) {
        SetStatus("PxGetPhysics export missing");
        return false;
    }
    ctx.physics = CallGetPhysics(reinterpret_cast<void*>(getPhysicsProc));
    // Slot 22/21 are hooked by us, so validate against an unhooked slot.
    if (!ctx.physics || !HasSlot(ctx.physics, slot::kCreateMaterial)) {
        ctx.physics = nullptr;
        SetStatus("PxPhysics unavailable or vtable mismatch");
        return false;
    }

    void* captured = InterlockedCompareExchangePointer(
        reinterpret_cast<void* volatile*>(&gCapturedScene), nullptr, nullptr);
    if (captured && HasSlot(captured, slot::kSceneGetNbActors)) {
        ctx.scene = captured;
        AppendStatus("createScene hook captured the scene\n");
    }
    AppendStatus("PxPhysics=0x%llx PxScene=0x%llx sceneActors=0\n",
               static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(ctx.physics)),
               static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(ctx.scene)));

    return ctx.physics != nullptr && ctx.scene != nullptr;
}

bool IsReady() {
    Context& ctx = Ctx();
    return ctx.physics && ctx.scene;
}

void* GetPhysics() {
    Initialize();
    return Ctx().physics;
}

void* GetScene() {
    Initialize();
    return Ctx().scene;
}

BodyHandle CreateBody(const void* geometry, Vec3 position, bool dynamic) {
    if (!Initialize()) {
        return {};
    }
    void** physicsTable = VTable(Ctx().physics);
    void** sceneTable = VTable(Ctx().scene);
    if (!physicsTable || !sceneTable) {
        return {};
    }

    DebugStep("CreateBody: calling createMaterial");
    void* material = CallCreateMaterial(Ctx().physics,
        physicsTable[slot::kCreateMaterial], 0.5f, 0.5f, 0.1f);
    DebugStep(material ? "CreateBody: material ok" : "CreateBody: material FAILED");
    if (!material) {
        return {};
    }

    void* materials[1] = {material};
    // PxShapeFlags is passed by invisible reference in this build: the sixth
    // argument is a pointer to the byte, not the byte itself.
    // eSIMULATION(1) | eQUERY(2) | eVISUALIZATION(8). Old value 0x07 also set
    // eTRIGGER(4), which makes shapes non-solid.
    uint8_t shapeFlags = 0x0B;
    DebugStep("CreateBody: calling createShape");
    void* shape = reinterpret_cast<void*>(CallRaw(
        physicsTable[slot::kCreateShape],
        reinterpret_cast<uint64_t>(Ctx().physics),
        reinterpret_cast<uint64_t>(geometry),
        reinterpret_cast<uint64_t>(materials), 1, 0,
        reinterpret_cast<uint64_t>(&shapeFlags)));
    DebugStep(shape ? "CreateBody: shape ok" : "CreateBody: shape FAILED");
    if (!shape) {
        return {};
    }

    Transform pose;
    pose.p = position;
    DebugStep("CreateBody: calling createRigidDynamic");
    void* actor = reinterpret_cast<void*>(CallRaw(
        physicsTable[dynamic ? slot::kCreateRigidDynamic : slot::kCreateRigidStatic],
        reinterpret_cast<uint64_t>(Ctx().physics),
        reinterpret_cast<uint64_t>(&pose), 0, 0, 0, 0));
    DebugStep(actor ? "CreateBody: actor ok" : "CreateBody: actor FAILED");
    if (!actor) {
        CallRaw(VTable(shape)[0], reinterpret_cast<uint64_t>(shape), 0, 0, 0, 0, 0);
        return {};
    }

    void** actorTable = VTable(actor);
    DebugStep("CreateBody: attachShape");
    CallRaw(actorTable[slot::kActorAttachShape],
        reinterpret_cast<uint64_t>(actor), reinterpret_cast<uint64_t>(shape), 0, 0, 0, 0);
    DebugStep("CreateBody: addActor");
    CallRaw(sceneTable[slot::kSceneAddActor],
        reinterpret_cast<uint64_t>(Ctx().scene), reinterpret_cast<uint64_t>(actor), 0, 0, 0, 0);
    DebugStep("CreateBody: addActor done");

    if (dynamic && HasSlot(actor, slot::kBodySetMass)) {
        CallSetMass(actor, VTable(actor)[slot::kBodySetMass], 0.05f);
    }

    std::lock_guard<std::mutex> lock(RegistryMutex());
    const uint64_t id = nextHandle++;
    Registry()[id] = {actor, shape, material, Ctx().scene};
    return BodyHandle{id};
}

BodyHandle CreateSphere(Vec3 position, float radius, bool dynamic) {
    if (radius <= 0.0f) {
        return {};
    }
    SphereGeometry geometry;
    geometry.radius = radius;
    return CreateBody(&geometry, position, dynamic);
}

BodyHandle CreateBox(Vec3 position, Vec3 halfExtents, bool dynamic) {
    BoxGeometry geometry;
    geometry.halfExtents = halfExtents;
    return CreateBody(&geometry, position, dynamic);
}

void DestroyBody(BodyHandle body) {
    if (!body.Valid()) {
        return;
    }
    std::lock_guard<std::mutex> lock(RegistryMutex());
    auto& bodies = Registry();
    const auto it = bodies.find(body.value);
    if (it == bodies.end()) {
        return;
    }
    const BodyRecord record = it->second;
    bodies.erase(it);

    if (record.scene && HasSlot(record.scene, slot::kSceneRemoveActor)) {
        CallRaw(VTable(record.scene)[slot::kSceneRemoveActor],
            reinterpret_cast<uint64_t>(record.scene),
            reinterpret_cast<uint64_t>(record.actor), 1, 0, 0, 0);
    }
    if (record.actor && HasSlot(record.actor, slot::kActorDetachShape)) {
        CallRaw(VTable(record.actor)[slot::kActorDetachShape],
            reinterpret_cast<uint64_t>(record.actor),
            reinterpret_cast<uint64_t>(record.shape), 1, 0, 0, 0);
    }
    if (record.shape && HasSlot(record.shape, 0)) {
        CallRaw(VTable(record.shape)[0], reinterpret_cast<uint64_t>(record.shape),
                0, 0, 0, 0, 0);
    }
    if (record.actor && HasSlot(record.actor, 0)) {
        CallRaw(VTable(record.actor)[0], reinterpret_cast<uint64_t>(record.actor),
                0, 0, 0, 0, 0);
    }
    if (record.material && HasSlot(record.material, 0)) {
        CallRaw(VTable(record.material)[0], reinterpret_cast<uint64_t>(record.material),
                0, 0, 0, 0, 0);
    }
}

void SetPose(BodyHandle body, Vec3 position, Quat orientation) {
    std::lock_guard<std::mutex> lock(RegistryMutex());
    const auto it = Registry().find(body.value);
    if (it == Registry().end() || !HasSlot(it->second.actor, slot::kActorSetGlobalPose)) {
        return;
    }
    Transform pose;
    pose.q = orientation;
    pose.p = position;
    CallRaw(VTable(it->second.actor)[slot::kActorSetGlobalPose],
        reinterpret_cast<uint64_t>(it->second.actor),
        reinterpret_cast<uint64_t>(&pose), 1, 0, 0, 0);
}

void SetVelocity(BodyHandle body, Vec3 velocity) {
    std::lock_guard<std::mutex> lock(RegistryMutex());
    const auto it = Registry().find(body.value);
    if (it == Registry().end() || !HasSlot(it->second.actor, slot::kBodySetLinearVelocity)) {
        return;
    }
    CallRaw(VTable(it->second.actor)[slot::kBodySetLinearVelocity],
        reinterpret_cast<uint64_t>(it->second.actor),
        reinterpret_cast<uint64_t>(&velocity), 1, 0, 0, 0);
}

void ApplyImpulse(BodyHandle body, Vec3 impulse) {
    std::lock_guard<std::mutex> lock(RegistryMutex());
    const auto it = Registry().find(body.value);
    if (it == Registry().end() || !HasSlot(it->second.actor, slot::kBodyAddForce)) {
        return;
    }
    CallRaw(VTable(it->second.actor)[slot::kBodyAddForce],
        reinterpret_cast<uint64_t>(it->second.actor),
        reinterpret_cast<uint64_t>(&impulse), static_cast<uint64_t>(ForceMode::Impulse),
        1, 0, 0);
}

void SetMass(BodyHandle body, float mass) {
    std::lock_guard<std::mutex> lock(RegistryMutex());
    const auto it = Registry().find(body.value);
    if (it == Registry().end() || !HasSlot(it->second.actor, slot::kBodySetMass)) {
        return;
    }
    CallSetMass(it->second.actor, VTable(it->second.actor)[slot::kBodySetMass], mass);
}

void SetCCD(BodyHandle body, bool enable) {
    std::lock_guard<std::mutex> lock(RegistryMutex());
    const auto it = Registry().find(body.value);
    if (it == Registry().end() || !HasSlot(it->second.actor, slot::kBodySetRigidBodyFlag)) {
        return;
    }
    CallRaw(VTable(it->second.actor)[slot::kBodySetRigidBodyFlag],
        reinterpret_cast<uint64_t>(it->second.actor),
        static_cast<uint64_t>(BodyFlag::Ccd), enable ? 1u : 0u, 0, 0, 0);
}

std::string Status() {
    Initialize();
    return Ctx().status;
}

const Api* GetPhysXExtApi() {
    static Api api{
        kApiVersion,
        &IsReady,
        &GetPhysics,
        &GetScene,
        &CreateSphere,
        &CreateBox,
        &DestroyBody,
        &SetPose,
        &SetVelocity,
        &ApplyImpulse,
        &SetMass,
        &SetCCD,
    };
    return &api;
}

} // namespace physxext
