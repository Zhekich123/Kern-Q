# Kern-Q — Digital Parametric Equalizer with Dynamic Bands

![Kern-Q](images/kern-q.png)

**Kern-Q** is a clean, precise digital parametric equalizer for mixing and mastering. Up to 24 bands, each with its own
shape, slope and stereo placement, and each one can become a dynamic band that reacts to the level of the music.
A live spectrum analyzer shows what you are doing while you do it.

Version **1.0.4** · VST3, AU and CLAP · macOS 11+ (Apple Silicon and Intel) · Linux x86_64 · Windows 10/11 x64 (beta)

## Features

**Equalizer**
- Up to **24 bands**. Double-click the display to add a band, drag a node to move it, scroll over it to change Q.
- **Shapes**: Bell, Low Shelf, High Shelf, Low Cut, High Cut, Notch, Band Pass, Tilt Shelf.
- **Slopes** from 6 to 96 dB/oct, plus **Brickwall** for the cuts.
- Gain ±30 dB, Q 0.025–40, frequency 10 Hz–30 kHz. Natural, analog-like curves right up to the top of the audio band,
  with zero latency.
- **Stereo placement** per band: Stereo, Left, Right, Mid or Side.
- Type exact values: double-click frequency, gain or Q on the band card, or any value box in the band panel.

**Dynamic bands**
- Any band with gain can be made dynamic: set the **Range** and the band moves between its static gain and
  static gain + range, following the level of the music in that band.
- **Threshold**: fixed, or **Auto** — the threshold follows the material, so the band reacts to peaks rather than to the
  overall loudness.
- **Timing**: Auto (program-dependent attack and release) or Manual (attack, release, ratio and knee).
- **Side chain**: a band can follow the plug-in's side-chain input instead of its own signal.

**Monitoring**
- **Spectrum analyzer** of input and output, with the sum curve and every band's curve on top.
- **Listen to a band**: hold the speaker on the band card to hear only what that band touches; drag to sweep.
- Display scale 3 / 6 / 12 / 30 dB.

**Output**
- **Output** gain, **Gain Scale** (scales the gain of all bands at once, 0–200 %), **Auto Gain** (keeps the perceived
  level when you boost or cut).

**Reliability**
- No clicks when automating or moving bands, no memory allocation on the audio thread, 44.1–192 kHz.
- Checked with pluginval (strictness 10) and auval.

## Installation

| System | Guide | Download |
|---|---|---|
| macOS 11+ (Apple Silicon and Intel) | [docs/install-macos.md](docs/install-macos.md) | **[⬇ Kern-Q-1.0.4-macOS.zip](https://github.com/Zhekich123/Kern-Q/releases/download/v1.0.4/Kern-Q-1.0.4-macOS.zip)** |
| Linux x86_64 | [docs/install-linux.md](docs/install-linux.md) | **[⬇ Kern-Q-1.0.4-Linux-x86_64.zip](https://github.com/Zhekich123/Kern-Q/releases/download/v1.0.4/Kern-Q-1.0.4-Linux-x86_64.zip)** |
| Windows 10/11 x64 (beta) | [docs/install-windows.md](docs/install-windows.md) | **[⬇ Kern-Q-1.0.4-Windows-x64.zip](https://github.com/Zhekich123/Kern-Q/releases/download/v1.0.4/Kern-Q-1.0.4-Windows-x64.zip)** |

The Windows version is a beta: please report problems in [Issues](https://github.com/Zhekich123/Kern-Q/issues).

All versions and checksums: the [Releases](https://github.com/Zhekich123/Kern-Q/releases) page. What was tested before release, and how: [TESTING.md](TESTING.md). Changes: [CHANGELOG.md](CHANGELOG.md).

Mac in short: copy `Kern-Q.component`, `Kern-Q.vst3` and `Kern-Q.clap` into the folders listed in the guide, then
remove the quarantine flag. In your DAW: **Kernlab → Kern-Q**.

VST2 is not offered: the VST2 SDK is no longer licensed by its owner; VST3 replaces it in every current host.

## Building from source

The code is open: see [docs/building.md](docs/building.md). How the filters and the dynamics work is described in
[deq/docs/model.md](deq/docs/model.md); the version history is in [CHANGELOG.md](CHANGELOG.md).

## License

Copyright © 2026 Kernlab.

Kern-Q is free software under the **GNU Affero General Public License v3.0** ([LICENSE](LICENSE)). It is built with
JUCE 8 (AGPLv3), clap-juce-extensions (MIT) and Catch2 (BSL-1.0, tests only).
