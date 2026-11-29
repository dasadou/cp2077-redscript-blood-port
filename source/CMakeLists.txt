cmake_minimum_required(VERSION 3.20)

# CMP0091 lets MSVC_RUNTIME_LIBRARY work. Everything is built with the static
# CRT (/MT) so no CRT objects cross DLL boundaries.
cmake_policy(SET CMP0091 NEW)

project(cp2077_blood LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/W4 /permissive-)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX)
endif()

# ---------------------------------------------------------------------------
# Droplet simulation: data-oriented, no PhysX, no game, no OOP
# ---------------------------------------------------------------------------
add_library(bloodsim STATIC
    blood-sim/src/BloodSim.cpp
)
target_include_directories(bloodsim PUBLIC blood-sim/include)
set_target_properties(bloodsim PROPERTIES MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_executable(bloodsim_test blood-sim/tests/test_ballistics.cpp)
target_link_libraries(bloodsim_test PRIVATE bloodsim)
set_target_properties(bloodsim_test PROPERTIES MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# ---------------------------------------------------------------------------
# Cyberpunk 2077 RED4ext plugin - no PhysX SDK dependency
# ---------------------------------------------------------------------------
set(RED4EXT_SDK_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party/red4ext-sdk" CACHE PATH "Path to RED4ext.SDK")
option(ENABLE_PHYSX5 "Link the vendored PhysX 5 GPU SDK for the experimental GPU fluid" OFF)
set(PHYSX5_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party/physx/physx" CACHE PATH "Path to PhysX 5 SDK")

if(EXISTS "${RED4EXT_SDK_ROOT}/include/RED4ext/RED4ext.hpp")
    message(STATUS "RED4ext.SDK: ${RED4EXT_SDK_ROOT}/include")

    file(GLOB_RECURSE _red4ext_src "${RED4EXT_SDK_ROOT}/src/*.cpp")
    add_library(red4ext_sdk STATIC ${_red4ext_src})
    target_include_directories(red4ext_sdk PUBLIC
        "${RED4EXT_SDK_ROOT}/include"
        "${RED4EXT_SDK_ROOT}/vendor/D3D12MemAlloc"
    )
    target_compile_definitions(red4ext_sdk PUBLIC RED4EXT_STATIC_LIB PRIVATE WIN32_LEAN_AND_MEAN)
    set_target_properties(red4ext_sdk PROPERTIES
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

    add_library(cp2077_blood_plugin SHARED
        red4ext-plugin/src/Main.cpp
        red4ext-plugin/src/Config.cpp
        red4ext-plugin/src/GameApi.cpp
        red4ext-plugin/src/GameWorld.cpp
        red4ext-plugin/src/WorldAdapter.cpp
        red4ext-plugin/src/Effects.cpp
        red4ext-plugin/src/LandingEffects.cpp
        red4ext-plugin/src/BloodVisuals.cpp
        red4ext-plugin/src/CollisionDebug.cpp
        red4ext-plugin/src/PhysXDiscovery.cpp
        red4ext-plugin/src/PhysXExt.cpp
        red4ext-plugin/src/PhysXFluid.cpp
        red4ext-plugin/src/PhysX5Fluid.cpp
        red4ext-plugin/src/PhysXPrivateScene.cpp
    )
    target_include_directories(cp2077_blood_plugin PRIVATE
        "${RED4EXT_SDK_ROOT}/include"
        "red4ext-plugin/src"
    )
    target_link_libraries(cp2077_blood_plugin PRIVATE
        bloodsim
        red4ext_sdk
    )
    set_target_properties(cp2077_blood_plugin PROPERTIES
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
        OUTPUT_NAME "CP2077_Blood_PhysX"
    )
    if(ENABLE_PHYSX5)
        target_compile_definitions(cp2077_blood_plugin PRIVATE PX_PHYSX_STATIC_LIB PX_SUPPORT_GPU_PHYSX=1)
        target_include_directories(cp2077_blood_plugin PRIVATE "${PHYSX5_ROOT}/include")
        file(GLOB PHYSX5_LIBS "${PHYSX5_ROOT}/bin/win.x86_64.vc143.mt/release/*_static_64.lib")
        target_link_libraries(cp2077_blood_plugin PRIVATE ${PHYSX5_LIBS})
    endif()
else()
    message(STATUS "RED4ext.SDK not found at '${RED4EXT_SDK_ROOT}' - skipping cp2077_blood_plugin.")
endif()
