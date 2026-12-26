"""Shared DX9 A8R8G8B8 DDS serialization helpers for atlas generators."""

from __future__ import annotations

import struct


def _make_dds_a8r8g8b8_header(width: int, height: int) -> bytes:
    # DDS_HEADER (124 bytes) + 4-byte "DDS " magic = 128 bytes
    # Flags: DDSD_CAPS (0x1) | DDSD_HEIGHT (0x2) | DDSD_WIDTH (0x4) |
    #        DDSD_PITCH (0x8) | DDSD_PIXELFORMAT (0x1000) = 0x100F
    header = struct.pack(
        "<4s7I11I8I5I",
        b"DDS ",
        124,  # dwSize
        0x100F,  # dwFlags
        height,
        width,
        width * 4,  # dwPitchOrLinearSize
        0,  # dwDepth
        1,  # dwMipMapCount
        *([0] * 11),  # dwReserved1[11]
        32,  # ddspf.dwSize
        0x41,  # ddspf.dwFlags (DDPF_ALPHAPIXELS | DDPF_RGB)
        0,  # ddspf.dwFourCC
        32,  # ddspf.dwRGBBitCount
        0x00FF0000,  # ddspf.dwRBitMask
        0x0000FF00,  # ddspf.dwGBitMask
        0x000000FF,  # ddspf.dwBBitMask
        0xFF000000,  # ddspf.dwABitMask
        0x1000,  # dwCaps (DDSCAPS_TEXTURE)
        0,  # dwCaps2
        0,  # dwCaps3
        0,  # dwCaps4
        0,  # dwReserved2
    )
    assert len(header) == 128
    return header


def _append_dds_hex_array(lines: list[str], size_name: str, array_name: str, dds: bytes) -> None:
    lines.extend(
        [
            f"inline constexpr std::size_t {size_name} = {len(dds)};",
            f"alignas(16) inline constexpr std::uint8_t {array_name}[{len(dds)}] = {{",
        ]
    )
    for off in range(0, len(dds), 16):
        chunk = dds[off : off + 16]
        hex_str = ",".join(f"0x{b:02x}" for b in chunk)
        lines.append(f"    {hex_str},")
    lines.append("};")
