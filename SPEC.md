# OpenHV Classic — System 7+ (68k & PowerPC) Port Specification

**Licence:** GNU General Public License v3.0 (GPLv3), matching upstream [OpenHV](https://github.com/OpenHV/OpenHV) and [OpenRA](https://www.openra.net).  
**Repository:** https://github.com/n0stalgia-mac/openhv-classic  
**Upstream Credits:** OpenHV (Matthias Mailänder, Paweł Dzierżanowski, and contributors), OpenRA team, and Daniel Cook (Hard Vacuum / Lost Garden sprites).

## 1. Licensing & Provenance
- **Source code:** GPLv3 (`COPYING` from upstream OpenHV). Translated/adapted from OpenHV/OpenRA C#, MiniYAML rules, and mission scripts into portable C99 + Classic Mac Toolbox.
- **Separation from commercial nilLib:** No GPLv3 code from this port is copied into `nilLib`, and proprietary `nilLib` modules are not linked into this repo. All engine helpers (blitter, tilemap, A* pathfinder, MiniYAML/data loader, sound) are self-contained GPLv3 C99 modules inside `src/`.
- **Assets (exact upstream licences preserved per subfolder & in `ASSET_LICENSES.md`):**
  - Sprites: 557 × CC-BY-3.0-US (Daniel Cook Hard Vacuum / Tyrian / Iron Plague), 283 × CC-BY-SA-4.0 (OpenHV team), 6 × CC0.
  - Rules, sequences, tileset (`PLANET`, 20×20 px), maps: CC-BY-SA-4.0 (OpenHV team). Mission previews: MIT (Deep-Fold / hmcGit).
  - Audio: CC-BY-3.0 (`cc-by-30`, `dzierzan`, `flamewh33l`, `graion`, `raxi88`), CC-BY-4.0 (`cc-by-40`, `timbeek` music), CC0 (`cc0`), Public Domain (`pd`, US Gov).
  - UI text: System 7 built-in bitmap fonts (Geneva / Chicago / Monaco).

## 2. Target Platforms & Display
- **Primary 68k target:** System 7.0+ on 68020+ with Color QuickDraw (tested on Macintosh IIx, System 7.5.5, 8 MB RAM, 640×480 256-colour MDC 8•24 in headless Snow).
- **PowerPC target:** Classic Mac OS 7.5–9.2.2 via Retro68 `powerpc-apple-macos` toolchain.
- **Palette:** Upstream `mods/hv/bits/palettes/colors.pal` (256-colour JASC-PAL) with faction colour remapping for **Yuruki Industries (`yi`)** and **Synapol Corporation (`sc`)**.
- **Tile size:** 20×20 pixels (upstream `tileset.yaml`), double-buffered into an 8-bit offscreen `GWorld` and blitted via `CopyBits`.

## 3. Architecture (NilObject-Style Independent Components)
All game state is structured as a clean hierarchy of independent components that each load and own only their own data:
- `world/map` — 20×20 terrain grid, passability, resource deposits (`gold` = 200, `iron` = 100, density 1–3).
- `world/players` — Yuruki Industries (`yi`) & Synapol Corporation (`sc`), cash (default 7500), power produced/consumed.
- `world/actors` — Buildings (`BASE`, `GENERATOR`, `FACTORY`, `MINER2`, `TURRET`, `RADAR`) and Units (`MBT`, `BUGGY`, `AATANK`, `APC`, infantry) with 8-direction facings, HP, orders, and A* path state.
- `ui/viewport` — 640×480 layout: 480×440 tactical map viewport + 160×440 Classic sidebar (minimap, credits/power, selection card, build queue tabs) + 640×20 top status strip.
- `sys/mac` — Event loop (`WaitNextEvent`), Color QuickDraw `GWorld`, `PaletteManager`/`CTabHandle`, single-button Mac mouse + keyboard controls, `SndPlay` audio (M4).

## 4. Milestones
- **M1 (First Playable — Map, Scrolling, Selection & A* Movement):** Real OpenHV `colors.pal` + converted 8-bit terrain, building, and unit sprites; 640×480 256-colour GWorld renderer; arrow/WASD/minimap scrolling; click & marquee-box selection; A* pathfinding & 8-facing smooth movement; 68k + PPC Retro68 builds; verified in headless Snow System 7.5.5 with proof screenshot.
- **M2 (Economy, Harvesting & Base Building):** Underground `gold`/`iron` mining via `MINER2`, power grid (`GENERATOR`), Classic production queues (Building / Defense / Vehicle / Infantry tabs) with placement validity & build progress.
- **M3 (Combat, Fog/Shroud & AI Skirmish):** Weapons/projectiles/explosions from OpenHV `weapons/*.yaml`, HP/damage/destruction, shroud/fog of war, and basic skirmish AI opponent.
- **M4 (Audio, Missions & Polish):** 8-bit Mac `snd ` conversion of CC/PD SFX, title/skirmish setup dialog, save/load, and PPC Mac OS 9 verification.
