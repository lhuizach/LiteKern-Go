#!/usr/bin/env python3
# The product film's soundtrack: original, synthesized here (no samples, no one else's music).
# 100 BPM, 11.5 bars = 27.6 s; tools/film/render.py cuts on the same beats (keep BPM and the bars in step).
#   python tools/film/music.py OUTDIR       -> OUTDIR/film-32k.wav (the preview) and film-16k.wav (the phone)
import math, os, random, struct, sys, wave
from array import array

SR = 32000
BPM = 100
BEAT = 60 / BPM                 # 0.6 s
BAR = 4 * BEAT                  # 2.4 s
LENGTH = 11.5 * BAR             # 27.6 s
N = int(SR * LENGTH)
rng = random.Random(12)

dry = array("f", bytes(4 * N))      # straight to the mix
wet = array("f", bytes(4 * N))      # through the reverb too
bass_bus = array("f", bytes(4 * N))  # ducked by the kick


def midi(n):
    return 440.0 * 2 ** ((n - 69) / 12)


def at(bar, beat=0.0):
    return bar * BAR + beat * BEAT


def put(buf, t0, sig, gain=1.0):
    a = int(t0 * SR)
    for i, v in enumerate(sig):
        j = a + i
        if 0 <= j < N:
            buf[j] += v * gain


def env_adsr(n, a, d, s, r, length):
    """Per-sample envelope list: attack, decay to sustain, release after `length` seconds."""
    out = []
    A, D, L, R = int(a * SR) or 1, int(d * SR) or 1, int(length * SR), int(r * SR) or 1
    for i in range(n):
        if i < A:
            e = i / A
        elif i < A + D:
            e = 1 - (1 - s) * (i - A) / D
        else:
            e = s
        if i > L:
            e *= max(0.0, 1 - (i - L) / R)
        out.append(e)
    return out


# --- instruments -------------------------------------------------------------------------------------

KICKS = []                      # when each kick lands: the bass ducks under them


def kick(t0, gain=1.0, big=False):
    KICKS.append(t0)
    n = int((0.5 if big else 0.32) * SR)
    ph, sig = 0.0, []
    for i in range(n):
        t = i / SR
        f = 45 + 110 * math.exp(-t * 28)
        ph += f / SR
        e = math.exp(-t * (5 if big else 9))
        v = math.sin(2 * math.pi * ph) * e
        if i < 60:
            v += (rng.random() * 2 - 1) * 0.5 * (1 - i / 60)      # the click
        sig.append(math.tanh(v * 1.6))
    put(dry, t0, sig, 0.9 * gain)


def noise_hit(t0, dur, decay, lo, hi, gain, buf=None, sweep=None):
    """Noise through a state-variable band pass; sweep=(f0, f1) slides its centre."""
    n = int(dur * SR)
    low = band = 0.0
    sig = []
    for i in range(n):
        t = i / SR
        fc = (sweep[0] + (sweep[1] - sweep[0]) * (i / n) ** 2) if sweep else (lo + hi) / 2
        f = 2 * math.sin(math.pi * min(fc, SR / 6) / SR)
        q = 0.6 if sweep else max(0.3, min(1.4, (hi - lo) / ((lo + hi) / 2)))
        x = rng.random() * 2 - 1
        low += f * band
        high = x - low - q * band
        band += f * high
        e = math.exp(-t * decay) if decay else 1.0
        sig.append(band * e)
    put(buf if buf is not None else dry, t0, sig, gain)


def clap(t0, gain=1.0):
    for k, off in enumerate((0, 0.011, 0.023)):
        noise_hit(t0 + off, 0.25 if k == 2 else 0.03, 14 if k == 2 else 60, 900, 2600, 0.55 * gain, wet)


def hat(t0, gain=1.0, open_=False):
    noise_hit(t0, 0.18 if open_ else 0.05, 14 if open_ else 70, 7000, 11000, 0.22 * gain)


def pluck(t0, note, dur, gain, buf=None, bright=1.0):
    n = int((dur + 0.25) * SR)
    f = midi(note)
    ph, lp, sig = 0.0, 0.0, []
    for i in range(n):
        t = i / SR
        ph += f / SR
        x = ph % 1.0
        v = 0.6 * (2 * x - 1) + 0.4 * (1 if x < 0.5 else -1)      # saw + square
        cut = (300 + 5200 * bright * math.exp(-t * 9)) / SR
        lp += min(1.0, 2 * math.pi * cut) * (v - lp)
        e = math.exp(-t * 7) * min(1, t * 400) * (1 if t < dur else math.exp(-(t - dur) * 30))
        sig.append(lp * e)
    put(buf if buf is not None else wet, t0, sig, gain)


