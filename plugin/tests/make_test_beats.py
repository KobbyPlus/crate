"""Synthesizes short beats with a known BPM and key, for checking Crate's analyzer.

    python3 make_test_beats.py out_dir

Each file is named <style>_<bpm>_<key>.wav so the expected answer is in the name.
"""
import os
import sys
import numpy as np
from scipy.io import wavfile

SR = 44100
rng = np.random.default_rng(7)

NOTE = {"C": 0, "C#": 1, "Db": 1, "D": 2, "D#": 3, "Eb": 3, "E": 4, "F": 5, "F#": 6, "Gb": 6,
        "G": 7, "G#": 8, "Ab": 8, "A": 9, "A#": 10, "Bb": 10, "B": 11}


def hz(midi, cents=0.0):
    return 440.0 * 2 ** ((midi - 69 + cents / 100.0) / 12.0)


def chord(root, quality, octave=4):
    base = 12 * (octave + 1) + NOTE[root]
    shapes = {"maj": [0, 4, 7], "min": [0, 3, 7], "min7": [0, 3, 7, 10], "maj7": [0, 4, 7, 11], "7": [0, 4, 7, 10]}
    return [base + i for i in shapes[quality]]


def env_adsr(n, a=0.01, d=0.2, s=0.6, r=0.2):
    t = np.arange(n) / SR
    e = np.ones(n) * s
    na, nd, nr = int(a * SR), int(d * SR), int(r * SR)
    e[:na] = np.linspace(0, 1, na, endpoint=False) if na else e[:na]
    e[na:na + nd] = np.linspace(1, s, len(e[na:na + nd]))
    if nr:
        e[-nr:] *= np.linspace(1, 0, nr)
    return e


def pad(notes, dur, cents=0.0, bright=6):
    n = int(dur * SR)
    t = np.arange(n) / SR
    out = np.zeros(n)
    for m in notes:
        f = hz(m, cents)
        for h in range(1, bright + 1):
            out += np.sin(2 * np.pi * f * h * t + rng.uniform(0, 6.28)) / (h ** 1.3)
    return out * env_adsr(n, 0.05, 0.3, 0.7, 0.15) / max(1, len(notes))


def bell(m, dur, cents=0.0):
    n = int(dur * SR)
    t = np.arange(n) / SR
    f = hz(m, cents)
    return (np.sin(2 * np.pi * f * t) + 0.3 * np.sin(2 * np.pi * 2 * f * t)) * np.exp(-t * 5)


def sub808(m, dur, cents=0.0):
    n = int(dur * SR)
    t = np.arange(n) / SR
    f = hz(m, cents)
    sweep = f * (1 + 1.5 * np.exp(-t * 40))
    ph = 2 * np.pi * np.cumsum(sweep) / SR
    x = np.tanh(1.8 * np.sin(ph))
    return x * np.exp(-t * 1.2) * env_adsr(n, 0.002, 0.05, 1.0, 0.03)


def kick():
    n = int(0.35 * SR)
    t = np.arange(n) / SR
    f = 50 + 120 * np.exp(-t * 35)
    return np.sin(2 * np.pi * np.cumsum(f) / SR) * np.exp(-t * 9)


def snare():
    n = int(0.25 * SR)
    t = np.arange(n) / SR
    noise = rng.standard_normal(n) * np.exp(-t * 18)
    tone = np.sin(2 * np.pi * 190 * t) * np.exp(-t * 25)
    return 0.6 * noise + 0.5 * tone


def hat(open_=False):
    n = int((0.18 if open_ else 0.05) * SR)
    t = np.arange(n) / SR
    x = rng.standard_normal(n)
    x = np.diff(np.concatenate([[0], x]))  # crude high-pass
    return 0.25 * x * np.exp(-t * (15 if open_ else 70))


def place(buf, sample, t, gain=1.0):
    i = int(round(t * SR))
    if i >= len(buf):
        return
    j = min(len(buf), i + len(sample))
    buf[i:j] += gain * sample[: j - i]


def build(bpm, bars, progression, drum_fn, bass_oct=1, cents=0.0, swing=0.0, melody_scale=None, parts=False):
    beat = 60.0 / bpm
    bar = 4 * beat
    total = bars * bar + 2.0
    n = int(total * SR)
    music = np.zeros(n)
    bass = np.zeros(n)
    drums = np.zeros(n)
    for b in range(bars):
        root, q = progression[b % len(progression)]
        place(music, pad(chord(root, q), bar, cents), b * bar, 0.35)
        place(bass, sub808(12 * (bass_oct + 1) + NOTE[root], bar * 0.95, cents), b * bar, 0.55)
        if melody_scale:
            for s in range(8):
                if rng.random() < 0.55:
                    m = 72 + melody_scale[rng.integers(len(melody_scale))]
                    place(music, bell(m, beat, cents), b * bar + s * beat / 2, 0.18)
        drum_fn(drums, b * bar, beat, swing)
    mix = music + bass + drums
    scale = 1.0 / (np.max(np.abs(mix)) * 1.1)
    st = lambda a: np.stack([a * scale, a * scale], axis=1)
    if parts:
        return st(mix), {"drums": st(drums), "bass": st(bass), "music": st(music)}
    return st(mix)


