#pragma once

#include <Windows.h>

#include <string>

namespace cp2077_blood {

// Runtime settings loaded from blood.ini next to the plugin DLL.
struct Config {
    bool        enableProbe     = false;
    bool        enablePhysXProbe = false;
    bool        enablePhysXExt   = false;
    bool        physXExtSelfTest = false;
    bool        enableFluidProbe = false;
    bool        enableActorProbe = false;
    bool        enableGpuProbe   = false;
    bool        enableFluid      = false;
    bool        enablePhysX5Fluid = false;
    bool        fluidRealCollision = false;
    bool        fluidRaycastBounce = true;
    bool        fluid3dContacts = false;
    int         fluidSceneMode   = 0;
    int         fluidSpeedMinCm  = 30;
    int         fluidSpeedMaxCm  = 120;
    std::string fluidPoolEffectPath;
    std::string fluidStreakEffectPath;
    int         fluidEmitCount   = 32;
    int         fluidEmitDelayMs = 80;
    int         fluidBounceCount = 6;
    int         fluidSideSpeedCm = 40;
    float       fluidDamping     = 0.05f;
    int         fluidLiveCap     = 256;
    bool        enableBloodDebug = false;
    bool        enablePhysX     = false;
    int         physxThreads    = 0;
    bool        enableBurst     = false;
    bool        enableScriptHook = true;
    bool        enableWorld     = true;
    bool        enableEffects   = true;
    int         effectMode      = 1;
    int         decalCap        = 0;
    int         hitCooldownMs   = 120;
    int         maxHitRange     = 60;
    std::string effectPath;
    std::string gibVisualPath;
    int         gibsPerHit      = 6;
    float       gibSize         = 0.03f;
    int         maxGibs         = 64;
    bool        gibDebugDraw    = false;
    int         deathPoolCount  = 2;
    int         deathPoolCap    = 40;
    int         deathPoolLifetime = 60;
    int         deathGibs       = 12;
    std::string deathPoolPath;
    std::string deathWallPath;
    std::string wallEffectPath;
    std::string ceilingEffectPath;
    std::string impactEffectPath;
    std::string woundEffectPath;
    int         woundIntervalMs = 90;
    int         woundDroplets  = 8;
    int         woundLifetime  = 8;
    bool        enableDropletsDraw = false;
    bool        enableCollisionOverlay = false;
    int         collisionOverlayRadius = 12;
    int         collisionOverlayActors = 1;
    int         collisionOverlaySeconds = 5;
    bool        enableJet      = true;
    int         jetCount       = 24;
    int         exitJetCount   = 16;
    int         jetSpeedMinCm  = 700;
    int         jetSpeedMaxCm  = 1300;
    int         jetRadiusMm    = 12;
    int         exitOffsetMm   = 220;
    std::string entryJetEffectPath;
    std::string exitJetEffectPath;
};

Config config_load(HMODULE module);
std::string config_describe(const Config& config);

} // namespace cp2077_blood
