#!/usr/bin/env python3
# /// script
# requires-python = ">=3.10"
# dependencies = [
#     "resvg-py",
#     "pillow",
# ]
# ///
"""Build the DX9 A8R8G8B8 icon and skin atlas headers (facade over split generators)."""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

SCRIPTS_DIR = Path(__file__).resolve().parent
if str(SCRIPTS_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPTS_DIR))

from build_icons_atlas import (
    ATLAS_HEIGHT,
    ATLAS_WIDTH,
    ICONS,
    build_atlas,
    ensure_icons_atlas_up_to_date,
)
from build_skin_atlas import (
    SKIN_ATLAS_HEIGHT,
    SKIN_ATLAS_WIDTH,
    SKIN_REGIONS,
    build_skin_atlas,
    ensure_skin_atlas_up_to_date,
)


def ensure_atlas_up_to_date(
    root_dir: Path,
    out_header: Path | None = None,
    force: bool = False,
) -> Path:
    default_icons = out_header is None
    result = ensure_icons_atlas_up_to_date(root_dir, out_header=out_header, force=force)
    if default_icons:
        ensure_skin_atlas_up_to_date(root_dir, force=force)
    return result


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Generate DX9 UI icon and skin atlas C++ headers.")
    parser.add_argument(
        "--output",
        type=Path,
        default=None,
        help="Output header path (default: <repo>/build/generated/ui_icons_atlas.hpp)",
    )
    parser.add_argument(
        "--preview",
        type=Path,
        default=None,
        help="Optional path to save a visual inspection PNG",
    )
    parser.add_argument(
        "--force",
        action="store_true",
        help="Force regeneration even if output is newer than SVG sources",
    )
    args = parser.parse_args(argv)

    root_dir = Path(__file__).resolve().parent.parent
    out_path = args.output
    if out_path is not None and not out_path.is_absolute():
        out_path = Path.cwd() / out_path
    preview_path = args.preview
    if preview_path is not None and not preview_path.is_absolute():
        preview_path = Path.cwd() / preview_path

    if preview_path is not None or args.force:
        generated = build_atlas(root_dir, out_header=out_path, preview_path=preview_path)
        if out_path is None:
            skin_generated = build_skin_atlas(root_dir) if args.force else ensure_skin_atlas_up_to_date(root_dir, force=False)
        else:
            skin_generated = None
    else:
        generated = ensure_atlas_up_to_date(root_dir, out_header=out_path, force=False)
        skin_generated = (root_dir / "build" / "generated" / "ui_skin_atlas.hpp") if out_path is None else None

    print(f"[atlas] Generated {generated} ({len(ICONS)} icons, {ATLAS_WIDTH}x{ATLAS_HEIGHT} A8R8G8B8 DDS)")
    if skin_generated is not None:
        print(f"[atlas] Generated {skin_generated} ({len(SKIN_REGIONS)} skin regions, {SKIN_ATLAS_WIDTH}x{SKIN_ATLAS_HEIGHT} A8R8G8B8 DDS)")
    if preview_path is not None:
        print(f"[atlas] Saved preview to {preview_path}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
