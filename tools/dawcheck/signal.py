# Test signal for the DAW check: 12 s stereo, 48 kHz, 32-bit float: noise with level steps, low hits, tones, a sweep, silence at the end.
import struct, sys, numpy as np
fs, n = 48000, 12 * 48000; t = np.arange(n) / fs; g = np.random.default_rng(1)
step = np.where((t * 2).astype(int) % 2, .25, .02)
hit = .5 * np.exp(-14 * (t % .75)) * np.sin(2 * np.pi * 55 * (t % .75))
sweep = .1 * np.sin(2 * np.pi * 20 * 12 / np.log(1000) * (np.exp(t / 12 * np.log(1000)) - 1))
x = np.stack([hit + sweep + step * g.uniform(-.5, .5, n), .8 * hit + sweep + step * g.uniform(-.5, .5, n)], 1)
x[-fs:] = 0
x = np.round(x * 2 ** 20) / 2 ** 20   # a coarse grid: the same bytes on every system, whatever its math library rounds
d = x.astype('<f4').tobytes()
open(sys.argv[1], 'wb').write(b'RIFF' + struct.pack('<I', 36 + len(d)) + b'WAVEfmt ' + struct.pack('<IHHIIHH', 16, 3, 2, fs, fs * 8, 8, 32) + b'data' + struct.pack('<I', len(d)) + d)
