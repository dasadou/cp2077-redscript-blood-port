# Status — CP2077 physics-driven blood

## What it does now

- A RED4ext plugin registers a `Running` game state and ticks every frame.
- A small redscript wrapper on `NPCPuppet::OnHit` calls the native `BloodOnHit(entity, evt)` function. No CET or other external scripting runtime is required.
- The native callback reads `hitPosition` and `hitDirection` from the real hit event, queues the hit, and returns immediately. All engine/PhysX work happens in `OnUpdate` outside the script callback.
- Each hit spawns 64 droplets in a cone around the hit direction. Droplets use a custom fixed-substep ballistic integrator (`bloodsim`) and collide with real Night City geometry through `gameSpatialQueriesSystem::SyncRaycastByCollisionGroup`.
- Landings produce vanilla blood decals. Mode 1 places one decal per burst at a real landing nearest the centroid; mode 2 spawns up to 16 per frame.
- Each hit also spawns PhysX 5 gibs (default 8 bodies, 10 cm, cap 64) into a local scene. Gibs collide with each other and with small static patch colliders placed at the raycast ground point. Contact points produce blood decals.

An `NPCPuppet::OnDeath` redscript hook queues deaths. On death, a downward raycast classifies the surface as floor or wall; a persistent blood-pool/splat effect is spawned at that point with a lifetime and cap, and an extra PhysX gore burst is spawned at the corpse. Debug Draw boxes are available but default off.
- Gib bodies are drawn each frame as oriented boxes through the Debug Draw mod on a `blood_gibs` channel (`GibDebugDraw=1`). This is a visualization aid; no custom rendering pass is used.
- PhysX is initialized in-game with worker threads disabled; `PxInitExtensions` is required for the simple-factory shapes to collide correctly.
- Per-target cooldown, range culling, a per-frame hit cap, and an effect-handle cap keep shotgun blasts and long fights bounded.

## Files

- `blood-sim/` — host-agnostic droplet simulator and offline tests (16/16 pass).
- `physx-smoke/` — offline PhysX validation executable; not installed in the game.
- `red4ext-plugin/src/Main.cpp` — plugin lifecycle, native hit entry point, queued hit processing, glue.
- `red4ext-plugin/src/Config.cpp/.h` — all `blood.ini` parsing.
- `red4ext-plugin/src/GameApi.cpp/.h` — RTTI call helpers.
- `red4ext-plugin/src/GameWorld.cpp/.h` — `IWorld` backed by game spatial queries.
- `red4ext-plugin/src/Effects.cpp/.h` — effect handle ownership, decal cap, `Kill`.
- `red4ext-plugin/src/LandingEffects.cpp/.h` — landing and gib-contact decal policies.
- `red4ext-plugin/src/GibSystem.cpp/.h` — PhysX scene, ground patches, bodies, fixed substeps, contacts, cleanup.
- `red4ext-plugin/src/DebugDrawVisuals.cpp/.h` — gib boxes drawn through Debug Draw.
- `red4ext-plugin/src/EntityVisual.cpp/.h` — experimental entity-based visuals (unused; kept as record).
- `red4ext-plugin/src/WorldAdapter.h` — Z-up flat-plane fallback world.
- `red4ext-plugin/blood_bridge.reds` — native declaration plus `NPCPuppet::OnHit` wrapper.
- `red4ext-plugin/blood.ini.example` — runtime toggles.
- `tools/build-physx.ps1`, `tools/get-physx.ps1` — PhysX 5.6.1 source build.
- `tools/build.ps1`, `build.bat` — build, test, install.

Build and install with `.\build.bat -Install`. Git HEAD tracks all source; downloaded tools and build outputs are ignored.

## Config (`blood.ini`)

- `EnableProbe` — one-shot RTTI dump.
- `EnablePhysX` / `PhysXThreads` — PhysX init and worker count.
- `EnableBurst` — periodic test burst at the player.
- `EnableScriptHook` — add `blood_bridge.reds` to script compilation.
- `EnableWorld` — game raycasts vs flat fallback plane.
- `EnableEffects`, `EffectMode`, `EffectPath`, `DecalCap` — decal behavior.
- `HitCooldownMs`, `MaxHitRange` — hit throttling.
- `GibsPerHit`, `GibSizeMillimeters`, `MaxGibs` — gib tuning.
- `GibVisualPath` — optional entity template for gib visuals; left empty (see visuals section).
- `GibDebugDraw` — draw each gib body as a Debug Draw box.
- `DeathPoolCount`, `DeathPoolCap`, `DeathPoolLifetime`, `DeathGibs`, `DeathPoolPath`, `DeathWallPath` — death gore behavior.

## Gib visuals: solved

Gib bodies are rendered each frame with `DebugDraw::OrientedBox` on the `blood_gibs` channel (`GibDebugDraw=1`). This was confirmed in-game: many boxes were visible, moving with the bodies, with no hitches.

Earlier approaches that did **not** work and were abandoned:

- Effect instances: `gameFxInstance::UpdateTransform` was called with correct data but the effects did not visibly follow.
- Static entities: `StaticEntitySystem::SpawnEntity` returns an `entEntityID`, not a handle; `StaticEntitySystem::GetEntity(id)` returned a null handle, so `entEntity::SetWorldTransform` was never reached. Entity spawning also caused a crash on exit.

`GibVisualPath` stays empty by default; the isolated `EntityVisual.cpp/.h` is kept only as a record of that attempt.

## Boundaries

- No GoreRunner code, meshes, textures, or effects are stored in this repo. His effect paths are used only at runtime for private testing.
- PhysX does not mirror Night City collision; gibs only use local patches from a raycast and collide with each other.
- No external scripting runtime and no custom rendering pass are used.

## Verified in-game

Clean startup/shutdown, damage-triggered droplets, real raycast landings, blood decals, gib bodies resting on patches, contact decals, no crash with visuals disabled. Log evidence lives in `red4ext\logs\cp2077_blood_physx-*.log`.
