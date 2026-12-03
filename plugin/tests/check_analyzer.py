"""Generates the test beats, runs crate-analyze on them and checks the answers.

    python3 check_analyzer.py path/to/crate-analyze

BPM must match the file name (half/double time is reported as a soft miss, since producers
label those both ways). Key must match, or be its relative major/minor (same notes).
"""
import os
import re
import subprocess
import sys
import tempfile

here = os.path.dirname(os.path.abspath(__file__))
exe = sys.argv[1]
out = tempfile.mkdtemp()
subprocess.run([sys.executable, os.path.join(here, "make_test_beats.py"), out], check=True, stdout=subprocess.DEVNULL)

NAMES = ["C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"]
ALIASES = {"C#": "Db", "D#": "Eb", "G#": "Ab", "A#": "Bb", "Gb": "F#"}


def parse_key(k):
    minor = k.endswith("m")
    root = k[:-1] if minor else k
    root = ALIASES.get(root, root)
    return NAMES.index(root) + (12 if minor else 0)


def relative(k):
    return (k - 12 + 3) % 12 if k >= 12 else 12 + (k + 9) % 12


files = sorted(f for f in os.listdir(out) if f.endswith(".wav"))
res = subprocess.run([exe] + [os.path.join(out, f) for f in files], capture_output=True, text=True, check=True).stdout

hard_fail = 0
for line in res.strip().splitlines():
    name = line.split("\t")[0]
    m = re.match(r".*_(\d+)_([A-G][b#]?m?)\.wav", name)
    want_bpm, want_key = float(m.group(1)), parse_key(m.group(2))
    got_bpm = float(re.search(r"bpm=([\d.]+)", line).group(1))
    key_text = re.search(r"key=([A-G][b#]?) (major|minor)", line)
    got_key = parse_key(key_text.group(1) + ("m" if key_text.group(2) == "minor" else "")) if key_text else -1

    if abs(got_bpm - want_bpm) < 0.01:
        bpm_note = "ok"
    elif abs(got_bpm - want_bpm * 2) < 0.01 or abs(got_bpm - want_bpm / 2) < 0.01:
        bpm_note = "half/double"
    else:
        bpm_note = "WRONG"
        hard_fail += 1

    if got_key == want_key:
        key_note = "ok"
    elif got_key == relative(want_key):
        key_note = "relative"
    else:
        key_note = "WRONG"
        hard_fail += 1

    print(f"{name:28s} bpm {got_bpm:6.1f} ({bpm_note:11s}) key {key_note}")

print("FAILED" if hard_fail else "PASSED", f"({hard_fail} wrong)")
sys.exit(1 if hard_fail else 0)
