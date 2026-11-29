// RED4ext plugin host for the physics-driven blood system.
//
// Owns plugin lifecycle and the Running-state tick. Gameplay systems live in
// their own modules: Config, GameWorld, Effects, and RttiProbe.

#include <RED4ext/RED4ext.hpp>
#include <RED4ext/Scripting/Natives/Generated/Quaternion.hpp>
#include <RED4ext/Scripting/Natives/Generated/Vector4.hpp>
#include <RED4ext/Scripting/Natives/ScriptGameInstance.hpp>

#include <RED4ext/RTTI/IType.hpp>

#include <algorithm>
#include <atomic>
#include <initializer_list>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "bloodsim/BloodSim.h"
#include "Config.h"
#include "WorldAdapter.h"
#include "GameWorld.h"
#include "Effects.h" // FxHandle for death pools
#include "PhysXDiscovery.h"
#include "PhysXExt.h"
#include "PhysXFluid.h"
#include "PhysX5Fluid.h"
#include "PhysXPrivateScene.h"
#include "LandingEffects.h"
#include "BloodVisuals.h"
#include "CollisionDebug.h"

namespace {

 constexpr float kGravity = -9.81f; // m/s^2, Z-up

 struct PluginState {
     std::mutex                             mtx;
     RED4ext::v1::PluginHandle              handle{};
     const RED4ext::v1::Sdk*                sdk = nullptr;
     bool                                   initialized = false;
     cp2077_blood::Config                   config;
     bool                                   effectSpawnedThisBurst = false;
     bool                                   logLanding   = false;
     uint32_t                               effectsSpawned = 0;
     uint64_t                               ticks = 0;
     bool                                   physXExtTestDone = false;
      bool                                   fluidProbeDone = false;
      bool                                   gpuProbeDone = false;
      bool                                   actorProbeDone = false;
      bool                                   collisionOverlayDone = false;
      bool                                   fluidReady = false;
      bool                                   privateSceneReady = false;
      uintptr_t                              playerPtr = 0;
      bool                                   physxPaused = false;
      float                                  physxRecreateDelay = 0.0f;
      physxscene::State                      privateScene;
      physxfluid::State                      fluid;
      physx5::State                          physx5State;
      bool                                   physx5Ready = false;
      bool                                   physx5Attempted = false;
      float              lastGroundZ = 0.0f;
      bool               hasGroundZ = false;
      float                                  sinceBurst = 0.0f;
     float                                  clock = 0.0f;

     // Hits are queued by the native script callback and handled in OnUpdate.
     struct HitRequest {
         bloodsim::Vec3 origin;
         bloodsim::Vec3 direction{0.0f, 0.0f, -1.0f};
         uintptr_t target = 0;
         int32_t attackType = 0;
         int32_t spread = 0;
     };
     struct Wound {
         uintptr_t target = 0;
         bloodsim::Vec3 origin;
         std::chrono::steady_clock::time_point born;
         float nextEmit = 0.0f;
     };
     struct Impact {
         cp2077_blood::FxHandle fx;
         std::chrono::steady_clock::time_point born;
         float lifetime = 0.4f;
     };
     struct RecentHit { uintptr_t target = 0; float time = 0.0f; };
      struct PendingEmit {
          bloodsim::Vec3 origin;
          bloodsim::Vec3 direction;
          uint32_t remaining = 0;
          float nextAt = 0.0f;
      };
     struct DeathRequest { bloodsim::Vec3 position; uintptr_t target = 0; };
     struct Pool {
         cp2077_blood::FxHandle fx;
         std::chrono::steady_clock::time_point born;
     };
     std::mutex                             queueMtx;
     std::vector<HitRequest>                hitQueue;
     std::vector<DeathRequest>              deathQueue;
     std::vector<Pool>                      pools;
     std::vector<Wound>                     wounds;
     std::vector<Impact>                    impacts;
     std::atomic<bool>                      accepting{false};
     std::vector<RecentHit>                 recentHits;
      std::vector<PendingEmit>               pendingEmits;
      std::vector<uint32_t>                  liveIndices;
      std::vector<uint8_t>                  landedFlags;
      std::vector<uint8_t>                  bounceCounts;

     bloodsim::Config                       simConfig{};
     bloodsim::SimState                     sim;
     cp2077_blood::FlatWorld                flatWorld{0.0f, 1};
     std::vector<bloodsim::Landing>         landings;
     std::chrono::steady_clock::time_point  lastTick{};


     PluginState() {
         simConfig = MakeConfig();
         bloodsim::sim_init(&sim, simConfig);
     }

     static bloodsim::Config MakeConfig() {
         bloodsim::Config c{};
         c.gravity          = {0.0f, 0.0f, kGravity};
         c.substepSeconds   = 1.0f / 120.0f;
         c.maxParticles     = 512;
         c.defaultRadius    = 0.004f;
         return c;
     }
 };

 PluginState& State() {
     static PluginState s;
     return s;
 }

 void Log(const char* aFormat, ...) {
     auto& st = State();
     if (!st.sdk || !st.sdk->logger) {
         return;
     }
     char buffer[1024];
     va_list args;
     va_start(args, aFormat);
     vsnprintf_s(buffer, sizeof(buffer), _TRUNCATE, aFormat, args);
     va_end(args);
     st.sdk->logger->InfoF(st.handle, "%s", buffer);
 }

 const char* random_splat_path();

void BloodStep(const char* text) {
     if (!State().config.enableBloodDebug) {
         return;
     }
     FILE* file = nullptr;
     if (fopen_s(&file, "C:\\Games\\Cyberpunk_2077\\red4ext\\logs\\blood_steps.log", "a") == 0
         && file) {
         std::fprintf(file, "%s\n", text);
         std::fclose(file);
     }
 }

 void LogWarn(const char* aFormat, ...) {
     auto& st = State();
     if (!st.sdk || !st.sdk->logger) {
         return;
     }
     char buffer[1024];
     va_list args;
     va_start(args, aFormat);
     vsnprintf_s(buffer, sizeof(buffer), _TRUNCATE, aFormat, args);
     va_end(args);
     st.sdk->logger->WarnF(st.handle, "%s", buffer);
 }

 // Subsystems can be toggled in blood.ini next to the DLL without rebuilding.
 void ReadConfig() {
     auto& st = State();
     st.config = cp2077_blood::config_load(st.handle);
     Log("config: %s", cp2077_blood::config_describe(st.config).c_str());
 }

