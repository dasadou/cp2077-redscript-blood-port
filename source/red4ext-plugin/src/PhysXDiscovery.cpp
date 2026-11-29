#include "PhysXDiscovery.h"

#include <Windows.h>

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <string>

namespace cp2077_blood {
namespace {

constexpr uint32_t kInvalidProbe = 0xFFFFFFFFu;

struct Report {
    std::string text;

    void Add(const char* aFormat, ...) {
        char buffer[1024];
        va_list args;
        va_start(args, aFormat);
        vsnprintf_s(buffer, sizeof(buffer), _TRUNCATE, aFormat, args);
        va_end(args);
        text += buffer;
        text += '\n';
    }
};

// These helpers deliberately contain no C++ objects with destructors: MSVC
// does not allow __try in a function that requires object unwinding.
#pragma warning(push)
#pragma warning(disable : 4100)

void* CallGetPhysics(void* aFunction) {
    __try {
        using Fn = void* (__cdecl*)();
        return reinterpret_cast<Fn>(aFunction)();
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

uint64_t CallReturnPointer(void* aObject, void* aFunction) {
    __try {
        using Fn = uint64_t(__cdecl*)(void*);
        return reinterpret_cast<Fn>(aFunction)(aObject);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

uint32_t CallGetNb(void* aObject, void* aFunction) {
    __try {
        using Fn = uint32_t(__cdecl*)(void*);
        return reinterpret_cast<Fn>(aFunction)(aObject);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return kInvalidProbe;
    }
}

uint32_t CallGetScenes(void* aObject, void* aFunction, void** aBuffer,
                       uint32_t aBufferSize, uint32_t aStartIndex) {
    __try {
        using Fn = uint32_t(__cdecl*)(void*, void**, uint32_t, uint32_t);
        return reinterpret_cast<Fn>(aFunction)(aObject, aBuffer, aBufferSize, aStartIndex);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return kInvalidProbe;
    }
}

#pragma warning(pop)

size_t ModuleImageSize(uintptr_t aModuleBase) {
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(aModuleBase);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
        return 0;
    }
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(
        aModuleBase + static_cast<size_t>(dos->e_lfanew));
    return nt->OptionalHeader.SizeOfImage;
}

// The vtable is followed by unrelated data. Only accept pointers that still
// point inside the PhysX module, so we do not log garbage as slots.
int VtableLength(void* const* aVtable, uintptr_t aModuleBase, size_t aModuleSize,
                 int aMaxSlots) {
    for (int i = 0; i < aMaxSlots; ++i) {
        const uintptr_t address = reinterpret_cast<uintptr_t>(aVtable[i]);
        if (address < aModuleBase || address >= aModuleBase + aModuleSize) {
            return i;
        }
    }
    return aMaxSlots;
}

void DumpVtable(Report& aReport, const char* aLabel, void* const* aVtable,
                uintptr_t aModuleBase, int aSlotCount) {
    aReport.Add("%s vtable (%d slots):", aLabel, aSlotCount);
    for (int i = 0; i < aSlotCount; ++i) {
        const uintptr_t address = reinterpret_cast<uintptr_t>(aVtable[i]);
        const uintptr_t rva = aModuleBase ? address - aModuleBase : 0;
        aReport.Add("  slot[%02d] = 0x%016llx (RVA +0x%llx)",
                    i, static_cast<unsigned long long>(address),
                    static_cast<unsigned long long>(rva));
    }
}

bool IsValidPointerRange(uint64_t aValue) {
    return aValue > 0x10000ull && aValue < 0x7FFFFFFFFFFFll;
}

} // namespace

std::string ProbeGamePhysX() {
    Report report;

    HMODULE module = GetModuleHandleW(L"PhysX3_x64.dll");
    if (!module) {
        report.Add("PhysX3_x64.dll is not loaded; skipping PhysX probe.");
        return report.text;
    }
    const uintptr_t moduleBase = reinterpret_cast<uintptr_t>(module);
    const size_t moduleSize = ModuleImageSize(moduleBase);
    report.Add("PhysX3_x64.dll base = 0x%016llx size = 0x%llx",
               static_cast<unsigned long long>(moduleBase),
               static_cast<unsigned long long>(moduleSize));

    using GetPhysicsFn = void* (__cdecl*)();
    auto* getPhysics = reinterpret_cast<GetPhysicsFn>(GetProcAddress(module, "PxGetPhysics"));
    if (!getPhysics) {
        report.Add("PxGetPhysics export not found.");
        return report.text;
    }
    report.Add("PxGetPhysics = 0x%016llx",
               static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(getPhysics)));

    void* physics = CallGetPhysics(reinterpret_cast<void*>(getPhysics));
    if (!physics) {
        report.Add("PxGetPhysics returned null (physics not created yet).");
        return report.text;
    }
    report.Add("PxPhysics = 0x%016llx",
               static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(physics)));

    void** vtable = *reinterpret_cast<void***>(physics);
    if (!vtable) {
        report.Add("PxPhysics vtable is null.");
        return report.text;
    }
    report.Add("PxPhysics vtable = 0x%016llx (RVA +0x%llx)",
               static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(vtable)),
               static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(vtable) - moduleBase));

