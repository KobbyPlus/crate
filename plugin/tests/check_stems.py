"""Runs the real crate-stems (Demucs) on a synthetic beat whose drums, bass and music are known,
and checks the split is sane.

    python3 check_stems.py path/to/crate-stems path/to/ggml-model-htdemucs-6s-f16.bin
"""
import os
import subprocess
import sys
import tempfile
import time

import numpy as np
from scipy.io import wavfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_test_beats as mtb  # noqa: E402

tool, model = sys.argv[1], sys.argv[2]
work = tempfile.mkdtemp()

bpm = 140
bars = int(np.ceil(20 / (240 / bpm)))
mix, parts = mtb.build(bpm, bars, [("F", "min"), ("Db", "maj"), ("Ab", "maj"), ("Eb", "maj")], mtb.trap_drums,
                       melody_scale=mtb.scale("F", mtb.MINOR), parts=True)
src = os.path.join(work, "beat.wav")
wavfile.write(src, 44100, (mix * 32767).astype(np.int16))

out = os.path.join(work, "stems")
t0 = time.time()
p = subprocess.run([tool, model, src, out], capture_output=True, text=True)
secs = time.time() - t0
print(p.stdout[-600:])
if p.returncode != 0:
    print(p.stderr[-2000:])
    sys.exit("crate-stems failed")
print(f"split {len(mix) / 44100:.1f} s of audio in {secs:.1f} s")
try:
    import resource
    peak = resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss
    print(f"peak memory: {peak / (1024 * 1024 if sys.platform == 'darwin' else 1024):.0f} MB")
except ImportError:
    pass

def load(name):
    sr, x = wavfile.read(os.path.join(out, name + ".wav"))
    assert sr == 44100, sr
    scale = {np.dtype(np.int16): 32768.0, np.dtype(np.int32): 2147483648.0}.get(x.dtype, 1.0)  # 24-bit reads as int32
    return x.astype(np.float64) / scale

def sdr(ref, est):
    n = min(len(ref), len(est))
    ref, est = ref[:n], est[:n]
    return 10 * np.log10(np.sum(ref ** 2) / max(1e-12, np.sum((ref - est) ** 2)))

stems = {n: load(n) for n in ["drums", "bass", "other", "vocals", "guitar", "piano"]}
total = sum(stems.values())
recon = sdr(mix, total)
drums = sdr(parts["drums"], stems["drums"])
bass = sdr(parts["bass"], stems["bass"])
music = sdr(parts["music"], stems["other"] + stems["guitar"] + stems["piano"] + stems["vocals"])
print(f"all stems back together vs the beat: {recon:.1f} dB")
print(f"drums {drums:.1f} dB, bass {bass:.1f} dB, everything else {music:.1f} dB (SDR, higher is better)")

ok = all(len(v) >= len(mix) - 10 for v in stems.values()) and recon > 10 and drums > 2
print("PASSED" if ok else "FAILED")
sys.exit(0 if ok else 1)
