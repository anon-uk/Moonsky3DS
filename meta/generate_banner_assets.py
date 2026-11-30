#!/usr/bin/env python3
"""Generate 256x128 Material 3 Expressive blue Crescent Moon HOME Menu banner.png and audio.wav."""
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

            # M3E sapphire-to-azure gradient
            t = clamp(u * 0.55 + v * 0.65)
            col = (
                lerp(10.0, 12.0, t),
                lerp(68.0, 156.0, t),
                lerp(216.0, 255.0, t),
            )

            # Soft ambient expressive tonal circles
            orbs = [
                (-92.0, -34.0, 34.0, 0.13),
                (96.0, 36.0, 42.0, 0.14),
                (76.0, -38.0, 22.0, 0.10),
            ]
            for ox, oy, orad, oa in orbs:
                d = sd_circle(px, py, ox, oy, orad)
                col = blend(col, (180.0, 232.0, 255.0), (1.0 - smoothstep(-1.5, 1.5, d)) * oa)

            # Central soft moonlight aura
            glow = math.exp(-(((px + 4.0) ** 2 + py ** 2) / 3400.0))
            col = blend(col, (150.0, 224.0, 255.0), glow * 0.42)

            # Clean M3E rounded card bezel
            d_card = sd_rounded_box(px, py, 118.0, 56.0, 20.0)
            if d_card > 0.0:
                col = blend(col, (6.0, 22.0, 62.0), smoothstep(0.0, 2.0, d_card) * 0.72)
            else:
                rim = smoothstep(-3.0, -0.5, d_card)
                col = blend(col, (185.0, 234.0, 255.0), rim * 0.35)

            # Simple iconic Crescent Moon emblem centered
            d_sh = max(sd_circle(px, py - 3.5, 0.0, 0.0, 33.0),
                       -sd_circle(px, py - 3.5, 15.0, -8.5, 28.0))
            col = blend(col, (4.0, 22.0, 78.0), (1.0 - smoothstep(-2.5, 5.5, d_sh)) * 0.30)

            d_moon = max(sd_circle(px, py, 0.0, 0.0, 33.0),
                         -sd_circle(px, py, 15.0, -8.5, 28.0))
            moon_a = 1.0 - smoothstep(-0.85, 0.85, d_moon)
            moon_tint = (
                lerp(255.0, 224.0, clamp((py + 34.0) / 68.0)),
                lerp(255.0, 242.0, clamp((py + 34.0) / 68.0)),
                255.0,
            )
            col = blend(col, moon_tint, moon_a)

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
    print(f"Generated crescent moon {path} ({len(png)} bytes)")

def make_banner_wav(path="meta/audio.wav"):
    sr = 22050
    dur = 1.35
    n = int(sr * dur)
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
