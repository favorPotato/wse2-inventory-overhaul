"""Render assets/icons/*.svg into the DX9 A8R8G8B8 UI icon atlas headers."""

from __future__ import annotations

import io
import re
from pathlib import Path
from typing import NamedTuple

import resvg_py
from PIL import Image, ImageDraw, ImageFont

import atlas_common
from atlas_common import _append_dds_hex_array, _make_dds_a8r8g8b8_header

ATLAS_WIDTH = 256
ATLAS_HEIGHT = 128
CELL_SIZE = 32
CELL_PADDING = 2
ATLAS_COLS = 8
ATLAS_ROWS = 4
SUPERSAMPLE = 4


def _solid_sample_xy() -> tuple[int, int]:
    for idx, spec in enumerate(ICONS):
        if spec.enum_name == "LockCircleFilled":
            col = idx % ATLAS_COLS
            row = idx // ATLAS_COLS
            return col * CELL_SIZE + 19, row * CELL_SIZE + 11
    raise RuntimeError("LockCircleFilled icon missing from ICONS")


class IconSpec(NamedTuple):
    filename: str
    enum_name: str
    comment: str


ICONS: tuple[IconSpec, ...] = (
    IconSpec("00_head_armor.svg", "HeadArmor", "headArmor"),
    IconSpec("01_body_armor.svg", "BodyArmor", "bodyArmor"),
    IconSpec("02_leg_armor.svg", "LegArmor", "legArmor"),
    IconSpec("03_strength.svg", "Strength", "str (mdi:arm-flex)"),
    IconSpec("04_agility.svg", "Agility", "agi (winged boot)"),
    IconSpec("05_riding.svg", "Riding", "riding (4-nail horseshoe)"),
    IconSpec("06_power_draw.svg", "PowerDraw", "powerDraw (45deg bow)"),
    IconSpec("07_power_throw.svg", "PowerThrow", "powerThrow (javelin thrower)"),
    IconSpec("09_lock_circle_empty.svg", "LockCircleEmpty", "unlocked circle"),
    IconSpec("10_lock_circle_filled.svg", "LockCircleFilled", "locked dot"),
    IconSpec("11_arrow_left.svg", "ArrowLeft", "transfer left (<)"),
    IconSpec("12_arrow_right.svg", "ArrowRight", "transfer right (>)"),
    IconSpec("13_arrow_double_left.svg", "ArrowDoubleLeft", "batch left (<<)"),
    IconSpec("14_arrow_double_right.svg", "ArrowDoubleRight", "batch right (>>)"),
    IconSpec("15_dropdown_triangle.svg", "DropdownTriangle", "dropdown triangle"),
    IconSpec("16_reset_undo.svg", "ResetUndo", "reset undo"),
    IconSpec("17_search_glass.svg", "SearchGlass", "search icon"),
    IconSpec("18_nav_prev.svg", "NavPrev", "prev char"),
    IconSpec("19_nav_next.svg", "NavNext", "next char"),
    IconSpec("20_help_question.svg", "HelpQuestion", "help (?)"),
    IconSpec("21_shield.svg", "Shield", "shield (skl_shield)"),
    IconSpec("22_encumbrance.svg", "Encumbrance", "encumbrance (equipped weight)"),
)


def _parse_viewbox_aspect(svg_text: str) -> float:
    m = re.search(r'viewBox\s*=\s*["\']([^"\']+)["\']', svg_text)
    if not m:
        return 1.0
    parts = [float(p) for p in re.split(r"[\s,]+", m.group(1).strip()) if p]
    if len(parts) == 4 and parts[2] > 0 and parts[3] > 0:
        return parts[2] / parts[3]
    return 1.0


