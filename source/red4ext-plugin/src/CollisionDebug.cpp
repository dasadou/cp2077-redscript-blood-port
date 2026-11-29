#include "CollisionDebug.h"

#include <RED4ext/RED4ext.hpp>
#include <RED4ext/RTTISystem.hpp>
#include <RED4ext/Scripting/Natives/Generated/Vector4.hpp>
#include <RED4ext/Scripting/Utils.hpp>

#include <cstdio>

namespace cp2077_blood {
namespace {

constexpr char kShowCollision[] =
    "DebugDrawOverlays::ShowCollision;Vector4FloatFloatBoolCName";

RED4ext::CBaseFunction* show_collision_function() {
    static auto* fn = []() -> RED4ext::CBaseFunction* {
        auto* rtti = RED4ext::CRTTISystem::Get();
        return rtti ? rtti->GetFunction(RED4ext::CName(kShowCollision)) : nullptr;
    }();
    return fn;
}

void diagnostic(const char* text) {
    static uint32_t counter = 0;
    if (++counter > 8) {
        return;
    }
    FILE* file = nullptr;
    if (fopen_s(&file,
                "C:\\Games\\Cyberpunk_2077\\red4ext\\logs\\collision_debug.log", "a") == 0
        && file) {
        std::fprintf(file, "%s\n", text);
        std::fclose(file);
    }
}

} // namespace

bool collision_debug_available() {
    const bool found = show_collision_function() != nullptr;
    if (!found) {
        diagnostic("ShowCollision: native not found");
    }
    return found;
}

void draw_collision_edges(const physxext::Vec3& center, float radius, float seconds) {
    auto* fn = show_collision_function();
    if (!fn) {
        return;
    }
    RED4ext::Vector4 centerArg{center.x, center.y, center.z, 0.0f};
    float radiusArg = radius;
    bool overlay = false;
    RED4ext::CName channel("blood_collision");

    RED4ext::StackArgs_t args;
    args.emplace_back(nullptr, &centerArg);
    args.emplace_back(nullptr, &radiusArg);
    args.emplace_back(nullptr, &seconds);
    args.emplace_back(nullptr, &overlay);
    args.emplace_back(nullptr, &channel);
    const bool ok = RED4ext::ExecuteGlobalFunction(
        RED4ext::CName(kShowCollision), nullptr, nullptr, args);
    if (!ok) {
        diagnostic("ShowCollision: execute FAILED");
    } else {
        diagnostic("ShowCollision: executed");
    }
}

} // namespace cp2077_blood
