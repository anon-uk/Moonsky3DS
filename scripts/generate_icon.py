#!/usr/bin/env python3
"""Generate a crisp 48x48 Material 3 Expressive blue icon for Moonsky3DS."""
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

def sd_ellipse(px, py, cx, cy, rx, ry, rot=0.0):
    dx = px - cx
    dy = py - cy
    c, s = math.cos(rot), math.sin(rot)
    lx = dx * c + dy * s
    ly = -dx * s + dy * c
    k0 = math.hypot(lx / rx, ly / ry)
    if k0 == 0:
        return -min(rx, ry)
    k1 = math.hypot(lx / (rx * rx), ly / (ry * ry))
    return k0 * (k0 - 1.0) / k1

def render():
    rows = []
    for y in range(H):
        row = bytearray([0])
        for x in range(W):
            # Supersample 2x2 for crisp anti-aliasing
            acc = [0.0, 0.0, 0.0]
            for sy in (-0.25, 0.25):
                for sx in (-0.25, 0.25):
                    px = (x + 0.5 + sx) - W * 0.5
                    py = (y + 0.5 + sy) - H * 0.5
                    u = (x + 0.5 + sx) / W
                    v = (y + 0.5 + sy) / H

                    # Deep M3E cobalt-to-azure expressive gradient background
                    bg_top = (14.0, 95.0, 238.0)     # #0E5FEE
                    bg_bot = (0.0, 148.0, 255.0)     # #0094FF
                    t = clamp(u * 0.45 + v * 0.75)
                    col = (
                        lerp(bg_top[0], bg_bot[0], t),
                        lerp(bg_top[1], bg_bot[1], t),
                        lerp(bg_top[2], bg_bot[2], t),
                    )

                    # Soft luminous glow behind center
                    glow = math.exp(-((px * px + (py + 2.0) ** 2) / 360.0))
                    col = blend(col, (120.0, 210.0, 255.0), glow * 0.35)

                    # Outer squircle frame subtle rim
                    d_box = sd_rounded_box(px, py, 22.5, 22.5, 11.0)
                    if d_box > 0.0:
                        col = blend(col, (8.0, 32.0, 82.0), smoothstep(0.0, 1.5, d_box))
                    else:
                        rim = smoothstep(-2.2, -0.4, d_box)
                        col = blend(col, (165.0, 222.0, 255.0), rim * 0.28)

                    # Subtle M3E crescent moon behind wings (top-right)
                    d_moon_outer = sd_circle(px, py, 5.5, -6.5, 11.5)
                    d_moon_cut = sd_circle(px, py, 10.0, -9.5, 9.8)
                    d_moon = max(d_moon_outer, -d_moon_cut)
                    moon_alpha = 1.0 - smoothstep(-0.7, 0.7, d_moon)
                    col = blend(col, (186.0, 230.0, 255.0), moon_alpha * 0.42)

                    # Expressive Bluesky butterfly silhouette (symmetric in X)
                    ax = abs(px)
                    # Upper wing
                    d_up = sd_ellipse(ax, py, 8.2, -3.5, 9.2, 6.2, rot=-0.42)
                    # Lower wing
                    d_lo = sd_ellipse(ax, py, 6.2, 5.2, 6.4, 4.6, rot=0.38)
                    # Smooth union of wings
                    k = 2.8
                    h = clamp(0.5 + 0.5 * (d_lo - d_up) / k)
                    d_wing = lerp(d_lo, d_up, h) - k * h * (1.0 - h)
                    # Body notch at top/bottom
                    d_body = sd_ellipse(px, py, 0.0, 1.2, 2.1, 6.8, 0.0)
                    d_bf = min(d_wing, d_body)

                    # Soft drop shadow
                    ax_s = abs(px)
                    d_up_s = sd_ellipse(ax_s, py - 1.8, 8.2, -3.5, 9.2, 6.2, rot=-0.42)
                    d_lo_s = sd_ellipse(ax_s, py - 1.8, 6.2, 5.2, 6.4, 4.6, rot=0.38)
                    hs = clamp(0.5 + 0.5 * (d_lo_s - d_up_s) / k)
                    d_sh = min(lerp(d_lo_s, d_up_s, hs) - k * hs * (1.0 - hs),
                               sd_ellipse(px, py - 1.8, 0.0, 1.2, 2.1, 6.8, 0.0))
                    sh_alpha = (1.0 - smoothstep(-1.5, 2.5, d_sh)) * 0.28
                    col = blend(col, (4.0, 28.0, 96.0), sh_alpha)

                    bf_alpha = 1.0 - smoothstep(-0.65, 0.65, d_bf)
                    bf_tint = (
                        lerp(255.0, 224.0, clamp((py + 12.0) / 24.0)),
                        lerp(255.0, 242.0, clamp((py + 12.0) / 24.0)),
                        255.0,
                    )
                    col = blend(col, bf_tint, bf_alpha)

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
    png = b"\x89PNG\r\n\x1a\n"
    png += png_chunk(b"IHDR", ihdr)
    png += png_chunk(b"IDAT", zlib.compress(raw, 9))
    png += png_chunk(b"IEND", b"")
    with open("icon.png", "wb") as f:
        f.write(png)
    print(f"Generated icon.png ({len(png)} bytes)")

if __name__ == "__main__":
    render()
