"""Regenerate the small procedural fixtures using the Python standard library."""
import math
import struct
import zlib
from pathlib import Path

ASSETS = Path(__file__).resolve().parent / "assets"


def png_chunk(kind, data):
    checksum = zlib.crc32(kind + data)
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", checksum)


def make_albedo():
    rows = bytearray()
    for y in range(64):
        rows.append(0)
        for x in range(64):
            tile = (x // 16 + y // 16) % 2
            base = (145, 115, 80) if tile else (62, 79, 91)
            grain = ((x * 13 + y * 23 + x * y * 3) % 17) - 8
            shade = -22 if x % 16 == 0 or y % 16 == 0 else grain
            rows.extend(max(0, channel + shade) for channel in base)
    header = struct.pack(">IIBBBBB", 64, 64, 8, 2, 0, 0, 0)
    (ASSETS / "albedo.png").write_bytes(
        b"\x89PNG\r\n\x1a\n" + png_chunk(b"IHDR", header)
        + png_chunk(b"sRGB", b"\0") + png_chunk(b"IDAT", zlib.compress(rows, 9))
        + png_chunk(b"IEND", b"")
    )


def rgbe(rgb):
    peak = max(rgb)
    if peak == 0.0:
        return (0, 0, 0, 0)
    mantissa, exponent = math.frexp(peak)
    scale = mantissa * 256.0 / peak
    return tuple(int(channel * scale) for channel in rgb) + (exponent + 128,)


def make_studio():
    hdr = bytearray(b"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 32 +X 64\n")
    for y in range(32):
        scanline = []
        for x in range(64):
            horizon = math.exp(-((y - 15.5) / 4.2) ** 2)
            sky = max(0.0, 1.0 - y / 18.0)
            sun = 22.0 * math.exp(-((x - 41.0) ** 2 + (y - 8.0) ** 2) / 2.2)
            softbox = 3.6 * math.exp(-((x - 15.0) / 7.0) ** 4 - ((y - 11.0) / 3.2) ** 4)
            scanline.append(rgbe((
                0.12 + 0.24 * sky + 0.39 * horizon + sun + softbox * 0.45,
                0.15 + 0.35 * sky + 0.32 * horizon + sun * 0.76 + softbox * 0.73,
                0.19 + 0.58 * sky + 0.26 * horizon + sun * 0.45 + softbox,
            )))
        hdr.extend((2, 2, 0, 64))
        for channel in range(4):
            hdr.append(64)
            hdr.extend(pixel[channel] for pixel in scanline)
    (ASSETS / "studio.hdr").write_bytes(hdr)


def make_spheres():
    records = [
        (-1.28, 0.90, -0.22, 0.90, 0.92, 0.30, 0.11, 0.48),
        (0.18, 1.24, -0.68, 1.24, 0.13, 0.39, 0.54, 0.88),
        (1.55, 0.76, 0.42, 0.76, 0.66, 0.79, 0.90, 1.0),
        (-0.42, 0.35, 1.10, 0.35, 0.12, 0.41, 0.34, 0.15),
        (0.47, 0.49, 1.16, 0.49, 0.90, 0.69, 0.25, 0.61),
    ]
    (ASSETS / "spheres.bin").write_bytes(b"".join(struct.pack("<8f", *record) for record in records))


if __name__ == "__main__":
    ASSETS.mkdir(parents=True, exist_ok=True)
    make_albedo()
    make_studio()
    make_spheres()
