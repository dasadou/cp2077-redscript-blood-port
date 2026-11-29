#include "PhysX5Fluid.h"

#include <PxPhysicsAPI.h>
#include <extensions/PxCudaHelpersExt.h>
#include <extensions/PxParticleExt.h>
#include <gpu/PxGpu.h>
#include <gpu/PxPhysicsGpu.h>
#include <PxIsosurfaceExtraction.h>
#include <PxSmoothing.h>
#include <PxParticleGpu.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace physx5 {
namespace {

using namespace physx;

void log_line(const char* text) {
    FILE* file = nullptr;
    if (fopen_s(&file, "C:\\Games\\Cyberpunk_2077\\red4ext\\logs\\physx5.log", "a") == 0
        && file) {
        std::fprintf(file, "%s\n", text);
        std::fclose(file);
    }
}

// SDK bridge: the only callback class in the project. It captures the GPU
// particle system and the CUDA stream PhysX actually used for this step.
class IsoCallback : public PxParticleSystemCallback {
public:
    PxGpuParticleSystem* host = nullptr;
    PxGpuParticleSystem* dev = nullptr;
    CUstream stream = 0;
    PxU32 count = 0;
    void onBegin(const PxGpuMirroredPointer<PxGpuParticleSystem>&, CUstream) override {}
    void onAdvance(const PxGpuMirroredPointer<PxGpuParticleSystem>&, CUstream) override {}
    void onPostSolve(const PxGpuMirroredPointer<PxGpuParticleSystem>& gps,
                     CUstream s) override {
        host = gps.mHostPtr;
        dev = gps.mDevicePtr;
        stream = s;
        count = host ? host->mCommonData.mNumParticles : 0;
    }
};
static IsoCallback gIsoCallback;
static std::vector<PxVec4> gSmoothScratch;

// Host result buffers for the GPU marching-cubes extraction. File-static so
// the rest of the plugin stays POD + free functions.
static std::vector<PxVec4> gIsoVertices;
static std::vector<PxU32> gIsoIndices;
static std::vector<PxVec4> gIsoNormals;
static constexpr PxU32 kIsoMaxVertices = 32768;
static constexpr PxU32 kIsoMaxTriangles = 65536;

} // namespace

