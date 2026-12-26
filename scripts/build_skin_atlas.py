"""Generate procedural medieval textures into the DX9 A8R8G8B8 UI skin atlas headers."""

from __future__ import annotations

import math
from pathlib import Path
from typing import NamedTuple

import atlas_common
from atlas_common import _append_dds_hex_array, _make_dds_a8r8g8b8_header

SKIN_ATLAS_WIDTH = 512
SKIN_ATLAS_HEIGHT = 256
SKIN_PAD_PX = 2


class SkinRegionSpec(NamedTuple):
    enum_name: str
    const_name: str
    x: int
    y: int
    w: int
    h: int
    border_px: int
    seamless: bool
    comment: str


SKIN_REGIONS: tuple[SkinRegionSpec, ...] = (
    SkinRegionSpec("ParchmentTile", "kSkinParchmentTile", 4, 4, 128, 128, 0, True, "seamless aged parchment fiber tile"),
    SkinRegionSpec("DarkWoodTile", "kSkinDarkWoodTile", 140, 4, 128, 128, 0, True, "seamless dark walnut plank tile"),
    SkinRegionSpec("CharAlcove", "kSkinCharAlcove", 276, 4, 128, 128, 0, False, "vignetted character preview stage"),
    SkinRegionSpec("WoodFrame9Slice", "kSkinWoodFrame9Slice", 412, 4, 96, 96, 16, False, "carved walnut 9-slice frame w/ rivets"),
    SkinRegionSpec("BevelButton9Slice", "kSkinBevelButton9Slice", 4, 144, 64, 64, 10, False, "neutral beveled button 9-slice for tinting"),
    SkinRegionSpec("SlotWell", "kSkinSlotWell", 76, 144, 64, 64, 6, False, "recessed dark item/equipment slot well"),
)


def _clamp8(v: float) -> int:
    if v <= 0.0:
        return 0
    if v >= 255.0:
        return 255
    return int(round(v))


def _lerp(a: float, b: float, t: float) -> float:
    return a + (b - a) * t


def _smoothstep(edge0: float, edge1: float, x: float) -> float:
    if edge1 == edge0:
        return 0.0
    t = (x - edge0) / (edge1 - edge0)
    if t <= 0.0:
        return 0.0
    if t >= 1.0:
        return 1.0
    return t * t * (3.0 - 2.0 * t)


def _hash2(ix: int, iy: int, seed: int) -> float:
    n = (ix * 374761393 + iy * 668265263 + seed * 2147483647) & 0xFFFFFFFF
    n = ((n ^ (n >> 13)) * 1274126177) & 0xFFFFFFFF
    n = n ^ (n >> 16)
    return n / 4294967295.0


def _periodic_value_noise(x: float, y: float, period_x: int, period_y: int, seed: int) -> float:
    fx = x * period_x
    fy = y * period_y
    x0 = int(fx) % period_x
    y0 = int(fy) % period_y
    x1 = (x0 + 1) % period_x
    y1 = (y0 + 1) % period_y
    tx = fx - int(fx)
    ty = fy - int(fy)
    ux = tx * tx * (3.0 - 2.0 * tx)
    uy = ty * ty * (3.0 - 2.0 * ty)
    v00 = _hash2(x0, y0, seed)
    v10 = _hash2(x1, y0, seed)
    v01 = _hash2(x0, y1, seed)
    v11 = _hash2(x1, y1, seed)
    return _lerp(_lerp(v00, v10, ux), _lerp(v01, v11, ux), uy)


def _periodic_fbm(u: float, v: float, base_period_x: int, base_period_y: int, octaves: int, seed: int) -> float:
    total = 0.0
    amp = 0.5
    norm = 0.0
    px = base_period_x
    py = base_period_y
    for i in range(octaves):
        total += _periodic_value_noise(u, v, px, py, seed + i * 31) * amp
        norm += amp
        amp *= 0.5
        px *= 2
        py *= 2
    return total / norm if norm > 0.0 else 0.5


