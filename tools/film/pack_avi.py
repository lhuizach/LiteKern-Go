#!/usr/bin/env python3
# Frames and a WAV -> the video Go's Gallery and the setup's film player play (apps/gallery/video.c,
# platform/film.c): an AVI of JPEG pictures with 16 bit mono sound, and an index for PC players. The whole file must be under 64 MB.
#   python3 tools/film/pack_avi.py FRAMEDIR OUT.avi --fps 15 [--wav sound.wav] [--quality 82]
# Needs Pillow. In WSL without it: PYTHONPATH=~/pil/root/usr/lib/python3/dist-packages
# Frames are the folder's .png and .jpg files in name order; the sound should be 16000 Hz mono.
import argparse, io, os, struct, wave

from PIL import Image


def chunk(kind, data):
    return kind + struct.pack("<I", len(data)) + data + b"\0" * (len(data) & 1)


def lst(kind, data):
    return chunk(b"LIST", kind + data)


ap = argparse.ArgumentParser()
ap.add_argument("frames")
ap.add_argument("out")
ap.add_argument("--fps", type=int, required=True)
ap.add_argument("--wav")
ap.add_argument("--quality", type=int, default=82)
a = ap.parse_args()

names = sorted(n for n in os.listdir(a.frames) if n.lower().endswith((".png", ".jpg")))
jpegs, size = [], None
for n in names:
    im = Image.open(os.path.join(a.frames, n)).convert("RGB")
    size = size or im.size
    assert im.size == size, "%s is %s, not %s" % (n, im.size, size)
    b = io.BytesIO()
    im.save(b, "JPEG", quality=a.quality, subsampling=2)    # 4:2:0, baseline
    jpegs.append(b.getvalue())
assert jpegs, "no frames"

rate, sound = 16000, b""
if a.wav:
    with wave.open(a.wav) as w:
        assert w.getnchannels() == 1 and w.getsampwidth() == 2, "the WAV must be 16 bit mono"
        rate, sound = w.getframerate(), w.readframes(w.getnframes())

w_, h_ = size
avih = struct.pack("<14I", 1000000 // a.fps, 0, 0, 0x10, len(jpegs), 0, 2 if sound else 1, 0, w_, h_, 0, 0, 0, 0)
vids = struct.pack("<4s4sIHHIIIIIIII4H", b"vids", b"MJPG", 0, 0, 0, 0, 1, a.fps, 0, len(jpegs), 0, 0, 0, 0, 0, w_, h_)
vidf = struct.pack("<IiiHH4sIiiII", 40, w_, h_, 1, 24, b"MJPG", w_ * h_ * 3, 0, 0, 0, 0)
head = chunk(b"avih", avih) + lst(b"strl", chunk(b"strh", vids) + chunk(b"strf", vidf))
if sound:
    auds = struct.pack("<4s4sIHHIIIIIIII4H", b"auds", b"\0\0\0\0", 0, 0, 0, 0, 1, rate, 0, len(sound) // 2, 0, 0, 2, 0, 0, 0, 0)
    head += lst(b"strl", chunk(b"strh", auds) + chunk(b"strf", struct.pack("<HHIIHH", 1, 1, rate, rate * 2, 2, 16)))

movi, sent, idx, at = [], 0, [], 4            # at: where the next chunk starts, from the "movi" tag


def add(kind, data):
    global at
    idx.append(struct.pack("<4sIII", kind, 0x10, at, len(data)))       # AVIIF_KEYFRAME: every picture is one
    c = chunk(kind, data)
    movi.append(c)
    at += len(c)


for i, j in enumerate(jpegs):
    if sound:                                   # each picture's share of the sound, before it
        upto = len(sound) if i == len(jpegs) - 1 else (i + 1) * rate // a.fps * 2
        add(b"01wb", sound[sent:upto])
        sent = upto
    add(b"00dc", j)
# the index (idx1): Go's players don't need it, but the header says there is one and PC players want it
body = b"AVI " + lst(b"hdrl", head) + lst(b"movi", b"".join(movi)) + chunk(b"idx1", b"".join(idx))
data = b"RIFF" + struct.pack("<I", len(body)) + body
open(a.out, "wb").write(data)
print("%s: %d pictures %dx%d at %d, %.1f s, %.1f MB" % (a.out, len(jpegs), w_, h_, a.fps, len(jpegs) / a.fps, len(data) / 1e6))
assert len(data) <= 64 << 20, "over Gallery's 64 MB: fewer frames or lower quality"
