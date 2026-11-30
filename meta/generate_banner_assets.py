#!/usr/bin/env python3
"""Generate 256x128 Material 3 Expressive blue HOME Menu banner.png and audio.wav for Moonsky3DS CIA."""
import math
import os
import struct
import wave
import zlib

os.makedirs("meta", exist_ok=True)

def clamp(v, lo=0.0, hi=1.0):
    return max(lo, min(hi, v))

def lerp(a, b, t):
    return a + (b - a) * t

def smoothstep(e0, e1, x):
    t = clamp((x - e0) / (e1 - e0))
    return t * t * (3.0 - 2.0 * t)

def blend(bg, fg, a):
    a = clamp(a)
    return (lerp(bg[0], fg[0], a), lerp(bg[1], fg[1], a), lerp(bg[2], fg[2], a))

def sd_rounded_box(px, py, bx, by, r):
    qx = abs(px) - bx + r
    qy = abs(py) - by + r
    return math.hypot(max(qx, 0.0), max(qy, 0.0)) + min(max(qx, qy), 0.0) - r

def sd_circle(px, py, cx, cy, r):
    return math.hypot(px - cx, py - cy) - r

def sd_ellipse(px, py, cx, cy, rx, ry, rot=0.0):
    dx, dy = px - cx, py - cy
    c, s = math.cos(rot), math.sin(rot)
    lx, ly = dx * c + dy * s, -dx * s + dy * c
    k0 = math.hypot(lx / rx, ly / ry)
    if k0 == 0:
        return -min(rx, ry)
    k1 = math.hypot(lx / (rx * rx), ly / (ry * ry))
    return k0 * (k0 - 1.0) / k1

def make_banner_png(path="meta/banner.png"):
    W, H = 256, 128
    rows = []
    for y in range(H):
        row = bytearray([0])
        for x in range(W):
            u = (x + 0.5) / W
            v = (y + 0.5) / H
            px = (x + 0.5) - W * 0.5
            py = (y + 0.5) - H * 0.5

            # M3E deep cobalt to vibrant azure diagonal gradient
            t = clamp(u * 0.55 + v * 0.65)
            col = (
                lerp(10.0, 12.0, t),
                lerp(72.0, 158.0, t),
                lerp(218.0, 255.0, t),
            )

            # Expressive floating translucent M3E tonal orbs
            orbs = [
                (-92.0, -34.0, 34.0, 0.14),
                (96.0, 36.0, 42.0, 0.16),
                (76.0, -40.0, 24.0, 0.12),
                (-74.0, 42.0, 28.0, 0.10),
            ]
            for ox, oy, orad, oa in orbs:
                d = sd_circle(px, py, ox, oy, orad)
                col = blend(col, (180.0, 232.0, 255.0), (1.0 - smoothstep(-1.5, 1.5, d)) * oa)

            # Soft central halo behind emblem
            glow = math.exp(-((px * px + (py + 2.0) ** 2) / 3600.0))
            col = blend(col, (150.0, 224.0, 255.0), glow * 0.42)

            # M3E rounded card bezel
            d_card = sd_rounded_box(px, py, 118.0, 56.0, 20.0)
            if d_card > 0.0:
                col = blend(col, (6.0, 22.0, 62.0), smoothstep(0.0, 2.0, d_card) * 0.72)
            else:
                rim = smoothstep(-3.0, -0.5, d_card)
                col = blend(col, (185.0, 234.0, 255.0), rim * 0.35)

            # Crescent moon behind butterfly
            d_m1 = sd_circle(px, py, 14.0, -14.0, 28.0)
            d_m2 = sd_circle(px, py, 26.0, -22.0, 24.0)
            d_moon = max(d_m1, -d_m2)
            col = blend(col, (200.0, 238.0, 255.0), (1.0 - smoothstep(-1.0, 1.0, d_moon)) * 0.48)

            # Expressive butterfly emblem centered
            ax = abs(px)
            d_up = sd_ellipse(ax, py, 20.0, -8.5, 22.5, 15.0, rot=-0.42)
            d_lo = sd_ellipse(ax, py, 15.0, 12.5, 15.5, 11.2, rot=0.38)
            k = 6.5
            h = clamp(0.5 + 0.5 * (d_lo - d_up) / k)
            d_wing = lerp(d_lo, d_up, h) - k * h * (1.0 - h)
            d_body = sd_ellipse(px, py, 0.0, 3.0, 4.8, 16.0, 0.0)
            d_bf = min(d_wing, d_body)

            # Soft shadow
            d_up_s = sd_ellipse(ax, py - 4.0, 20.0, -8.5, 22.5, 15.0, rot=-0.42)
            d_lo_s = sd_ellipse(ax, py - 4.0, 15.0, 12.5, 15.5, 11.2, rot=0.38)
            hs = clamp(0.5 + 0.5 * (d_lo_s - d_up_s) / k)
            d_sh = min(lerp(d_lo_s, d_up_s, hs) - k * hs * (1.0 - hs),
                       sd_ellipse(px, py - 4.0, 0.0, 3.0, 4.8, 16.0, 0.0))
            col = blend(col, (4.0, 24.0, 84.0), (1.0 - smoothstep(-3.0, 6.0, d_sh)) * 0.30)

            bf_a = 1.0 - smoothstep(-0.9, 0.9, d_bf)
            bf_tint = (
                lerp(255.0, 226.0, clamp((py + 28.0) / 56.0)),
                lerp(255.0, 243.0, clamp((py + 28.0) / 56.0)),
                255.0,
            )
            col = blend(col, bf_tint, bf_a)

            # Subtle M3E pill badge at bottom center
            d_pill = sd_rounded_box(px, py - 44.0, 46.0, 6.5, 6.5)
            col = blend(col, (255.0, 255.0, 255.0), (1.0 - smoothstep(-0.8, 0.8, d_pill)) * 0.25)

            row.extend([int(clamp(col[0] / 255.0) * 255),
                        int(clamp(col[1] / 255.0) * 255),
                        int(clamp(col[2] / 255.0) * 255)])
        rows.append(bytes(row))

    def png_chunk(ctype, data):
        chunk = ctype + data
        return struct.pack(">I", len(data)) + chunk + struct.pack(">I", zlib.crc32(chunk) & 0xffffffff)

    raw = b"".join(rows)
    ihdr = struct.pack(">IIBBBBB", W, H, 8, 2, 0, 0, 0)
    png = b"\x89PNG\r\n\x1a\n" + png_chunk(b"IHDR", ihdr) + png_chunk(b"IDAT", zlib.compress(raw, 9)) + png_chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)
    print(f"Generated {path} ({len(png)} bytes)")