def trap_drums(buf, t0, beat, swing):
    s16 = beat / 4
    for step in (0, 10):
        place(buf, kick(), t0 + step * s16, 0.9)
    place(buf, snare(), t0 + 8 * s16, 0.7)
    for i in range(8):
        place(buf, hat(), t0 + i * 2 * s16, 0.6)
    if rng.random() < 0.6:
        for k in range(6):
            place(buf, hat(), t0 + 12 * s16 + k * s16 * 2 / 3, 0.45)


def boombap_drums(buf, t0, beat, swing):
    for k in (0, 2.5):
        place(buf, kick(), t0 + k * beat, 0.9)
    for k in (1, 3):
        place(buf, snare(), t0 + k * beat, 0.8)
    for i in range(8):
        off = swing * beat / 2 if i % 2 else 0
        place(buf, hat(), t0 + i * beat / 2 + off, 0.5)


def house_drums(buf, t0, beat, swing):
    for k in range(4):
        place(buf, kick(), t0 + k * beat, 0.9)
        place(buf, hat(True), t0 + k * beat + beat / 2, 0.5)
    for k in (1, 3):
        place(buf, snare(), t0 + k * beat, 0.5)


def rnb_drums(buf, t0, beat, swing):
    for k in (0, 1.75, 2.5):
        place(buf, kick(), t0 + k * beat, 0.8)
    for k in (1, 3):
        place(buf, snare(), t0 + k * beat, 0.7)
    for i in range(16):
        place(buf, hat(), t0 + i * beat / 4, 0.35)


def triplet_drums(buf, t0, beat, swing):
    s16 = beat / 4
    for step in (0, 6, 11):
        place(buf, kick(), t0 + step * s16, 0.8)
    place(buf, snare(), t0 + 8 * s16, 0.7)
    for i in range(12):
        place(buf, hat(), t0 + i * beat / 3, 0.45)


def drill_drums(buf, t0, beat, swing):
    s16 = beat / 4
    for step in (0, 7, 10):
        place(buf, kick(), t0 + step * s16, 0.8)
    for step in (4, 12):
        place(buf, snare(), t0 + step * s16 + (s16 if step == 12 else 0), 0.7)
    for i in range(16):
        if i % 3 != 2:
            place(buf, hat(), t0 + i * s16, 0.45)


MINOR = [0, 2, 3, 5, 7, 8, 10]
MAJOR = [0, 2, 4, 5, 7, 9, 11]


def scale(root, mode):
    return [(NOTE[root] + i) % 12 for i in mode]


TESTS = [
    ("trap_140_Fm", 140, [("F", "min"), ("Db", "maj"), ("Ab", "maj"), ("Eb", "maj")], trap_drums, 0, 0.0, scale("F", MINOR)),
    ("boombap_90_Am", 90, [("A", "min7"), ("D", "min7"), ("E", "min7"), ("A", "min7")], boombap_drums, 0.22, 0.0, scale("A", MINOR)),
    ("house_124_Db", 124, [("Db", "maj7"), ("Bb", "min7"), ("Gb", "maj7"), ("Ab", "7")], house_drums, 0, 0.0, scale("Db", MAJOR)),
    ("rnb_68_Eb", 68, [("Eb", "maj7"), ("C", "min7"), ("Ab", "maj7"), ("Bb", "7")], rnb_drums, 0, 0.0, scale("Eb", MAJOR)),
    ("drill_143_Gm", 143, [("G", "min"), ("Eb", "maj"), ("C", "min"), ("D", "maj")], drill_drums, 0, 0.0, scale("G", MINOR)),
    ("trap_detuned_150_Bm", 150, [("B", "min"), ("G", "maj"), ("D", "maj"), ("A", "maj")], trap_drums, 0, 30.0, scale("B", MINOR)),
    ("triplet_142_Ebm", 142, [("Eb", "min"), ("B", "maj"), ("Gb", "maj"), ("Db", "maj")], triplet_drums, 0, 0.0, scale("Eb", MINOR)),
    ("boombap_87_Cm", 87, [("C", "min7"), ("Ab", "maj7"), ("F", "min7"), ("G", "7")], boombap_drums, 0.15, 0.0, scale("C", MINOR)),
]

if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else "test_beats"
    os.makedirs(out, exist_ok=True)
    for name, bpm, prog, drums, swing, cents, mel in TESTS:
        bars = int(np.ceil(45 / (240 / bpm)))
        x = build(bpm, bars, prog, drums, cents=cents, swing=swing, melody_scale=mel)
        wavfile.write(os.path.join(out, name + ".wav"), SR, (x * 32767).astype(np.int16))
        print("wrote", name)