bool init(State* state, uint32_t capacity, float spacing) {
    if (!state || capacity == 0 || state->system) {
        return state && state->system != nullptr;
    }
    state->capacity = capacity;
    state->spacing = spacing;

    static PxDefaultAllocator allocator;
    static PxDefaultErrorCallback errorCallback;

    PxFoundation* foundation = PxCreateFoundation(PX_PHYSICS_VERSION, allocator, errorCallback);
    if (!foundation) {
        log_line("PxCreateFoundation failed");
        return false;
    }
    state->foundation = foundation;

    PxCudaContextManagerDesc cudaDesc;
    PxCudaContextManager* cuda = PxCreateCudaContextManager(*foundation, cudaDesc);
    if (!cuda || !cuda->contextIsValid()) {
        log_line("CUDA context unavailable");
        if (cuda) { cuda->release(); }
        return false;
    }
    state->cuda = cuda;
    char logBuf[256];
    std::snprintf(logBuf, sizeof(logBuf), "CUDA device: %s", cuda->getDeviceName());
    log_line(logBuf);

    PxTolerancesScale scale;
    PxPhysics* physics = PxCreatePhysics(PX_PHYSICS_VERSION, *foundation, scale);
    if (!physics) {
        log_line("PxCreatePhysics failed");
        return false;
    }
    state->physics = physics;

    PxSceneDesc sceneDesc(scale);
    sceneDesc.gravity = PxVec3(0.0f, 0.0f, -9.81f); // game world is Z-up
    sceneDesc.cpuDispatcher = PxDefaultCpuDispatcherCreate(2);
    sceneDesc.filterShader = PxDefaultSimulationFilterShader;
    sceneDesc.cudaContextManager = cuda;
    sceneDesc.flags |= PxSceneFlag::eENABLE_GPU_DYNAMICS;
    sceneDesc.broadPhaseType = PxBroadPhaseType::eGPU;
    sceneDesc.gpuMaxNumPartitions = 8;
    sceneDesc.gpuDynamicsConfig.tempBufferCapacity = 64 * 1024 * 1024;
    sceneDesc.gpuDynamicsConfig.maxRigidContactCount = 4 * 1024 * 1024;
    sceneDesc.gpuDynamicsConfig.heapCapacity = 256 * 1024 * 1024;
    sceneDesc.gpuDynamicsConfig.maxParticleContacts = 1 * 1024 * 1024;
    PxScene* scene = physics->createScene(sceneDesc);
    if (!scene) {
        log_line("createScene failed");
        return false;
    }
    state->scene = scene;

    const PxReal particleSize = static_cast<PxReal>(spacing);
    const PxReal restOffset = 0.5f * particleSize / 0.6f;
    PxPBDMaterial* material = physics->createPBDMaterial(
        0.1f, 0.0f, 0.0f, 0.2f, 0.2f, 0.2f, 0.2f, 0.0f, 0.0f);
    if (!material) {
        log_line("createPBDMaterial failed");
        return false;
    }
    material->setGravityScale(1.0f);
    state->material = material;
    state->shapeMaterial = physics->createMaterial(0.5f, 0.5f, 0.0f);

    PxPBDParticleSystem* system = physics->createPBDParticleSystem(*cuda, 96);
    if (!system) {
        log_line("createPBDParticleSystem failed");
        return false;
    }
    state->system = system;
    system->setRestOffset(restOffset);
    system->setContactOffset(restOffset + 0.01f);
    system->setParticleContactOffset(restOffset);
    system->setSolidRestOffset(restOffset);
    system->setFluidRestOffset(restOffset * 0.6f);
    system->setMaxVelocity(restOffset * 100.0f);
    system->setParticleFlag(PxParticleFlag::eENABLE_SPECULATIVE_CCD, false);
    state->phase = system->createPhase(material,
        PxParticlePhaseFlags(PxParticlePhaseFlag::eParticlePhaseFluid
                           | PxParticlePhaseFlag::eParticlePhaseSelfCollide));
    // A zero filter data blocks every particle/shape pair in the game-style
    // filter shader; give the particles a layer and a full mask.
    system->setSimulationFilterData(PxFilterData(1, 0xFFFFFFFF, 0, 0));
    scene->addActor(*system);

    PxVec4 seedPos(0.0f);
    PxVec4 seedVel(0.0f);
    PxU32 seedPhase = state->phase;
    // Godot module's diffuse/foam settings: PBD emits spray where the fluid
    // is agitated, into the same buffer's diffuse particle array.
    PxDiffuseParticleParams diffuse;
    diffuse.threshold = 100.0f;
    diffuse.lifetime = 2.0f;
    diffuse.airDrag = 0.0f;
    diffuse.bubbleDrag = 0.9f;
    diffuse.buoyancy = 0.8f;
    diffuse.kineticEnergyWeight = 0.01f;
    diffuse.pressureWeight = 1.0f;
    diffuse.divergenceWeight = 10.0f;
    diffuse.collisionDecay = 0.5f;
    diffuse.useAccurateVelocity = false;

    const PxU32 foamCapacity = std::max<PxU32>(1u, capacity / 4u);
    ExtGpu::PxParticleAndDiffuseBufferDesc desc;
    desc.maxParticles = capacity;
    desc.numActiveParticles = 0;
    desc.positions = &seedPos;
    desc.velocities = &seedVel;
    desc.phases = &seedPhase;
    desc.maxDiffuseParticles = foamCapacity;
    desc.maxActiveDiffuseParticles = foamCapacity;
    desc.diffuseParams = diffuse;
    PxParticleBuffer* buffer = ExtGpu::PxCreateAndPopulateParticleAndDiffuseBuffer(desc, cuda);
    if (!buffer) {
        log_line("PxCreateAndPopulateParticleAndDiffuseBuffer failed");
        return false;
    }
    state->buffer = buffer;
    system->addParticleBuffer(buffer);
    state->active = 0;
    state->writeHead = 0;
    PxPhysicsGpu* gpu = PxGetPhysicsGpu();
    if (gpu) {
        PxSparseGridParams sgp;
        sgp.subgridSizeX = 16;
        sgp.subgridSizeY = 16;
        sgp.subgridSizeZ = 16;
        sgp.haloSize = 0;
        sgp.maxNumSubgrids = 2048;
        sgp.gridSpacing = 3.5f * static_cast<PxReal>(restOffset);
        PxIsosurfaceParams ip;
        ip.particleCenterToIsosurfaceDistance = 3.4f * static_cast<PxReal>(restOffset);
        ip.numMeshSmoothingPasses = 9;
        ip.numMeshNormalSmoothingPasses = 5;
        gIsoVertices.resize(kIsoMaxVertices);
        gIsoIndices.resize(3u * kIsoMaxTriangles);
        gIsoNormals.resize(kIsoMaxVertices);
        PxSparseGridIsosurfaceExtractor* iso = gpu->createSparseGridIsosurfaceExtractor(
            cuda, sgp, ip, capacity, kIsoMaxVertices, kIsoMaxTriangles);
        if (iso) {
            iso->setResultBufferHost(gIsoVertices.data(), gIsoIndices.data(), gIsoNormals.data());
            state->extractor = iso;
            PxSmoothedPositionGenerator* smoothing =
                gpu->createSmoothedPositionGenerator(cuda, capacity, 0.65f);
            PxVec4* devSmoothed =
                PX_EXT_DEVICE_MEMORY_ALLOC(PxVec4, *cuda, capacity);
            if (smoothing && devSmoothed) {
                smoothing->setResultBufferDevice(devSmoothed);
                state->smoothing = smoothing;
                state->devSmoothed = devSmoothed;
                gSmoothScratch.resize(capacity);
                system->setParticleSystemCallback(&gIsoCallback);
                state->isoCallback = &gIsoCallback;
                log_line("isosurface callback + smoothing ready");
            }
            log_line("isosurface extractor ready");
        }
    }
    log_line("PhysX 5 GPU fluid ready");
    return true;
}