def _render_icon_cell(svg_path: Path) -> Image.Image:
    svg_text = svg_path.read_text(encoding="utf-8")
    svg_white = svg_text.replace("currentColor", "#ffffff")
    if 'xmlns="http://www.w3.org/2000/svg"' not in svg_white:
        svg_white = svg_white.replace("<svg", '<svg xmlns="http://www.w3.org/2000/svg"', 1)

    inner_px = CELL_SIZE - 2 * CELL_PADDING
    inner_ss = inner_px * SUPERSAMPLE
    aspect = _parse_viewbox_aspect(svg_white)
    if aspect >= 1.0:
        render_w = inner_ss
        render_h = max(1, round(inner_ss / aspect))
    else:
        render_h = inner_ss
        render_w = max(1, round(inner_ss * aspect))

    png_bytes = resvg_py.svg_to_bytes(
        svg_string=svg_white,
        width=render_w,
        height=render_h,
        shape_rendering="geometric_precision",
    )
    rendered = Image.open(io.BytesIO(png_bytes)).convert("RGBA")

    ss_canvas = Image.new("RGBA", (inner_ss, inner_ss), (255, 255, 255, 0))
    offset_x = (inner_ss - rendered.width) // 2
    offset_y = (inner_ss - rendered.height) // 2
    ss_canvas.paste(rendered, (offset_x, offset_y), rendered)

    down = ss_canvas.resize((inner_px, inner_px), Image.Resampling.BOX)
    cell = Image.new("RGBA", (CELL_SIZE, CELL_SIZE), (255, 255, 255, 0))
    cell.paste(down, (CELL_PADDING, CELL_PADDING), down)
    return cell


def _build_dds_a8r8g8b8(atlas_rgba: Image.Image) -> bytes:
    assert atlas_rgba.size == (ATLAS_WIDTH, ATLAS_HEIGHT)
    header = _make_dds_a8r8g8b8_header(ATLAS_WIDTH, ATLAS_HEIGHT)

    # Encode RGB=255 everywhere (alpha carries silhouette) to avoid dark fringes under bilinear filtering.
    alpha_bytes = atlas_rgba.getchannel("A").tobytes()
    pixels = bytearray(ATLAS_WIDTH * ATLAS_HEIGHT * 4)
    for i, a in enumerate(alpha_bytes):
        base = i * 4
        pixels[base] = 255  # B
        pixels[base + 1] = 255  # G
        pixels[base + 2] = 255  # R
        pixels[base + 3] = a  # A

    return header + bytes(pixels)


STAT_ICON_ENUM_NAMES: frozenset[str] = frozenset(
    {
        "HeadArmor",
        "BodyArmor",
        "LegArmor",
        "Strength",
        "Agility",
        "Riding",
        "PowerDraw",
        "PowerThrow",
        "Shield",
        "Encumbrance",
    }
)

SKILL_ROW_ICON_ENUM_NAMES: frozenset[str] = frozenset(
    {
        "Strength",
        "Agility",
        "Riding",
        "PowerDraw",
        "PowerThrow",
        "Shield",
    }
)


def _verify_stat_icon_optical_bounds(cells: list[Image.Image]) -> None:
    cell_center = CELL_SIZE / 2.0
    for spec, cell in zip(ICONS, cells):
        if spec.enum_name not in STAT_ICON_ENUM_NAMES:
            continue
        alpha = cell.getchannel("A")
        bbox = alpha.point(lambda v: 255 if v >= 24 else 0).getbbox()
        if bbox is None:
            raise RuntimeError(f"Stat icon {spec.filename} rendered empty")
        x0, y0, x1, y1 = bbox
        bw = x1 - x0
        bh = y1 - y0
        max_dim = max(bw, bh)
        min_bh = 23 if spec.enum_name in SKILL_ROW_ICON_ENUM_NAMES else 21
        cx = (x0 + x1) / 2.0
        cy = (y0 + y1) / 2.0
        if x0 < CELL_PADDING or y0 < CELL_PADDING or x1 > CELL_SIZE - CELL_PADDING or y1 > CELL_SIZE - CELL_PADDING:
            raise RuntimeError(
                f"Stat icon {spec.filename} touches gutter: bbox={bbox} (cell={CELL_SIZE}, pad={CELL_PADDING})"
            )
        if not (23 <= max_dim <= 25):
            raise RuntimeError(
                f"Stat icon {spec.filename} optical extent out of range [23, 25]: {bw}x{bh} (bbox={bbox})"
            )
        if bh < min_bh:
            raise RuntimeError(
                f"Stat icon {spec.filename} vertical optical height {bh} < {min_bh} (size={bw}x{bh}, bbox={bbox})"
            )
        if abs(cx - cell_center) > 1.0 or abs(cy - cell_center) > 1.0:
            raise RuntimeError(
                f"Stat icon {spec.filename} optical center ({cx:.1f}, {cy:.1f}) drifted from ({cell_center:.1f}, {cell_center:.1f})"
            )