def bell(t0, note, gain, decay=1.6):
    n = int(3.0 * SR)
    f = midi(note)
    sig = []
    for i in range(n):
        t = i / SR
        m = math.sin(2 * math.pi * f * 3.5 * t) * 2.2 * math.exp(-t * 3)
        v = math.sin(2 * math.pi * f * t + m) * math.exp(-t * decay) * min(1, t * 800)
        sig.append(v)
    put(wet, t0, sig, gain)


def pad(t0, notes, dur, gain, cut0=400, cut1=2400, attack=0.4, release=0.8):
    """Detuned saws, slow low pass sweep: the chord bed."""
    n = int((dur + release) * SR)
    env = env_adsr(n, attack, 0.3, 0.85, release, dur)
    oscs = [(midi(nt) * d, rng.random()) for nt in notes for d in (0.996, 1.0, 1.005)]
    lp1 = lp2 = 0.0
    sig = []
    phs = [p for _, p in oscs]
    incs = [f / SR for f, _ in oscs]
    k = len(oscs)
    for i in range(n):
        s = 0.0
        for j in range(k):
            phs[j] += incs[j]
            s += (phs[j] % 1.0) * 2 - 1
        s /= k
        cut = cut0 + (cut1 - cut0) * min(1, i / (dur * SR))
        a = min(1.0, 2 * math.pi * cut / SR)
        lp1 += a * (s - lp1)
        lp2 += a * (lp1 - lp2)
        sig.append(lp2 * env[i])
    put(wet, t0, sig, gain)


def bass(t0, note, dur, gain):
    n = int(dur * SR)
    f = midi(note)
    ph, lp, sig = 0.0, 0.0, []
    for i in range(n):
        t = i / SR
        ph += f / SR
        v = (ph % 1.0) * 2 - 1
        sub = math.sin(2 * math.pi * ph)
        cut = (180 + 900 * math.exp(-t * 12)) / SR
        lp += min(1.0, 2 * math.pi * cut) * (v - lp)
        e = min(1, t * 300) * min(1, (n - i) / 200)
        sig.append((0.6 * lp + 0.7 * sub) * e)
    put(bass_bus, t0, sig, gain)


def boom(t0, gain=1.0):
    """The impact: a long sub drop and a burst of air."""
    n = int(1.6 * SR)
    ph, sig = 0.0, []
    for i in range(n):
        t = i / SR
        ph += (38 + 70 * math.exp(-t * 10)) / SR
        sig.append(math.tanh(1.8 * math.sin(2 * math.pi * ph) * math.exp(-t * 2.6)))
    put(dry, t0, sig, 0.85 * gain)
    noise_hit(t0, 1.2, 4, 300, 3000, 0.35 * gain, wet)


def riser(t0, dur, gain=1.0):
    noise_hit(t0, dur, 0, 0, 0, 0.5 * gain, wet, sweep=(300, 9000))
    n = int(dur * SR)
    ph, sig = 0.0, []
    for i in range(n):
        t = i / n
        ph += midi(57 + 24 * t * t) / SR
        sig.append(((ph % 1.0) * 2 - 1) * t * t * 0.5)
    put(wet, t0, sig, 0.25 * gain)


def whoosh(t0, dur=0.35, gain=1.0, up=True):
    n = int(dur * SR)
    low = band = 0.0
    sig = []
    for i in range(n):
        x = i / n
        fc = 400 + 6000 * (x if up else 1 - x)
        f = 2 * math.sin(math.pi * fc / SR)
        r = rng.random() * 2 - 1
        low += f * band
        band += f * (r - low - 0.5 * band)
        sig.append(band * math.sin(math.pi * x) ** 2)
    put(wet, t0, sig, 0.35 * gain)


def tick(t0, gain=1.0):
    n = int(0.03 * SR)
    put(dry, t0, [math.sin(2 * math.pi * 2600 * i / SR) * math.exp(-i / SR * 180) for i in range(n)], 0.25 * gain)


# --- the arrangement ---------------------------------------------------------------------------------
# A minor / C major. Bars (0-based): 0-1 the phone rises ("Say hello to Go."), 2 unlock and home, 3 control
# centre and folder, 4-6 the drop (the games), 7-8 camera, video, gallery, music, 9 the breakdown ("12"),
# 10-11 the end ("Made for you.", half a bar of tail).
Am, F, C, G = [57, 60, 64], [53, 57, 60], [48, 52, 55, 60], [55, 59, 62]