bool add_proxy(State* state, const physxext::Vec3& point,
               const physxext::Vec3& normal, float halfSize, bool wall) {
    if (!state || !state->scene || !state->shapeMaterial) {
        return false;
    }
    PxScene* scene = static_cast<PxScene*>(state->scene);
    PxPhysics* physics = static_cast<PxPhysics*>(state->physics);

    // Recycle the oldest proxy so a long session does not accumulate actors.
    const uint32_t slot = wall ? (4u + state->proxyWallNext++ % 4u) : (state->proxyNext++ % 4u);
    if (state->proxies[slot]) {
        PxRigidStatic* old = static_cast<PxRigidStatic*>(state->proxies[slot]);
        scene->removeActor(*old);
        old->release();
        state->proxies[slot] = nullptr;
    }


    const float n = std::sqrtf(normal.x * normal.x + normal.y * normal.y
                             + normal.z * normal.z);
    PxTransform pose(PxVec3(point.x, point.y, point.z));
    if (n > 1e-4f) {
        // Rotate the box's local +Z (its thin axis) onto the surface normal.
        PxVec3 up(normal.x / n, normal.y / n, normal.z / n);
        if (up.z > 0.999f) {
            pose.q = PxQuat(PxIdentity);
        } else if (up.z < -0.999f) {
            pose.q = PxQuat(PxPi, PxVec3(1.0f, 0.0f, 0.0f));
        } else {
            PxVec3 axis = PxVec3(0.0f, 0.0f, 1.0f).cross(up);
            const float angle = std::acos(PxClamp(up.z, -1.0f, 1.0f));
            pose.q = PxQuat(angle, axis.getNormalized());
        }
    }
    PxRigidStatic* actor = physics->createRigidStatic(pose);
    if (!actor) {
        return false;
    }
    PxShape* shape = physics->createShape(
        PxBoxGeometry(halfSize, halfSize, 0.2f),
        *static_cast<PxMaterial*>(state->shapeMaterial));
    if (!shape) {
        actor->release();
        return false;
    }
    // Match the particle system's layer/mask so the default filter shader
    // allows particle-vs-proxy pairs.
    shape->setSimulationFilterData(PxFilterData(1, 0xFFFFFFFF, 0, 0));
    actor->attachShape(*shape);
    scene->addActor(*actor);
    state->proxies[slot] = actor;
    { char buf[160]; std::snprintf(buf, sizeof(buf), "proxy %u at (%.2f %.2f %.2f)", slot, point.x, point.y, point.z); log_line(buf); }
    return true;
}

bool emit(State* state, const physxext::Vec3* positions,
          const physxext::Vec3* velocities, uint32_t count) {
    if (!state || !state->buffer || !state->cuda || count == 0) {
        return false;
    }
    const uint32_t n = std::min(count, state->capacity);
    PxParticleBuffer* buffer = static_cast<PxParticleBuffer*>(state->buffer);
    PxCudaContextManager* cuda = static_cast<PxCudaContextManager*>(state->cuda);

    std::vector<PxVec4> pos(n);
    std::vector<PxVec4> vel(n);
    std::vector<PxU32> phase(n, state->phase);
    for (uint32_t i = 0; i < n; ++i) {
        // w holds inverse mass; zero would make the particle static.
        pos[i] = PxVec4(positions[i].x, positions[i].y, positions[i].z, 37.0f);
        vel[i] = PxVec4(velocities[i].x, velocities[i].y, velocities[i].z, 0.0f);
    }
    uint32_t done = 0;
    while (done < n) {
        const uint32_t slot = (state->writeHead + done) % state->capacity;
        const uint32_t run = std::min(n - done, state->capacity - slot);
        Ext::PxCudaHelpersExt::copyHToD(*cuda, buffer->getPositionInvMasses() + slot,
                                        pos.data() + done, run);
        Ext::PxCudaHelpersExt::copyHToD(*cuda, buffer->getVelocities() + slot,
                                        vel.data() + done, run);
        Ext::PxCudaHelpersExt::copyHToD(*cuda, buffer->getPhases() + slot,
                                        phase.data() + done, run);
        done += run;
    }
    buffer->raiseFlags(PxParticleBufferFlag::eUPDATE_POSITION);
    buffer->raiseFlags(PxParticleBufferFlag::eUPDATE_VELOCITY);
    buffer->raiseFlags(PxParticleBufferFlag::eUPDATE_PHASE);
    state->writeHead = (state->writeHead + n) % state->capacity;
    state->active = std::min(state->active + n, state->capacity);
    buffer->setNbActiveParticles(state->active);
    return true;
}