def _verify_solid_rect_sample(dds: bytes) -> None:
    solid_x, solid_y = _solid_sample_xy()
    pixels = memoryview(dds)[128:]
    for dy in (-1, 0, 1):
        for dx in (-1, 0, 1):
            x = solid_x + dx
            y = solid_y + dy
            off = (y * ATLAS_WIDTH + x) * 4
            bgra = tuple(pixels[off : off + 4])
            if bgra != (255, 255, 255, 255):
                raise RuntimeError(
                    f"LockCircleFilled solid-rect sample pixel ({x}, {y}) is {bgra}, "
                    "expected (255, 255, 255, 255)"
                )


def _format_icons_defs_header() -> str:
    solid_x, solid_y = _solid_sample_xy()
    lines: list[str] = [
        "#pragma once",
        "// Auto-generated WSE2 List Inventory UI Icon Atlas definitions (from assets/icons/*.svg)",
        "// Lightweight header: enum, dimensions, and UV coordinates only (no embedded DDS bytes).",
        "#include <cstdint>",
        "",
        "namespace wse2_inv::assets {",
        "",
        f"inline constexpr int kIconAtlasWidth   = {ATLAS_WIDTH};",
        f"inline constexpr int kIconAtlasHeight  = {ATLAS_HEIGHT};",
        f"inline constexpr int kIconCellSize     = {CELL_SIZE};",
        f"inline constexpr int kIconCellPadding  = {CELL_PADDING};",
        f"inline constexpr int kIconAtlasCols    = {ATLAS_COLS};",
        f"inline constexpr int kIconAtlasRows    = {ATLAS_ROWS};",
        f"inline constexpr int kIconSolidSampleX = {solid_x};",
        f"inline constexpr int kIconSolidSampleY = {solid_y};",
        "",
        "enum class UiIcon : int {",
    ]

    for idx, spec in enumerate(ICONS):
        col = idx % ATLAS_COLS
        row = idx // ATLAS_COLS
        lines.append(f"    {spec.enum_name} = {idx}, // cell ({col},{row}) - {spec.comment}")
    lines.extend(
        [
            f"    Count = {len(ICONS)},",
            "};",
            "",
            "struct IconUV {",
            "    float u0; // left",
            "    float v0; // top",
            "    float u1; // right",
            "    float v1; // bottom",
            "};",
            "",
            "// UV coordinates inset by 1px into the 2px transparent gutter to avoid neighbor bleed under bilinear filtering.",
            f"inline constexpr IconUV kIconUVs[{len(ICONS)}] = {{",
        ]
    )

    for idx, spec in enumerate(ICONS):
        col = idx % ATLAS_COLS
        row = idx // ATLAS_COLS
        u0 = (col * CELL_SIZE + 1) / ATLAS_WIDTH
        v0 = (row * CELL_SIZE + 1) / ATLAS_HEIGHT
        u1 = ((col + 1) * CELL_SIZE - 1) / ATLAS_WIDTH
        v1 = ((row + 1) * CELL_SIZE - 1) / ATLAS_HEIGHT
        lines.append(f"    {{ {u0:.8f}f, {v0:.8f}f, {u1:.8f}f, {v1:.8f}f }}, // {spec.enum_name}")

    lines.extend(
        [
            "};",
            "",
            "inline constexpr IconUV getIconUV(UiIcon icon) noexcept {",
            "    const int idx = static_cast<int>(icon);",
            f"    if (idx < 0 || idx >= {len(ICONS)}) return kIconUVs[0];",
            "    return kIconUVs[idx];",
            "}",
            "",
            "} // namespace wse2_inv::assets",
            "",
        ]
    )
    return "\n".join(lines)


