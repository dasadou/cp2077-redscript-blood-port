#pragma once

#include "bloodsim/BloodSim.h"

#include <RED4ext/Handle.hpp>
#include <RED4ext/Scripting/IScriptable.hpp>

#include <cstddef>

namespace cp2077_blood {

// Spawn a vanilla (or GoreRunner-overridden, for private testing) blood decal
// effect at a landing point. Returns false if the game API is unavailable.
bool SpawnBloodDecal(const char* aEffectPath,
                     const bloodsim::Vec3& position, const bloodsim::Vec3& normal);

// Keep the newest N spawned effect instances; Kill() the oldest beyond that.
// 0 = keep no handles (effects live as long as their own definition says).
void SetDecalCap(std::size_t aCap);
std::size_t LiveDecalCount();

// Drop all held handles. aKill = true also calls Kill() on each instance.
void ReleaseDecals(bool aKill);

using FxHandle = RED4ext::Handle<RED4ext::IScriptable>;

// A standalone effect instance that the caller owns and can move each frame.
FxHandle SpawnEffectInstance(const char* aEffectPath,
                             const bloodsim::Vec3& position,
                             const bloodsim::Vec3& normal);
void UpdateEffectTransform(const FxHandle& instance,
                           const bloodsim::Vec3& position,
                           const bloodsim::Vec3& normal);
void UpdateEffectPose(const FxHandle& instance,
                      const bloodsim::Vec3& position,
                      float qx, float qy, float qz, float qw);
void KillEffectInstance(const FxHandle& instance);

} // namespace cp2077_blood
