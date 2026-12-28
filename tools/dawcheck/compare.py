# Compares two 32-bit float WAV files. usage: compare.py A.wav B.wav LIMIT|exact|differ [label]
# LIMIT: energy of the difference relative to A, dB, at most (the first 0.5 s is printed separately); exact: the same samples; differ: the difference must be above -20 dB
import struct, sys, numpy as np
def load(p):
    b = open(p, 'rb').read(); i = 12; f = None
    while i + 8 <= len(b):
        k, n = b[i:i + 4], struct.unpack('<I', b[i + 4:i + 8])[0]
        if k == b'fmt ': f = struct.unpack('<HHI', b[i + 8:i + 16]) + (struct.unpack('<H', b[i + 22:i + 24])[0],)
        if k == b'data': assert f[3] == 32, f; return np.frombuffer(b[i + 8:i + 8 + n], '<f4').reshape(-1, f[1]).astype(float), f[2]
        i += 8 + n + (n & 1)
(a, fa), (b, fb) = load(sys.argv[1]), load(sys.argv[2]); lim = sys.argv[3]
assert fa == fb and a.shape == b.shape, (fa, fb, a.shape, b.shape)
d = a - b; start = ''
if lim not in ('exact', 'differ'):   # the first half second apart: hosts order the first calls differently, so ramps may start elsewhere
    n = fa // 2; e = lambda v: 10 * np.log10((v ** 2).sum() + 1e-30); start = '; first 0.5 s apart: %.1f dB' % (e(d[:n]) - e(a[:n])); a, d = a[n:], d[n:]
db = 10 * np.log10((d ** 2).sum() / (a ** 2).sum() + 1e-30); peak = 20 * np.log10(abs(d).max() + 1e-15)
ok = not d.any() if lim == 'exact' else db > -20 if lim == 'differ' else db <= float(lim)
print('%-34s difference %8.1f dB, largest sample %8.1f dBFS, %s: %s%s' % (sys.argv[4] if len(sys.argv) > 4 else '', db, peak, lim, 'PASSED' if ok else 'FAILED', start))
sys.exit(not ok)