def _gen_parchment_tile(w: int, h: int) -> list[tuple[int, int, int, int]]:
    pixels: list[tuple[int, int, int, int]] = []
    for y in range(h):
        v = y / h
        for x in range(w):
            u = x / w
            macro = _periodic_fbm(u, v, 2, 2, 4, 101)
            blotch = _periodic_value_noise(u, v, 4, 4, 173)
            fiber_h = _periodic_value_noise(u, v, 8, 32, 211)
            fiber_v = _periodic_value_noise(u, v, 32, 8, 257)
            grain = _hash2(x % w, y % h, 307) - 0.5
            fleck_raw = _hash2(x % w, y % h, 389)
            fleck = -6.0 if fleck_raw > 0.994 else (-2.5 if fleck_raw > 0.985 else 0.0)

            tone = (
                (macro - 0.5) * 0.72
                + (blotch - 0.5) * 0.28
                + (fiber_h - 0.5) * 0.20
                + (fiber_v - 0.5) * 0.12
            )
            # Warm, bright aged parchment #CDB486 (205,180,134) <-> #DFCCA4 (223,204,164)
            t = max(0.0, min(1.0, 0.54 + tone))
            r = _lerp(205.0, 223.0, t) + grain * 4.5 + fleck
            g = _lerp(180.0, 204.0, t) + grain * 4.0 + fleck * 0.86
            b = _lerp(134.0, 164.0, t) + grain * 3.2 + fleck * 0.70
            pixels.append((_clamp8(r), _clamp8(g), _clamp8(b), 255))
    return pixels


def _gen_dark_wood_tile(w: int, h: int) -> list[tuple[int, int, int, int]]:
    pixels: list[tuple[int, int, int, int]] = []
    plank_h = 32
    for y in range(h):
        v = y / h
        plank_idx = y // plank_h
        py_local = y % plank_h
        plank_tint = (_hash2(plank_idx, 7, 503) - 0.5) * 0.14
        seam_dark = 0.0
        if py_local == 0:
            seam_dark = -6.0
        elif py_local == 1:
            seam_dark = 3.0
        elif py_local == plank_h - 1:
            seam_dark = -3.0

        for x in range(w):
            u = x / w
            warp = _periodic_fbm(u, v, 1, 4, 3, 521)
            ring_phase = (v * 10.0 + plank_idx * 1.9 + warp * 0.75) * (2.0 * math.pi)
            ring = 0.5 + 0.5 * math.sin(ring_phase)
            ring = ring * ring * (3.0 - 2.0 * ring)
            pores = _periodic_value_noise(u, v, 6, 48, 613)
            streak = _periodic_value_noise(u, v, 2, 32, 677)
            fine_h = _periodic_value_noise(u, v, 3, 64, 691)
            grain = _hash2(x % w, y % h, 709) - 0.5

            t = max(
                0.0,
                min(
                    1.0,
                    0.34
                    + ring * 0.24
                    + (streak - 0.5) * 0.30
                    + (pores - 0.5) * 0.20
                    + (fine_h - 0.5) * 0.14
                    + plank_tint,
                ),
            )
            # Deep walnut #2A1B10 (42,27,16) <-> #3E2818 (62,40,24)
            r = _lerp(42.0, 62.0, t) + seam_dark + grain * 2.5
            g = _lerp(27.0, 40.0, t) + seam_dark * 0.68 + grain * 1.8
            b = _lerp(16.0, 24.0, t) + seam_dark * 0.44 + grain * 1.2
            pixels.append((_clamp8(r), _clamp8(g), _clamp8(b), 255))
    return pixels