def groove(bar, chords, drop=False, clap_on=True, arp_gain=0.09):
    """One bar of the beat: chords a half bar each, the pumping bass, a sixteenth arp, kick, hats, claps."""
    for half, ch in enumerate(chords):
        t = at(bar, half * 2)
        pad(t, [n + 12 for n in ch], 2 * BEAT, 0.20 if drop else 0.15, 600, 2600, attack=0.05, release=0.25)
        root = ch[0] - 24 if ch[0] >= 52 else ch[0] - 12
        for e in range(2):                                # offbeat eighths
            bass(t + (e + 0.5) * BEAT, root, BEAT * 0.42, 0.55)
        pat = [0, 1, 2, 1, 2, 3 % len(ch), 1, 2] if len(ch) > 3 else [0, 1, 2, 1, 2, 1, 0, 1]
        for st in range(8):
            nt = ch[pat[st] % len(ch)] + 12 + (12 if st >= 4 and drop else 0)
            pluck(t + st * BEAT / 4, nt, BEAT / 4, arp_gain * (1.15 if drop else 1.0), bright=1.0 if drop else 0.7)
    for b in range(4):
        kick(at(bar, b), 1.1 if drop else 1.0)
        hat(at(bar, b + 0.5), 1.0)
        if drop:
            hat(at(bar, b + 0.25), 0.5)
            hat(at(bar, b + 0.75), 0.5)
        if clap_on and b in (1, 3):
            clap(at(bar, b), 1.0)


def score():
    # the phone rises: a pad opening up over two bars, a shimmer, a soft pulse; "Go." lands on bar 1
    pad(at(0), [53, 57, 60, 64, 67], 2 * BAR, 0.85, 380, 2400, attack=1.6, release=0.3)
    for k, nt in enumerate([76, 79, 84, 88]):
        bell(at(0, 1.5 + k * 0.5), nt, 0.09, decay=2.5)
    boom(at(1), 0.45)
    bell(at(1), 84, 0.12, decay=1.8)
    for st in range(16):                                  # the arp creeping in, filtered
        pluck(at(1, st / 4), [69, 72, 76, 79][st % 4], BEAT / 4, 0.03 + 0.003 * st, bright=0.35 + 0.03 * st)
    kick(at(1, 2), 0.45)
    riser(at(1, 2), 2 * BEAT, 0.8)
    # the groove: unlock, home, control centre, folder; a build at the end of bar 3
    boom(at(2), 0.7)
    groove(2, [Am, F])
    groove(3, [C, G])
    riser(at(3, 2), 2 * BEAT, 1.0)
    for k in range(8):
        clap(at(3, 2 + k * 0.25), 0.35 + 0.08 * k)
    whoosh(at(2, 1.7), 0.35)
    whoosh(at(3) - 0.2, 0.3, up=False)
    whoosh(at(3, 2) - 0.2, 0.3)
    # the drop: three bars of the games, a whoosh into each cut
    boom(at(4), 1.0)
    for bar, ch in ((4, [Am, F]), (5, [C, G]), (6, [Am, G])):
        groove(bar, ch, drop=True)
    hook = [(0, 81), (0.5, 84), (1, 88), (1.5, 86), (2, 84), (2.75, 81), (3.25, 79), (3.5, 76),
            (4, 81), (4.5, 84), (5, 88), (5.5, 91), (6, 88), (6.75, 86), (7.25, 84), (7.5, 83),
            (8, 81), (8.5, 84), (9, 88), (9.5, 86), (10, 84), (10.5, 83), (11, 81), (11.5, 79)]
    for bt, nt in hook:
        pluck(at(4, bt), nt, BEAT * 0.45, 0.16, bright=1.0)
        pluck(at(4, bt), nt - 12, BEAT * 0.45, 0.06, bright=0.6)
    for bt in (1, 3, 4, 6, 8, 10):
        whoosh(at(4, bt) - 0.16, 0.2, 0.6)
    # camera, video, gallery, music: lighter, a tick on each word
    whoosh(at(7) - 0.22, 0.3)
    groove(7, [F, G], clap_on=False, arp_gain=0.08)
    groove(8, [Am, C], arp_gain=0.08)
    for bt in (0, 2, 4, 6):
        tick(at(7, bt), 0.9)
    riser(at(8, 2), 2 * BEAT, 0.7)
    # the breakdown: "12"
    boom(at(9), 0.9)
    kick(at(9), 1.0, big=True)
    pad(at(9), [53, 57, 60, 64, 69], 2 * BEAT, 0.40, 500, 3000, attack=0.02, release=0.3)
    pad(at(9, 2), [55, 59, 62, 67, 71], 2 * BEAT, 0.40, 800, 3200, attack=0.05, release=0.4)
    for k, nt in enumerate([72, 76, 79, 84, 88, 91]):
        bell(at(9, k * 0.5), nt, 0.08)
    riser(at(9, 2.5), 1.5 * BEAT, 0.5)
    # the end: C major, a bell phrase like Go's own chime, a long tail that's gone before the last picture
    pad(at(10), [48, 55, 60, 64, 67, 74], BAR * 1.1, 0.55, 900, 1600, attack=0.03, release=1.2)
    bass(at(10), 36, BAR * 0.9, 0.6)
    kick(at(10), 0.9, big=True)
    boom(at(10), 0.5)
    for k, nt in enumerate([84, 88, 91, 96]):
        bell(at(10, 0.5 + k * 0.5), nt, 0.13, decay=1.6)
    bell(at(10, 3), 79, 0.09, decay=1.2)


