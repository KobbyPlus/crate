"""Checks the key/tempo flip: renders flips of the test beats, then makes sure Crate's
analyzer hears the new BPM and key.

    python3 check_flip.py path/to/crate-flip path/to/crate-analyze
"""
import os
import re
import subprocess
import sys
import tempfile

here = os.path.dirname(os.path.abspath(__file__))
flip, analyze = sys.argv[1], sys.argv[2]
work = tempfile.mkdtemp()
subprocess.run([sys.executable, os.path.join(here, "make_test_beats.py"), work], check=True, stdout=subprocess.DEVNULL)

NAMES = ["C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"]
ALIASES = {"C#": "Db", "D#": "Eb", "G#": "Ab", "A#": "Bb", "Gb": "F#"}


def key_index(name, mode):
    return NAMES.index(ALIASES.get(name, name)) + (12 if mode == "minor" else 0)


def relative(k):
    return (k - 12 + 3) % 12 if k >= 12 else 12 + (k + 9) % 12


# (beat, semitones, cents, target bpm, key lock, reverse)
CASES = [
    ("trap_140_Fm", 2, 0, 150, 1, 0),
    ("boombap_90_Am", -3, 0, 85, 1, 0),
    ("house_124_Db", 0, 0, 128, 1, 0),
    ("drill_143_Gm", 4, 0, 0, 1, 0),
    ("boombap_90_Am", 0, 0, 90 * 2 ** (2 / 12), 0, 0),   # key lock off: faster and 2 semitones higher
    ("trap_140_Fm", 0, 0, 0, 1, 1),                       # reversed
    ("rnb_68_Eb", -2, 0, 0, 1, 0),
]

failures = 0
for beat, semis, cents, bpm, lock, rev in CASES:
    out = os.path.join(work, f"{beat}_{semis}_{bpm:.0f}_{lock}_{rev}.flip.wav")
    info = subprocess.run([flip, os.path.join(work, beat + ".wav"), out, str(semis), str(cents), str(bpm), str(lock), str(rev)],
                          capture_output=True, text=True, check=True).stdout
    m = re.search(r"expected bpm ([\d.]+) key ([A-G][b#]?) (major|minor)", info)
    want_bpm, want_key = float(m.group(1)), key_index(m.group(2), m.group(3))

    res = subprocess.run([analyze, out], capture_output=True, text=True, check=True).stdout
    got_bpm = float(re.search(r"bpm=([\d.]+)", res).group(1))
    km = re.search(r"key=([A-G][b#]?) (major|minor)", res)
    got_key = key_index(km.group(1), km.group(2)) if km else -1

    bpm_ok = abs(got_bpm - round(want_bpm)) < 0.6 or abs(got_bpm - want_bpm) < 0.6
    key_ok = got_key in (want_key, relative(want_key))
    if not (bpm_ok and key_ok):
        failures += 1
    print(f"{beat:16s} key {semis:+d} bpm->{bpm:6.1f} lock {lock} rev {rev}:  "
          f"bpm {got_bpm:6.1f} (want {want_bpm:6.1f}) {'ok' if bpm_ok else 'WRONG'}  "
          f"key {'ok' if key_ok else 'WRONG'}")

print("FAILED" if failures else "PASSED", f"({failures} wrong)")
sys.exit(1 if failures else 0)
