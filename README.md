# Redscript Blood Port

An **isolated** reimplementation of GoreRunner-style blood behaviour for Cyberpunk 2077 2.5:
redscript wrappers on `NPCPuppet::OnHit` / `OnDeath` call a native RED4ext plugin. No CET/Lua,
no GoreRunner assets, and no crossover with a GoreRunner install.

## What is in this repo

- `mods/RedscriptBloodPort/` — a ready Amethyst mod folder:
  - `meta.ini` — Amethyst metadata (edit IDs if you publish it)
  - `r6/scripts/BloodPort/blood_bridge.reds` — hit/death hooks
  - `red4ext/plugins/CP2077_Blood_PhysX/` — native DLL + `blood.ini` (vanilla effect paths only)
- `source/` — C++ and redscript sources, CMake build files, blood simulation, tools
- `docs/` — milestone plan, original package notes, isolation and testing notes

## Install / A/B test in Amethyst (Linux or Windows)

1. Copy `mods/RedscriptBloodPort` into your Amethyst `mods` folder
   (Linux: `~/Games/Amethyst/Cyberpunk 2077/mods/`), or install the ready zip
   `dist/RedscriptBloodPort-0.1.0-mod.zip` (built locally, `dist/` is gitignored).
2. In Amethyst, **disable the original GoreRunner mod** and its `####GoreRunner.archive`
   when testing this port — otherwise its effect overrides can mask the difference.
3. Enable **Redscript Blood Port**. Requirements: RED4ext 1.31+, redscript 0.5.32+.
4. Toggle the two mods to compare. Performance captures can be made with
   `RedProfiler` (`red4ext/plugins/RedProfiler/captures/`).

## Isolation rules

- No GoreRunner code, meshes, textures, effects or archives are stored here.
- `blood.ini` uses only vanilla game effect paths. Nothing resolves through
  GoreRunner's `static_effects.csv` overrides.
- The DLL is named `CP2077_Blood_PhysX.dll` and the redscript file is unique to this mod.
- The original GoreRunner mod stays installed in Amethyst and is enabled only when you want it.

See `docs/ISOLATION.md` for details.

## Credits

- GoreRunner-style concept: GoreRunner (no files redistributed here).
- RED4ext.SDK: MIT (wopss/psiberx). Godot PhysX example research: MIT (uno1982/Wild Ox Studios).
- PhysX: BSD-3 (only referenced by the later fluid experiments, not by this port).