def reverb(x):
    """Schroeder: four combs into two all passes."""
    out = array("f", bytes(4 * N))
    for d, g in ((1557, 0.80), (1617, 0.79), (1491, 0.81), (1422, 0.78)):
        d = d * SR // 44100
        buf = array("f", bytes(4 * N))
        lp = 0.0
        for i in range(N):
            y = buf[i - d] if i >= d else 0.0
            lp = 0.6 * y + 0.4 * lp
            buf[i] = x[i] + g * lp
            out[i] += y * 0.25
    for d, g in ((225, 0.7), (556, 0.7)):
        d = d * SR // 44100
        buf = array("f", out)
        for i in range(N):
            bd = buf[i - d] if i >= d else 0.0
            od = out[i - d] if i >= d else 0.0
            out[i] = -g * buf[i] + bd + g * od
    return out


def main(outdir):
    os.makedirs(outdir, exist_ok=True)
    score()
    # the kick ducks the bass
    kicks = sorted(set(KICKS))
    ki = 0
    for i in range(N):
        t = i / SR
        while ki + 1 < len(kicks) and kicks[ki + 1] <= t:
            ki += 1
        dt = t - kicks[ki] if kicks[ki] <= t else 1.0
        bass_bus[i] *= 1 - 0.85 * math.exp(-dt / 0.07)
    rv = reverb(wet)
    mix = [dry[i] + wet[i] + 0.55 * rv[i] + bass_bus[i] for i in range(N)]
    # a gentle low cut (the phone's speaker), soft clip, level, the fade at the end
    hp, prev = 0.0, 0.0
    for i in range(N):
        hp = 0.995 * (hp + mix[i] - prev)
        prev = mix[i]
        mix[i] = hp
    peak = max(abs(v) for v in mix) or 1
    fade0 = int((LENGTH - 1.6) * SR)
    for i in range(N):
        v = math.tanh(mix[i] / peak * 1.5) / math.tanh(1.5)
        if i > fade0:
            v *= max(0.0, 1 - (i - fade0) / (N - fade0)) ** 2
        mix[i] = v * 0.89
    write(os.path.join(outdir, "film-32k.wav"), mix, SR)
    # 16000 Hz for the phone: a low pass, then every other sample
    taps = [0.5 if k == 0 else math.sin(math.pi * k / 2) / (math.pi * k) for k in range(-15, 16)]
    taps = [t * (0.54 + 0.46 * math.cos(math.pi * k / 15)) for t, k in zip(taps, range(-15, 16))]
    s = sum(taps)
    taps = [t / s for t in taps]
    half = [sum(taps[k] * mix[i + k - 15] for k in range(31) if 0 <= i + k - 15 < N) for i in range(0, N, 2)]
    write(os.path.join(outdir, "film-16k.wav"), half, SR // 2)


def write(path, sig, rate):
    with wave.open(path, "wb") as w:
        w.setnchannels(1), w.setsampwidth(2), w.setframerate(rate)
        w.writeframes(array("h", [max(-32767, min(32767, int(v * 32767))) for v in sig]).tobytes())
    print(path, "%.2f s" % (len(sig) / rate))


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else ".")