def _gen_wood_frame_9slice(w: int, h: int, border: int) -> list[tuple[int, int, int, int]]:
    pixels: list[tuple[int, int, int, int]] = []
    rivets = ((7.5, 7.5), (w - 8.5, 7.5), (7.5, h - 8.5), (w - 8.5, h - 8.5))

    for y in range(h):
        for x in range(w):
            dx_l = x
            dx_r = w - 1 - x
            dy_t = y
            dy_b = h - 1 - y
            d = min(dx_l, dx_r, dy_t, dy_b)

            # Transparent interior so underlying tiled ParchmentTile or DarkWoodTile shines through cleanly
            if d >= border:
                pixels.append((28, 18, 10, 0))
                continue

            if min(dy_t, dy_b) <= min(dx_l, dx_r):
                is_lit_side = (dy_t < dy_b)
                along = x / float(w)
                across = (dy_t if is_lit_side else dy_b) / float(border)
            else:
                is_lit_side = (dx_l < dx_r)
                along = y / float(h)
                across = (dx_l if is_lit_side else dx_r) / float(border)

            g_noise = _periodic_value_noise(along, across, 16, 4, 919)
            g_fine = _hash2(x, y, 947) - 0.5
            light_mul = 1.08 if is_lit_side else 0.88
            alpha = 255

            if d == 0:
                # Crisp dark wood outer edge (#1B1008 .. #331F10)
                r, g, b = 32.0 * light_mul, 20.0 * light_mul, 10.0 * light_mul
            elif d == 1:
                # Carved dark wood outer rail (#331F10 = 51,31,16)
                r = 51.0 * light_mul + g_fine * 2.0
                g = 31.0 * light_mul + g_fine * 1.5
                b = 16.0 * light_mul + g_fine * 1.0
            elif d == 2:
                # Outer bevel highlight (#7C5634 = 124,86,52)
                r = 124.0 * light_mul + g_fine * 2.5
                g = 86.0 * light_mul + g_fine * 2.0
                b = 52.0 * light_mul + g_fine * 1.5
            elif d <= 10:
                # Carved walnut frame body (#331F10 -> #7C5634 rounded moulding profile)
                profile = math.sin(((d - 2.0) / 9.0) * math.pi)
                t_wood = max(0.0, min(1.0, 0.22 + 0.56 * profile + (g_noise - 0.5) * 0.22))
                r = _lerp(51.0, 124.0, t_wood) * light_mul + g_fine * 3.0
                g = _lerp(31.0, 86.0, t_wood) * light_mul + g_fine * 2.2
                b = _lerp(16.0, 52.0, t_wood) * light_mul + g_fine * 1.5
            elif d == 11 or d == 12:
                # Inner trim (#8A643C = 138,100,60)
                trim_mul = 1.04 if is_lit_side else 0.92
                if d == 11:
                    trim_mul *= 0.94
                r = 138.0 * trim_mul + g_fine * 2.0
                g = 100.0 * trim_mul + g_fine * 1.6
                b = 60.0 * trim_mul + g_fine * 1.2
            elif d == 13:
                # Crisp dark inner recess groove
                r, g, b = 38.0, 23.0, 12.0
            elif d == 14:
                # Soft translucent drop shadow onto inner tile
                r, g, b, alpha = 28.0, 18.0, 10.0, 150
            else:
                # Innermost feathered drop shadow pixel (d == 15)
                r, g, b, alpha = 28.0, 18.0, 10.0, 58

            if d <= 13:
                for rx, ry in rivets:
                    dist = math.hypot(x - rx, y - ry)
                    if dist <= 4.3:
                        if dist > 3.2:
                            sh = _smoothstep(3.2, 4.3, dist)
                            r = _lerp(22.0, r, sh)
                            g = _lerp(14.0, g, sh)
                            b = _lerp(7.0, b, sh)
                        else:
                            nx = (x - rx) / 3.2
                            ny = (y - ry) / 3.2
                            nz = math.sqrt(max(0.0, 1.0 - nx * nx - ny * ny))
                            ndotl = max(0.0, -0.52 * nx - 0.56 * ny + 0.64 * nz)
                            spec = max(0.0, (-0.38 * nx - 0.44 * ny + 0.81 * nz)) ** 5
                            edge_ao = _smoothstep(3.2, 2.2, dist)
                            # Warm antique brass rivet dome
                            br_r = (82.0 + 130.0 * ndotl + 64.0 * spec) * (0.68 + 0.32 * edge_ao)
                            br_g = (60.0 + 98.0 * ndotl + 52.0 * spec) * (0.68 + 0.32 * edge_ao)
                            br_b = (28.0 + 48.0 * ndotl + 24.0 * spec) * (0.68 + 0.32 * edge_ao)
                            cov = _smoothstep(3.2, 2.55, dist)
                            r = _lerp(r, br_r, cov)
                            g = _lerp(g, br_g, cov)
                            b = _lerp(b, br_b, cov)

            pixels.append((_clamp8(r), _clamp8(g), _clamp8(b), alpha))
    return pixels


