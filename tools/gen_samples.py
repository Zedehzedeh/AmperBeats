#!/usr/bin/env python3
"""Erzeugt die 8 eingebauten Test-Samples (22050 Hz, 16 Bit, mono) als C-Datei.  gen_samples.py OUT.c"""
import math, random, sys
SR = 22050
random.seed(1)
def env(t, d): return math.exp(-t / d)
def noise(): return random.uniform(-1, 1)
class HP:
    def __init__(s, f): s.a = 1 / (1 + 2 * math.pi * f / SR); s.x = s.y = 0
    def __call__(s, x): s.y = s.a * (s.y + x - s.x); s.x = x; return s.y
class BP:  # einfache Resonanz (Zustandsvariablenfilter)
    def __init__(s, f, q): s.f = 2 * math.sin(math.pi * f / SR); s.q = 1 / q; s.l = s.b = 0
    def __call__(s, x):
        s.l += s.f * s.b; h = x - s.l - s.q * s.b; s.b += s.f * h; return s.b
def kick(n):
    out, ph = [], 0
    for i in range(n):
        t = i / SR; f = 45 + 110 * math.exp(-t / 0.04); ph += 2 * math.pi * f / SR
        out.append(math.sin(ph) * env(t, 0.18) + (0.4 * noise() * env(t, 0.003)))
    return out
def snare(n):
    hp, out, ph = HP(1200), [], 0
    for i in range(n):
        t = i / SR; ph += 2 * math.pi * 185 / SR
        out.append(0.55 * math.sin(ph) * env(t, 0.06) + 0.7 * hp(noise()) * env(t, 0.09))
    return out
def hat(n, d):
    hp, hp2 = HP(6000), HP(6000)
    return [0.8 * hp2(hp(noise())) * env(i / SR, d) for i in range(n)]
def clap(n):
    bp, out = BP(1100, 1.5), []
    for i in range(n):
        t = i / SR
        e = max([env(t - o, 0.008) if t >= o else 0 for o in (0, 0.011, 0.022)] + [0.6 * env(t - 0.03, 0.09) if t >= 0.03 else 0])
        out.append(1.6 * bp(noise()) * e)
    return out
def tom(n):
    out, ph = [], 0
    for i in range(n):
        t = i / SR; f = 95 + 40 * math.exp(-t / 0.08); ph += 2 * math.pi * f / SR
        out.append(math.sin(ph) * env(t, 0.15))
    return out
def rim(n):
    bp = BP(1700, 8)
    return [3 * bp(noise() * env(i / SR, 0.002) + (1 if i == 0 else 0)) * env(i / SR, 0.02) for i in range(n)]
def synth(n):  # Ton C3 (130,81 Hz): saegezahnaehnlich, fuer chromatisches Spielen
    out, f = [], 130.81
    for i in range(n):
        t = i / SR
        s = sum(math.sin(2 * math.pi * f * k * t) / k for k in range(1, 40) if f * k < SR / 2)
        out.append(0.55 * s * (min(1, t / 0.005)) * (1 if t < 0.6 else env(t - 0.6, 0.06)))
    return out
SAMPLES = [("KICK", kick, 0.45), ("SNARE", snare, 0.30), ("CL HAT", lambda n: hat(n, 0.025), 0.08),
           ("OP HAT", lambda n: hat(n, 0.16), 0.45), ("CLAP", clap, 0.30), ("TOM", tom, 0.40),
           ("RIM", rim, 0.06), ("SYNTH C3", synth, 0.80)]
lines = ["/* erzeugt von gen_samples.py: 8 Test-Samples, 22050 Hz, 16 Bit, mono */", '#include "samples.h"', ""]
table = []
for idx, (name, fn, sec) in enumerate(SAMPLES):
    d = fn(int(sec * SR)); pk = max(abs(x) for x in d) or 1
    q = [max(-32767, min(32767, int(round(x / pk * 0.89 * 32767)))) for x in d]
    q[-64:] = [int(v * (63 - k) / 63) for k, v in enumerate(q[-64:])]   # sauberes Ende
    lines.append(f"static const int16_t s{idx}[{len(q)}] = {{")
    for k in range(0, len(q), 16): lines.append("    " + ", ".join(map(str, q[k:k + 16])) + ",")
    lines.append("};")
    table.append(f'    {{s{idx}, {len(q)}u, "{name}"}},')
lines += ["", "const smp_t SMP[SMP_N] = {"] + table + ["};", ""]
open(sys.argv[1], "w").write("\n".join(lines))
print("ok", sum(int(s[2] * SR) for s in SAMPLES) * 2, "Bytes")