def make_banner_wav(path="meta/audio.wav"):
    sr = 22050
    dur = 1.35
    n = int(sr * dur)
    # Bright expressive major-9th bell arpeggio (C5 - E5 - G5 - B5 - D6)
    notes = [
        (0.00, 523.25, 0.35),
        (0.11, 659.25, 0.32),
        (0.22, 783.99, 0.32),
        (0.34, 987.77, 0.30),
        (0.47, 1174.66, 0.34),
    ]
    samples = bytearray()
    for i in range(n):
        t = i / sr
        lval = 0.0
        rval = 0.0
        for idx, (start, freq, amp) in enumerate(notes):
            if t >= start:
                dt = t - start
                env = min(1.0, dt / 0.012) * math.exp(-dt * 4.2)
                tone = (math.sin(2.0 * math.pi * freq * dt) * 0.72 +
                        math.sin(2.0 * math.pi * freq * 2.0 * dt) * 0.20 * math.exp(-dt * 7.0) +
                        math.sin(2.0 * math.pi * freq * 3.0 * dt) * 0.08 * math.exp(-dt * 11.0))
                pan = 0.35 + 0.30 * (idx / 4.0)
                lval += tone * env * amp * (1.0 - pan * 0.3)
                rval += tone * env * amp * (0.7 + pan * 0.3)
        # Fade tail cleanly
        if t > dur - 0.15:
            fade = max(0.0, (dur - t) / 0.15)
            lval *= fade
            rval *= fade
        li = int(max(-32767, min(32767, lval * 24000.0)))
        ri = int(max(-32767, min(32767, rval * 24000.0)))
        samples.extend(struct.pack("<hh", li, ri))

    with wave.open(path, "wb") as wf:
        wf.setnchannels(2)
        wf.setsampwidth(2)
        wf.setframerate(sr)
        wf.writeframes(bytes(samples))
    print(f"Generated {path} ({os.path.getsize(path)} bytes)")

if __name__ == "__main__":
    make_banner_png()
    make_banner_wav()