 // ---------------------------------------------------------------------------
 // Diagnostics for the R2 RTTI work. Logs the exact native names/signatures
 // available in this game build so we do not have to guess them.
 // ---------------------------------------------------------------------------
 void ProbeRtti() {
     auto* rtti = RED4ext::CRTTISystem::Get();
     if (!rtti) {
         LogWarn("RTTI system unavailable");
         return;
     }

     static const char* classNames[] = {
         "SpatialQueriesSystem", "gameSpatialQueriesSystem", "FxSystem",
         "gameFxSystem", "FxResource", "WorldRaycastResult", "physicsTraceResult",
         "FxInstance", "gameFxInstance", "StaticEntitySystem", "gameStaticEntitySystem",
         "StaticEntitySpec", "entEntity", "gameTimeSystem", "TimeSystem",
         "DebugDraw", "DebugDrawOverlays"
     };
     for (const char* name : classNames) {
         auto* cls = rtti->GetClass(RED4ext::CName(name));
         Log("RTTI class %-28s %s", name, cls ? "FOUND" : "-");
         if (!cls) {
             continue;
         }
         for (uint32_t i = 0; i < cls->funcs.Size(); ++i) {
             auto* fn = cls->funcs[i];
             if (!fn) {
                 continue;
             }
             const char* shortName = fn->shortName.ToString();
             if (!shortName) {
                 continue;
             }
             if (std::strstr(shortName, "Raycast") || std::strstr(shortName, "Effect")
                 || std::strstr(shortName, "WorldPosition") || std::strstr(shortName, "Kill")
                 || std::strstr(shortName, "UpdateTransform") || std::strstr(shortName, "SpawnEntity")
                 || std::strstr(shortName, "DespawnEntity") || std::strstr(shortName, "SetWorldTransform")
                 || std::strstr(shortName, "Paused") || std::strstr(shortName, "Dilation")
                 || std::strstr(shortName, "Time") || std::strstr(shortName, "EntityID")
                 || std::strstr(shortName, "FindEntity") || std::strstr(shortName, "GetEntity")
                 || std::strstr(shortName, "Transform")
                 || std::strcmp(name, "DebugDraw") == 0
                 || std::strcmp(name, "DebugDrawOverlays") == 0) {
                 Log("RTTI func  %s::%s  params=%u  ret=%s", name, shortName,
                     fn->params.Size(), fn->returnType ? fn->returnType->name.ToString() : "void");
                 for (uint32_t p = 0; p < fn->params.Size(); ++p) {
                     auto* param = fn->params[p];
                     if (!param) {
                         continue;
                     }
                     Log("    param[%u] %s : %s%s", p, param->name.ToString(),
                         param->type ? param->type->GetName().ToString() : "?",
                         param->flags.isOut ? " (out)" : "");
                 }
             }
         }
     }

     // Debug Draw registers static/global functions; log all of them and any
     // static members of the DebugDraw classes.
     {
         RED4ext::DynArray<RED4ext::CBaseFunction*> globals;
         rtti->GetGlobalFunctions(globals);
         for (uint32_t i = 0; i < globals.Size(); ++i) {
             auto* fn = globals[i];
             const char* full = fn ? fn->fullName.ToString() : nullptr;
             if (!full || !std::strstr(full, "DebugDraw")) {
                 continue;
             }
             Log("RTTI global %s  params=%u  ret=%s", full, fn->params.Size(),
                 fn->returnType ? fn->returnType->name.ToString() : "void");
             for (uint32_t p = 0; p < fn->params.Size(); ++p) {
                 auto* param = fn->params[p];
                 if (param) {
                     Log("    param[%u] %s : %s%s", p, param->name.ToString(),
                         param->type ? param->type->GetName().ToString() : "?",
                         param->flags.isOut ? " (out)" : "");
                 }
             }
         }
         for (const char* className : {"DebugDraw", "DebugDrawOverlays"}) {
             auto* cls = rtti->GetClass(RED4ext::CName(className));
             if (!cls) {
                 continue;
             }
             for (uint32_t i = 0; i < cls->staticFuncs.Size(); ++i) {
                 auto* fn = cls->staticFuncs[i];
                 const char* shortName = fn ? fn->shortName.ToString() : nullptr;
                 if (!shortName) {
                     continue;
                 }
                 Log("RTTI static %s::%s params=%u ret=%s", className, shortName,
                     fn->params.Size(),
                     fn->returnType ? fn->returnType->name.ToString() : "void");
                 for (uint32_t p = 0; p < fn->params.Size(); ++p) {
                     auto* param = fn->params[p];
                     if (param) {
                         Log("    param[%u] %s : %s%s", p, param->name.ToString(),
                             param->type ? param->type->GetName().ToString() : "?",
                             param->flags.isOut ? " (out)" : "");
                     }
                 }
             }
         }
     }

     static const char* globalNames[] = {
         "GetPlayer;GameInstance", "GetSpatialQueriesSystem;GameInstance",
         "GetFxSystem;GameInstance"
     };
     for (const char* name : globalNames) {
         auto* fn = rtti->GetFunction(RED4ext::CName(name));
         Log("RTTI global %-34s %s", name, fn ? "FOUND" : "-");
     }

     // Exact signatures for the redscript damage wrappers (R4).
     static const char* damageClasses[] = {
         "NPCPuppet", "PlayerPuppet", "gameObject", "gamePuppet", "gameDamageSystem"
     };
     static const char* damageFuncs[] = {
         "OnStatusEffectApplied", "OnDeath", "OnHit", "ApplyDamage",
         "GetHealth", "GetCurrentHealth", "GetMaxHealth", "TakeDamage"
     };
     for (const char* className : damageClasses) {
         auto* cls = rtti->GetClass(RED4ext::CName(className));
         if (!cls) {
             continue;
         }
         for (const char* funcName : damageFuncs) {
             auto* fn = cls->GetFunction(RED4ext::CName(funcName));
             if (!fn) {
                 continue;
             }
             Log("DAMAGE SIG %s::%s ret=%s params=%u", className, funcName,
                 fn->returnType ? fn->returnType->name.ToString() : "void",
                 fn->params.Size());
             for (uint32_t p = 0; p < fn->params.Size(); ++p) {
                 auto* param = fn->params[p];
                 if (param) {
                     Log("    param[%u] %s : %s%s", p, param->name.ToString(),
                         param->type ? param->type->GetName().ToString() : "?",
                         param->flags.isOut ? " (out)" : "");
                 }
             }
         }
     }

     // Exact fields for hit data, effect handles, entity visuals and game time.
     static const char* detailClasses[] = {
         "gameeventsHitEvent", "gameHitEvent", "gamedamageAttackData",
         "gameAttackData", "gameAttackComputed", "StaticEntitySpec"
     };
     for (const char* name : detailClasses) {
         auto* cls = rtti->GetClass(RED4ext::CName(name));
         Log("RTTI detail %-24s %s", name, cls ? "FOUND" : "-");
         for (auto* c = cls; c; c = c->parent) {
             for (uint32_t i = 0; i < c->props.Size(); ++i) {
                 auto* prop = c->props[i];
                 if (prop) {
                     Log("    prop %s::%s : %s", c->GetName().ToString(),
                         prop->name.ToString(),
                         prop->type ? prop->type->GetName().ToString() : "?");
                 }
             }
             for (uint32_t i = 0; i < c->funcs.Size(); ++i) {
                 auto* fn = c->funcs[i];
                 const char* shortName = fn ? fn->shortName.ToString() : nullptr;
                 if (shortName) {
                     Log("    func %s::%s params=%u", c->GetName().ToString(),
                         shortName, fn->params.Size());
                 }
             }
         }
     }
 }

 // ---------------------------------------------------------------------------
 bool GetEntityPosition(const RED4ext::Handle<RED4ext::IScriptable>& entity, bloodsim::Vec3& out) {
     if (!entity) {
         return false;
     }
     auto* cls = entity->nativeType;
     if (!cls) {
         return false;
     }
     auto* fn = cls->GetFunction("GetWorldPosition");
     if (!fn) {
         return false;
     }
     RED4ext::Vector4 pos{};
     if (!RED4ext::ExecuteFunction(entity, fn, &pos)) {
         return false;
     }
     out = {pos.X, pos.Y, pos.Z};
     return true;
 }

 RED4ext::CProperty* FindProperty(const RED4ext::Handle<RED4ext::IScriptable>& object,
                                  const char* name) {
    if (!object || !object->nativeType) {
        return nullptr;
    }
    // GetProperty only searches the class itself; hit data lives on parents.
    for (auto* cls = object->nativeType; cls; cls = cls->parent) {
        if (auto* prop = cls->GetProperty(RED4ext::CName(name))) {
            return prop;
        }
    }
    return nullptr;
}

bool ReadVector4Property(const RED4ext::Handle<RED4ext::IScriptable>& object,
                          const char* name, bloodsim::Vec3& out) {
     if (!object || !object->nativeType) {
         return false;
     }
     auto* prop = FindProperty(object, name);
     if (!prop || !prop->type || prop->type->GetName() != RED4ext::CName("Vector4")) {
         return false;
     }
     const RED4ext::Vector4 v = prop->GetValue<RED4ext::Vector4>(object.operator->());
     out = {v.X, v.Y, v.Z};
     return true;
 }

 bool ReadInt32Property(const RED4ext::Handle<RED4ext::IScriptable>& object,
                       const char* name, int32_t& out) {
    if (!object || !object->nativeType) { return false; }
    auto* prop = FindProperty(object, name);
    if (!prop || !prop->type || prop->type->GetSize() != 4) { return false; }
    out = prop->GetValue<int32_t>(object.operator->());
    return true;
}

bool ReadHandleProperty(const RED4ext::Handle<RED4ext::IScriptable>& object,
                        const char* name,
                        RED4ext::Handle<RED4ext::IScriptable>& out) {
    if (!object || !object->nativeType) { return false; }
    auto* prop = FindProperty(object, name);
    if (!prop || !prop->type) { return false; }
    out = prop->GetValue<RED4ext::Handle<RED4ext::IScriptable>>(object.operator->());
    return out.operator bool();
}

bool GetPlayerHandle(RED4ext::Handle<RED4ext::IScriptable>& out) {
    RED4ext::ScriptGameInstance gi;
    return RED4ext::ExecuteGlobalFunction("GetPlayer;GameInstance", &out, gi);
}

bool GetPlayerPosition(bloodsim::Vec3& out) {
     RED4ext::ScriptGameInstance gi;
     RED4ext::Handle<RED4ext::IScriptable> player;
     if (!RED4ext::ExecuteGlobalFunction("GetPlayer;GameInstance", &player, gi)) {
         return false;
     }
     return GetEntityPosition(player, out);
 }

 void SpawnTestBurst() {
     auto& st = State();
     bloodsim::Vec3 origin{0.0f, 0.0f, 1.7f};
     if (GetPlayerPosition(origin)) {
         // GetWorldPosition is the player's root (feet). Spawn at chest height
         // so droplets actually travel before they hit the ground.
         origin.z += 1.6f;
     } else {
         LogWarn("player position unavailable; using fixed burst origin");
     }

     // A downward cone that hits the flat ground within a fraction of a second.
     const uint32_t made = bloodsim::sim_spawnCone(
         &st.sim, origin, bloodsim::Vec3{0.0f, 0.0f, -1.0f}, 0.45f, 96u,
         2.0f, 5.0f, 0.004f, 3.0f);
     st.logLanding = true;
     st.effectSpawnedThisBurst = false;
     Log("burst: origin=(%.2f %.2f %.2f) spawned=%u alive=%u",
         origin.x, origin.y, origin.z, made, bloodsim::sim_alive(&st.sim));
 }

