CP2077 Blood - native redscript/C++ build, no PhysX, no CET (game 2.5)
=======================================================================

This is the GoreRunner-style blood behavior reimplemented with native hooks:
redscript wrappers call C++ functions; droplets use a custom ballistic
integrator and the game's own collision queries. There is NO PhysX dependency,
NO gib simulation, NO Debug Draw dependency, and NO CET/Lua.

Install (Windows, or Linux via Steam Proton with the Windows game files):
1. Install RED4ext 1.31.1+ and redscript 0.5.32+.
2. Copy the "red4ext" folder from this zip into the Cyberpunk 2077 game root
   (the folder with bin, archive and r6), merging folders.
3. Optional: install AABLUD (Visceral Blood) into archive/pc/mod for the gory
   puddle visuals. Without it, vanilla blood puddle effects are used.
4. Optional: install GoreRunner's archive if you want his effect overrides for
   private testing. No files from his mod are included in this package.
5. Start the game and load a save. Plugin log: red4ext/logs/cp2077_blood_physx-*.log

What it does:
- NPCPuppet::OnHit -> native BloodOnHit(entity, evt) -> 64 ballistic droplets
  from the real hit position, in the hit direction.
- Droplets collide with Night City geometry via SyncRaycastByCollisionGroup.
- One blood decal per burst at an actual landing, oriented to the surface.
- NPCPuppet::OnDeath -> native BloodOnDeath -> persistent blood pool/splat at
  the corpse's ground point, with lifetime and cap.
- Per-target cooldown and range culling keep shotgun blasts bounded.

Tuning: edit red4ext/plugins/CP2077_Blood_PhysX/blood.ini and restart.
Only these settings matter: EnableScriptHook, EnableWorld, EnableEffects,
EffectMode, DecalCap, HitCooldownMs, MaxHitRange, DeathPool*, EffectPath,
DeathPoolPath, DeathWallPath.

The DLL is a Windows x64 binary, like any other CP2077 mod. Under Proton it
runs as a Windows DLL; RED4ext must work in your Proton setup.

No GoreRunner code, meshes, textures or effects are redistributed here.