void step(State* state, float dt) {
    if (!state || !state->scene || dt <= 0.0f) {
        return;
    }
    PxScene* scene = static_cast<PxScene*>(state->scene);
    log_line("step: begin");
    scene->simulate(dt);
    log_line("step: simulated");
    scene->fetchResults(true);
    log_line("step: fetched");



    if (state->extractor && state->smoothing && state->devSmoothed
        && state->cuda && gIsoCallback.host && gIsoCallback.dev) {
        const PxU32 n = std::min<PxU32>(gIsoCallback.count, state->capacity);
        if (n > 0) {
            PxSmoothedPositionGenerator* smoothing =
                static_cast<PxSmoothedPositionGenerator*>(state->smoothing);
            PxVec4* devSmoothed = static_cast<PxVec4*>(state->devSmoothed);
            PxCudaContextManager* cuda = static_cast<PxCudaContextManager*>(state->cuda);
            smoothing->generateSmoothedPositions(gIsoCallback.dev, state->capacity,
                                                  gIsoCallback.stream);
            cuda->getCudaContext()->streamSynchronize(gIsoCallback.stream);
            Ext::PxCudaHelpersExt::copyDToH(*cuda, gSmoothScratch.data(),
                                            devSmoothed, n);
            { char buf[192]; std::snprintf(buf, sizeof(buf), "smooth0=(%.2f %.2f %.2f)",
                          gSmoothScratch[0].x, gSmoothScratch[0].y, gSmoothScratch[0].z);
              log_line(buf); }
            PxVec3 center(0.0f);
            for (PxU32 i = 0; i < n; ++i) { center += gSmoothScratch[i].getXYZ(); }
            center *= 1.0f / static_cast<PxReal>(n);
            for (PxU32 i = 0; i < n; ++i) {
                PxVec3 p = gSmoothScratch[i].getXYZ();
                const PxVec3 d = p - center;
                const PxReal reach = 3.5f;
                p.x = center.x + PxClamp(d.x, -reach, reach);
                p.y = center.y + PxClamp(d.y, -reach, reach);
                p.z = center.z + PxClamp(d.z, -reach, reach);
                gSmoothScratch[i] = PxVec4(p, gSmoothScratch[i].w);
            }
            Ext::PxCudaHelpersExt::copyHToD(*cuda, devSmoothed,
                                            gSmoothScratch.data(), n);
            PxSparseGridIsosurfaceExtractor* iso =
                static_cast<PxSparseGridIsosurfaceExtractor*>(state->extractor);
            iso->extractIsosurface(devSmoothed, n, gIsoCallback.stream,
                                   gIsoCallback.host->mUnsortedPhaseArray,
                                   PxParticlePhaseFlag::eParticlePhaseFluid, nullptr,
                                   nullptr, nullptr, nullptr,
                                   gIsoCallback.host->mCommonData.mParticleContactDistance);
            cuda->getCudaContext()->streamSynchronize(gIsoCallback.stream);
        }
    }
}

