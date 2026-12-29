# OpenHV Classic

OpenHV Classic is a GPLv3 port of [OpenHV](https://github.com/OpenHV/OpenHV) to Classic Mac OS System 7 and later, for 68020+ Macintosh and PowerPC. Milestone 1 is a first playable skirmish view: an 8-bit map, scrolling, selection, and movement. Milestone 2 adds harvesting, power, and the build queues.

The game runs in 256 colours (8 bits per pixel) at 640×480. On a 640×480 display the menu bar is 20 pixels, so the window is a plain window tucked under the menu bar and the bottom of the frame is clipped only when the screen is too short to show all 480 rows. Pixels are not scaled. Arrow keys, the mouse, and the Orders menu behave the same on either window.

## Milestone 1

- OpenHV terrain, buildings, and units in the upstream 256-colour palette, with Yuruki Industries in blue and Synapol Corporation in red.
- 640×480 view: status strip, tactical map, sidebar, and minimap.
- Scrolling, click and drag selection, click-to-move orders, and A* movement with 8 facings.
- Retro68 builds for 68k and PowerPC (`dist/OpenHV-68k` and `dist/OpenHV-PPC`).

### Controls

| Input | Action |
| --- | --- |
| Arrow keys or W A S D | Scroll the map |
| Click and drag | Select units |
| Click | Move the selection |
| Minimap | Scroll the view |
| 1 | Select all |
| Tab | Cycle the selection |
| G | Move to the crossroads |
| H | Centre on your base |
| E | Centre on the enemy |
| Q | Quit |

The Orders menu and File → Quit issue the same commands. Command-Q quits as well.

## Milestone 2

- A hauler for the Yuruki miner loads gold, and iron once the gold is gone, and drops it at the base. Credits rise by the load.
- Power starts at 240 produced / 120 used (base and generator produce, the factory consumes). Extra generators add 120. Turrets add 20 of use. When use exceeds production, queues advance on even ticks only.
- BLDG, DEF, VEH, and INF queues deduct the cost up front and show a progress bar. A finished building must sit on free ground within 14 cells of a friendly building. A finished unit walks out of the factory.

| Key | Action |
| --- | --- |
| Z | Queue a generator (300) |
| F | Queue a factory (1000) |
| T | Queue a turret (1000) |
| V | Queue an MBT (1700) |
| I | Queue a rifle (200) |
| P | Place the finished building on the nearest valid pad by the base |

Z, F, T, V, I, and P do not replace 1, Tab, G, H, E, Q, the arrows, or WASD.

The right side of the status strip shows one sample a second: `F` frame calls, `C` CopyBits calls, `P` pixels copied, `D` draw ticks, `B` CopyBits ticks, `W` event-wait ticks, then the offscreen and window depths. `8=8` means both are 8-bit and the colour-table seeds match. `8!8` means CopyBits is still matching colours. The FPS number counts frames actually copied, not sim ticks.

## Build

Builds use [Retro68](https://github.com/autc04/Retro68) installed at `/Users/tycho/opt/Retro68-build/toolchain`. From this directory:

```sh
make all
make test
```

`make all` regenerates the asset tables, runs the host tests, and produces both Mac applications:

- `dist/OpenHV-68k.bin` and `dist/OpenHV-68k.dsk`
- `dist/OpenHV-PPC.bin` and `dist/OpenHV-PPC.dsk`

`make test` runs the host tests only. `make 68k` and `make ppc` build one architecture. Override the toolchain with `make RETRO68=/path/to/toolchain all`.

The 68k disk image is the System 7.5.5 target (Macintosh IIx, Color QuickDraw, 256 colours). The PowerPC image targets Classic Mac OS 7.5 through 9.2.2.

## Licences and credits

The code is GPLv3. See `COPYING` and `CREDITS`. This port is not part of nilLib: no GPL source from this tree is copied into nilLib, and nilLib is not linked here.

Assets keep the upstream licence of each file. Those licences are CC BY 3.0 US, CC BY-SA 4.0, CC0, and public domain, listed per file in `ASSET_LICENSES.md`. CC BY-SA assets stay under CC BY-SA 4.0.