def _gen_bevel_button_9slice(w: int, h: int) -> list[tuple[int, int, int, int]]:
    pixels: list[tuple[int, int, int, int]] = []
    for y in range(h):
        vy = y / float(h - 1)
        # Smooth neutral top-to-bottom bevel (252 -> 212) so C++ tints match prototype cleanly
        face = _lerp(252.0, 212.0, vy)
        for x in range(w):
            dx_l = x
            dx_r = w - 1 - x
            dy_t = y
            dy_b = h - 1 - y
            d = min(dx_l, dx_r, dy_t, dy_b)
            grain = (_hash2(x, y, 1013) - 0.5) * 2.2 + (_periodic_value_noise(x / w, y / h, 4, 16, 1031) - 0.5) * 2.8

            val = face + grain
            if d == 0:
                val = 92.0
            elif d == 1:
                if dy_t == 1:
                    val = 255.0
                elif dx_l == 1 and dy_b > 1:
                    val = 248.0
                elif dy_b == 1:
                    val = 132.0
                else:
                    val = 148.0
            elif d == 2:
                if dy_t == 2:
                    val = 253.0
                elif dx_l == 2 and dy_b > 2:
                    val = 243.0
                elif dy_b == 2:
                    val = 164.0
                else:
                    val = 178.0
            elif d == 3:
                if dy_t == 3 or dx_l == 3:
                    val = _lerp(val, 249.0, 0.30)
                elif dy_b == 3 or dx_r == 3:
                    val = _lerp(val, 186.0, 0.30)

            corner_dist = min(
                math.hypot(dx_l, dy_t),
                math.hypot(dx_r, dy_t),
                math.hypot(dx_l, dy_b),
                math.hypot(dx_r, dy_b),
            )
            if corner_dist < 1.2:
                val = 80.0

            c = _clamp8(val)
            pixels.append((c, c, c, 255))
    return pixels


def _gen_slot_well(w: int, h: int) -> list[tuple[int, int, int, int]]:
    pixels: list[tuple[int, int, int, int]] = []
    for y in range(h):
        for x in range(w):
            dx_l = x
            dx_r = w - 1 - x
            dy_t = y
            dy_b = h - 1 - y
            d = min(dx_l, dx_r, dy_t, dy_b)

            # Flat, noise-free, vignette-free deep walnut well (#201812, lum ~26)
            r, g, b = 32, 24, 18
            if d == 0:
                if dy_t == 0 or dx_l == 0:
                    r, g, b = 24, 18, 13
                else:
                    r, g, b = 38, 29, 22

            pixels.append((r, g, b, 255))
    return pixels


def _gen_char_alcove(w: int, h: int) -> list[tuple[int, int, int, int]]:
    pixels: list[tuple[int, int, int, int]] = []
    for y in range(h):
        ny = y / float(h - 1)
        for x in range(w):
            nx = x / float(w - 1)
            # Match prototype .preview-well: radial-gradient(ellipse at 50% 30%, #4A3929 0%, #251B13 60%, #16100B 100%)
            sx = (nx - 0.50) / 0.62
            sy = (ny - 0.30) / 0.72
            dist = min(1.0, math.hypot(sx, sy))

            if dist <= 0.60:
                t = _smoothstep(0.0, 0.60, dist)
                r = _lerp(74.0, 37.0, t)
                g = _lerp(57.0, 27.0, t)
                b = _lerp(41.0, 19.0, t)
            else:
                t = _smoothstep(0.60, 1.0, dist)
                r = _lerp(37.0, 22.0, t)
                g = _lerp(27.0, 16.0, t)
                b = _lerp(19.0, 11.0, t)

            grain_v = _periodic_value_noise(nx, ny, 20, 6, 1217) - 0.5
            dither = (_hash2(x, y, 1259) - 0.5) * 3.0
            r += grain_v * 3.2 + dither
            g += grain_v * 2.4 + dither * 0.8
            b += grain_v * 1.6 + dither * 0.6

            # Subtle warm lit pedestal stage near bottom
            px = (nx - 0.50) / 0.42
            py = (ny - 0.86) / 0.085
            p_d2 = px * px + py * py
            if p_d2 < 1.0:
                ped = (1.0 - p_d2)
                ped = ped * ped
                r += ped * 15.0
                g += ped * 11.5
                b += ped * 7.5

            # Soft contact shadow ellipse right beneath character feet
            ex = (nx - 0.50) / 0.28
            ey = (ny - 0.86) / 0.055
            e_d2 = ex * ex + ey * ey
            if e_d2 < 1.0:
                sh = (1.0 - e_d2)
                sh = sh * sh * 0.36
                r *= (1.0 - sh)
                g *= (1.0 - sh)
                b *= (1.0 - sh)

            # Subtle recessed inset shadow vignette along outer edge
            d_edge = min(x, w - 1 - x, y, h - 1 - y)
            if d_edge < 6:
                v_mul = _lerp(0.76, 1.0, d_edge / 6.0)
                r *= v_mul
                g *= v_mul
                b *= v_mul

            pixels.append((_clamp8(r), _clamp8(g), _clamp8(b), 255))
    return pixels