    // Slot map was verified against the PhysX 3.4 headers and by disassembling
    // PhysX3_x64.dll. Only read-only getters are called here: calling a slot
    // with the wrong signature corrupts memory (that caused the first crash).
    const int slotCount = VtableLength(vtable, moduleBase, moduleSize, 64);
    DumpVtable(report, "PxPhysics", vtable, moduleBase, slotCount);
    report.Add("Verified slot map: 1=release 2=getFoundation 3=createAggregate "
               "4=getTolerancesScale 18=createScene 19=getNbScenes 20=getScenes "
               "21=createRigidStatic 22=createRigidDynamic 27=createShape "
               "28=getNbShapes 29=getShapes 32=createMaterial 33=getNbMaterials "
               "34=getMaterials");

    const uint64_t foundation = CallReturnPointer(physics, vtable[2]);
    report.Add("getFoundation(slot 2) = 0x%016llx (%s)",
               static_cast<unsigned long long>(foundation),
               IsValidPointerRange(foundation) ? "valid" : "invalid");

    const uint64_t tolerances = CallReturnPointer(physics, vtable[4]);
    report.Add("getTolerancesScale(slot 4) = 0x%016llx (%s)",
               static_cast<unsigned long long>(tolerances),
               IsValidPointerRange(tolerances) ? "valid" : "invalid");

    const uint32_t sceneCount = CallGetNb(physics, vtable[19]);
    report.Add("getNbScenes(slot 19) = %u", sceneCount);

    void* scenes[8] = {};
    const uint32_t written = CallGetScenes(physics, vtable[20], scenes, 8, 0);
    report.Add("getScenes(slot 20) returned %u", written);
    if (written != kInvalidProbe && written <= 8) {
        for (uint32_t i = 0; i < written; ++i) {
            report.Add("  scene[%u] = 0x%016llx", i,
                       static_cast<unsigned long long>(
                           reinterpret_cast<uintptr_t>(scenes[i])));
            if (scenes[i]) {
                void** sceneVtable = *reinterpret_cast<void***>(scenes[i]);
                if (sceneVtable) {
                    const int sceneSlots = VtableLength(sceneVtable, moduleBase, moduleSize, 128);
                    DumpVtable(report, "PxScene", sceneVtable, moduleBase, sceneSlots);
                }
            }
        }
    }

    void* shapes[8] = {};
    const uint32_t shapeCount = CallGetNb(physics, vtable[28]);
    const uint32_t shapesWritten = CallGetScenes(physics, vtable[29], shapes, 8, 0);
    report.Add("getNbShapes(slot 28) = %u, getShapes(slot 29) returned %u",
               shapeCount, shapesWritten);

    void* materials[8] = {};
    const uint32_t materialCount = CallGetNb(physics, vtable[33]);
    const uint32_t materialsWritten = CallGetScenes(physics, vtable[34], materials, 8, 0);
    report.Add("getNbMaterials(slot 33) = %u, getMaterials(slot 34) returned %u",
               materialCount, materialsWritten);

    return report.text;
}

} // namespace cp2077_blood