 // Chooses game raycasts or the flat fallback for droplets and puddles.
 bloodsim::World ActiveWorld() {
     auto& st = State();
     if (st.config.enableWorld) {
         return {&cp2077_blood::game_raycast, nullptr};
     }
     return {&cp2077_blood::flat_raycast, &st.flatWorld};
 }

 // Native function called from blood_bridge.reds. Redscript must declare it as
 // `public static native func BloodOnHit(entity: ref<gameObject>) -> Void`.
 // Registration happens in PostRegisterTypes with native/static flags.
 // ---------------------------------------------------------------------------
 void BloodOnHit(RED4ext::IScriptable* aContext, RED4ext::CStackFrame* aFrame, void*, int64_t) {
     RED4EXT_UNUSED_PARAMETER(aContext);
     if (!aFrame) {
         return;
     }

     RED4ext::Handle<RED4ext::IScriptable> entity;
     RED4ext::Vector4 position{};
     RED4ext::Vector4 direction{};
     int32_t attackType = 0;
     int32_t spread = 0;
     RED4ext::GetParameter(aFrame, &entity);
     RED4ext::GetParameter(aFrame, &position);
     RED4ext::GetParameter(aFrame, &direction);
     RED4ext::GetParameter(aFrame, &attackType);
     RED4ext::GetParameter(aFrame, &spread);
     aFrame->code++; // skip ParamEnd

     auto& st = State();
     if (!st.accepting.load()) {
         return;
     }

     // Hit data arrives as explicit parameters from redscript. No native
     // gameHitEvent RTTI reading is needed here.
     PluginState::HitRequest request;
     request.origin = {position.X, position.Y, position.Z};
     request.direction = {direction.X, direction.Y, direction.Z};
     if (bloodsim::length(request.direction) < 1e-4f) {
         request.direction = {0.0f, 0.0f, -1.0f};
     } else {
         request.direction = bloodsim::normalize(request.direction);
     }
     request.target = reinterpret_cast<uintptr_t>(entity.operator->());
     request.attackType = attackType;
     request.spread = spread;

     std::lock_guard<std::mutex> lock(st.queueMtx);
     if (st.hitQueue.size() < 64) {
         st.hitQueue.push_back(request);
     }
 }

 void OpenWound(const PluginState::HitRequest& hit) {
    auto& st = State();
    for (auto& wound : st.wounds) {
        if (wound.target == hit.target) {
            wound.origin = hit.origin;
            wound.nextEmit = st.clock;
            return;
        }
    }
    if (st.wounds.size() >= 32) {
        st.wounds.erase(st.wounds.begin());
    }
    st.wounds.push_back({hit.target, hit.origin,
                         std::chrono::steady_clock::now(), st.clock});
}

void SpawnImpactEffect(const bloodsim::Vec3& position) {
    auto& st = State();
    if (st.config.impactEffectPath.empty()) {
        return;
    }
    auto fx = cp2077_blood::SpawnEffectInstance(
        st.config.impactEffectPath.c_str(), position, {0.0f, 0.0f, 1.0f});
    if (!fx) {
        return;
    }
    st.impacts.push_back({fx, std::chrono::steady_clock::now(), 0.4f});
    while (st.impacts.size() > 24) {
        st.impacts.erase(st.impacts.begin());
    }
}

void SpawnOrientedEffect(const char* path, const bloodsim::Vec3& position,
                         const bloodsim::Vec3& direction, float lifetime) {
    auto& st = State();
    if (!path || path[0] == '\0') {
        return;
    }
    if (st.config.enableBloodDebug) {
        Log("oriented effect: before spawn %s", path);
    }
    auto fx = cp2077_blood::SpawnEffectInstance(path, position, direction);
    if (st.config.enableBloodDebug) {
        Log("oriented effect: after spawn handle=%d", fx ? 1 : 0);
    }
    if (!fx) {
        return;
    }
    st.impacts.push_back({fx, std::chrono::steady_clock::now(), lifetime});
    while (st.impacts.size() > 24) {
        st.impacts.erase(st.impacts.begin());
    }
}

// Handles queued hits. Called from OnRunningUpdate with st.mtx held; BloodOnHit
 // never takes st.mtx, so it cannot block or deadlock this function.
 void ProcessHits() {
     auto& st = State();
     std::vector<PluginState::HitRequest> hits;
     {
         std::lock_guard<std::mutex> lock(st.queueMtx);
         hits.swap(st.hitQueue);
     }
     if (hits.empty()) {
         return;
     }

     bloodsim::Vec3 player{};
     const bool cullByRange = st.config.maxHitRange > 0 && GetPlayerPosition(player);
     const float range2 = static_cast<float>(st.config.maxHitRange)
                        * static_cast<float>(st.config.maxHitRange);
     const float cooldown = static_cast<float>(st.config.hitCooldownMs) * 0.001f;

     const float keepFor = std::max(cooldown, 0.5f);
     st.recentHits.erase(
         std::remove_if(st.recentHits.begin(), st.recentHits.end(),
                        [&](const PluginState::RecentHit& r) { return st.clock - r.time > keepFor; }),
         st.recentHits.end());

     constexpr size_t kMaxHitsPerFrame = 8;
     size_t handled = 0;
     for (const auto& hit : hits) {
         if (handled >= kMaxHitsPerFrame) {
             break;
         }
         if (cullByRange) {
             const float dx = hit.origin.x - player.x;
             const float dy = hit.origin.y - player.y;
             const float dz = hit.origin.z - player.z;
             if (dx * dx + dy * dy + dz * dz > range2) {
                 continue;
             }
         }
         if (cooldown > 0.0f && hit.target != 0) {
             PluginState::RecentHit* seen = nullptr;
             for (auto& recent : st.recentHits) {
                 if (recent.target == hit.target) {
                     seen = &recent;
                     break;
                 }
             }
             if (seen) {
                 if ((st.clock - seen->time) < cooldown) {
                     continue;
                 }
                 seen->time = st.clock;
             } else if (st.recentHits.size() < 64) {
                 st.recentHits.push_back({hit.target, st.clock});
             }
         }
         ++handled;

         uint32_t count = 64u;
         float cone = 0.5f;
         float speedMin = 2.0f;
         float speedMax = 6.0f;
         float radius = 0.004f;
         if (hit.spread > 1) {
             count = 48u; cone = 0.85f; speedMin = 1.5f; speedMax = 4.5f; radius = 0.003f;
         } else if (hit.attackType == 1) {
             count = 32u; cone = 0.35f; speedMin = 1.0f; speedMax = 3.0f; radius = 0.006f;
         }
         const uint32_t made = bloodsim::sim_spawnCone(&st.sim,
             hit.origin, hit.direction, cone, count,
             speedMin, speedMax, radius, 3.0f);
         uint32_t jetMade = 0;
         uint32_t exitMade = 0;
         if (st.config.enableJet) {
             const float jetRadius =
                 std::max(0.001f, static_cast<float>(st.config.jetRadiusMm) / 1000.0f);
             const float jetMin =
                 std::max(0.1f, static_cast<float>(st.config.jetSpeedMinCm) / 100.0f);
             const float jetMax =
                 std::max(jetMin, static_cast<float>(st.config.jetSpeedMaxCm) / 100.0f);
             const float exitOffset =
                 static_cast<float>(st.config.exitOffsetMm) / 1000.0f;
             jetMade = bloodsim::sim_spawnCone(&st.sim,
                 hit.origin, hit.direction, 0.06f,
                 static_cast<uint32_t>(std::max(0, st.config.jetCount)),
                 jetMin, jetMax, jetRadius, 2.0f);
             const bloodsim::Vec3 exitOrigin{
                 hit.origin.x - hit.direction.x * exitOffset,
                 hit.origin.y - hit.direction.y * exitOffset,
                 hit.origin.z - hit.direction.z * exitOffset,
             };
             exitMade = bloodsim::sim_spawnCone(&st.sim,
                 exitOrigin, hit.direction, 0.08f,
                 static_cast<uint32_t>(std::max(0, st.config.exitJetCount)),
                 jetMin * 0.8f, jetMax * 0.9f, jetRadius * 0.8f, 2.0f);
             SpawnOrientedEffect(st.config.entryJetEffectPath.c_str(),
                                 hit.origin, hit.direction, 0.5f);
             SpawnOrientedEffect(st.config.exitJetEffectPath.c_str(),
                                 exitOrigin, hit.direction, 0.5f);
         }
         if (st.config.enableFluid && st.fluidReady && !st.physxPaused) {
             st.pendingEmits.push_back({
                 {hit.origin.x, hit.origin.y, hit.origin.z},
                 {hit.direction.x, hit.direction.y, hit.direction.z},
                 static_cast<uint32_t>(std::max(0, st.config.fluidEmitCount)),
                 st.clock,
             });
             SpawnOrientedEffect(st.config.fluidStreakEffectPath.c_str(),
                                 hit.origin, hit.direction, 0.6f);
             // Immediate small splat on the ground below the wound, so blood
             // appears before the SPH particles finish falling.
             const bloodsim::Hit ground = bloodsim::world_raycast(
                 ActiveWorld(), hit.origin, {0.0f, 0.0f, -1.0f}, 6.0f);
             if (st.physx5Ready && ground.hit) {
                 physx5::add_proxy(&st.physx5State,
                                          {ground.point.x, ground.point.y, ground.point.z},
                                          {ground.normal.x, ground.normal.y, ground.normal.z}, 2.0f);
             }
             if (ground.hit) { st.lastGroundZ = ground.point.z; st.hasGroundZ = true; }
             if (ground.hit && st.config.enableEffects) {
                 cp2077_blood::SpawnBloodDecal(random_splat_path(),
                                               ground.point, ground.normal);
             }
         }
         st.logLanding = true;
         st.effectSpawnedThisBurst = false;
         BloodStep("hit: before open wound");
         OpenWound(hit);
         BloodStep("hit: before impact effect");
         SpawnImpactEffect(hit.origin);
         BloodStep("hit: after impact effect");
         Log("hit burst: pos=(%.2f %.2f %.2f) spawned=%u jets=%u+%u type=%d spread=%d",
             hit.origin.x, hit.origin.y, hit.origin.z, made, jetMade, exitMade,
             hit.attackType, hit.spread);
     }
 }

