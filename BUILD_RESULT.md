# OpenHV Classic build result

`make all` passed: 217 host tests, 68k and PowerPC Retro68 builds, outputs in `dist/`. Not pushed.

## Movement: root cause and fix

The old 68k step was numerically right. `HV_SPEED` is `2<<16` (131072), the actor fields sit where the 68000 code reads them, and the hypotenuse was a correct 64-bit Newton iteration. Two other things kept the nine Yuruki units pixel-identical for the whole Snow script (start, move1, moved, moved2, about 21 emulated seconds after G).

G ran nine A* searches inside the key handler, before the event loop could tick or present. The Mac target was built at `-O0`. Each search cleared about 11 KB of score grids and walked an unoptimized binary heap for up to 768 expansions. On a 16 MHz 68020 that stall outlasted the script, so move1, the 8 second wait, and the 10 second wait all happened before G returned and before any player unit had a path. The two Synapol MBTs already had paths from startup, which is why their orange minimap dots could drift while the squad did not.

The frame loop then threw sim time away. It ran at most 4 ticks per present, and if it was still more than 8 Mac ticks behind it set the next tick to "now". A full 640×480 redraw is much slower than 1/30 s on the IIx, so the sim crawled at about 4 times the frame rate. That is the ~13 world pixels of enemy drift (about 6 or 7 ticks) across the whole capture.

The fix:

- `issue_move` only stores the destination and sets `HV_ORDER_MOVE`. Each tick pathfinds at most 4 units, then steps them. G returns immediately. The status strip's `M` count is 9 as soon as the key is handled, and the first units step on the following ticks.
- A* stamps cells instead of clearing the score grids on every search.
- The step is 32-bit (`hv_hyp32` plus `muldiv32`). Speed is still 2 pixels per tick. The 68k `hv_world` object references `__divsi3` / `__mulsi3` only, not `__divdi3` / `__muldi3`.
- The sim is driven by `TickCount` at 30 Hz (one tick every 2 Mac ticks) and catches up owed ticks, up to 90 per pass. It discards debt only when more than about 10 seconds is still owed after that pass, and it keeps 3 seconds. Ordinary play does not drop time.
- The Mac target is compiled at `-O2`.

Host coverage: select-all then G orders all 9 units before any tick; by tick 40 each has moved more than 40 pixels; all 9 are within 3 tiles of the crossroads on a tick in the 80–180 band (the old host crossing was about 126).

## Speed

- A malloc'd terrain cache holds the tactical view. The camera rebuilds it. Otherwise a frame restores only the rectangles covered by units, selection marks, water phase changes, and a harvested cell, then redraws the sprites on top. The sidebar text is redrawn only when credits, power, selection, or a queue change. The minimap is redrawn only when a dot or the camera moves.
- The window is an 8-bit GWorld with the game CLUT. `CopyBits` is given the dirty rectangles after the GWorld colour-table seed is copied from the screen, so it copies indexes instead of matching colours. If the display is not already 8-bit, the app asks for 8-bit before opening the window.
- Fills are `memset`. Sprite and glyph loops write through pointers. There is no per-pixel call in those loops.
- The FPS number is how many `CopyBits` presents completed per 60 Mac ticks, not how many sim steps ran. The status strip also shows `T` (sim tick) and `M` (units with a move order).

## Window

`hv_ui_init` takes the desktop size under the menu bar. On a 640×480 screen that is 460 rows. The status strip is 20 and the tactical view stays 440, which is exactly 460, so the map is not scaled and nothing is clipped. The old window was 480 rows tall, and the menu bar cut the bottom 20 off. The 460-row window is a plain box placed directly under the menu bar (no title bar). Queue tabs are anchored to the bottom of the sidebar with a 4 pixel margin, and the host test checks that every tab sits inside the frame and that the bottom row is painted. A taller desktop keeps the 640×480 frame and, when the title bar fits, the drag bar and close box. Mouse hits use the same `hv_ui` rectangles the pixels use.

## M2

Done, with host tests:

- A hauler for the Yuruki MINER2 starts on the gold at (10, 30), loads 100 ore, and carries it to the base. Credits rise and the gold total falls. Cell ore is density 1–3 times 200 for gold and 100 for iron (SPEC.md). The hauler is not part of the 9-unit selection.
- Power is base +120, generator +120, factory −120, turret −20, miner 0. The match starts at 240 produced / 120 used. When use exceeds production, queues advance only on even ticks, so a build takes about twice as long. The sidebar shows the ratio and `LOW`.
- BLDG / DEF / VEH / INF queues. A click deducts the cost and shows progress. Buildings finish into placement mode: the footprint must be passable and within 14 cells (Chebyshev) of a friendly building. Units leave a passable cell beside the factory and get a short move order. Costs follow upstream OpenHV: generator 300, factory 1000, turret 1000, MBT 1700, buggy 800, AA tank 1000, rifle 200. Build time is cost/5 ticks at full power.

Not in this milestone: radar and module, a separate refinery actor (the base takes the ore), a tanker sprite (the hauler is drawn as a small truck), and the upstream MINER2 building's own large ore pool. Deposits use the SPEC.md per-cell amounts.

## Tests and dist

Host: `217 passed` (`make test`, `cc -std=c99 -Wall -Wextra -O2`).

68k and PowerPC both linked with `-O2`.

| file | bytes |
| --- | ---: |
| dist/OpenHV-68k.bin | 107520 |
| dist/OpenHV-68k.dsk | 819200 |
| dist/OpenHV-PPC.bin | 116736 |
| dist/OpenHV-PPC.dsk | 819200 |