def _format_header(dds: bytes) -> str:
    lines: list[str] = [
        "#pragma once",
        "// Auto-generated WSE2 List Inventory UI Icon Atlas DDS payload (from assets/icons/*.svg)",
        "// Format: Uncompressed DX9 A8R8G8B8 DDS (256x128, 8x4 grid of 32x32 cells, 2px padding)",
        "// RGB = pure white (255,255,255), Alpha = 4x supersampled antialiased silhouette.",
        "// Multiply by any ARGB vertex/material color (parchment ink, gold, alert red, disabled gray).",
        "// Include ONLY from src/ui/atlas_dx9.cpp; other TUs must include ui_icons_defs.hpp.",
        "#include <cstddef>",
        "#include <cstdint>",
        "",
        '#include "ui_icons_defs.hpp"',
        "",
        "namespace wse2_inv::assets {",
        "",
    ]

    _append_dds_hex_array(lines, "kUiIconsAtlasDdsSize", "kUiIconsAtlasDds", dds)
    lines.extend(
        [
            "",
            "} // namespace wse2_inv::assets",
            "",
        ]
    )
    return "\n".join(lines)


def _tint_cell(cell_rgba: Image.Image, rgb: tuple[int, int, int], size: int) -> Image.Image:
    alpha = cell_rgba.getchannel("A")
    if size != CELL_SIZE:
        alpha = alpha.resize((size, size), Image.Resampling.LANCZOS)
    tinted = Image.new("RGBA", (size, size), (*rgb, 0))
    tinted.putalpha(alpha)
    return tinted


