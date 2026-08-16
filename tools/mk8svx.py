"""Generate a handful of short IFF 8SVX one-shots, so the disk plays something
straight out of the box. Replace them with your own samples."""

import math
import struct

RATE = 11025


def _iff8svx(samples, rate=RATE, name=None):
    body = bytes((s + 256) & 0xFF for s in samples)     # 8 bit signed
    vhdr = struct.pack(">IIIHBBi", len(body), 0, 0, rate, 1, 0, 0x10000)
    assert len(vhdr) == 20

    chunks = b"VHDR" + struct.pack(">I", len(vhdr)) + vhdr
    if name:
        nb = name.encode("latin-1")
        chunks += b"NAME" + struct.pack(">I", len(nb)) + nb + (b"\0" if len(nb) & 1 else b"")
    chunks += b"BODY" + struct.pack(">I", len(body)) + body + (b"\0" if len(body) & 1 else b"")

    return b"FORM" + struct.pack(">I", 4 + len(chunks)) + b"8SVX" + chunks


def _clip(v):
    return max(-127, min(127, int(round(v))))


def ping(dur=0.55, freq=880.0, amp=105):
    n = int(RATE * dur)
    return [_clip(amp * math.exp(-4.5 * i / n) *
                  (math.sin(2 * math.pi * freq * i / RATE) +
                   0.35 * math.sin(4 * math.pi * freq * i / RATE)))
            for i in range(n)]


def blip(dur=0.16, freq=520.0, amp=95):
    n = int(RATE * dur)
    out = []
    for i in range(n):
        sq = 1.0 if (i * freq / RATE) % 1.0 < 0.5 else -1.0
        out.append(_clip(amp * sq * math.exp(-9.0 * i / n)))
    return out


def chirp(dur=0.45, f0=300.0, f1=1500.0, amp=100):
    n = int(RATE * dur)
    out, phase = [], 0.0
    for i in range(n):
        f = f0 + (f1 - f0) * (i / n)
        phase += 2 * math.pi * f / RATE
        env = math.sin(math.pi * i / n) ** 0.6          # fade in and out
        out.append(_clip(amp * env * math.sin(phase)))
    return out


DEMOS = {
    "Ping.iff":  ("Ping",  ping),
    "Blip.iff":  ("Blip",  blip),
    "Chirp.iff": ("Chirp", chirp),
}


def write_demos(dest_dir):
    import os
    paths = []
    for fname, (name, gen) in DEMOS.items():
        p = os.path.join(dest_dir, fname)
        with open(p, "wb") as f:
            f.write(_iff8svx(gen(), name=name))
        paths.append(p)
    return sorted(paths)
