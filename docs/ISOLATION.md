# Isolation & performance testing

## Why this exists

The original GoreRunner mod is installed via Amethyst on Linux (CET Lua + settings reds).
This repo contains a **port** of the blood behaviour to redscript + a native RED4ext plugin.
To measure the port's performance honestly, the two must not run together:

- GoreRunner's `####GoreRunner.archive` overrides vanilla blood effects at runtime.
- The port's `blood.ini` points at **vanilla** effect paths only. If GoreRunner's archive is
  enabled, those same paths may resolve to GoreRunner's effects, masking the comparison.

## A/B procedure

1. Amethyst: enable **Redscript Blood Port**, disable **GoreRunner** (and its archive).
   Play the same encounter, capture with RedProfiler (`mods.csv`, `cet_mods.csv`,
   `cet_functions.csv`, `spikes.csv`).
2. Amethyst: disable the port, enable **GoreRunner**. Same encounter, second capture.
3. Compare spikes/frame time and function costs. The port should show no CET Lua frames at all.

## What is NOT in this repo

- No GoreRunner `.lua`, `.effect`, `.particle`, `.archive`, meshes or textures.
- No effect paths that depend on `static_effects.csv` merges from GoreRunner.
- No CET dependency. The port needs only RED4ext + redscript (Codeware not required).

## Known runtime knobs (`blood.ini`)

`EnableScriptHook=1`, `EnableWorld=1`, `EnableEffects=1`, `WoundDroplets=0`,
`EnableJet=1`, `EnableDropletsDraw=0`, `EnableFluid=0`, `EnablePhysXExt=0`.
The PhysX/Godot fluid work is deliberately off in this mod package.