def _load_font(size: int) -> ImageFont.ImageFont | ImageFont.FreeTypeFont:
    for candidate in (
        "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    ):
        if Path(candidate).is_file():
            return ImageFont.truetype(candidate, size)
    return ImageFont.load_default()


def _write_preview(atlas_rgba: Image.Image, cells: list[Image.Image], preview_path: Path) -> None:
    preview_path.parent.mkdir(parents=True, exist_ok=True)
    canvas = Image.new("RGBA", (960, 760), (26, 20, 15, 255))
    draw = ImageDraw.Draw(canvas)
    font_title = _load_font(15)
    font_small = _load_font(11)

    gold_txt = (233, 196, 93, 255)
    ink = (35, 22, 12)
    red = (163, 25, 20)
    gold = (233, 196, 93)
    parchment = (214, 194, 153, 255)
    dark_bar = (68, 43, 20, 255)

    draw.text((20, 14), "WSE2 List Inventory Icon Atlas (256x128 A8R8G8B8 DDS, 32x32 cells w/ 2px pad) - 2x View:", fill=gold_txt, font=font_title)

    grid_x, grid_y = 20, 42
    scaled = atlas_rgba.resize((ATLAS_WIDTH * 2, ATLAS_HEIGHT * 2), Image.Resampling.NEAREST)
    draw.rectangle((grid_x, grid_y, grid_x + ATLAS_WIDTH * 2, grid_y + ATLAS_HEIGHT * 2), fill=(31, 37, 45, 255), outline=(140, 108, 70, 255))
    canvas.alpha_composite(scaled, (grid_x, grid_y))
    for c in range(ATLAS_COLS + 1):
        x = grid_x + c * CELL_SIZE * 2
        draw.line((x, grid_y, x, grid_y + ATLAS_HEIGHT * 2), fill=(72, 82, 96, 255))
    for r in range(ATLAS_ROWS + 1):
        y = grid_y + r * CELL_SIZE * 2
        draw.line((grid_x, y, grid_x + ATLAS_WIDTH * 2, y), fill=(72, 82, 96, 255))

    legend_x = grid_x + ATLAS_WIDTH * 2 + 18
    draw.text((legend_x, grid_y), f"Total icons: {len(ICONS)} / {ATLAS_COLS * ATLAS_ROWS} cells", fill=(224, 210, 185, 255), font=font_small)
    for idx, spec in enumerate(ICONS):
        col = idx % ATLAS_COLS
        row = idx // ATLAS_COLS
        lx = legend_x if idx < 12 else legend_x + 185
        ly = grid_y + 20 + (idx if idx < 12 else idx - 12) * 18
        draw.text((lx, ly), f"[{idx:02d}] ({col},{row}) {spec.enum_name}", fill=(205, 190, 165, 255), font=font_small)

    sec2_y = 320
    draw.text((20, sec2_y), "Native 32x32 Cells Tinted to Warband Parchment Ink (#23160c) on Parchment (#d6c299):", fill=gold_txt, font=font_title)
    draw.rectangle((20, sec2_y + 26, 940, sec2_y + 210), fill=parchment, outline=(120, 88, 52, 255), width=2)
    for idx, spec in enumerate(ICONS):
        c = idx % 8
        r = idx // 8
        px = 42 + c * 112
        py = sec2_y + 38 + r * 56
        canvas.alpha_composite(_tint_cell(cells[idx], ink, 32), (px, py))
        draw.text((px - 4, py + 34), spec.enum_name, fill=(*ink, 255), font=font_small)

    sec3_y = 550
    draw.text((20, sec3_y), "16x16 In-Game Simulation (Parchment Ink / Deficit Red / Dark Bar Gold):", fill=gold_txt, font=font_title)
    draw.rectangle((20, sec3_y + 26, 940, sec3_y + 190), fill=parchment, outline=(120, 88, 52, 255), width=2)

    draw.rectangle((40, sec3_y + 44, 315, sec3_y + 114), outline=(110, 82, 50, 255))
    draw.text((46, sec3_y + 30), "Normal (Ink #23160c)", fill=(*ink, 255), font=font_small)
    stat_pairs = [(0, "58"), (1, "64"), (2, "42"), (3, "24"), (4, "18"), (5, "7"), (6, "7"), (7, "5")]
    for i, (icon_idx, val) in enumerate(stat_pairs):
        bx = 52 + (i % 3 if i < 3 else i - 3) * (84 if i < 3 else 52)
        by = sec3_y + (54 if i < 3 else 84)
        canvas.alpha_composite(_tint_cell(cells[icon_idx], ink, 16), (bx, by))
        draw.text((bx + 20, by + 1), val, fill=(*ink, 255), font=font_small)

    draw.rectangle((340, sec3_y + 44, 615, sec3_y + 114), outline=(110, 82, 50, 255))
    draw.text((346, sec3_y + 30), "Requirement Deficit (Red #a31914)", fill=(*red, 255), font=font_small)
    red_pairs = [(0, "58", ink), (1, "64", ink), (2, "42", ink), (3, "12", red), (4, "18", ink), (5, "3", red), (6, "4", red), (7, "2", red)]
    for i, (icon_idx, val, col_rgb) in enumerate(red_pairs):
        bx = 352 + (i % 3 if i < 3 else i - 3) * (84 if i < 3 else 52)
        by = sec3_y + (54 if i < 3 else 84)
        canvas.alpha_composite(_tint_cell(cells[icon_idx], col_rgb, 16), (bx, by))
        draw.text((bx + 20, by + 1), val, fill=(*col_rgb, 255), font=font_small)

    draw.rectangle((635, sec3_y + 44, 920, sec3_y + 114), outline=(110, 82, 50, 255))
    draw.text((641, sec3_y + 30), "UI Controls (16x16)", fill=(*ink, 255), font=font_small)
    ctrl_indices = list(range(8, len(ICONS)))
    for i, icon_idx in enumerate(ctrl_indices):
        bx = 648 + (i % 8) * 32
        by = sec3_y + (54 if i < 8 else 84)
        col_rgb = (150, 108, 32) if ICONS[icon_idx].enum_name == "LockCircleFilled" else ink
        canvas.alpha_composite(_tint_cell(cells[icon_idx], col_rgb, 16), (bx, by))

    draw.rectangle((40, sec3_y + 132, 920, sec3_y + 174), fill=dark_bar, outline=(120, 88, 52, 255))
    draw.text((52, sec3_y + 146), "Dark Bar (Gold #e9c45d):", fill=(*gold, 255), font=font_small)
    for idx in range(len(ICONS)):
        canvas.alpha_composite(_tint_cell(cells[idx], gold, 16), (242 + idx * 31, sec3_y + 145))

    canvas.save(preview_path, "PNG")


def build_atlas(
    root_dir: Path,
    out_header: Path | None = None,
    preview_path: Path | None = None,
) -> Path:
    icons_dir = root_dir / "assets" / "icons"
    if out_header is None:
        out_header = root_dir / "build" / "generated" / "ui_icons_atlas.hpp"
    defs_header = out_header.parent / "ui_icons_defs.hpp"

    atlas_rgba = Image.new("RGBA", (ATLAS_WIDTH, ATLAS_HEIGHT), (255, 255, 255, 0))
    cells: list[Image.Image] = []

    for idx, spec in enumerate(ICONS):
        svg_path = icons_dir / spec.filename
        if not svg_path.is_file():
            raise FileNotFoundError(f"Missing SVG icon source: {svg_path}")
        cell = _render_icon_cell(svg_path)
        cells.append(cell)
        col = idx % ATLAS_COLS
        row = idx // ATLAS_COLS
        atlas_rgba.paste(cell, (col * CELL_SIZE, row * CELL_SIZE))

    _verify_stat_icon_optical_bounds(cells)
    dds = _build_dds_a8r8g8b8(atlas_rgba)
    _verify_solid_rect_sample(dds)

    out_header.parent.mkdir(parents=True, exist_ok=True)
    defs_header.write_text(_format_icons_defs_header(), encoding="utf-8", newline="\n")
    out_header.write_text(_format_header(dds), encoding="utf-8", newline="\n")

    if preview_path is not None:
        _write_preview(atlas_rgba, cells, preview_path)

    return out_header


def ensure_icons_atlas_up_to_date(
    root_dir: Path,
    out_header: Path | None = None,
    force: bool = False,
) -> Path:
    if out_header is None:
        out_header = root_dir / "build" / "generated" / "ui_icons_atlas.hpp"
    defs_header = out_header.parent / "ui_icons_defs.hpp"
    icons_dir = root_dir / "assets" / "icons"
    script_inputs = [
        Path(__file__).resolve(),
        Path(atlas_common.__file__).resolve(),
        Path(__file__).resolve().parent / "build_atlas.py",
    ]
    inputs = [*script_inputs, *(icons_dir / spec.filename for spec in ICONS)]

    outputs_exist = out_header.is_file() and defs_header.is_file()
    oldest_output = min(out_header.stat().st_mtime, defs_header.stat().st_mtime) if outputs_exist else -1.0

    if force or not outputs_exist or any(not p.is_file() or p.stat().st_mtime > oldest_output for p in inputs):
        return build_atlas(root_dir, out_header=out_header)
    return out_header