def _blit_region_with_padding(
    atlas: list[tuple[int, int, int, int]],
    region: SkinRegionSpec,
    src: list[tuple[int, int, int, int]],
) -> None:
    rw, rh = region.w, region.h
    for dy in range(-SKIN_PAD_PX, rh + SKIN_PAD_PX):
        sy = (dy % rh) if region.seamless else max(0, min(rh - 1, dy))
        ay = region.y + dy
        row_off = ay * SKIN_ATLAS_WIDTH
        src_off = sy * rw
        for dx in range(-SKIN_PAD_PX, rw + SKIN_PAD_PX):
            sx = (dx % rw) if region.seamless else max(0, min(rw - 1, dx))
            atlas[row_off + region.x + dx] = src[src_off + sx]


def _build_skin_dds_a8r8g8b8(atlas_rgba: list[tuple[int, int, int, int]]) -> bytes:
    assert len(atlas_rgba) == SKIN_ATLAS_WIDTH * SKIN_ATLAS_HEIGHT
    header = _make_dds_a8r8g8b8_header(SKIN_ATLAS_WIDTH, SKIN_ATLAS_HEIGHT)

    pixels = bytearray(SKIN_ATLAS_WIDTH * SKIN_ATLAS_HEIGHT * 4)
    for i, (r, g, b, a) in enumerate(atlas_rgba):
        base = i * 4
        pixels[base] = b
        pixels[base + 1] = g
        pixels[base + 2] = r
        pixels[base + 3] = a
    return header + bytes(pixels)


def _format_skin_defs_header() -> str:
    lines: list[str] = [
        "#pragma once",
        "// Auto-generated WSE2 List Inventory UI Skin Atlas definitions (procedural medieval textures)",
        "// Lightweight header: dimensions, UiSkinRegion, enum, and UV constants only (no embedded DDS bytes).",
        "#include <cstdint>",
        "",
        "namespace wse2_inv::assets {",
        "",
        f"inline constexpr int kUiSkinAtlasWidth  = {SKIN_ATLAS_WIDTH};",
        f"inline constexpr int kUiSkinAtlasHeight = {SKIN_ATLAS_HEIGHT};",
        "",
        "struct UiSkinRegion {",
        "    float u0;        // left texcoord (image top-left origin)",
        "    float v0;        // top texcoord",
        "    float u1;        // right texcoord",
        "    float v1;        // bottom texcoord",
        "    float texW;      // region pixel width",
        "    float texH;      // region pixel height",
        "    float borderPx;  // 9-slice border width in texels (0 if not 9-slice)",
        "};",
        "",
        "enum class UiSkin : int {",
    ]

    for idx, reg in enumerate(SKIN_REGIONS):
        lines.append(f"    {reg.enum_name} = {idx}, // ({reg.x},{reg.y}) {reg.w}x{reg.h} - {reg.comment}")
    lines.extend(
        [
            f"    Count = {len(SKIN_REGIONS)},",
            "};",
            "",
        ]
    )

    for reg in SKIN_REGIONS:
        if reg.seamless:
            u0 = reg.x / SKIN_ATLAS_WIDTH
            v0 = reg.y / SKIN_ATLAS_HEIGHT
            u1 = (reg.x + reg.w) / SKIN_ATLAS_WIDTH
            v1 = (reg.y + reg.h) / SKIN_ATLAS_HEIGHT
        else:
            u0 = (reg.x + 0.5) / SKIN_ATLAS_WIDTH
            v0 = (reg.y + 0.5) / SKIN_ATLAS_HEIGHT
            u1 = (reg.x + reg.w - 0.5) / SKIN_ATLAS_WIDTH
            v1 = (reg.y + reg.h - 0.5) / SKIN_ATLAS_HEIGHT
        lines.append(
            f"inline constexpr UiSkinRegion {reg.const_name} = "
            f"{{ {u0:.8f}f, {v0:.8f}f, {u1:.8f}f, {v1:.8f}f, "
            f"{reg.w:.1f}f, {reg.h:.1f}f, {reg.border_px:.1f}f }};"
        )

    lines.extend(
        [
            "",
            f"inline constexpr UiSkinRegion kSkinRegions[{len(SKIN_REGIONS)}] = {{",
            *(f"    {reg.const_name}," for reg in SKIN_REGIONS),
            "};",
            "",
            "inline constexpr UiSkinRegion getSkinRegion(UiSkin skin) noexcept {",
            "    const int idx = static_cast<int>(skin);",
            f"    if (idx < 0 || idx >= {len(SKIN_REGIONS)}) return kSkinRegions[0];",
            "    return kSkinRegions[idx];",
            "}",
            "",
            "} // namespace wse2_inv::assets",
            "",
        ]
    )
    return "\n".join(lines)


