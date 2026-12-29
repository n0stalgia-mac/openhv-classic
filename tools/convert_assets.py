#!/usr/bin/env python3
"""Convert OpenHV sprites and colors.pal into Classic Mac 8-bit C data.

Reads each sprite's .yaml sidecar (Author, License, FrameSize, FrameAmount)
and writes:
  src/generated_assets.h
  assets/ASSET_MANIFEST.txt
  ASSET_LICENSES.md

OpenHV draws with colors.pal and treats palette index 255 as transparent
(see mods/hv/rules/world.yaml PaletteFromGimpOrJascFile TransparentIndex).
Classic Mac 8-bit hardware reserves index 0 as white and index 255 as black,
so converted pixels remap source 255 -> 0 (skip on blit) and source 0 -> 255
(black). Other indices stay aligned with colors.pal.

Player-colour pixels stay on the green ramp (indices 48..63). The game
remaps that ramp per faction at blit time.
"""

from __future__ import annotations

import os
import struct
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
REF = Path(os.environ.get("OPENHV_REF", "/tmp/ref-openhv"))
SPRITE_ROOT = REF / "mods" / "hv" / "bits" / "sprites"
PAL_PATH = REF / "mods" / "hv" / "bits" / "palettes" / "colors.pal"
OUT_H = ROOT / "src" / "generated_assets.h"
OUT_MANIFEST = ROOT / "assets" / "ASSET_MANIFEST.txt"
OUT_LIC = ROOT / "ASSET_LICENSES.md"

# frames are indices into the sheet described by the sprite yaml.
SPRITES = [
    ("grass", "terrain/grass.png", [0, 1, 2, 5]),
    ("dirt", "terrain/dirt.png", [0, 6]),
    ("sand", "terrain/sand.png", [0, 1]),
    # grasroad: 3 horizontal, 1 vertical, 5 crossing, 14 horizontal alt
    ("road", "terrain/grasroad.png", [3, 1, 5, 14]),
    ("cliff", "terrain/grasclif.png", [1, 3, 4]),
    ("rock", "terrain/rock1.png", [0]),
    ("rockb", "terrain/rock6.png", [0]),
    ("crater", "terrain/crater.png", [0, 2]),
    ("water", "terrain/water.png", [0]),
    ("water2", "terrain/grs2watr.png", [5]),
    ("gold", "gold.png", [0, 1, 2]),
    ("iron", "iron.png", [0, 1, 2]),
    ("base", "buildings/base.png", [0]),
    ("generator", "buildings/generator.png", [0]),
    ("factory", "buildings/factory.png", [0]),
    ("miner", "buildings/miner2.png", [0]),
    ("mbt", "vehicles/mbt.png", list(range(16))),
    ("buggy", "vehicles/buggy.png", list(range(16))),
    ("aatank", "vehicles/aatank.png", list(range(16))),
    ("rifleman", "infantry/rifleman.png", list(range(8))),
]


