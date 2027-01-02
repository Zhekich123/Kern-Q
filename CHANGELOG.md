# Changelog

## 1.0.5 — 2027-01-02

Smoother dynamics on the display. The sound is unchanged.

Fixed:
- The curve of a dynamic band moves evenly on every screen refresh, whatever the buffer size, and in step with the spectrum. It
  used to jump once per audio block.

## 1.0.4 — 2027-01-01

Smoother display. The sound is unchanged.

Fixed:
- The spectrum moves evenly on every screen refresh, whatever the buffer size of the host. It used to move once per audio
  block: with large buffers only about 20 times a second.
- The window is drawn in step with the screen: no more doubled frames, also while bands are added and dragged.
- Adding or removing a band is one step for the host instead of 17 parameter gestures in a row.

## 1.0.3 — 2026-12-28

Added:
- Windows 10/11 x64 (beta): VST3 and CLAP, nothing else to install. Please report problems in
  [Issues](https://github.com/Zhekich123/Kern-Q/issues).

Fixed:
- After a project was loaded, Output and Gain Scale could glide from their defaults to the saved values during the first
  moments of playback or of a render (Output: 0.15 s). The saved values now apply from the first sample. Everything
  after that moment sounds exactly as in 1.0.2, and moving the knobs is as smooth as before.

## 1.0.2 — 2026-12-24

Display fix. The sound is unchanged: every test render of 1.0.1 is reproduced exactly.

Fixed:
- The node of a Low Shelf or High Shelf band now sits on its curve at the shelf frequency, half way to the shelf gain,
  instead of floating at the full gain beside the curve. Dragging the node keeps it under the pointer; the end mark of
  a dynamic shelf follows the same rule.

## 1.0.1 — 2026-12-24

Reliability update. The sound is unchanged: every test render of 1.0.0 is reproduced exactly.

Fixed:
- A corrupt input sample (NaN or infinity) from a plug-in or source earlier in the chain no longer leaves Kern-Q
  silent or broken for the rest of the session: such samples are treated as silence, in the main input and in the
  side chain, and the spectrum analyzer no longer sees them.
- With extreme settings (many bands boosting the same frequency at high Gain Scale and a very hot input) the numbers
  could overflow and the filters stayed broken; now that block is muted and the filters start again cleanly.
- A damaged or hand-edited project or preset with invalid numbers loads with safe values instead of breaking the
  output: a value that is not a number takes the parameter's default, an out-of-range value is clamped.
- Two internal lookup tables are now filled when the plug-in loads instead of on first use, so the audio thread never
  waits on a lock (it happened once per session, on the first use of a steep bell or a high-order filter).

Added:
- Robustness check tools used for this release: `tools/plugstress` (drives a built plug-in through rate and buffer
  changes, fuzzing, editor and state tests and long runs) and `tools/rtguard` (counts memory allocations, locks and
  system calls on the audio thread). See [TESTING.md](TESTING.md).

## 1.0.0 — 2026-12-23

First public release.

- Digital parametric equalizer with up to 24 bands: Bell, Low/High Shelf, Low/High Cut, Notch, Band Pass and Tilt Shelf,
  slopes from 6 to 96 dB/oct and Brickwall, gain ±30 dB, Q 0.025–40, 10 Hz–30 kHz, zero latency.
- Per-band stereo placement: Stereo, Left, Right, Mid, Side.
- Dynamic bands: range, fixed or automatic threshold, automatic or manual timing (attack, release, ratio, knee),
  external side chain.
- Spectrum analyzer of input and output with band and sum curves; band listening; display scale 3 / 6 / 12 / 30 dB.
- Output, Gain Scale and Auto Gain.
- Formats: VST3, AU and CLAP on macOS 11+ (universal: Apple Silicon and Intel); VST3 and CLAP on Linux x86_64.
