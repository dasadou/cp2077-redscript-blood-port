#include "Effects.h"
#include "GameApi.h"

#include <RED4ext/ResourceReference.hpp>
#include <RED4ext/Scripting/Natives/Generated/Quaternion.hpp>
#include <RED4ext/Scripting/Natives/Generated/Vector3.hpp>
#include <RED4ext/Scripting/Natives/Generated/WorldTransform.hpp>
#include <RED4ext/Scripting/Natives/Generated/game/FxResource.hpp>
#include <RED4ext/Scripting/Natives/Generated/world/Effect.hpp>

#include <cmath>
#include <cstdint>
#include <deque>
#include <iterator>
#include <utility>
#include <vector>

namespace cp2077_blood {
namespace {

using FxHandle = RED4ext::Handle<RED4ext::IScriptable>;

std::deque<FxHandle> g_live;
std::size_t g_cap = 0;

// Smallest rotation that takes +Z onto the surface normal.
RED4ext::Quaternion AlignToNormal(const bloodsim::Vec3& normal) {
    const bloodsim::Vec3 n = bloodsim::normalize(normal);
    const float w = 1.0f + n.z;
    if (w < 1e-4f) {
        return {1.0f, 0.0f, 0.0f, 0.0f};
    }
    const float x = -n.y;
    const float y =  n.x;
    const float inv = 1.0f / std::sqrt(x * x + y * y + w * w);
    return {x * inv, y * inv, 0.0f, w * inv};
}

void KillInstance(const FxHandle& instance) {
    if (!instance) {
        return;
    }
    auto* cls = instance->nativeType;
    auto* func = cls ? cls->GetFunction(RED4ext::CName("Kill")) : nullptr;
    if (!func) {
        return;
    }
    size_t retSize = 0;
    if (func->returnType && func->returnType->type) {
        retSize = func->returnType->type->GetSize();
    }
    std::vector<uint8_t> scratch(retSize ? retSize : 1);
    RED4ext::ExecuteFunction(instance, func, scratch.data());
}

} // namespace

bool SpawnBloodDecal(const char* aEffectPath,
                     const bloodsim::Vec3& position, const bloodsim::Vec3& normal) {
    auto* cls  = FindClass("gameFxSystem");
    auto* func = cls ? cls->GetFunction(RED4ext::CName("SpawnEffect")) : nullptr;
    if (!func) {
        return false;
    }

    RED4ext::game::FxResource resource{};
    resource.effect = RED4ext::RaRef<RED4ext::world::Effect>(
        RED4ext::ResourcePath(aEffectPath ? aEffectPath : ""));

    RED4ext::WorldTransform transform{};
    transform.Position    = RED4ext::WorldPosition(
        RED4ext::Vector3{position.x, position.y, position.z});
    transform.Orientation = AlignToNormal(normal);

    bool ignoreTimeDilation = false;
    RED4ext::StackArgs_t args;
    args.emplace_back(nullptr, &resource);
    args.emplace_back(nullptr, &transform);
    args.emplace_back(nullptr, &ignoreTimeDilation);

    size_t returnSize = sizeof(FxHandle);
    if (func->returnType && func->returnType->type) {
        returnSize = func->returnType->type->GetSize();
    }

    if (returnSize == sizeof(FxHandle)) {
        // Receiving the returned handle in a real Handle releases the reference
        // when it goes out of scope; previously a scratch buffer leaked it.
        FxHandle instance;
        if (!CallSystem(cls, func, &instance, args)) {
            return false;
        }
        if (g_cap > 0 && instance) {
            g_live.push_back(std::move(instance));
            while (g_live.size() > g_cap) {
                KillInstance(g_live.front());
                g_live.pop_front();
            }
        }
        return true;
    }

    // Unexpected return type: use a correctly sized scratch buffer.
    std::vector<uint8_t> scratch(returnSize ? returnSize : 1);
    return CallSystem(cls, func, scratch.data(), args);
}

void SetDecalCap(std::size_t aCap) {
    g_cap = aCap;
    while (g_cap > 0 && g_live.size() > g_cap) {
        KillInstance(g_live.front());
        g_live.pop_front();
    }
    if (g_cap == 0) {
        g_live.clear();
    }
}

std::size_t LiveDecalCount() {
    return g_live.size();
}

void ReleaseDecals(bool aKill) {
    if (aKill) {
        for (const auto& instance : g_live) {
            KillInstance(instance);
        }
    } else {
        // Releasing handles while the game tears down its FX system can fault.
        // Leak them into an intentionally undeleted container instead.
        static auto* leaked = new std::vector<FxHandle>();
        leaked->insert(leaked->end(),
                       std::make_move_iterator(g_live.begin()),
                       std::make_move_iterator(g_live.end()));
    }
    g_live.clear();
}

FxHandle SpawnEffectInstance(const char* aEffectPath,
                             const bloodsim::Vec3& position,
                             const bloodsim::Vec3& normal) {
    auto* cls  = FindClass("gameFxSystem");
    auto* func = cls ? cls->GetFunction(RED4ext::CName("SpawnEffect")) : nullptr;
    if (!func) {
        return {};
    }

    RED4ext::game::FxResource resource{};
    resource.effect = RED4ext::RaRef<RED4ext::world::Effect>(
        RED4ext::ResourcePath(aEffectPath ? aEffectPath : ""));

    RED4ext::WorldTransform transform{};
    transform.Position    = RED4ext::WorldPosition(
        RED4ext::Vector3{position.x, position.y, position.z});
    transform.Orientation = AlignToNormal(normal);

    bool ignoreTimeDilation = false;
    RED4ext::StackArgs_t args;
    args.emplace_back(nullptr, &resource);
    args.emplace_back(nullptr, &transform);
    args.emplace_back(nullptr, &ignoreTimeDilation);

    FxHandle instance;
    if (!CallSystem(cls, func, &instance, args)) {
        return {};
    }
    return instance;
}

void UpdateEffectTransform(const FxHandle& instance,
                           const bloodsim::Vec3& position,
                           const bloodsim::Vec3& normal) {
    if (!instance || !instance->nativeType) {
        return;
    }
    auto* func = instance->nativeType->GetFunction(RED4ext::CName("UpdateTransform"));
    if (!func) {
        return;
    }
    RED4ext::WorldTransform transform{};
    transform.Position    = RED4ext::WorldPosition(
        RED4ext::Vector3{position.x, position.y, position.z});
    transform.Orientation = AlignToNormal(normal);
    RED4ext::StackArgs_t args;
    args.emplace_back(nullptr, &transform);
    CallSystem(instance->nativeType, func, nullptr, args);
}

void UpdateEffectPose(const FxHandle& instance,
                      const bloodsim::Vec3& position,
                      float qx, float qy, float qz, float qw) {
    if (!instance || !instance->nativeType) {
        return;
    }
    auto* func = instance->nativeType->GetFunction(RED4ext::CName("UpdateTransform"));
    if (!func) {
        return;
    }
    RED4ext::WorldTransform transform{};
    transform.Position    = RED4ext::WorldPosition(
        RED4ext::Vector3{position.x, position.y, position.z});
    transform.Orientation = RED4ext::Quaternion{qx, qy, qz, qw};
    RED4ext::StackArgs_t args;
    args.emplace_back(nullptr, &transform);
    CallSystem(instance->nativeType, func, nullptr, args);
}

void KillEffectInstance(const FxHandle& instance) {
    KillInstance(instance);
}

} // namespace cp2077_blood
