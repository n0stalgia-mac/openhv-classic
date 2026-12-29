# OpenHV Classic build result

`make all` passed: 365 host tests, 68k and PowerPC Retro68 builds at `-O2`, outputs in `dist/`. Not pushed. The Macintosh IIx was not run in this pass. The FPS number on the status strip is still presents that called `CopyBits`, not sim ticks.

## Speed: why cf13485 showed 0–2 FPS

The sim was already fine. T advanced about 30 ticks per emulated second, which is one tick every 2 Mac ticks. A present that takes half a second is 0–2 FPS. The 68k render object is built with `-O2`. `blit_span` is inlined (no per-pixel call). `fill_rect` multiplies the row address once, then adds the pitch and calls `memset` once per row. That was not the frame cost.

What the frame did while anything moved, including the two Synapol tanks that path from startup:

- The minimap hash included every actor position, so every present rebuilt all 48×48 cells: a `fill_rect` per cell, two map lookups, then a `CopyBits` of the 144×144 map (20,736 pixels).
- The status hash included `w->tick`, so the whole 640×20 strip was repainted and copied every present.
- Any dirty view rectangle redrew every actor, clipped only to the whole view, and each unit draws two sprite layers.
- The dirty list held 24 rectangles and, on overflow, folded them into one. A spread squad plus the status strip became one near-fullscreen `CopyBits`.
- `LockPixels` / `UnlockPixels` ran on the ~300 KB GWorld every frame, so the Memory Manager was free to move it.
- The GWorld colour-table seed was taken from the device. `CopyBits` colour-matches when the seed or the depth differs, even if both pixmaps are 8-bit. The destination is the window pixmap.
- A running queue stored `progress` in the sidebar hash, so the whole sidebar was redrawn every sim tick.
- The event loop slept up to 4 Mac ticks even when a frame was already due.

Water is not what the Snow script measured. The lake is at (40, 30), off the camera that starts on the Yuruki base. A phase change there does not touch the view.

## Speed: what changed

- The minimap terrain is cached. A frame restores only the dots that moved, plus one ore cell when a load is taken, plus the camera rectangle when the view scrolls. Dots are 2×2. Buildings stay put.
- The status strip has fixed digit columns. A tick repaints five glyphs (30×7). Credits, power, selection, move count, and FPS have their own columns. The Mac shell adds one sample a second on the right: `F` `hv_frame` calls, `C` `CopyBits` calls, `P` pixels copied, `D` draw ticks, `B` `CopyBits` ticks, `W` ticks inside `WaitNextEvent`, then the depths. `8=8` means both pixmaps are 8-bit and the GWorld seed was copied from the window. `8!8` means `CopyBits` is still matching colours.
- Actors are redrawn only when their box overlaps a dirty rectangle, sprites first and selection bars after, in painter order. The box includes the sprite, the selection corners, and the HP bar. The clip is a scissor. Positions stay in view space.
- Dirty rectangles merge only inside the same panel (status, view, minimap, sidebar), capped at 2 / 4 / 3 / 2. The present list holds 32. A single union of those panels would be most of the window, so that was not done.
- Visible water is one rectangle, not one per tile. On the base camera that rectangle is empty.
- The camera shift uses `memmove` on the terrain cache and paints only the exposed strips.
- The GWorld is locked once and unlocked on quit. Each present copies the window pixmap's `ctSeed` onto the GWorld and records both depths.
- Queue progress paints the 2-pixel bar. The rest of the sidebar waits for credits, power, the queue contents, or placement.
- The loop sleeps only until the next sim tick, and at most 2 Mac ticks. When a frame is due it skips `WaitNextEvent` unless an event is waiting or 8 ticks have passed since the last yield.

Host measurement on the 460-row layout, select-all then G, 40 frames of 2 ticks, compared with a full `hv_render` (the view is 480×440 = 211,200 pixels, the minimap 144×144 = 20,736):

| | mean pixels | max pixels |
| --- | ---: | ---: |
| tactical view | 11,252 | 13,842 |
| status strip | 226 | |
| minimap | 2,676 | |
| lake camera, view | | 13,029 |

Every one of those frames matched a full paint, including the progress bar and the diagnostic text. A phase change on the base camera stayed at the view maximum above. It did not fill the view.

## Movement and window

Kept from cf13485. G stores destinations and returns. Each tick pathfinds at most 4 units, then steps them at 2 pixels per tick with 32-bit arithmetic. The sim is `TickCount` at 30 Hz and catches up owed ticks. On a 640×480 desktop the window is a plain 640×460 box under the menu bar, so the 20-pixel status strip and the 440-pixel view both fit and the queue tabs stay on screen.

## M2

Harvesting, power, queues, placement, and the factory exit were already in the sim. This pass adds keyboard hooks so a headless script can run them without the mouse, and a host test that the hauler banks iron after the gold is gone.

- Gold, then iron. The hauler loads 100 ore and adds it to credits at the base. Cell ore is density 1–3 times 200 for gold and 100 for iron.
- Power starts at 240 / 120. A generator adds 120, a factory uses 120, a turret uses 20. Low power advances queues on even ticks only.
- Queues deduct the cost up front. Buildings place on free ground within 14 cells of a friendly building. Units walk out of the factory.

| Key | Action |
| --- | --- |
| Z | Queue a generator (300) |
| F | Queue a factory (1000) |
| T | Queue a turret (1000) |
| V | Queue an MBT (1700) |
| I | Queue a rifle (200) |
| P | Place the finished building on the nearest valid pad by the base |

1, Tab, G, H, E, Q, the arrows, and WASD are unchanged. Z then P is covered by a host test: credits fall by 300, the generator becomes ready, P places it, and power produced becomes 360.

Not in this milestone: radar, a separate refinery, a tanker sprite, and the upstream miner's own ore pool.

## Tests and dist

Host: `365 passed` (`make test`, `cc -std=c99 -Wall -Wextra -O2`). That includes the pixel match, the dirty-area budget, iron delivery within 2500 ticks, and the Z F T V I P keys.

68k and PowerPC both linked. `build-68k/CMakeFiles/OpenHV.dir/flags.make` has `C_FLAGS = -O2`.

| file | bytes |
| --- | ---: |
| dist/OpenHV-68k.bin | 120704 |
| dist/OpenHV-68k.dsk | 819200 |
| dist/OpenHV-PPC.bin | 133504 |
| dist/OpenHV-PPC.dsk | 819200 |
