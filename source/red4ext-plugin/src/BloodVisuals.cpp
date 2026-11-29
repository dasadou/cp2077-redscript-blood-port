#include "BloodVisuals.h"

#include <RED4ext/RED4ext.hpp>
#include <RED4ext/RTTISystem.hpp>
#include <RED4ext/Scripting/Natives/Generated/Color.hpp>
#include <RED4ext/Scripting/Natives/Generated/Quaternion.hpp>
#include <RED4ext/Scripting/Natives/Generated/Vector3.hpp>
#include <RED4ext/Scripting/Natives/Generated/Vector4.hpp>
#include <RED4ext/Scripting/Natives/Generated/WorldTransform.hpp>
#include <RED4ext/Scripting/Utils.hpp>
#include <RED4ext/Containers/DynArray.hpp>

#include <cstdio>
#include <cstring>

namespace cp2077_blood {
namespace {

constexpr char kSolidSphere[] = "DebugDraw::SolidSphere;Vector4FloatColorFloatBoolCName";
constexpr char kChannel[] = "blood_droplets";

RED4ext::CBaseFunction* solid_sphere_function() {
    static auto* func = []() -> RED4ext::CBaseFunction* {
        auto* rtti = RED4ext::CRTTISystem::Get();
        return rtti ? rtti->GetFunction(RED4ext::CName(kSolidSphere)) : nullptr;
    }();
    return func;
}

} // namespace

void draw_droplets(const bloodsim::SimState* sim, int maxDroplets) {
    auto* func = solid_sphere_function();
    if (!func || !sim) {
        return;
    }
    int drawn = 0;
    for (const auto& particle : sim->active) {
        if (drawn >= maxDroplets) {
            break;
        }
        RED4ext::Vector4 center{particle.position.x, particle.position.y,
                                particle.position.z, 0.0f};
        float radius = particle.radius > 0.001f ? particle.radius : 0.004f;
        float seconds = 0.0f;                   // this frame only
        RED4ext::Color color{210, 20, 30, 255}; // blood red
        bool overlay = false;

        RED4ext::CName channel(kChannel);


        RED4ext::StackArgs_t args;
        args.emplace_back(nullptr, &center);
        args.emplace_back(nullptr, &radius);
        args.emplace_back(nullptr, &color);
        args.emplace_back(nullptr, &seconds);
        args.emplace_back(nullptr, &overlay);
        args.emplace_back(nullptr, &channel);

        RED4ext::ExecuteGlobalFunction(RED4ext::CName(kSolidSphere), nullptr, args);
        ++drawn;
    }
}

RED4ext::CBaseFunction* solid_box_function() {
    static auto* func = []() -> RED4ext::CBaseFunction* {
        auto* rtti = RED4ext::CRTTISystem::Get();
        if (!rtti) {
            return nullptr;
        }
        // Debug Draw exposes Box(min, max, color, seconds, overlay, channel[, thickness]).
        // Older builds used the "DebugDraw::Name;ParamTypes" full names; newer ones
        // register plain global names. Try both before falling back to spheres.
        static const char* candidates[] = {
            "DebugDraw::Box;Vector4Vector4ColorFloatBoolCName",
            "DebugDraw::Box;Vector4Vector4ColorFloatBoolCNameFloat",
            "DebugDraw::Box;WorldPositionWorldPositionColorFloatBoolCName",
            "DebugDraw_Box",
            "DebugDraw::SolidBox;Vector4Vector4ColorFloatBoolCName",
            "DebugDraw::SolidBox;Vector4Vector4ColorFloatBoolCNameFloat",
            "DebugDraw_SolidBox"
        };
        for (const char* name : candidates) {
            if (auto* fn = rtti->GetFunction(RED4ext::CName(name))) {
                return fn;
            }
        }
        // Diagnostic: list every registered global function containing "Box".
        RED4ext::DynArray<RED4ext::CBaseFunction*> globals;
        rtti->GetGlobalFunctions(globals);
        for (uint32_t i = 0; i < globals.Size(); ++i) {
            auto* fn = globals[i];
            const char* full = fn ? fn->fullName.ToString() : nullptr;
            if (full && std::strstr(full, "Box")) {
                FILE* file = nullptr;
                if (fopen_s(&file,
                            "C:\\Games\\Cyberpunk_2077\\red4ext\\logs\\debugdraw_names.log",
                            "a") == 0 && file) {
                    std::fprintf(file, "%s\n", full);
                    std::fclose(file);
                }
            }
        }
        return nullptr;
    }();
    return func;
}

void draw_boxes(const std::vector<physxext::Vec3>& positions, float halfExtent,
                int maxPoints, const std::vector<uint8_t>* bounceLevels, bool gpuTint) {
    auto* func = solid_box_function();
    if (!func) {
        // Fall back to spheres if this Debug Draw build has no box function.
        draw_points(positions, halfExtent, maxPoints);
        return;
    }
    int drawn = 0;
    for (const auto& position : positions) {
        if (drawn >= maxPoints) {
            break;
        }
        RED4ext::Vector4 minCorner{position.x - halfExtent, position.y - halfExtent,
                                   position.z - halfExtent, 0.0f};
        RED4ext::Vector4 maxCorner{position.x + halfExtent, position.y + halfExtent,
                                   position.z + halfExtent, 0.0f};
        // Debug colour codes contact history: cyan = no contact yet,
        // yellow = bounced once, red = bounced twice+, white = landing imminent.
        uint8_t level = bounceLevels && drawn < static_cast<int>(bounceLevels->size())
                      ? (*bounceLevels)[drawn] : 0;
        RED4ext::Color color =
            level == 0 ? RED4ext::Color{20, 200, 255, 255} :
            level == 1 ? RED4ext::Color{255, 230, 0, 255} :
            level == 2 ? RED4ext::Color{255, 90, 40, 255} :
                         RED4ext::Color{255, 255, 255, 255};
        float seconds = 0.0f;
        bool overlay = false;
        float thickness = 0.0f; // hairline; optional last param in newer builds
        RED4ext::CName channel(kChannel);

        if (gpuTint) { color = RED4ext::Color{255, 80, 255, 255}; }
        RED4ext::StackArgs_t args;
        args.emplace_back(nullptr, &minCorner);
        args.emplace_back(nullptr, &maxCorner);
        args.emplace_back(nullptr, &color);
        args.emplace_back(nullptr, &seconds);
        args.emplace_back(nullptr, &overlay);
        args.emplace_back(nullptr, &channel);
        if (func->params.Size() >= 7) {
            args.emplace_back(nullptr, &thickness);
        }
        RED4ext::ExecuteGlobalFunction(RED4ext::CName(func->fullName.ToString()), nullptr, args);
        ++drawn;
    }
}

void draw_points(const std::vector<physxext::Vec3>& positions, float radius, int maxPoints,
                bool overlay) {
    auto* func = solid_sphere_function();
    if (!func) {
        return;
    }
    int drawn = 0;
    for (const auto& position : positions) {
        if (drawn >= maxPoints) {
            break;
        }
        RED4ext::Vector4 center{position.x, position.y, position.z, 0.0f};
        float sphereRadius = radius > 0.001f ? radius : 0.01f;
        RED4ext::Color color{20, 200, 255, 255}; // cyan debug fluid points
        float seconds = 0.0f;
        // overlay comes from the caller parameter
        RED4ext::CName channel(kChannel);


        RED4ext::StackArgs_t args;
        args.emplace_back(nullptr, &center);
        args.emplace_back(nullptr, &sphereRadius);
        args.emplace_back(nullptr, &color);
        args.emplace_back(nullptr, &seconds);
        args.emplace_back(nullptr, &overlay);
        args.emplace_back(nullptr, &channel);

        RED4ext::ExecuteGlobalFunction(RED4ext::CName(kSolidSphere), nullptr, args);
        ++drawn;
    }
}

void draw_triangles(const std::vector<physxext::Vec3>& corners,
                    uint8_t r, uint8_t g, uint8_t b, uint8_t a, bool overlay) {
    if (corners.size() < 3) { return; }
    static RED4ext::CBaseFunction* fn = []() -> RED4ext::CBaseFunction* {
        auto* rtti = RED4ext::CRTTISystem::Get();
        if (!rtti) { return nullptr; }
        if (auto* f = rtti->GetFunction(
                RED4ext::CName("DebugDraw::Triangles;array<Vector4>ColorFloatBoolCNameFloat"))) {
            return f;
        }
        return rtti->GetFunction(RED4ext::CName("DebugDraw_Triangles"));
    }();
    if (!fn) { return; }

    RED4ext::DynArray<RED4ext::Vector4> points;
    points.Reserve(static_cast<uint32_t>(corners.size()));
    for (const auto& p : corners) {
        points.EmplaceBack(p.x, p.y, p.z, 0.0f);
    }
    RED4ext::Color color{r, g, b, a};
    float seconds = 0.0f;
    bool overlayArg = overlay;
    float thickness = 0.0f;
    RED4ext::CName channel(kChannel);

    RED4ext::StackArgs_t args;
    args.emplace_back(nullptr, &points);
    args.emplace_back(nullptr, &color);
    args.emplace_back(nullptr, &seconds);
    args.emplace_back(nullptr, &overlayArg);
    args.emplace_back(nullptr, &channel);
    args.emplace_back(nullptr, &thickness);
    RED4ext::ExecuteGlobalFunction(RED4ext::CName(fn->fullName.ToString()), nullptr, args);
}

} // namespace cp2077_blood
