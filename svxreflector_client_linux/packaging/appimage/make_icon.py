#!/usr/bin/env python3
"""Render svxreflector-client-linux.png (256x256 RGBA) with the standard library.

The artwork matches svxreflector-client-linux.svg: a rounded deep-blue tile with
three mirrored signal arcs and an amber centre dot. It is original project
artwork; no external image assets or fonts are used.

Usage: python3 make_icon.py [output.png] [size]
"""

import math
import struct
import sys
import zlib

BG_TOP = (0x0D, 0x24, 0x38)
BG_BOTTOM = (0x1A, 0x4A, 0x68)
FG = (0xF5, 0xF8, 0xFA)
DOT = (0xFF, 0xB6, 0x48)

TILE_X0 = TILE_Y0 = 8.0
TILE_X1 = TILE_Y1 = 248.0
TILE_R = 52.0

CENTRE = 128.0
DOT_R = 13.0
ARC_RADII = (34.0, 58.0, 82.0)
ARC_WIDTH = 13.0
ARC_HALF = math.radians(52.0)

SUPERSAMPLE = 4


def in_rounded_rect(x, y):
    if x < TILE_X0 or x > TILE_X1 or y < TILE_Y0 or y > TILE_Y1:
        return False
    qx = min(max(x, TILE_X0 + TILE_R), TILE_X1 - TILE_R)
    qy = min(max(y, TILE_Y0 + TILE_R), TILE_Y1 - TILE_R)
    return (x - qx) ** 2 + (y - qy) ** 2 <= TILE_R * TILE_R


def arc_endpoints(radius):
    dx = radius * math.cos(ARC_HALF)
    dy = radius * math.sin(ARC_HALF)
    return ((CENTRE + dx, CENTRE - dy), (CENTRE + dx, CENTRE + dy))


def in_arc(x, y):
    dx = x - CENTRE
    dy = y - CENTRE
    dist = math.hypot(dx, dy)
    for radius in ARC_RADII:
        if abs(dist - radius) <= ARC_WIDTH / 2.0:
            angle = math.atan2(dy, dx)
            if abs(angle) <= ARC_HALF or abs(angle) >= math.pi - ARC_HALF:
                return True
        for ex, ey in arc_endpoints(radius):
            if math.hypot(x - ex, y - ey) <= ARC_WIDTH / 2.0:
                return True
    return False


def render(size):
    scale = size / 256.0
    samples = SUPERSAMPLE
    total = samples * samples
    rows = []
    for py in range(size):
        row = bytearray()
        for px in range(size):
            alpha_sum = 0.0
            r_sum = g_sum = b_sum = 0.0
            for sy in range(samples):
                for sx in range(samples):
                    x = (px + (sx + 0.5) / samples) / scale
                    y = (py + (sy + 0.5) / samples) / scale
                    if not in_rounded_rect(x, y):
                        continue
                    alpha_sum += 1.0
                    t = ((x - TILE_X0) + (y - TILE_Y0)) / (
                        (TILE_X1 - TILE_X0) + (TILE_Y1 - TILE_Y0)
                    )
                    if math.hypot(x - CENTRE, y - CENTRE) <= DOT_R:
                        colour = DOT
                    elif in_arc(x, y):
                        colour = FG
                    else:
                        colour = tuple(
                            BG_TOP[i] + (BG_BOTTOM[i] - BG_TOP[i]) * t for i in range(3)
                        )
                    r_sum += colour[0]
                    g_sum += colour[1]
                    b_sum += colour[2]
            alpha = alpha_sum / total
            if alpha_sum:
                row += bytes(
                    (
                        round(r_sum / alpha_sum),
                        round(g_sum / alpha_sum),
                        round(b_sum / alpha_sum),
                        round(alpha * 255.0),
                    )
                )
            else:
                row += b"\x00\x00\x00\x00"
        rows.append(bytes(row))
    return rows


def chunk(tag, payload):
    return (
        struct.pack(">I", len(payload))
        + tag
        + payload
        + struct.pack(">I", zlib.crc32(tag + payload) & 0xFFFFFFFF)
    )


def write_png(path, size, rows):
    header = struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)
    raw = b"".join(b"\x00" + row for row in rows)
    data = (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", header)
        + chunk(b"IDAT", zlib.compress(raw, 9))
        + chunk(b"IEND", b"")
    )
    with open(path, "wb") as handle:
        handle.write(data)


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else "svxreflector-client-linux.png"
    size = int(sys.argv[2]) if len(sys.argv) > 2 else 256
    write_png(out, size, render(size))
    print(f"wrote {out} ({size}x{size})")


if __name__ == "__main__":
    main()