def _format_skin_header(dds: bytes) -> str:
    lines: list[str] = [
        "#pragma once",
        "// Auto-generated WSE2 List Inventory UI Skin Atlas DDS payload (procedural medieval textures)",
        "// Format: Uncompressed DX9 A8R8G8B8 DDS (512x256, 2px extruded/wrapped padding per region)",
        "// Include ONLY from src/ui/atlas_dx9.cpp; other TUs must include ui_skin_defs.hpp.",
        "#include <cstddef>",
        "#include <cstdint>",
        "",
        '#include "ui_skin_defs.hpp"',
        "",
        "namespace wse2_inv::assets {",
        "",
    ]

    _append_dds_hex_array(lines, "kUiSkinAtlasDdsSize", "kUiSkinAtlasDds", dds)
    lines.extend(
        [
            "",
            "} // namespace wse2_inv::assets",
            "",
        ]
    )
    return "\n".join(lines)


def build_skin_atlas(
    root_dir: Path,
    out_header: Path | None = None,
) -> Path:
    if out_header is None:
        out_header = root_dir / "build" / "generated" / "ui_skin_atlas.hpp"
    defs_header = out_header.parent / "ui_skin_defs.hpp"

    atlas: list[tuple[int, int, int, int]] = [(24, 16, 10, 255)] * (SKIN_ATLAS_WIDTH * SKIN_ATLAS_HEIGHT)

    generators = {
        "ParchmentTile": lambda r: _gen_parchment_tile(r.w, r.h),
        "DarkWoodTile": lambda r: _gen_dark_wood_tile(r.w, r.h),
        "CharAlcove": lambda r: _gen_char_alcove(r.w, r.h),
        "WoodFrame9Slice": lambda r: _gen_wood_frame_9slice(r.w, r.h, r.border_px),
        "BevelButton9Slice": lambda r: _gen_bevel_button_9slice(r.w, r.h),
        "SlotWell": lambda r: _gen_slot_well(r.w, r.h),
    }

    for reg in SKIN_REGIONS:
        if (
            reg.x - SKIN_PAD_PX < 0
            or reg.y - SKIN_PAD_PX < 0
            or reg.x + reg.w + SKIN_PAD_PX > SKIN_ATLAS_WIDTH
            or reg.y + reg.h + SKIN_PAD_PX > SKIN_ATLAS_HEIGHT
        ):
            raise RuntimeError(f"Skin region {reg.enum_name} padding overflows atlas bounds")
        _blit_region_with_padding(atlas, reg, generators[reg.enum_name](reg))

    dds = _build_skin_dds_a8r8g8b8(atlas)
    out_header.parent.mkdir(parents=True, exist_ok=True)
    defs_header.write_text(_format_skin_defs_header(), encoding="utf-8", newline="\n")
    out_header.write_text(_format_skin_header(dds), encoding="utf-8", newline="\n")
    return out_header


def ensure_skin_atlas_up_to_date(
    root_dir: Path,
    out_header: Path | None = None,
    force: bool = False,
) -> Path:
    if out_header is None:
        out_header = root_dir / "build" / "generated" / "ui_skin_atlas.hpp"
    defs_header = out_header.parent / "ui_skin_defs.hpp"
    inputs = [
        Path(__file__).resolve(),
        Path(atlas_common.__file__).resolve(),
        Path(__file__).resolve().parent / "build_atlas.py",
    ]
    outputs_exist = out_header.is_file() and defs_header.is_file()
    oldest_output = min(out_header.stat().st_mtime, defs_header.stat().st_mtime) if outputs_exist else -1.0
    if not force and outputs_exist and all(p.is_file() and p.stat().st_mtime <= oldest_output for p in inputs):
        return out_header
    return build_skin_atlas(root_dir, out_header=out_header)
