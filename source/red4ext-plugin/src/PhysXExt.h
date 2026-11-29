#pragma once

#include "PhysXTypes.h"

#include <string>

namespace physxext {

constexpr uint32_t kApiVersion = 1;

struct BodyHandle {
    uint64_t value = 0;
    bool Valid() const { return value != 0; }
};

// Versioned C++ consumer API. Other RED4ext plugins can retrieve this table
// with GetPhysXExtApi() instead of linking against our CRT or PhysX headers.
struct Api {
    uint32_t version = kApiVersion;
    bool (*IsReady)() = nullptr;
    void* (*GetPhysics)() = nullptr;
    void* (*GetScene)() = nullptr;
    BodyHandle (*CreateSphere)(Vec3 position, float radius, bool dynamic) = nullptr;
    BodyHandle (*CreateBox)(Vec3 position, Vec3 halfExtents, bool dynamic) = nullptr;
    void (*DestroyBody)(BodyHandle body) = nullptr;
    void (*SetPose)(BodyHandle body, Vec3 position, Quat orientation) = nullptr;
    void (*SetVelocity)(BodyHandle body, Vec3 velocity) = nullptr;
    void (*ApplyImpulse)(BodyHandle body, Vec3 impulse) = nullptr;
    void (*SetMass)(BodyHandle body, float mass) = nullptr;
    void (*SetCCD)(BodyHandle body, bool enable) = nullptr;
};

// Installs a chained PxPhysics::createScene hook at plugin load so the game's
// PxScene pointer is captured when the scene is created. Must be called before
// the game creates its scene.
std::string InstallSceneHook();
void RestoreSceneHooks();
void SetHooksPassThrough(bool enable);
void ClearSceneForRecapture();
const void* CapturedSceneDesc();

// Diagnostic only: checks whether PhysX 3.4 particle fluids can be created.
std::string ProbeFluidSupport();
std::string ProbeGpuSupport();
std::string ProbeSceneActors();

// Snapshot of the PxSceneDesc the game passed to createScene. Null until captured.
const void* CapturedSceneDesc();

// Enables step-by-step file logging for diagnostics (development only).
void SetDebugSteps(bool enable);

// Retries scene discovery from the last actor created by the game. Called each
// frame until the scene is available.
void TryCaptureScene();

// Populates singleton state from the game's live PhysX instance. Safe to call
// repeatedly; returns true once both PxPhysics and PxScene are available.
bool Initialize();

// Acquires the exported API table.
extern "C" __declspec(dllexport) const Api* GetPhysXExtApi();

// Direct C++ entry points (used by our own modules).
bool IsReady();
void* GetPhysics();
void* GetScene();
BodyHandle CreateSphere(Vec3 position, float radius, bool dynamic);
BodyHandle CreateBox(Vec3 position, Vec3 halfExtents, bool dynamic);
void DestroyBody(BodyHandle body);
void SetPose(BodyHandle body, Vec3 position, Quat orientation);
void SetVelocity(BodyHandle body, Vec3 velocity);
void ApplyImpulse(BodyHandle body, Vec3 impulse);
void SetMass(BodyHandle body, float mass);
void SetCCD(BodyHandle body, bool enable);

// Human-readable status for logs/diagnostics.
std::string Status();

} // namespace physxext
