#pragma once

#include <cstdint>

namespace physxext {

// Minimal ABI-compatible mirror of PhysX 3.4 POD types. Layouts are verified
// against the PhysX 3.4 headers; no PhysX SDK headers are included.
struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct Quat {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 1.0f;
};

struct Transform {
    Quat q;
    Vec3 p;
};

// PxGeometry base is a 4-byte enum (PxGeometryType::eSPHERE == 0).
struct SphereGeometry {
    uint32_t type = 0;
    float radius = 0.0f;
};

// PxBoxGeometry: PxGeometry (4-byte enum eBOX == 3) + half extents.
struct BoxGeometry {
    uint32_t type = 3;
    Vec3 halfExtents;
};

struct FilterData {
    uint32_t word0 = 0;
    uint32_t word1 = 0;
    uint32_t word2 = 0;
    uint32_t word3 = 0;
};

// PxStrideIterator<T> is pointer + stride + 4 bytes padding (16 bytes).
struct StrideIterator {
    const void* ptr = nullptr;
    uint32_t stride = 0;
    uint32_t pad = 0;
};

// PxParticleCreationData: 4-byte count, 4 bytes padding, five stride iterators.
struct ParticleCreationData {
    uint32_t numParticles = 0;
    uint32_t pad = 0;
    StrideIterator indexBuffer;
    StrideIterator positionBuffer;
    StrideIterator velocityBuffer;
    StrideIterator restOffsetBuffer;
    StrideIterator flagBuffer;
};

// PxParticleReadData inherits PxLockedData (8-byte vptr, no data).
struct ParticleReadData {
    void* vtable = nullptr;
    uint32_t nbValidParticles = 0;
    uint32_t validParticleRange = 0;
    const uint32_t* validParticleBitmap = nullptr;
    StrideIterator positionBuffer;
    StrideIterator velocityBuffer;
    StrideIterator restOffsetBuffer;
    StrideIterator flagsBuffer;
    StrideIterator collisionNormalBuffer;
    StrideIterator collisionVelocityBuffer;
};

enum class ForceMode : uint32_t {
    Force = 0,
    Impulse = 1,
    VelocityChange = 2,
    Acceleration = 3,
};

enum class BodyFlag : uint32_t {
    Kinematic = 1u << 0,
    Ccd = 1u << 2,
};

// Verified vtable slot indices for PhysX 3.4 in Cyberpunk 2077 2.50.
// Cloth and particle APIs are compiled in, matching the official header order.
namespace rva {

// Verified in two sessions on game 2.50. Guarded by a slot-target check before use.
constexpr uintptr_t kPhysicsVtable = 0x20A310;
constexpr uintptr_t kCreateScene = 0x47D80;
constexpr uintptr_t kCreateRigidStatic = 0x48090;
constexpr uintptr_t kCreateRigidDynamic = 0x48150;

} // namespace rva

namespace slot {

// PxPhysics
constexpr int kRelease = 1;
constexpr int kGetFoundation = 2;
constexpr int kCreateAggregate = 3;
constexpr int kGetTolerancesScale = 4;
constexpr int kCreateScene = 18;
constexpr int kGetNbScenes = 19;
constexpr int kGetScenes = 20;
constexpr int kCreateRigidStatic = 21;
constexpr int kCreateRigidDynamic = 22;
constexpr int kCreateParticleSystem = 23;
constexpr int kCreateParticleFluid = 24;
constexpr int kCreateShape = 27;
constexpr int kGetNbShapes = 28;
constexpr int kGetShapes = 29;
constexpr int kCreateMaterial = 32;
constexpr int kGetNbMaterials = 33;
constexpr int kGetMaterials = 34;

// PxShape (PxBase slots 0..4, then PxShape virtuals in declaration order)
constexpr int kShapeGetActor = 16;
constexpr int kShapeSetSimulationFilterData = 19;
constexpr int kShapeSetQueryFilterData = 21;

// PxActor (PxBase slots 0..4, then PxActor virtuals)
constexpr int kActorGetType = 5;
constexpr int kActorGetScene = 6;

// PxRigidActor (PxActor slots 0..19, then PxRigidActor virtuals)
constexpr int kActorSetGlobalPose = 21;
constexpr int kActorAttachShape = 23;
constexpr int kActorDetachShape = 24;

// PxRigidBody (PxRigidActor slots 0..28, then PxRigidBody virtuals)
constexpr int kBodySetMass = 31;
constexpr int kBodyGetLinearVelocity = 37;
constexpr int kBodySetLinearVelocity = 38;
constexpr int kBodyAddForce = 41;
constexpr int kBodySetRigidBodyFlag = 45;

// PxParticleBase (after PxActor slots 0..19)
// Slot 20 is the working lock-read entry in this build; slot 21 faults.
constexpr int kParticleLockRead = 20;
constexpr int kParticleCreate = 22;
// Verified in this build: slot 23 releases everything, slot 24 takes an index
// list. This differs from stock PhysX 3.4 header order.
constexpr int kParticleReleaseAll = 23;
constexpr int kParticleReleaseIndexed = 24;
constexpr int kParticleSetPositions = 25;
constexpr int kParticleSetVelocities = 26;
constexpr int kParticleSetDamping = 30;
constexpr int kParticleSetMass = 36;
constexpr int kParticleSetRestOffset = 51;
constexpr int kParticleSetContactOffset = 53;
constexpr int kParticleSetMaxMotionDistance = 49;
constexpr int kParticleSetBaseFlag = 45;
constexpr int kParticleSetReadDataFlag = 57;

// PxParticleFluid (after PxParticleBase slots 0..57)
constexpr int kFluidSetStiffness = 61;
constexpr int kFluidSetViscosity = 63;
constexpr int kFluidSetRestParticleDistance = 65;

// PxScene (destructor is slot 0 in this build)
constexpr int kSceneAddActor = 10;
constexpr int kSceneRemoveActor = 13;
constexpr int kSceneGetNbActors = 18;
constexpr int kSceneGetActors = 19;

} // namespace slot
} // namespace physxext
