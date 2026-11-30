#!/usr/bin/env python3
"""Generate a clean 48x48 Material 3 Expressive blue Crescent Moon icon for Moonsky3DS."""
import math
import struct
import zlib

W, H = 48, 48

def clamp(v, lo=0.0, hi=1.0):
    return max(lo, min(hi, v))

def lerp(a, b, t):
    return a + (b - a) * t

def smoothstep(edge0, edge1, x):
    t = clamp((x - edge0) / (edge1 - edge0))
    return t * t * (3.0 - 2.0 * t)

def blend(bg, fg, alpha):
    a = clamp(alpha)
    return (
        lerp(bg[0], fg[0], a),
        lerp(bg[1], fg[1], a),
        lerp(bg[2], fg[2], a),
    )

def sd_rounded_box(px, py, bx, by, r):
    qx = abs(px) - bx + r
    qy = abs(py) - by + r
    return math.hypot(max(qx, 0.0), max(qy, 0.0)) + min(max(qx, qy), 0.0) - r

def sd_circle(px, py, cx, cy, r):
    return math.hypot(px - cx, py - cy) - r

def render():
    rows = []
    for y in range(H):
        row = bytearray([0])
        for x in range(W):
            # 2x2 supersampling for crisp anti-aliased edges
            acc = [0.0, 0.0, 0.0]
            for sy in (-0.25, 0.25):
                for sx in (-0.25, 0.25):
                    px = (x + 0.5 + sx) - W * 0.5
                    py = (y + 0.5 + sy) - H * 0.5
                    u = (x + 0.5 + sx) / W
                    v = (y + 0.5 + sy) / H

                    # Deep M3E sapphire-to-azure expressive gradient background
                    bg_top = (12.0, 78.0, 224.0)     # #0C4EE0
                    bg_bot = (10.0, 154.0, 255.0)    # #0A9AFF
                    t = clamp(u * 0.40 + v * 0.80)
                    col = (
                        lerp(bg_top[0], bg_bot[0], t),
                        lerp(bg_top[1], bg_bot[1], t),
                        lerp(bg_top[2], bg_bot[2], t),
                    )

                    # Soft luminous glow behind moon
                    glow = math.exp(-(((px + 1.5) ** 2 + (py + 1.0) ** 2) / 340.0))
                    col = blend(col, (140.0, 220.0, 255.0), glow * 0.38)

                    # Clean M3E squircle rim
                    d_box = sd_rounded_box(px, py, 22.5, 22.5, 11.5)
                    if d_box > 0.0:
                        col = blend(col, (6.0, 24.0, 68.0), smoothstep(0.0, 1.5, d_box))
                    else:
                        rim = smoothstep(-2.0, -0.3, d_box)
                        col = blend(col, (180.0, 230.0, 255.0), rim * 0.30)

                    # Simple iconic Crescent Moon (outer circle minus offset inner circle)
                    # Soft drop shadow
                    d_sh = max(sd_circle(px, py - 1.6, 0.0, 0.0, 13.5),
                               -sd_circle(px, py - 1.6, 6.2, -3.6, 11.4))
                    col = blend(col, (4.0, 24.0, 82.0), (1.0 - smoothstep(-1.2, 2.4, d_sh)) * 0.30)

                    d_moon = max(sd_circle(px, py, 0.0, 0.0, 13.5),
                                 -sd_circle(px, py, 6.2, -3.6, 11.4))
                    moon_alpha = 1.0 - smoothstep(-0.65, 0.65, d_moon)
                    moon_tint = (
                        lerp(255.0, 226.0, clamp((py + 14.0) / 28.0)),
                        lerp(255.0, 243.0, clamp((py + 14.0) / 28.0)),
                        255.0,
                    )
                    col = blend(col, moon_tint, moon_alpha)

                    for i in range(3):
                        acc[i] += col[i] * 0.25
            row.extend([int(clamp(acc[0] / 255.0) * 255),
                        int(clamp(acc[1] / 255.0) * 255),
                        int(clamp(acc[2] / 255.0) * 255)])
        rows.append(bytes(row))

    def png_chunk(ctype, data):
        chunk = ctype + data
        return struct.pack(">I", len(data)) + chunk + struct.pack(">I", zlib.crc32(chunk) & 0xffffffff)

    raw = b"".join(rows)
    ihdr = struct.pack(">IIBBBBB", W, H, 8, 2, 0, 0, 0)
    png = b"\x89PNG\r\n\x1a\n" + png_chunk(b"IHDR", ihdr) + png_chunk(b"IDAT", zlib.compress(raw, 9)) + png_chunk(b"IEND", b"")
    with open("icon.png", "wb") as f:
        f.write(png)
    print(f"Generated crescent moon icon.png ({len(png)} bytes)")

if __name__ == "__main__":
    render()