def load_png(path: Path):
    data = path.read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise SystemExit(f"{path} is not a PNG")
    pos = 8
    w = h = bit = color = inter = 0
    idat = b""
    while pos + 8 <= len(data):
        ln, typ = struct.unpack(">I4s", data[pos : pos + 8])
        chunk = data[pos + 8 : pos + 8 + ln]
        pos += 12 + ln
        if typ == b"IHDR":
            w, h, bit, color, _comp, _filt, inter = struct.unpack(">IIBBBBB", chunk)
        elif typ == b"IDAT":
            idat += chunk
        elif typ == b"IEND":
            break
    if bit != 8 or color != 3 or inter != 0:
        raise SystemExit(
            f"{path} must be non-interlaced 8-bit indexed PNG "
            f"(got bit={bit} color={color} inter={inter})"
        )
    raw = zlib.decompress(idat)
    stride = w
    rows = []
    i = 0
    prev = bytearray(stride)
    for _y in range(h):
        if i >= len(raw):
            raise SystemExit(f"{path} truncated")
        filt = raw[i]
        i += 1
        row = bytearray(raw[i : i + stride])
        i += stride
        if filt == 0:
            pass
        elif filt == 1:
            for x in range(stride):
                left = row[x - 1] if x else 0
                row[x] = (row[x] + left) & 255
        elif filt == 2:
            for x in range(stride):
                row[x] = (row[x] + prev[x]) & 255
        elif filt == 3:
            for x in range(stride):
                left = row[x - 1] if x else 0
                row[x] = (row[x] + ((left + prev[x]) // 2)) & 255
        elif filt == 4:
            for x in range(stride):
                a = row[x - 1] if x else 0
                b = prev[x]
                c = prev[x - 1] if x else 0
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pr = a if pa <= pb and pa <= pc else (b if pb <= pc else c)
                row[x] = (row[x] + pr) & 255
        else:
            raise SystemExit(f"{path} bad filter {filt}")
        rows.append(row)
        prev = row
    return w, h, rows


def parse_yaml(path: Path):
    meta = {
        "Author": "",
        "License": "",
        "FrameSize": "",
        "FrameAmount": "",
        "Offset": "",
    }
    if not path.is_file():
        raise SystemExit(f"missing sprite metadata {path}")
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        s = line.strip()
        if not s or s.startswith("#"):
            continue
        for key in meta:
            prefix = key + ":"
            if s.startswith(prefix):
                meta[key] = s[len(prefix) :].strip()
    if not meta["License"] or not meta["FrameSize"] or not meta["FrameAmount"]:
        raise SystemExit(f"{path} is missing License, FrameSize, or FrameAmount")
    wh = meta["FrameSize"].replace(" ", "").split(",")
    if len(wh) != 2:
        raise SystemExit(f"{path} bad FrameSize {meta['FrameSize']}")
    fw, fh = int(wh[0]), int(wh[1])
    fa = int(meta["FrameAmount"])
    return meta, fw, fh, fa


def load_palette(path: Path):
    lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
    if not lines or lines[0].strip() != "JASC-PAL":
        raise SystemExit(f"{path} is not a JASC-PAL")
    count = int(lines[2].strip())
    colors = []
    for line in lines[3:]:
        if not line.strip():
            continue
        parts = line.split()
        if len(parts) < 3:
            raise SystemExit(f"bad palette row {line!r}")
        colors.append(tuple(int(p) for p in parts[:3]))
        if len(colors) == count:
            break
    if len(colors) != 256:
        raise SystemExit(f"expected 256 palette colours, got {len(colors)}")
    return colors


def mac_index(src: int) -> int:
    """Map an OpenHV palette index onto the Classic Mac 8-bit CLUT."""
    if src == 255:
        return 0
    if src == 0:
        return 255
    return src


def extract_frames(rows, img_w, img_h, fw, fh, frames):
    cols = img_w // fw
    if cols < 1 or img_h < fh:
        raise SystemExit(f"sheet {img_w}x{img_h} smaller than frame {fw}x{fh}")
    out = bytearray()
    for fr in frames:
        fx = (fr % cols) * fw
        fy = (fr // cols) * fh
        if fy + fh > img_h or fx + fw > img_w:
            raise SystemExit(f"frame {fr} outside sheet")
        for y in range(fh):
            row = rows[fy + y]
            for x in range(fw):
                out.append(mac_index(row[fx + x]))
    return bytes(out)


def c_array(name: str, data: bytes) -> str:
    lines = [f"static const uint8_t {name}[{len(data)}] = {{"]
    for i in range(0, len(data), 20):
        chunk = data[i : i + 20]
        lines.append("    " + ", ".join(f"0x{b:02x}" for b in chunk) + ",")
    lines.append("};")
    return "\n".join(lines)


def licence_url(lic: str) -> str:
    key = lic.strip()
    urls = {
        "CC-BY-3.0-US": "https://creativecommons.org/licenses/by/3.0/us/",
        "CC-BY-SA-4.0": "https://creativecommons.org/licenses/by-sa/4.0/",
        "CC0": "https://creativecommons.org/publicdomain/zero/1.0/",
        "CC0-1.0": "https://creativecommons.org/publicdomain/zero/1.0/",
    }
    return urls.get(key, "")


def main() -> None:
    if not PAL_PATH.is_file():
        raise SystemExit(f"missing palette {PAL_PATH}")
    pal = load_palette(PAL_PATH)
    mac_pal = [(0, 0, 0)] * 256
    mac_pal[0] = (255, 255, 255)  # white transparent key
    mac_pal[255] = (0, 0, 0)  # black
    for i in range(1, 255):
        mac_pal[i] = pal[i]

    records = []
    blobs = []
    for sid, rel, frames in SPRITES:
        png = SPRITE_ROOT / rel
        yml = png.with_suffix(".yaml")
        meta, fw, fh, fa = parse_yaml(yml)
        img_w, img_h, rows = load_png(png)
        for fr in frames:
            if fr < 0 or fr >= fa:
                raise SystemExit(f"{rel} frame {fr} outside FrameAmount {fa}")
        pix = extract_frames(rows, img_w, img_h, fw, fh, frames)
        records.append(
            {
                "id": sid,
                "rel": rel.replace("\\", "/"),
                "meta": meta,
                "fw": fw,
                "fh": fh,
                "fa": fa,
                "frames": frames,
                "pix": pix,
            }
        )
        blobs.append(pix)

    # Merge rock + rockb and water + water2 into the anims the game expects.
    by_id = {r["id"]: r for r in records}

    def cat(a, b):
        if a["fw"] != b["fw"] or a["fh"] != b["fh"]:
            raise SystemExit(f"cannot merge {a['id']} and {b['id']}")
        return a["pix"] + b["pix"], a["fw"], a["fh"], len(a["frames"]) + len(b["frames"])

    rock_pix, rock_w, rock_h, rock_n = cat(by_id["rock"], by_id["rockb"])
    water_pix, water_w, water_h, water_n = cat(by_id["water"], by_id["water2"])

    anims = [
        ("grass", by_id["grass"]["pix"], by_id["grass"]["fw"], by_id["grass"]["fh"], len(by_id["grass"]["frames"])),
        ("dirt", by_id["dirt"]["pix"], by_id["dirt"]["fw"], by_id["dirt"]["fh"], len(by_id["dirt"]["frames"])),
        ("sand", by_id["sand"]["pix"], by_id["sand"]["fw"], by_id["sand"]["fh"], len(by_id["sand"]["frames"])),
        ("road", by_id["road"]["pix"], by_id["road"]["fw"], by_id["road"]["fh"], len(by_id["road"]["frames"])),
        ("cliff", by_id["cliff"]["pix"], by_id["cliff"]["fw"], by_id["cliff"]["fh"], len(by_id["cliff"]["frames"])),
        ("rock", rock_pix, rock_w, rock_h, rock_n),
        ("crater", by_id["crater"]["pix"], by_id["crater"]["fw"], by_id["crater"]["fh"], len(by_id["crater"]["frames"])),
        ("water", water_pix, water_w, water_h, water_n),
        ("gold", by_id["gold"]["pix"], by_id["gold"]["fw"], by_id["gold"]["fh"], len(by_id["gold"]["frames"])),
        ("iron", by_id["iron"]["pix"], by_id["iron"]["fw"], by_id["iron"]["fh"], len(by_id["iron"]["frames"])),
        ("base", by_id["base"]["pix"], by_id["base"]["fw"], by_id["base"]["fh"], len(by_id["base"]["frames"])),
        ("generator", by_id["generator"]["pix"], by_id["generator"]["fw"], by_id["generator"]["fh"], len(by_id["generator"]["frames"])),
        ("factory", by_id["factory"]["pix"], by_id["factory"]["fw"], by_id["factory"]["fh"], len(by_id["factory"]["frames"])),
        ("miner", by_id["miner"]["pix"], by_id["miner"]["fw"], by_id["miner"]["fh"], len(by_id["miner"]["frames"])),
        ("mbt", by_id["mbt"]["pix"], by_id["mbt"]["fw"], by_id["mbt"]["fh"], len(by_id["mbt"]["frames"])),
        ("buggy", by_id["buggy"]["pix"], by_id["buggy"]["fw"], by_id["buggy"]["fh"], len(by_id["buggy"]["frames"])),
        ("aatank", by_id["aatank"]["pix"], by_id["aatank"]["fw"], by_id["aatank"]["fh"], len(by_id["aatank"]["frames"])),
        ("rifle", by_id["rifleman"]["pix"], by_id["rifleman"]["fw"], by_id["rifleman"]["fh"], len(by_id["rifleman"]["frames"])),
    ]

    pal_bytes = bytearray()
    for r, g, b in mac_pal:
        pal_bytes += bytes((r, g, b))

    parts = []
    parts.append(
        "/* Generated by tools/convert_assets.py — do not edit.\n"
        "   OpenHV Classic, GPLv3. Sprite bytes are converted upstream art;\n"
        "   each source file's Author and License are in ASSET_LICENSES.md\n"
        "   and assets/ASSET_MANIFEST.txt. Index 0 is the transparent key.\n"
        "   Index 255 is black. Indices 48..63 are the player-colour ramp. */\n"
        "#ifndef GENERATED_ASSETS_H\n"
        "#define GENERATED_ASSETS_H\n"
        "\n"
        "#include <stdint.h>\n"
        "\n"
        "typedef struct HVAnim {\n"
        "    const uint8_t *pix;\n"
        "    short w, h, frames;\n"
        "} HVAnim;\n"
    )
    parts.append(c_array("hv_pal_rgb", bytes(pal_bytes)))
    parts.append("")
    for name, pix, fw, fh, n in anims:
        parts.append(c_array(f"hv_px_{name}", pix))
        parts.append(
            f"static const HVAnim hv_anim_{name} = "
            f"{{ hv_px_{name}, {fw}, {fh}, {n} }};\n"
        )
    parts.append("#endif /* GENERATED_ASSETS_H */\n")
    OUT_H.parent.mkdir(parents=True, exist_ok=True)
    OUT_H.write_text("\n".join(parts), encoding="utf-8")

    man = []
    man.append("OpenHV Classic asset manifest")
    man.append("Generated by tools/convert_assets.py")
    man.append(f"Upstream: {REF}")
    man.append("")
    man.append("PALETTE")
    man.append(f"file: mods/hv/bits/palettes/colors.pal")
    man.append("format: JASC-PAL 256")
    man.append("source_index_0: RGB from first entry (extra 4th field ignored)")
    man.append("source_transparent_index: 255 (OpenHV PaletteFromGimpOrJascFile)")
    man.append("mac_index_0: 255,255,255 white, transparent key (skipped by the blitter)")
    man.append("mac_index_255: 0,0,0 black (source index 0)")
    man.append("mac_index_1_to_254: colors.pal indices 1..254 unchanged")
    man.append("player_ramp: 63,62,61,60,59,58,57,56,55,54,53,52,51,50,49,48")
    man.append("player_ramp_note: PlayerColorPalette@GreenRemap in mods/hv/rules/world.yaml")
    man.append("faction_yi: blue/cyan ramp applied at blit (does not replace terrain greens)")
    man.append("faction_sc: red/orange ramp applied at blit")
    man.append("")
    for rec in records:
        meta = rec["meta"]
        man.append("SPRITE")
        man.append(f"id: {rec['id']}")
        man.append(f"file: mods/hv/bits/sprites/{rec['rel']}")
        man.append(f"yaml: mods/hv/bits/sprites/{Path(rec['rel']).with_suffix('.yaml').as_posix()}")
        man.append(f"Author: {meta['Author']}")
        man.append(f"License: {meta['License']}")
        man.append(f"FrameSize: {meta['FrameSize']}")
        man.append(f"FrameAmount: {meta['FrameAmount']}")
        man.append(f"Offset: {meta['Offset']}")
        man.append("frames_used: " + ",".join(str(f) for f in rec["frames"]))
        man.append(f"converted_pixels: {rec['fw']}x{rec['fh']} x {len(rec['frames'])}")
        man.append("")
    OUT_MANIFEST.parent.mkdir(parents=True, exist_ok=True)
    OUT_MANIFEST.write_text("\n".join(man) + "\n", encoding="utf-8")

    counts = {}
    for rec in records:
        lic = rec["meta"]["License"]
        counts[lic] = counts.get(lic, 0) + 1

    md = []
    md.append("# OpenHV Classic asset licences")
    md.append("")
    md.append("Sprites converted into this port are taken from upstream OpenHV")
    md.append("`mods/hv/bits/sprites/`. Each file keeps the **Author** and **License**")
    md.append("written in its `.yaml` sidecar. Those strings are copied below exactly.")
    md.append("`assets/ASSET_MANIFEST.txt` is the same record in a line-oriented form")
    md.append("and is regenerated by `tools/convert_assets.py` together with this file.")
    md.append("")
    md.append("The palette `mods/hv/bits/palettes/colors.pal` is the shared JASC-PAL")
    md.append("(256 colours) named by `PaletteFromGimpOrJascFile` in")
    md.append("`mods/hv/rules/world.yaml`. TransparentIndex there is **255**.")
    md.append("This port stores that index as Mac colour 0 (white key, not drawn)")
    md.append("and stores source index 0 (black) as Mac colour 255.")
    md.append("")
    md.append("## Licence counts (converted sprites)")
    md.append("")
    for lic in sorted(counts):
        url = licence_url(lic)
        extra = f" — {url}" if url else ""
        md.append(f"- `{lic}`: {counts[lic]} sprite sheet(s){extra}")
    md.append("")
    md.append("## Sprites")
    md.append("")
    md.append("| Id | File | Author | License | FrameSize | FrameAmount | Frames used |")
    md.append("| --- | --- | --- | --- | --- | --- | --- |")
    for rec in records:
        meta = rec["meta"]
        frames = ",".join(str(f) for f in rec["frames"])
        author = meta["Author"].replace("|", "/")
        md.append(
            f"| `{rec['id']}` | `mods/hv/bits/sprites/{rec['rel']}` | {author} | "
            f"`{meta['License']}` | {meta['FrameSize']} | {meta['FrameAmount']} | {frames} |"
        )
    md.append("")
    md.append("## Per-sprite detail")
    md.append("")
    for rec in records:
        meta = rec["meta"]
        url = licence_url(meta["License"])
        md.append(f"### `{rec['id']}`")
        md.append("")
        md.append(f"- File: `mods/hv/bits/sprites/{rec['rel']}`")
        md.append(f"- Yaml: `mods/hv/bits/sprites/{Path(rec['rel']).with_suffix('.yaml').as_posix()}`")
        md.append(f"- Author: {meta['Author']}")
        md.append(f"- License: `{meta['License']}`" + (f" ({url})" if url else ""))
        md.append(f"- FrameSize: {meta['FrameSize']}")
        md.append(f"- FrameAmount: {meta['FrameAmount']}")
        md.append(f"- Offset: {meta['Offset'] or '0,0'}")
        md.append("- Frames used: " + ", ".join(str(f) for f in rec["frames"]))
        md.append("")
    md.append("## Faction colour")
    md.append("")
    md.append("Units and buildings are drawn with `RenderSprites.PlayerPalette: green`.")
    md.append("That palette is `PlayerColorPalette@GreenRemap`, whose `RemapIndex` is")
    md.append("`63, 62, 61, 60, 59, 58, 57, 56, 55, 54, 53, 52, 51, 50, 49, 48`.")
    md.append("Yuruki Industries (player) remaps that ramp onto the blue entries")
    md.append("already in `colors.pal`. Synapol Corporation remaps it onto the")
    md.append("red/orange entries. Terrain keeps the original greens.")
    md.append("")
    OUT_LIC.write_text("\n".join(md), encoding="utf-8")
    total = sum(len(r["pix"]) for r in records)
    print(f"wrote {OUT_H} ({total} sprite bytes, {len(records)} sheets)")
    print(f"wrote {OUT_MANIFEST}")
    print(f"wrote {OUT_LIC}")
    for lic, n in sorted(counts.items()):
        print(f"  {lic}: {n}")


if __name__ == "__main__":
    main()
