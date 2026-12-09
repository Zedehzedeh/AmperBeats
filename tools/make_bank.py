#!/usr/bin/env python3
"""FM1DT-Sample-Bank (Referenz fuer die Sample-Werkstatt und die Tests).

Aufbau (little endian):
  0   "FDSB"  u16 Version 1  u16 Anzahl  u32 Gesamtgroesse  u32 CRC-32 (zlib) der Bytes 16 .. Ende
  16  bis 127 Eintraege zu 32 Bytes: Name (12, mit 0 aufgefuellt), u32 Anfang, u32 Werte, u32 Abtastrate,
      u8 Format (0: 16 Bit, 1: 4-Bit-IMA-ADPCM), u8 Merker (Bit 0: Schleife ueber das ganze Sample), u16 0, u32 0
  4096 die Daten, jedes Sample auf 4 Bytes ausgerichtet.
4 Bit: Bloecke zu 256 Werten, je 132 Bytes: int16 Wert 0, u8 Index, u8 0, dann die Werte 1..255 als Halbbytes
(das niedrige zuerst; das letzte Halbbyte bleibt 0).
"""
import struct
import zlib

HEAD = 4096
STEP = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
        107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
        876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871,
        5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623,
        27086, 29794, 32767]
IDX = [-1, -1, -1, -1, 2, 4, 6, 8]


def _step(pred, idx, nib):
    st = STEP[idx]
    d = st >> 3
    if nib & 4: d += st
    if nib & 2: d += st >> 1
    if nib & 1: d += st >> 2
    pred = pred - d if nib & 8 else pred + d
    pred = max(-32768, min(32767, pred))
    idx = max(0, min(88, idx + IDX[nib & 7]))
    return pred, idx


def ima_encode(x):
    """int16-Werte -> Bytes (Bloecke zu 256 Werten)"""
    out = bytearray()
    idx = 0
    for b0 in range(0, len(x), 256):
        blk = list(x[b0:b0 + 256]) + [0] * max(0, 256 - len(x[b0:b0 + 256]))
        pred = blk[0]
        out += struct.pack("<hBB", pred, idx, 0)
        nibs = []
        for v in blk[1:]:
            diff = v - pred
            st = STEP[idx]
            nib = 0
            if diff < 0:
                nib = 8
                diff = -diff
            if diff >= st: nib |= 4; diff -= st
            if diff >= st >> 1: nib |= 2; diff -= st >> 1
            if diff >= st >> 2: nib |= 1
            pred, idx = _step(pred, idx, nib)
            nibs.append(nib)
        nibs.append(0)
        out += bytes(nibs[k] | nibs[k + 1] << 4 for k in range(0, 256, 2))
    return bytes(out)


def ima_decode(data, frames):
    out = []
    for b0 in range(0, len(data), 132):
        b = data[b0:b0 + 132]
        pred, idx = struct.unpack_from("<hB", b)
        out.append(pred)
        for i in range(1, 256):
            nib = (b[4 + (i - 1) // 2] >> (((i - 1) & 1) * 4)) & 15
            pred, idx = _step(pred, idx, nib)
            out.append(pred)
    return out[:frames]


def build(samples):
    """samples: [(Name, [int16], Abtastrate, Format 0/1, Merker)] -> die Bank (bytes)"""
    assert len(samples) <= 127
    data = bytearray()
    ents = []
    for name, x, rate, fmt, flags in samples:
        off = HEAD + len(data)
        blob = struct.pack(f"<{len(x)}h", *x) if fmt == 0 else ima_encode(x)
        data += blob + bytes((-len(blob)) % 4)
        ents.append(struct.pack("<12sIIIBBHI", name.encode()[:12], off, len(x), int(round(rate)), fmt, flags, 0, 0))
    head = bytearray(HEAD)
    total = HEAD + len(data)
    struct.pack_into("<4sHHI", head, 0, b"FDSB", 1, len(samples), total)
    for i, e in enumerate(ents):
        head[16 + 32 * i:48 + 32 * i] = e
    crc = zlib.crc32(bytes(head[16:]) + bytes(data)) & 0xFFFFFFFF
    struct.pack_into("<I", head, 12, crc)
    return bytes(head) + bytes(data)
