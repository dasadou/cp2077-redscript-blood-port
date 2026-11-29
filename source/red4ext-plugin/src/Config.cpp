#include "Config.h"

#include <cstdio>

namespace cp2077_blood {
namespace {

std::wstring IniPath(HMODULE module) {
    wchar_t path[MAX_PATH]{};
    if (!GetModuleFileNameW(module, path, MAX_PATH)) {
        return L"blood.ini";
    }
    std::wstring ini(path);
    const size_t slash = ini.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        ini.resize(slash + 1);
    }
    return ini + L"blood.ini";
}

std::string Narrow(const wchar_t* value) {
    char buffer[MAX_PATH]{};
    WideCharToMultiByte(CP_UTF8, 0, value, -1, buffer, MAX_PATH, nullptr, nullptr);
    return buffer;
}

} // namespace

Config config_load(HMODULE module) {
    Config cfg;
    const std::wstring ini = IniPath(module);

    cfg.enableProbe      = GetPrivateProfileIntW(L"debug", L"EnableProbe",      0, ini.c_str()) != 0;
    cfg.enablePhysXProbe = GetPrivateProfileIntW(L"debug", L"EnablePhysXProbe", 0, ini.c_str()) != 0;
    cfg.enablePhysXExt   = GetPrivateProfileIntW(L"debug", L"EnablePhysXExt",   0, ini.c_str()) != 0;
    cfg.physXExtSelfTest = GetPrivateProfileIntW(L"debug", L"PhysXExtSelfTest", 0, ini.c_str()) != 0;
    cfg.enableFluidProbe  = GetPrivateProfileIntW(L"debug", L"EnableFluidProbe",  0, ini.c_str()) != 0;
    cfg.enableActorProbe  = GetPrivateProfileIntW(L"debug", L"EnableActorProbe",  0, ini.c_str()) != 0;
    cfg.enableGpuProbe    = GetPrivateProfileIntW(L"debug", L"EnableGpuProbe",    0, ini.c_str()) != 0;
    cfg.enableFluid       = GetPrivateProfileIntW(L"debug", L"EnableFluid",       0, ini.c_str()) != 0;
    cfg.enablePhysX5Fluid = GetPrivateProfileIntW(L"debug", L"EnablePhysX5Fluid", 0, ini.c_str()) != 0;
    cfg.fluidRealCollision = GetPrivateProfileIntW(L"debug", L"FluidRealCollision", 0, ini.c_str()) != 0;
    cfg.fluidRaycastBounce = GetPrivateProfileIntW(L"debug", L"FluidRaycastBounce", 1, ini.c_str()) != 0;
    cfg.fluid3dContacts   = GetPrivateProfileIntW(L"debug", L"Fluid3dContacts",   0, ini.c_str()) != 0;
    cfg.fluidSceneMode    = GetPrivateProfileIntW(L"debug", L"FluidSceneMode",    0, ini.c_str());
    cfg.fluidSpeedMinCm   = GetPrivateProfileIntW(L"debug", L"FluidSpeedMinCm", 30, ini.c_str());
    cfg.fluidSpeedMaxCm   = GetPrivateProfileIntW(L"debug", L"FluidSpeedMaxCm", 120, ini.c_str());
    wchar_t fluidPool[MAX_PATH]{};
    GetPrivateProfileStringW(L"debug", L"FluidPoolEffectPath",
        L"base\\fx\\characters\\common\\death\\npc_blood_puddle.effect",
        fluidPool, MAX_PATH, ini.c_str());
    cfg.fluidPoolEffectPath = Narrow(fluidPool);
    wchar_t fluidStreak[MAX_PATH]{};
    GetPrivateProfileStringW(L"debug", L"FluidStreakEffectPath",
        L"base\\fx\\blood\\physx_streak.particle",
        fluidStreak, MAX_PATH, ini.c_str());
    cfg.fluidStreakEffectPath = Narrow(fluidStreak);
    cfg.fluidEmitCount    = GetPrivateProfileIntW(L"debug", L"FluidEmitCount",   32, ini.c_str());
    cfg.fluidEmitDelayMs  = GetPrivateProfileIntW(L"debug", L"FluidEmitDelayMs", 80, ini.c_str());
    cfg.fluidBounceCount  = GetPrivateProfileIntW(L"debug", L"FluidBounceCount", 6, ini.c_str());
    cfg.fluidSideSpeedCm  = GetPrivateProfileIntW(L"debug", L"FluidSideSpeedCm", 40, ini.c_str());
    cfg.fluidDamping      = static_cast<float>(GetPrivateProfileIntW(
        L"debug", L"FluidDampingMilli", 50, ini.c_str())) / 1000.0f;
    cfg.fluidLiveCap      = GetPrivateProfileIntW(L"debug", L"FluidLiveCap", 256, ini.c_str());
    cfg.enableBloodDebug = GetPrivateProfileIntW(L"debug", L"EnableBloodDebug", 0, ini.c_str()) != 0;
    cfg.enablePhysX      = GetPrivateProfileIntW(L"debug", L"EnablePhysX",      0, ini.c_str()) != 0;
    cfg.physxThreads     = GetPrivateProfileIntW(L"debug", L"PhysXThreads",     0, ini.c_str());
    cfg.enableBurst      = GetPrivateProfileIntW(L"debug", L"EnableBurst",      0, ini.c_str()) != 0;
    cfg.enableScriptHook = GetPrivateProfileIntW(L"debug", L"EnableScriptHook", 1, ini.c_str()) != 0;
    cfg.enableWorld      = GetPrivateProfileIntW(L"debug", L"EnableWorld",      1, ini.c_str()) != 0;
    cfg.enableEffects    = GetPrivateProfileIntW(L"debug", L"EnableEffects",    1, ini.c_str()) != 0;
    cfg.effectMode       = GetPrivateProfileIntW(L"debug", L"EffectMode",       1, ini.c_str());
    cfg.decalCap         = GetPrivateProfileIntW(L"debug", L"DecalCap",         0, ini.c_str());
    cfg.hitCooldownMs    = GetPrivateProfileIntW(L"debug", L"HitCooldownMs",  120, ini.c_str());
    cfg.maxHitRange      = GetPrivateProfileIntW(L"debug", L"MaxHitRange",     60, ini.c_str());

    wchar_t pathBuffer[MAX_PATH]{};
    GetPrivateProfileStringW(
        L"debug", L"EffectPath",
        L"base\\fx\\characters\\common\\dismemberment\\impact_blood_small_trail_decal.effect",
        pathBuffer, MAX_PATH, ini.c_str());
    cfg.effectPath = Narrow(pathBuffer);

    wchar_t gibBuffer[MAX_PATH]{};
    GetPrivateProfileStringW(L"debug", L"GibVisualPath", L"", gibBuffer, MAX_PATH, ini.c_str());
    cfg.gibVisualPath = Narrow(gibBuffer);
    cfg.gibsPerHit    = GetPrivateProfileIntW(L"debug", L"GibsPerHit",   6, ini.c_str());
    cfg.maxGibs       = GetPrivateProfileIntW(L"debug", L"MaxGibs",     64, ini.c_str());
    cfg.gibSize       = static_cast<float>(GetPrivateProfileIntW(
        L"debug", L"GibSizeMillimeters", 30, ini.c_str())) / 1000.0f;
    cfg.gibDebugDraw  = GetPrivateProfileIntW(L"debug", L"GibDebugDraw", 0, ini.c_str()) != 0;
    cfg.deathPoolCount   = GetPrivateProfileIntW(L"debug", L"DeathPoolCount",   2, ini.c_str());
    cfg.deathPoolCap     = GetPrivateProfileIntW(L"debug", L"DeathPoolCap",    40, ini.c_str());
    cfg.deathPoolLifetime = GetPrivateProfileIntW(L"debug", L"DeathPoolLifetime", 60, ini.c_str());
    cfg.deathGibs        = GetPrivateProfileIntW(L"debug", L"DeathGibs",      12, ini.c_str());

    wchar_t poolBuffer[MAX_PATH]{};
    GetPrivateProfileStringW(L"debug", L"DeathPoolPath",
        L"base\\fx\\characters\\common\\dismemberment\\impact_blood_small_trail_decal.effect",
        poolBuffer, MAX_PATH, ini.c_str());
    cfg.deathPoolPath = Narrow(poolBuffer);
    wchar_t wallBuffer[MAX_PATH]{};
    GetPrivateProfileStringW(L"debug", L"DeathWallPath",
        L"base\\fx\\characters\\common\\dismemberment\\impact_blood_small_trail_decal.effect",
        wallBuffer, MAX_PATH, ini.c_str());
    cfg.deathWallPath = Narrow(wallBuffer);

    wchar_t wallFx[MAX_PATH]{};
    GetPrivateProfileStringW(L"debug", L"WallEffectPath",
        L"base\\fx\\characters\\common\\dismemberment\\impact_blood_small_trail_decal.effect",
        wallFx, MAX_PATH, ini.c_str());
    cfg.wallEffectPath = Narrow(wallFx);
    wchar_t ceilFx[MAX_PATH]{};
    GetPrivateProfileStringW(L"debug", L"CeilingEffectPath",
        L"base\\fx\\characters\\common\\dismemberment\\impact_blood_small_trail_decal.effect",
        ceilFx, MAX_PATH, ini.c_str());
    cfg.ceilingEffectPath = Narrow(ceilFx);

    wchar_t impactFx[MAX_PATH]{};
    GetPrivateProfileStringW(L"debug", L"ImpactEffectPath",
        L"base\\fx\\characters\\common\\dismemberment\\impact_blood_squirt_guns.particle",
        impactFx, MAX_PATH, ini.c_str());
    cfg.impactEffectPath = Narrow(impactFx);
    wchar_t woundFx[MAX_PATH]{};
    GetPrivateProfileStringW(L"debug", L"WoundEffectPath",
        L"base\\fx\\characters\\common\\dismemberment\\impact_blood_squirt.particle",
        woundFx, MAX_PATH, ini.c_str());
    cfg.woundEffectPath = Narrow(woundFx);
    cfg.woundIntervalMs = GetPrivateProfileIntW(L"debug", L"WoundIntervalMs", 90, ini.c_str());
    cfg.woundDroplets  = GetPrivateProfileIntW(L"debug", L"WoundDroplets",  8, ini.c_str());
    cfg.woundLifetime  = GetPrivateProfileIntW(L"debug", L"WoundLifetime", 8, ini.c_str());

    cfg.enableDropletsDraw = GetPrivateProfileIntW(L"debug", L"EnableDropletsDraw", 0, ini.c_str()) != 0;
    cfg.enableCollisionOverlay = GetPrivateProfileIntW(L"debug", L"EnableCollisionOverlay", 0, ini.c_str()) != 0;
    cfg.collisionOverlayRadius = GetPrivateProfileIntW(L"debug", L"CollisionOverlayRadius", 12, ini.c_str());
    cfg.collisionOverlayActors = GetPrivateProfileIntW(L"debug", L"CollisionOverlayActors", 1, ini.c_str());
    cfg.collisionOverlaySeconds = GetPrivateProfileIntW(L"debug", L"CollisionOverlaySeconds", 5, ini.c_str());
    cfg.enableJet      = GetPrivateProfileIntW(L"debug", L"EnableJet",      1, ini.c_str()) != 0;
    cfg.jetCount       = GetPrivateProfileIntW(L"debug", L"JetCount",      24, ini.c_str());
    cfg.exitJetCount   = GetPrivateProfileIntW(L"debug", L"ExitJetCount",  16, ini.c_str());
    cfg.jetSpeedMinCm  = GetPrivateProfileIntW(L"debug", L"JetSpeedMinCm", 700, ini.c_str());
    cfg.jetSpeedMaxCm  = GetPrivateProfileIntW(L"debug", L"JetSpeedMaxCm",1300, ini.c_str());
    cfg.jetRadiusMm    = GetPrivateProfileIntW(L"debug", L"JetRadiusMm",    12, ini.c_str());
    cfg.exitOffsetMm   = GetPrivateProfileIntW(L"debug", L"ExitOffsetMm",  220, ini.c_str());

    wchar_t entryJet[MAX_PATH]{};
    GetPrivateProfileStringW(L"debug", L"EntryJetEffectPath", L"", entryJet, MAX_PATH, ini.c_str());
    cfg.entryJetEffectPath = Narrow(entryJet);
    wchar_t exitJet[MAX_PATH]{};
    GetPrivateProfileStringW(L"debug", L"ExitJetEffectPath", L"", exitJet, MAX_PATH, ini.c_str());
    cfg.exitJetEffectPath = Narrow(exitJet);
    return cfg;
}

std::string config_describe(const Config& config) {
    char buffer[512];
    std::snprintf(buffer, sizeof(buffer),
                  "probe=%d physxProbe=%d ext=%d extTest=%d physx=%d threads=%d burst=%d script=%d world=%d effects=%d mode=%d "
                  "decalCap=%d cooldown=%d range=%d path=%s",
                  config.enableProbe, config.enablePhysXProbe, config.enablePhysXExt,
                  config.physXExtSelfTest, config.enablePhysX, config.physxThreads,
                  config.enableBurst, config.enableScriptHook, config.enableWorld,
                  config.enableEffects, config.effectMode, config.decalCap,
                  config.hitCooldownMs, config.maxHitRange, config.effectPath.c_str());
    return buffer;
}

} // namespace cp2077_blood