 void ProcessWounds() {
    auto& st = State();
    if (st.wounds.empty()) {
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    const float lifetime = static_cast<float>(std::max(1, st.config.woundLifetime));
    const float interval = std::max(0.02f,
        static_cast<float>(st.config.woundIntervalMs) * 0.001f);
    for (auto it = st.wounds.begin(); it != st.wounds.end();) {
        const float age = std::chrono::duration<float>(now - it->born).count();
        if (age > lifetime) {
            it = st.wounds.erase(it);
            continue;
        }
        const bloodsim::Vec3 world = it->origin;
        if (st.clock >= it->nextEmit && st.config.woundDroplets > 0) {
            bloodsim::sim_spawnCone(&st.sim,world, {0.0f, 0.0f, -1.0f}, 0.35f,
                             static_cast<uint32_t>(st.config.woundDroplets),
                             1.0f, 3.0f, 0.003f, 2.5f);
            if (st.config.woundEffectPath.empty()) {
                it->nextEmit = st.clock + interval;
                ++it;
                continue;
            }
            auto fx = cp2077_blood::SpawnEffectInstance(
                st.config.woundEffectPath.c_str(), world, {0.0f, 0.0f, 1.0f});
            if (fx) {
                st.impacts.push_back({fx, now, 1.0f});
                while (st.impacts.size() > 24) {
                    st.impacts.erase(st.impacts.begin());
                }
            }
            // Wound droplets do not create extra decals; the hit burst already
            // spawned one, and resetting the flag here caused hundreds of
            // effect instances over a long fight.
            it->nextEmit = st.clock + interval;
        }
        ++it;
    }
}

void ProcessImpacts() {
    auto& st = State();
    if (st.impacts.empty()) {
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    for (auto it = st.impacts.begin(); it != st.impacts.end();) {
        if (std::chrono::duration<float>(now - it->born).count() > it->lifetime) {
            it = st.impacts.erase(it);
        } else {
            ++it;
        }
    }
}

void ResetSessionState() {
    auto& st = State();
    // A save/load destroys the world. Drop handles without calling Kill().
    static auto* leaked = new std::vector<cp2077_blood::FxHandle>();
    for (const auto& pool : st.pools) { leaked->push_back(pool.fx); }
    for (const auto& impact : st.impacts) { leaked->push_back(impact.fx); }
    st.pools.clear();
    st.impacts.clear();
    st.wounds.clear();
    {
        std::lock_guard<std::mutex> lock(st.queueMtx);
        st.hitQueue.clear();
        st.deathQueue.clear();
    }
    st.recentHits.clear();
    st.pendingEmits.clear();
        st.bounceCounts.clear();
    st.collisionOverlayDone = false;
    st.liveIndices.clear();
    st.landedFlags.clear();
    st.landings.clear();
    // Drop references only. Calling PhysX release during a load transition
    // faults, so the old scene/fluid are intentionally left to the game.
    physxfluid::shutdown(&st.fluid);
      physx5::reset_dynamic(&st.physx5State);

    physxscene::release(&st.privateScene);
    physxext::ClearSceneForRecapture();
    st.fluidReady = false;
    st.privateSceneReady = false;
    st.physxRecreateDelay = 2.0f;
    bloodsim::sim_reset(&st.sim, 20261127u);
    st.effectSpawnedThisBurst = false;
    st.logLanding = false;
    Log("Session changed: blood state reset");
}

void BloodOnDeath(RED4ext::IScriptable* aContext, RED4ext::CStackFrame* aFrame, void*, int64_t) {
     RED4EXT_UNUSED_PARAMETER(aContext);
     if (!aFrame) {
         return;
     }

     RED4ext::Handle<RED4ext::IScriptable> entity;
     RED4ext::GetParameter(aFrame, &entity);
     aFrame->code++; // skip ParamEnd

     auto& st = State();
     if (!st.accepting.load()) {
         return;
     }
     PluginState::DeathRequest request;
     if (!GetEntityPosition(entity, request.position)) {
         return;
     }
     request.target = reinterpret_cast<uintptr_t>(entity.operator->());

     std::lock_guard<std::mutex> lock(st.queueMtx);
     if (st.deathQueue.size() < 32) {
         st.deathQueue.push_back(request);
     }
 }

 // Handles queued deaths in OnUpdate. Milestone 1 only logs; later milestones
 // add pools and gore bursts.
 void ProcessDeaths() {
     auto& st = State();
     std::vector<PluginState::DeathRequest> deaths;
     {
         std::lock_guard<std::mutex> lock(st.queueMtx);
         deaths.swap(st.deathQueue);
     }
     constexpr size_t kMaxDeathsPerFrame = 8;
     size_t handled = 0;
     for (const auto& death : deaths) {
         if (handled++ >= kMaxDeathsPerFrame) {
             break;
         }

         bloodsim::Hit ground = bloodsim::world_raycast(ActiveWorld(),
             death.position, {0.0f, 0.0f, -1.0f}, 3.0f);
         if (!ground.hit) {
             ground.point  = death.position;
             ground.normal = {0.0f, 0.0f, 1.0f};
         }

         const bool floor = ground.normal.z >= 0.5f;
         const char* path = floor ? st.config.deathPoolPath.c_str()
                                  : st.config.deathWallPath.c_str();
         const auto now = std::chrono::steady_clock::now();
         const int count = std::max(0, st.config.deathPoolCount);
         for (int i = 0; i < count; ++i) {
             bloodsim::Vec3 poolPos = ground.point;
             poolPos.x += static_cast<float>((i % 3) - 1) * 0.25f;
             poolPos.y += static_cast<float>(((i / 3) % 3) - 1) * 0.25f;
             auto fx = cp2077_blood::SpawnEffectInstance(path, poolPos, ground.normal);
             if (fx) {
                 st.pools.push_back({fx, now});
             }
         }
         for (auto wit = st.wounds.begin(); wit != st.wounds.end();) {
             if (wit->target == death.target) {
                 wit = st.wounds.erase(wit);
             } else {
                 ++wit;
             }
         }
         const size_t cap = static_cast<size_t>(std::max(0, st.config.deathPoolCap));
         while (st.pools.size() > cap) {
             cp2077_blood::KillEffectInstance(st.pools.front().fx);
             st.pools.erase(st.pools.begin());
         }

         Log("death: pos=(%.2f %.2f %.2f) surface=%s pools=%zu",
             death.position.x, death.position.y, death.position.z,
             floor ? "floor" : "wall", st.pools.size());
     }
 }

 void ProcessPools() {
     auto& st = State();
     if (st.pools.empty()) {
         return;
     }
     const auto now = std::chrono::steady_clock::now();
     const float lifetime = static_cast<float>(std::max(1, st.config.deathPoolLifetime));
     for (auto it = st.pools.begin(); it != st.pools.end();) {
         const float age = std::chrono::duration<float>(now - it->born).count();
         if (age > lifetime) {
             cp2077_blood::KillEffectInstance(it->fx);
             it = st.pools.erase(it);
         } else {
             ++it;
         }
     }
 }

 const char* random_splat_path() {
    static const char* paths[] = {
        "base\\fx\\characters\\_damage\\impacts\\_splatters\\ch_floor_pool_01.effect",
        "base\\fx\\characters\\_damage\\impacts\\_splatters\\ch_floor_blades_splatter_01.effect",
        "base\\fx\\characters\\_damage\\impacts\\_splatters\\ch_pseudo_piercing_splatter_01.effect",
        "base\\fx\\characters\\_damage\\impacts\\_splatters\\ch_floor_head_dism_01.effect",
    };
    static uint32_t seed = 0x1234567u;
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return paths[seed % (sizeof(paths) / sizeof(paths[0]))];
}

physxext::Vec3 ToPxVec(const RED4ext::Vector4& v) {
    return {v.X, v.Y, v.Z};
}

void PhysXExtIsReadyNative(RED4ext::IScriptable*, RED4ext::CStackFrame* aFrame,
                           void* aRet, int64_t) {
    if (!aFrame) { return; }
    aFrame->code++;
    if (aRet) { *static_cast<bool*>(aRet) = physxext::IsReady(); }
}

void PhysXExtCreateSphereNative(RED4ext::IScriptable*, RED4ext::CStackFrame* aFrame,
                                void* aRet, int64_t) {
    if (!aFrame) { return; }
    RED4ext::Vector4 pos{};
    float radius = 0.0f;
    bool dynamic = false;
    RED4ext::GetParameter(aFrame, &pos);
    RED4ext::GetParameter(aFrame, &radius);
    RED4ext::GetParameter(aFrame, &dynamic);
    aFrame->code++;
    const auto body = physxext::CreateSphere(ToPxVec(pos), radius, dynamic);
    if (aRet) { *static_cast<uint64_t*>(aRet) = body.value; }
}

void PhysXExtCreateBoxNative(RED4ext::IScriptable*, RED4ext::CStackFrame* aFrame,
                             void* aRet, int64_t) {
    if (!aFrame) { return; }
    RED4ext::Vector4 pos{};
    RED4ext::Vector4 half{};
    bool dynamic = false;
    RED4ext::GetParameter(aFrame, &pos);
    RED4ext::GetParameter(aFrame, &half);
    RED4ext::GetParameter(aFrame, &dynamic);
    aFrame->code++;
    const auto body = physxext::CreateBox(ToPxVec(pos), ToPxVec(half), dynamic);
    if (aRet) { *static_cast<uint64_t*>(aRet) = body.value; }
}

void PhysXExtHandleVoidNative(RED4ext::IScriptable*, RED4ext::CStackFrame* aFrame,
                              void*, int64_t, int aKind) {
    if (!aFrame) { return; }
    uint64_t handle = 0;
    RED4ext::GetParameter(aFrame, &handle);
    const physxext::BodyHandle body{handle};
    switch (aKind) {
    case 0: physxext::DestroyBody(body); break;
    case 1: {
        RED4ext::Vector4 value{};
        RED4ext::GetParameter(aFrame, &value);
        physxext::SetVelocity(body, ToPxVec(value));
        break;
    }
    case 2: {
        RED4ext::Vector4 value{};
        RED4ext::GetParameter(aFrame, &value);
        physxext::ApplyImpulse(body, ToPxVec(value));
        break;
    }
    case 3: {
        float mass = 0.0f;
        RED4ext::GetParameter(aFrame, &mass);
        physxext::SetMass(body, mass);
        break;
    }
    case 4: {
        bool enable = false;
        RED4ext::GetParameter(aFrame, &enable);
        physxext::SetCCD(body, enable);
        break;
    }
    case 5: {
        RED4ext::Vector4 pos{};
        RED4ext::Quaternion rot{};
        RED4ext::GetParameter(aFrame, &pos);
        RED4ext::GetParameter(aFrame, &rot);
        physxext::SetPose(body, ToPxVec(pos), {rot.i, rot.j, rot.k, rot.r});
        break;
    }
    }
    aFrame->code++;
}

void PhysXExtDestroyNative(RED4ext::IScriptable* c, RED4ext::CStackFrame* f, void* r, int64_t e) {
    PhysXExtHandleVoidNative(c, f, r, e, 0);
}
void PhysXExtSetVelocityNative(RED4ext::IScriptable* c, RED4ext::CStackFrame* f, void* r, int64_t e) {
    PhysXExtHandleVoidNative(c, f, r, e, 1);
}
void PhysXExtApplyImpulseNative(RED4ext::IScriptable* c, RED4ext::CStackFrame* f, void* r, int64_t e) {
    PhysXExtHandleVoidNative(c, f, r, e, 2);
}
void PhysXExtSetMassNative(RED4ext::IScriptable* c, RED4ext::CStackFrame* f, void* r, int64_t e) {
    PhysXExtHandleVoidNative(c, f, r, e, 3);
}
void PhysXExtSetCCDNative(RED4ext::IScriptable* c, RED4ext::CStackFrame* f, void* r, int64_t e) {
    PhysXExtHandleVoidNative(c, f, r, e, 4);
}
void PhysXExtSetPoseNative(RED4ext::IScriptable* c, RED4ext::CStackFrame* f, void* r, int64_t e) {
    PhysXExtHandleVoidNative(c, f, r, e, 5);
}

void PostRegisterPhysXTypes() {
    auto* rtti = RED4ext::CRTTISystem::Get();
    if (!rtti) { return; }
    const RED4ext::CBaseFunction::Flags flags = {.isNative = true, .isStatic = true};

    auto add = [rtti, &flags](const char* name, auto* handler,
                              RED4ext::CName returnType,
                              std::initializer_list<RED4ext::CName> params) {
        auto* fn = RED4ext::CGlobalFunction::Create(name, name, handler);
        if (!fn) { return; }
        fn->flags = flags;
        if (returnType != RED4ext::CName()) {
            fn->SetReturnType(returnType);
        }
        for (auto param : params) {
            fn->AddParam(param, "arg");
        }
        rtti->RegisterFunction(fn);
        Log("PhysXExt redscript registered: %s", name);
    };

    add("PhysXExtIsReady", &PhysXExtIsReadyNative, RED4ext::CName("Bool"), {});
    add("PhysXExtCreateSphere", &PhysXExtCreateSphereNative, RED4ext::CName("Uint64"),
        {RED4ext::CName("Vector4"), RED4ext::CName("Float"), RED4ext::CName("Bool")});
    add("PhysXExtCreateBox", &PhysXExtCreateBoxNative, RED4ext::CName("Uint64"),
        {RED4ext::CName("Vector4"), RED4ext::CName("Vector4"), RED4ext::CName("Bool")});
    add("PhysXExtDestroyBody", &PhysXExtDestroyNative, RED4ext::CName(),
        {RED4ext::CName("Uint64")});
    add("PhysXExtSetPose", &PhysXExtSetPoseNative, RED4ext::CName(),
        {RED4ext::CName("Uint64"), RED4ext::CName("Vector4"), RED4ext::CName("Quaternion")});
    add("PhysXExtSetVelocity", &PhysXExtSetVelocityNative, RED4ext::CName(),
        {RED4ext::CName("Uint64"), RED4ext::CName("Vector4")});
    add("PhysXExtApplyImpulse", &PhysXExtApplyImpulseNative, RED4ext::CName(),
        {RED4ext::CName("Uint64"), RED4ext::CName("Vector4")});
    add("PhysXExtSetMass", &PhysXExtSetMassNative, RED4ext::CName(),
        {RED4ext::CName("Uint64"), RED4ext::CName("Float")});
    add("PhysXExtSetCCD", &PhysXExtSetCCDNative, RED4ext::CName(),
        {RED4ext::CName("Uint64"), RED4ext::CName("Bool")});
}

void PostRegisterBloodTypes() {
     auto* rtti = RED4ext::CRTTISystem::Get();
     if (!rtti) {
         LogWarn("PostRegisterBloodTypes: no RTTI");
         return;
     }
     auto* func = RED4ext::CGlobalFunction::Create("BloodOnHit", "BloodOnHit", &BloodOnHit);
     if (!func) {
         LogWarn("PostRegisterBloodTypes: CGlobalFunction::Create failed");
         return;
     }
     RED4ext::CBaseFunction::Flags flags = {.isNative = true, .isStatic = true};
     func->flags = flags;
     func->AddParam(RED4ext::CName("handle:gameObject"), "entity");
     func->AddParam(RED4ext::CName("Vector4"), "position");
     func->AddParam(RED4ext::CName("Vector4"), "direction");
     func->AddParam(RED4ext::CName("Int32"), "attackType");
     func->AddParam(RED4ext::CName("Int32"), "spread");
     rtti->RegisterFunction(func);
     Log("PostRegisterBloodTypes: BloodOnHit registered");

     auto* deathFunc = RED4ext::CGlobalFunction::Create("BloodOnDeath", "BloodOnDeath", &BloodOnDeath);
     if (!deathFunc) {
         LogWarn("PostRegisterBloodTypes: BloodOnDeath creation failed");
         return;
     }
     deathFunc->flags = flags;
     deathFunc->AddParam(RED4ext::CName("handle:gameObject"), "entity");
     rtti->RegisterFunction(deathFunc);
     Log("PostRegisterBloodTypes: BloodOnDeath registered");
 }

 // ---------------------------------------------------------------------------
 // Running game state callbacks. IMPORTANT: OnUpdate must return false, or
 // RED4ext removes the callback after the first call (StateSystem::Run).
 // ---------------------------------------------------------------------------
 bool OnRunningEnter(RED4ext::CGameApplication*) {
     auto& st = State();
     std::lock_guard<std::mutex> lock(st.mtx);
     if (st.initialized) {
         return false;
     }
     bloodsim::sim_reset(&st.sim, 20261127u);
     st.landings.clear();
     st.lastTick   = std::chrono::steady_clock::now();
     st.initialized = true;

     Log("Running state entered");
     ReadConfig();
     if (st.config.enableProbe) {
         ProbeRtti();
         Log("RTTI probe done");
     }
     if (st.config.enablePhysXProbe) {
         Log("=== PhysX discovery probe ===");
         const std::string report = cp2077_blood::ProbeGamePhysX();
         size_t pos = 0;
         while (pos < report.size()) {
             const size_t end = report.find('\n', pos);
             const size_t stop = (end == std::string::npos) ? report.size() : end;
             Log("%.*s", static_cast<int>(stop - pos), report.data() + pos);
             pos = (end == std::string::npos) ? report.size() : end + 1;
         }
         Log("=== end PhysX discovery probe ===");
     }
     if (st.config.enablePhysXExt) {
         physxext::SetDebugSteps(st.config.physXExtSelfTest);
         Log("PhysXExt: %s", physxext::Status().c_str());
     }
     st.clock = 0.0f;
     st.recentHits.clear();
     cp2077_blood::SetDecalCap(
         st.config.decalCap > 0 ? static_cast<size_t>(st.config.decalCap) : 0u);
     st.accepting.store(true);
     return false;
 }

 bool OnRunningUpdate(RED4ext::CGameApplication*) {
     auto& st = State();
     std::lock_guard<std::mutex> lock(st.mtx);
     if (!st.initialized) {
         return false;
     }

     const auto now = std::chrono::steady_clock::now();
     float dt = std::chrono::duration<float>(now - st.lastTick).count();
     st.lastTick = now;
     if (dt <= 0.0f) {
         return false;
     }
     dt = std::min(dt, 0.05f);
     st.clock += dt;
      if (st.config.enableFluid && st.fluidReady && !st.physxPaused
          && !st.pendingEmits.empty()) {
          const float delay = std::max(0.001f,
              static_cast<float>(st.config.fluidEmitDelayMs) / 1000.0f);
          const float minSpeed = std::max(0.01f,
              static_cast<float>(st.config.fluidSpeedMinCm) / 100.0f);
          const float maxSpeed = std::max(minSpeed,
              static_cast<float>(st.config.fluidSpeedMaxCm) / 100.0f);
          for (auto it = st.pendingEmits.begin(); it != st.pendingEmits.end();) {
              while (it->remaining > 0 && st.clock >= it->nextAt) {
                  if (st.physx5Ready) {
                      const physxext::Vec3 gpuOrigin{it->origin.x, it->origin.y, it->origin.z};
                      const float gpuDirLen = std::sqrtf(it->direction.x * it->direction.x + it->direction.y * it->direction.y + it->direction.z * it->direction.z);
                      const float gpuScale = gpuDirLen > 1e-4f ? 0.5f / gpuDirLen : 0.0f;
                      const physxext::Vec3 gpuVel{it->direction.x * gpuScale, it->direction.y * gpuScale, it->direction.z * gpuScale};
                      physx5::emit(&st.physx5State, &gpuOrigin, &gpuVel, 1);
                  }
                   const bool emitted = physxfluid::emit(&st.fluid,
                                        {it->origin.x, it->origin.y, it->origin.z},
                                        {it->direction.x, it->direction.y, it->direction.z},
                                        1, minSpeed, maxSpeed,
                                        std::max(0.0f,
                                            static_cast<float>(st.config.fluidSideSpeedCm) / 100.0f));

                    if (emitted) {
                        const uint32_t idx = physxfluid::last_emitted_index(&st.fluid);
                        if (st.bounceCounts.empty()) st.bounceCounts.assign(4096, 0);
                        if (st.landedFlags.empty()) st.landedFlags.assign(4096, 0);
                        if (idx < st.bounceCounts.size()) st.bounceCounts[idx] = 0;
                        if (idx < st.landedFlags.size()) st.landedFlags[idx] = 0;
                        st.liveIndices.push_back(idx);
                    }
                  --it->remaining;
                  it->nextAt += delay;
              }
              it = (it->remaining == 0) ? st.pendingEmits.erase(it) : it + 1;
           const size_t cap = static_cast<size_t>(std::max(1, std::min(4096, st.config.fluidLiveCap)));
           while (st.liveIndices.size() > cap) {
               const uint32_t oldest = st.liveIndices.front();
               physxfluid::release_indices(&st.fluid, &oldest, 1);
               st.liveIndices.erase(st.liveIndices.begin());
           }
          }
      }
     if (st.physxRecreateDelay > 0.0f) {
         st.physxRecreateDelay = std::max(0.0f, st.physxRecreateDelay - dt);
     }
     {
         RED4ext::Handle<RED4ext::IScriptable> player;
         if (GetPlayerHandle(player) && player) {
             const uintptr_t ptr = reinterpret_cast<uintptr_t>(player.operator->());
             if (st.playerPtr != 0 && ptr != st.playerPtr) {
                 ResetSessionState();
             }
             st.playerPtr = ptr;
             st.physxPaused = false;
         } else {
             // No player during a load transition: the game's dispatcher is
             // being torn down, so our borrowed-dispatcher scene must not tick.
             st.physxPaused = true;
         }
     }
     BloodStep("update: begin");
     ProcessHits();
     BloodStep("update: hits done");
     ProcessDeaths();
     BloodStep("update: deaths done");
     ProcessPools();
     BloodStep("update: pools done");
     ProcessWounds();
     BloodStep("update: wounds done");
     ProcessImpacts();
     BloodStep("update: impacts done");

     if (st.config.enablePhysXExt) {
         if (!physxext::IsReady()) {
             physxext::TryCaptureScene();
             if (physxext::IsReady()) {
                 Log("PhysXExt: scene acquired: %s", physxext::Status().c_str());
              physxext::SetHooksPassThrough(true);
             }
         }
         if (st.config.enableGpuProbe && !st.gpuProbeDone && physxext::IsReady()) {
             st.gpuProbeDone = true;
             const std::string report = physxext::ProbeGpuSupport();
             size_t pos = 0;
             while (pos < report.size()) {
                 const size_t end = report.find('\n', pos);
                 const size_t stop = (end == std::string::npos) ? report.size() : end;
                 Log("%.*s", static_cast<int>(stop - pos), report.data() + pos);
                 pos = (end == std::string::npos) ? report.size() : end + 1;
             }
         }
          if (st.config.enableActorProbe && !st.actorProbeDone && st.ticks > 60
              && physxext::IsReady()) {
              st.actorProbeDone = true;
              const std::string report = physxext::ProbeSceneActors();
              size_t pos = 0;
              while (pos < report.size()) {
                  const size_t end = report.find('\n', pos);
                  const size_t stop = (end == std::string::npos) ? report.size() : end;
                  Log("%.*s", static_cast<int>(stop - pos), report.data() + pos);
                  pos = (end == std::string::npos) ? report.size() : end + 1;
              }
          }
         if (st.config.enableFluidProbe && !st.fluidProbeDone && physxext::IsReady()) {
             st.fluidProbeDone = true;
             const std::string report = physxext::ProbeFluidSupport();
             size_t pos = 0;
             while (pos < report.size()) {
                 const size_t end = report.find('\n', pos);
                 const size_t stop = (end == std::string::npos) ? report.size() : end;
                 Log("%.*s", static_cast<int>(stop - pos), report.data() + pos);
                 pos = (end == std::string::npos) ? report.size() : end + 1;
             }
         }
          if (st.config.enablePhysX5Fluid && !st.physx5Ready && !st.physx5Attempted && st.ticks > 60) {
              st.physx5Attempted = true;
              st.physx5Ready = physx5::init(&st.physx5State, 4096, 0.03f);
              Log("PhysX5Fluid: init=%d", st.physx5Ready ? 1 : 0);
          }
         if (st.config.enableFluid && !st.fluidReady && !st.physxPaused
             && st.physxRecreateDelay <= 0.0f && physxext::IsReady()) {
             if (st.config.fluidSceneMode == 0) {
                 // Game scene: the game drives simulation. Visual path is proven;
                 // save/load and quit remain known-unsafe with this mode.
                 st.fluidReady = physxfluid::init(&st.fluid,
                                                  physxext::GetPhysics(),
                                                  physxext::GetScene(), st.config.fluidRealCollision, st.config.fluidDamping);
                 Log("PhysXFluid: game-scene init=%d fluid=%p",
                     st.fluidReady ? 1 : 0, st.fluid.fluid);
             } else {
                 st.privateSceneReady = physxscene::create(&st.privateScene,
                                                           physxext::GetPhysics(),
                                                           physxext::CapturedSceneDesc());
                 Log("PhysXPrivateScene: create=%d scene=%p",
                     st.privateSceneReady ? 1 : 0, st.privateScene.scene);
                 if (st.privateSceneReady) {
                     st.fluidReady = physxfluid::init(&st.fluid,
                                                      physxext::GetPhysics(),
                                                      st.privateScene.scene,
                                                      st.config.fluidRealCollision,
                                                      st.config.fluidDamping);
                     Log("PhysXFluid: init=%d fluid=%p",
                         st.fluidReady ? 1 : 0, st.fluid.fluid);
                 }
             }
         }
         if (st.config.physXExtSelfTest && !st.physXExtTestDone && physxext::IsReady()) {
             st.physXExtTestDone = true;
             bloodsim::Vec3 origin{0.0f, 0.0f, 3.0f};
             if (GetPlayerPosition(origin)) {
                 origin.z += 3.0f;
             }
             const auto handle = physxext::CreateSphere(
                 {origin.x, origin.y, origin.z}, 0.05f, true);
             Log("PhysXExt self-test: handle=%llu ready=%d",
                 static_cast<unsigned long long>(handle.value),
                 physxext::IsReady() ? 1 : 0);
             if (handle.Valid()) {
                 physxext::SetVelocity(handle, {0.0f, 0.0f, -2.0f});
                 physxext::ApplyImpulse(handle, {0.0f, 0.0f, -0.01f});
                 physxext::SetMass(handle, 0.05f);
                 physxext::DestroyBody(handle);
                 Log("PhysXExt self-test: body created and destroyed");
             }
         }
     }

     if (st.config.enableBurst) {
         st.sinceBurst += dt;
         if (st.sinceBurst >= 2.0f) {
             st.sinceBurst = 0.0f;
             SpawnTestBurst();
         }
     }

     BloodStep("sim: before step");
     bloodsim::sim_step(&st.sim, dt, ActiveWorld());
     BloodStep("sim: after step");
     bloodsim::sim_drainLanded(&st.sim, st.landings);
     const size_t batchSize = st.landings.size();
     ++st.ticks;

     if (st.logLanding && !st.landings.empty()) {
         const auto& first = st.landings.front();
         Log("first landing: pos=(%.2f %.2f %.2f) n=(%.2f %.2f %.2f) speed=%.2f surface=%u",
             first.position.x, first.position.y, first.position.z,
             first.normal.x, first.normal.y, first.normal.z, first.speed, first.surfaceId);
         st.logLanding = false;
     }

     if (st.config.enableEffects) {
         BloodStep("effects: before landing spawn");
         st.effectsSpawned += static_cast<uint32_t>(
             cp2077_blood::SpawnLandingEffects(
                 st.landings, st.config.effectPath.c_str(),
                 st.config.wallEffectPath.c_str(),
                 st.config.ceilingEffectPath.c_str(),
                 st.config.effectMode, st.effectSpawnedThisBurst));
         BloodStep("effects: after landing spawn");
     }

     if (st.config.enableDropletsDraw && !st.config.enableFluid) {
         cp2077_blood::draw_droplets(&st.sim, 128);
     }
     if (st.config.enableCollisionOverlay && !st.collisionOverlayDone
         && st.ticks > 60 && cp2077_blood::collision_debug_available()) {
         st.collisionOverlayDone = true;
         bloodsim::Vec3 center{};
         if (GetPlayerPosition(center)) {
             cp2077_blood::draw_collision_edges(
                 {center.x, center.y, center.z},
                 static_cast<float>(st.config.collisionOverlayRadius),
                 static_cast<float>(st.config.collisionOverlaySeconds));
         }
     }
     if (st.config.enableFluid && st.privateSceneReady && !st.physxPaused) {
         physxscene::step(&st.privateScene, dt);
     }
      if (st.physx5Ready) {
          physx5::step(&st.physx5State, dt);
          static std::vector<physxext::Vec3> gpuFluidPositions;
          const uint32_t gpuCount = physx5::read(&st.physx5State, gpuFluidPositions);
          if (gpuCount > 0 && st.config.enableDropletsDraw) {
              static std::vector<physxext::Vec3> gpuVisible;
              gpuVisible.clear();
              const float minZ = st.hasGroundZ ? st.lastGroundZ - 3.0f : -1000.0f;
              for (const auto& p : gpuFluidPositions) {
                  if (p.z > minZ) { gpuVisible.push_back(p); }
              }
              cp2077_blood::draw_boxes(gpuVisible, 0.025f, 256, nullptr, true);
              static std::vector<physxext::Vec3> surfaceCorners;
              const uint32_t surfaceTris = physx5::read_triangles(
                  &st.physx5State, surfaceCorners, 1500);
              if (surfaceTris > 0) {
                  static std::vector<physxext::Vec3> surfaceVisible;
                  surfaceVisible.clear();
                  for (size_t i = 0; i + 2 < surfaceCorners.size(); i += 3) {
                      const float z = (surfaceCorners[i].z + surfaceCorners[i + 1].z
                                     + surfaceCorners[i + 2].z) / 3.0f;
                      if (z > minZ) {
                          surfaceVisible.push_back(surfaceCorners[i]);
                          surfaceVisible.push_back(surfaceCorners[i + 1]);
                          surfaceVisible.push_back(surfaceCorners[i + 2]);
                      }
                  }
                  cp2077_blood::draw_triangles(surfaceVisible, 60, 200, 255, 160, true);
              }

          }
      }
     if (st.config.enableFluid && st.fluidReady && !st.physxPaused) {
         static std::vector<physxext::Vec3> fluidPositions;
         static std::vector<physxext::Vec3> fluidVelocities;
         static std::vector<uint32_t> fluidIndices;
         static std::vector<uint32_t> expiredIndices;
          static std::vector<uint32_t> fluidFlags;
          static std::vector<physxext::Vec3> fluidNormals;
         const uint32_t fluidCount =
             physxfluid::read(&st.fluid, fluidPositions, fluidVelocities, fluidIndices,
                                          &fluidFlags, &fluidNormals);
          if (st.bounceCounts.empty()) st.bounceCounts.assign(4096, 0);
          static std::vector<uint8_t> bounceLevels;
          bounceLevels.resize(fluidCount);
          for (uint32_t i = 0; i < fluidCount; ++i) {
              const uint32_t idx = fluidIndices[i];
              bounceLevels[i] = idx < st.bounceCounts.size() ? st.bounceCounts[idx] : 0;
          }
          if (fluidCount > 0 && st.config.enableDropletsDraw) {
              static std::vector<physxext::Vec3> fluidVisible;
              static std::vector<uint8_t> bounceVisible;
              fluidVisible.clear();
              bounceVisible.clear();
              const float blueMinZ = st.hasGroundZ ? st.lastGroundZ - 3.0f : -1000.0f;
              for (uint32_t i = 0; i < fluidCount; ++i) {
                  if (fluidPositions[i].z > blueMinZ) {
                      fluidVisible.push_back(fluidPositions[i]);
                      bounceVisible.push_back(bounceLevels[i]);
                  }
              }
              cp2077_blood::draw_boxes(fluidVisible, 0.03f, 256, &bounceVisible);
          }
         static uint32_t bounceTotal = 0;
         static uint32_t landingTotal = 0;
         if (st.ticks % 120 == 0) {
             Log("PhysXFluid: live=%u bounces=%u landings=%u",
                 fluidCount, bounceTotal, landingTotal);
         }

         // Game collision is query-only, so particles would tunnel through the
         // floor. Use the raycast normal to bounce them a couple of times, then
         // settle into a pool effect.
         static std::vector<uint32_t> bounceIndices;
         static std::vector<physxext::Vec3> bouncePositions;
         static std::vector<physxext::Vec3> bounceVelocities;
         expiredIndices.clear();
         bounceIndices.clear();
         bouncePositions.clear();
         bounceVelocities.clear();
         int poolsThisFrame = 0;
         const uint32_t checkCount = std::min(fluidCount, 128u);
         for (uint32_t i = 0; i < checkCount; ++i) {
             const uint32_t index = fluidIndices[i];
             const auto& p = fluidPositions[i];
             const auto& v = fluidVelocities[i];
             const bloodsim::Vec3 from{p.x, p.y, p.z};
             const bloodsim::Hit hit =
                 bloodsim::world_raycast(ActiveWorld(), {from.x, from.y, from.z + 0.5f}, {0.0f, 0.0f, -1.0f}, 1.5f);
              if (st.ticks % 120 == 0 && i < 4) {
                  const physxext::Vec3 n = i < fluidNormals.size() ? fluidNormals[i] : physxext::Vec3{};
                  FILE* file = nullptr;
                  if (fopen_s(&file, "C:\\Games\\Cyberpunk_2077\\red4ext\\logs\\fluid_collision.log", "a") == 0 && file) {
                       std::fprintf(file, "tick=%llu idx=%u pz=%.3f groundZ=%.3f hit=%d vz=%.3f flags=%u ptype=%u sim=%u proxy=%u actor=%u shape=%u n=(%.2f %.2f %.2f)\n",
                           static_cast<unsigned long long>(st.ticks), index, p.z, hit.point.z,
                           hit.hit ? 1 : 0, v.z, i < fluidFlags.size() ? fluidFlags[i] : 0u,
                           hit.proxyType, hit.simulationType, hit.proxyId,
                           hit.actorIndex, hit.shapeIndex, n.x, n.y, n.z);

                      std::fclose(file);
                  }
              }
             if (!hit.hit) {
                 continue;
             }
             const float toward =
                 v.x * hit.normal.x + v.y * hit.normal.y + v.z * hit.normal.z;
             if (toward >= -0.5f) {
                 continue; // already moving away from the surface
             }

             if (st.bounceCounts[index] < static_cast<uint8_t>(
                    std::max(1, std::min(255, st.config.fluidBounceCount)))) {
                 if (st.config.fluidRaycastBounce) {
                   const float restitution = 0.70f;
                   const float k = 2.0f * toward * restitution;
                   bounceIndices.push_back(index);
                   bouncePositions.push_back({
                       hit.point.x + hit.normal.x * 0.03f,
                       hit.point.y + hit.normal.y * 0.03f,
                       hit.point.z + hit.normal.z * 0.03f,
                   });
                   bounceVelocities.push_back({
                       (v.x - k * hit.normal.x) * restitution,
                       (v.y - k * hit.normal.y) * restitution,
                       (v.z - k * hit.normal.z) * restitution,
                   });
                 }
                 ++st.bounceCounts[index];
                 ++bounceTotal;
                 continue;
             }

             ++landingTotal;
              if (st.landedFlags.empty()) st.landedFlags.assign(4096, 0);
              if (index < st.landedFlags.size() && !st.landedFlags[index]) {
                  st.landedFlags[index] = 1;
                  if (poolsThisFrame < 2 && st.config.enableEffects) {
                      cp2077_blood::SpawnBloodDecal(random_splat_path(),
                                                    hit.point, hit.normal);
                      ++poolsThisFrame;
                  }
              }
         }
         // Optional 3D contacts: short rays around a few particles catch walls,
         // ceilings and props, not only the floor below. Mirrors the explicit
         // collider-gathering approach used by other PhysX integrations.
         if (st.config.fluid3dContacts) {
             static const bloodsim::Vec3 sides[6] = {
                 {1.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f},
                 {0.0f, 1.0f, 0.0f}, {0.0f, -1.0f, 0.0f},
                 {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, -1.0f},
             };
             const uint32_t sideCount = std::min<uint32_t>(fluidCount, 8u);
             bool proxyAddedThisFrame = false;
             for (uint32_t i = 0; i < sideCount; ++i) {
                 const auto& p = fluidPositions[i];
                 const auto& v = fluidVelocities[i];
                 for (const auto& d : sides) {
                     const bloodsim::Hit side = bloodsim::world_raycast(
                         ActiveWorld(), {p.x, p.y, p.z}, d, 0.12f);
                     if (!side.hit) { continue; }
                     if (st.physx5Ready && !proxyAddedThisFrame) {
                         physx5::add_proxy(&st.physx5State,
                             {side.point.x, side.point.y, side.point.z},
                             {side.normal.x, side.normal.y, side.normal.z}, 1.0f, true);
                         proxyAddedThisFrame = true;
                     }
                     const float toward = v.x * side.normal.x + v.y * side.normal.y
                         + v.z * side.normal.z;
                     if (toward >= -0.3f) { continue; }
                     const float restitution = 0.60f;
                     const float k = 2.0f * toward * restitution;
                     bounceIndices.push_back(fluidIndices[i]);
                     bouncePositions.push_back({
                         p.x + side.normal.x * 0.04f,
                         p.y + side.normal.y * 0.04f,
                         p.z + side.normal.z * 0.04f,
                     });
                     bounceVelocities.push_back({
                         (v.x - k * side.normal.x) * restitution,
                         (v.y - k * side.normal.y) * restitution,
                         (v.z - k * side.normal.z) * restitution,
                     });
                     break;
                 }
             }
          }
         if (!bounceIndices.empty()) {
             physxfluid::set_positions(&st.fluid, bounceIndices.data(),
                                       bouncePositions.data(),
                                       static_cast<uint32_t>(bounceIndices.size()));
             physxfluid::set_velocities(&st.fluid, bounceIndices.data(),
                                        bounceVelocities.data(),
                                        static_cast<uint32_t>(bounceIndices.size()));
         }
     }

     if (st.ticks % 120 == 0) {
         Log("tick=%llu alive=%u landed=%u expired=%u batch=%zu effects=%u",
             static_cast<unsigned long long>(st.ticks), bloodsim::sim_alive(&st.sim),
             bloodsim::sim_landedTotal(&st.sim), bloodsim::sim_expiredTotal(&st.sim), batchSize,
             st.effectsSpawned);
     }
     st.landings.clear();
     return false;
 }

 bool OnRunningExit(RED4ext::CGameApplication*) {
     auto& st = State();
     std::lock_guard<std::mutex> lock(st.mtx);
     if (!st.initialized) {
         return false;
     }
     st.accepting.store(false);
     {
         std::lock_guard<std::mutex> queueLock(st.queueMtx);
         st.hitQueue.clear();
         st.deathQueue.clear();
     }
     st.recentHits.clear();
     static auto* leakedFx = new std::vector<cp2077_blood::FxHandle>();
     for (const auto& pool : st.pools) { leakedFx->push_back(pool.fx); }
     for (const auto& impact : st.impacts) { leakedFx->push_back(impact.fx); }
     st.pools.clear();
     st.wounds.clear();
     st.impacts.clear();
     cp2077_blood::ReleaseDecals(false); // world is going away: drop handles, do not Kill
      st.pendingEmits.clear();
        st.bounceCounts.clear();
      st.collisionOverlayDone = false;
      st.liveIndices.clear();
      st.landedFlags.clear();
     physxext::SetHooksPassThrough(true);
     Log("Running state exited (ticks=%llu)", static_cast<unsigned long long>(st.ticks));
     physxfluid::shutdown(&st.fluid);
      physx5::reset_dynamic(&st.physx5State);

     st.fluidReady = false;
     physxscene::release(&st.privateScene);
     st.privateSceneReady = false;
     bloodsim::sim_reset(&st.sim, 1);
     st.landings.clear();
     st.initialized = false;
     return false;
 }

} // namespace

RED4EXT_C_EXPORT bool RED4EXT_CALL Main(RED4ext::v1::PluginHandle aHandle,
                                        RED4ext::v1::EMainReason aReason,
                                        const RED4ext::v1::Sdk* aSdk) {
     auto& st = State();
     switch (aReason) {
     case RED4ext::v1::EMainReason::Load: {
         st.handle = aHandle;
         st.sdk    = aSdk;
         Log("CP2077_Blood_PhysX loaded");
         ReadConfig();
         if (st.config.enablePhysXExt) {
             Log("PhysXExt: %s", physxext::InstallSceneHook().c_str());
         }

         // Native function registration must happen in PostRegisterTypes, with
         // native/static flags and a matching `native func` declaration in redscript.
         auto* rtti = RED4ext::CRTTISystem::Get();
         if (rtti) {
             rtti->AddPostRegisterCallback(&PostRegisterBloodTypes);
             if (st.config.enablePhysXExt) {
                 rtti->AddPostRegisterCallback(&PostRegisterPhysXTypes);
             }
         }
         if (st.config.enableScriptHook && aSdk && aSdk->scripts) {
             if (!aSdk->scripts->Add(aHandle, L"blood_bridge.reds")) {
                 LogWarn("could not add blood_bridge.reds to script compilation");
             }
             if (st.config.enablePhysXExt) {
                 if (!aSdk->scripts->Add(aHandle, L"physx_ext.reds")) {
                     LogWarn("could not add physx_ext.reds to script compilation");
                 }
             }
         }

         RED4ext::v1::GameState state{
             .OnEnter  = &OnRunningEnter,
             .OnUpdate = &OnRunningUpdate,
             .OnExit   = &OnRunningExit,
         };
         if (!aSdk || !aSdk->gameStates
             || !aSdk->gameStates->Add(aHandle, RED4ext::EGameStateType::Running, &state)) {
             LogWarn("could not register the Running game state");
             return false;
         }
         return true;
     }
     case RED4ext::v1::EMainReason::Unload: {
         // All game-facing resources are released in OnRunningExit. Touching
         // effect handles or PhysX here races with the game's own teardown.
         st.accepting.store(false);
         Log("CP2077_Blood_PhysX unloaded");
         return true;
     }
     }
     return true;
}

RED4EXT_C_EXPORT void RED4EXT_CALL Query(RED4ext::v1::PluginInfo* aInfo) {
    aInfo->name    = L"CP2077_Blood_PhysX";
    aInfo->author  = L"Blood PhysX";
    aInfo->version = RED4EXT_V1_SEMVER(0, 3, 0);
    aInfo->runtime = RED4EXT_V1_RUNTIME_VERSION_LATEST;
    aInfo->sdk     = RED4EXT_V1_SDK_VERSION_CURRENT;
}

RED4EXT_C_EXPORT uint32_t RED4EXT_CALL Supports() {
    return RED4EXT_API_VERSION_1;
}
