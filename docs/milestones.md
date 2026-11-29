# CP2077 PhysX Extender / Framework Helper — Progress

## Project goal

Native RED4ext plugin that exposes the game's own PhysX 3.4 to other plugins (C++ SDK) and to redscript. Visual blood/smoke/glass are consumers of the framework, not the whole project.

## Standing constraints

- **All project code is data-oriented / procedural (ECS-style)**: POD components in arrays, free-function systems, no classes with methods or virtual interfaces. Function pointers into game/PhysX APIs are fine.
- Extend the game's PhysX 3 in place via captured vtables. No DLL replacement, no PhysX 5 for core.
- Side-by-side PhysX 5 allowed only for later Flow/Blast subsystems.
- Both a versioned C++ SDK (`GetPhysXExtApi()`) and redscript native functions.
- No CET/Lua dependency in shipped mod. An optional CET diagnostic overlay is a separate later milestone.
- No GoreRunner assets in the repo; runtime-only effect paths for private testing.
- No vanilla assets for final visuals (Debug Draw / vanilla effects are diagnostics only).
- Final package must work under Proton on Linux.

---

## Stable baseline (verified 2026-11-28)

Config that quits cleanly:

```
EnablePhysXExt=1
EnableFluid=1
WoundDroplets=0
EnableJet=1
EnableDropletsDraw=1
EnableEffects=1
EffectMode=1
```

Verified: private PhysX scene + fluid created, recreated cleanly across multiple save/load session changes, `Running state exited` + `CP2077_Blood_PhysX unloaded`, no crash.

Key stability rules discovered:
- Clone the game's real `PxSceneDesc` captured in `createScene`; never hand-build it.
- Keep hooks installed but pass-through; pin our DLL; never restore hooks from update.
- Never call PhysX release during load/quit teardown — drop references only.
- Reset blood handles on player/session change without `Kill()`.
- Blocking `fetchResults(true)` before each simulate; no SEH around simulate/fetchResults.

---

## Completed milestones

### 0 — PhysX discovery probe (DONE)

- `PxGetPhysics` export used instead of hooking.
- Verified 41-slot PxPhysics vtable and mapped all slots from PhysX 3.4 headers + disassembly.
- `PxPhysics::getScenes()` returns 0 in this build; scene acquisition moved to hooks.

### 1 — Framework core (DONE)

- Chained hooks on `createScene` / `createRigidDynamic` / `createRigidStatic` capture the game's `PxScene*` via `PxActor::getScene`.
- Verified in-game: createMaterial → createShape → createRigidDynamic → attachShape → addActor → velocity/impulse/mass → destroy, no crash.
- Key ABI findings: `PxShapeFlags` and `PxActorTypeFlags` are passed by invisible reference.
- Versioned export `GetPhysXExtApi()` present; DLL imports only KERNEL32/USER32.

### 2 — redscript API (DONE)

- Nine natives registered: `PhysXExtIsReady`, `CreateSphere`, `CreateBox`, `DestroyBody`, `SetPose`, `SetVelocity`, `ApplyImpulse`, `SetMass`, `SetCCD`.
- `physx_ext.reds` installed with matching declarations.
- Hit data now passed explicitly from redscript (`hitPosition`, `hitDirection`, `attackType`, `numAttackSpread`). This fixed the old fallback to enemy center; `NPCPuppet::OnHit`/`OnDeath` wrappers now `return wrappedMethod(evt)` (Bool preserved).

### 3a — Blood demo, stable parts (DONE)

- Directional entry/exit jets: thick ballistic droplets along bullet path, Debug Draw visualization, 24+16 droplets.
- Vanilla landing decals and death pools.
- All 16 bloodsim tests pass after conversion to procedural/ECS style.
- Confirmed visually: debug blood originates at the actual wound position, not enemy center.

---

## Known regressions / unstable features (DO NOT ENABLE)

### Wound streaming (`WoundDroplets>0`) — REGRESSION

- Entity-following version crashed on save/load.
- Captured-position version (no per-frame entity calls) also crashes on quit when enabled.
- Must stay disabled until redesigned. Next approach: attach a looping bleeding effect to the entity from redscript, or stream only while a safe game state is confirmed.

### Game-scene fluid (abandoned)

- Capability probe succeeded: `PxRegisterParticles` export present, `createParticleFluid` works, 73-slot vtable, read-data layout correct (`nbValid == range`, position/velocity buffers valid, `live=640` observed).
- Verified slot fixes: `lockParticleReadData()` is slot 20 (slot 21 needs a flags pointer); `releaseParticles()` is slot 23; `setParticleReadDataFlag` is slot 57.
- Crashed on quit/save-load because the actor lived in the game scene. Replaced by a private `PxScene` clone of the game descriptor; the private-scene version is stable.

### Private-scene fluid (DONE, stable)

- `PhysXPrivateScene.cpp` clones the game's `PxSceneDesc` captured in `CreateSceneDetour`, creates an independent scene, steps it with blocking `fetchResults(true)`, and recreates it on session change.
- Fluid actor lives in the private scene; cyan Debug Draw points confirmed visible.
- Verified stable across multiple save/loads and quit.

### PhysX hooks (`EnablePhysXExt=1`) — STABLE after fix

- Hooks remain installed but switch to pass-through after scene capture; our DLL is pinned; hooks are never restored from update, and restore on Unload only if the slot still equals our detour.

---

## Remaining milestones

### 4 — Blood visuals without Debug Draw

- Build a small custom `.effect` / particle archive with WolvenKit for thick streaks and jets, or find a safe game particle path.
- Replace Debug Draw dots with real particle rendering.

### 5 — Smoke

- PhysX 3 particle/fluid driven puff prototype with Debug Draw; muzzle and grenade origins.
- Then custom assets; Flow 2 volumetric remains a later, separate milestone.

### 6 — Glass shatter

- Blast / PhysX-based destruction with own chunk meshes, deferred.

### 7 — CET diagnostic overlay (optional)

- Separate CET Lua reads a status JSON written by the native plugin. Never a shipped dependency.

### 8 — Packaging

- Produce final zip and test on Linux/Proton. Keep old `CP2077_Blood_PhysX_no-gibs.zip` as fallback.