uint32_t read(State* state, std::vector<physxext::Vec3>& positions) {
    positions.clear();
    if (!state || !state->buffer || !state->cuda) {
        return 0;
    }
    PxParticleBuffer* buffer = static_cast<PxParticleBuffer*>(state->buffer);
    PxCudaContextManager* cuda = static_cast<PxCudaContextManager*>(state->cuda);
    state->active = buffer->getNbActiveParticles();
    if (state->active == 0) {
        return 0;
    }
    std::vector<PxVec4> scratch(state->active);
    Ext::PxCudaHelpersExt::copyDToH(*cuda, scratch.data(),
                                    buffer->getPositionInvMasses(), state->active);
    static uint32_t logTick = 0;
    if (++logTick % 240 == 0 && state->active > 0) {
        char buf[256];
        std::snprintf(buf, sizeof(buf), "read: active=%u foam=%u p0=(%.2f %.2f %.2f) w=%.3f", state->active,
                      static_cast<PxParticleAndDiffuseBuffer*>(buffer)->getNbActiveDiffuseParticles(),
                      scratch[0].x, scratch[0].y, scratch[0].z, scratch[0].w);
        log_line(buf);
        if (state->extractor) {
            PxSparseGridIsosurfaceExtractor* iso =
                static_cast<PxSparseGridIsosurfaceExtractor*>(state->extractor);
            std::snprintf(buf, sizeof(buf), "iso: vertices=%u triangles=%u",
                          iso->getNumVertices(), iso->getNumTriangles());
            log_line(buf);
        }
    }
    positions.reserve(state->active);
    for (uint32_t i = 0; i < state->active; ++i) {
        positions.push_back({scratch[i].x, scratch[i].y, scratch[i].z});
    }
    return static_cast<uint32_t>(positions.size());
}

uint32_t read_surface(State* state, std::vector<physxext::Vec3>& vertices,
                      uint32_t maxVertices) {
    vertices.clear();
    if (!state || !state->extractor || gIsoVertices.empty()) {
        return 0;
    }
    PxSparseGridIsosurfaceExtractor* iso =
        static_cast<PxSparseGridIsosurfaceExtractor*>(state->extractor);
    const PxU32 nv = std::min<PxU32>(iso->getNumVertices(),
                                     static_cast<PxU32>(gIsoVertices.size()));
    const PxU32 stride = std::max<PxU32>(1u, nv / std::max<PxU32>(1u, maxVertices));
    for (PxU32 i = 0; i < nv; i += stride) {
        const PxVec4& v = gIsoVertices[i];
        vertices.push_back({v.x, v.y, v.z});
    }
    return static_cast<uint32_t>(vertices.size());
}

uint32_t read_triangles(State* state, std::vector<physxext::Vec3>& corners,
                        uint32_t maxTriangles) {
    corners.clear();
    if (!state || !state->extractor || gIsoVertices.empty() || gIsoIndices.empty()) {
        return 0;
    }
    PxSparseGridIsosurfaceExtractor* iso =
        static_cast<PxSparseGridIsosurfaceExtractor*>(state->extractor);
    const PxU32 nv = std::min<PxU32>(iso->getNumVertices(),
                                     static_cast<PxU32>(gIsoVertices.size()));
    const PxU32 nt = std::min<PxU32>(iso->getNumTriangles(),
                                     static_cast<PxU32>(gIsoIndices.size() / 3u));
    const PxU32 limit = std::min<PxU32>(nt, maxTriangles);
    corners.reserve(static_cast<size_t>(limit) * 3u);
    for (PxU32 t = 0; t < limit; ++t) {
        for (PxU32 c = 0; c < 3; ++c) {
            const PxU32 vi = gIsoIndices[t * 3u + c];
            if (vi >= nv) { break; }
            const PxVec4& v = gIsoVertices[vi];
            corners.push_back({v.x, v.y, v.z});
        }
    }
    static uint32_t triLog = 0;
    if (!corners.empty() && ++triLog % 240 == 0) {
        char buf[192];
        std::snprintf(buf, sizeof(buf), "tri: count=%u v0=(%.2f %.2f %.2f)",
                      static_cast<uint32_t>(corners.size() / 3u),
                      corners[0].x, corners[0].y, corners[0].z);
        log_line(buf);
    }
    return static_cast<uint32_t>(corners.size() / 3u);
}

void reset_dynamic(State* state) {
    if (!state) { return; }
    if (state->scene && state->buffer) {
        PxScene* scene = static_cast<PxScene*>(state->scene);
        for (uint32_t i = 0; i < 8; ++i) {
            if (!state->proxies[i]) { continue; }
            PxRigidStatic* actor = static_cast<PxRigidStatic*>(state->proxies[i]);
            scene->removeActor(*actor);
            actor->release();
            state->proxies[i] = nullptr;
        }
        static_cast<PxParticleBuffer*>(state->buffer)->setNbActiveParticles(0);
    }
    state->active = 0;
    state->writeHead = 0;
    state->proxyNext = 0;
    state->proxyWallNext = 0;
}

void shutdown(State* state) {
    // PhysX only permits one foundation per process. A save/load keeps this DLL
    // loaded, so the state must survive the session change; do not release or
    // clear it here, or re-initialisation fails with "PxCreateFoundation failed".
    (void)state;
}


} // namespace physx5
