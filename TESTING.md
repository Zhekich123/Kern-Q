# Testing — Kern-Q 1.0.1

What was checked before release 1.0.1, on which systems, and the results. Every check was run on the **release
archives** — the same files that are attached to the release (macOS: the zip built and signed on the test machine;
Linux: the zip built by GitHub Actions) — except the sanitizer runs, which need their own builds of the same plug-in
code. The checksums of the attached files are in `SHA256SUMS` on the release page. The tools are in this repository
(`tools/plugstress`, `tools/rtguard`), so every check can be repeated.

## 1.0.5 (2027-01-02)

1.0.5 changes only the display: the curve of a dynamic band is drawn from the gain noted along the sound instead of one value per
audio block. The sound is the same as in 1.0.4 (sample-identical on macOS with a dynamic band).

| Check | macOS (Apple M4) | Linux (GitHub Actions) | Windows Server 2025 (GitHub Actions) |
|---|---|---|---|
| Core tests (51 test cases, 143 787 checks, including the golden renders) | pass | pass | pass |
| pluginval, strictness 10, with the editor | pass | pass | pass |
| Fuzzing, editor opened and closed 400 times, 50 instances, damaged states | pass | pass | pass |
| Audio thread: allocations, locks, system calls in Kern-Q | 0 | 0 | not run |
| AddressSanitizer + UndefinedBehaviorSanitizer | not repeated | no reports | not run |
| ThreadSanitizer (tests, states, editor) | no reports | not finished at release | not run |

Movement of the curve, 60 frames a second, drum-like bursts: with buffers of 1024 and 2048 samples it stood still in 13 and 36 of
59 frames in 1.0.4, and in none in 1.0.5; the movement is the same for 512, 1024 and 2048 samples. Measured on macOS only.

In REAPER (VST3 and CLAP) a project made on macOS and rendered on Windows differs from the macOS render by -140.9 dB (energy, relative to the signal); a project
saved on Windows, opened again and rendered again is sample-identical. The 12-hour runs were not repeated; a 30-minute run on Linux passed.

## 1.0.4 (2027-01-01)

1.0.4 changes only the window: how the spectrum is read and when it is drawn. The audio code is the same as in 1.0.3.

| Check | macOS (Apple M4) | Linux (GitHub Actions) | Windows Server 2025 (GitHub Actions) |
|---|---|---|---|
| Core tests (50 test cases, 143 466 checks, including the golden renders) | pass | pass | pass |
| pluginval, strictness 10, with the editor | pass | pass | pass |
| Fuzzing, editor opened and closed 400 times, 50 instances, damaged states | pass | pass | pass |
| Audio thread: allocations, locks, system calls in Kern-Q | 0 | 0 | not run |
| AddressSanitizer + UndefinedBehaviorSanitizer | not repeated | no reports | not run |

Display in REAPER on macOS, buffers of 512 and 2048 samples: 60 frames and 60 spectrum updates a second, no late frames while
bands are added and dragged (1.0.3 with 2048 samples: 21 updates a second). Smoothness on Windows and Linux was not measured.

In REAPER (VST3 and CLAP) a project made on macOS and rendered on Windows differs from the macOS render by -140.9 dB (energy, relative to the signal); a project
saved on Windows, opened again and rendered again is sample-identical. The long real-time runs were not repeated.

## 1.0.3 (2026-12-28)

1.0.3 adds the Windows build and makes the saved Output and Gain Scale apply from the first sample after loading.

| Check | macOS (Apple M4) | Linux (GitHub Actions) | Windows Server 2025 (GitHub Actions) |
|---|---|---|---|
| Core tests (48 test cases, 131 434 checks, including the golden renders) | pass | pass | pass |
| pluginval, strictness 10, with the editor | pass | pass | pass |
| Fuzzing, editor opened and closed 400 times, 50 instances, damaged states | pass | pass | pass |
| AddressSanitizer + UndefinedBehaviorSanitizer | not repeated | no reports | not run |
| MSVC runtime inside the plug-in, nothing else to install | - | - | checked |

In a real DAW (REAPER 7.8, VST3 and CLAP): a project made on macOS and rendered on Windows differs from the macOS render
by -140.9 dB (energy, relative to the signal); a project saved on Windows, opened again and rendered again is
sample-identical, with every parameter the same. The window was checked at display scales of 100, 125 and 150 %.

Golden renders on Windows, with the same tolerances as before: the current models are within -121 dB; one group of early,
superseded band-pass models (up to 11, never released) is at -44 dB, its long-standing tolerance outside macOS is -30 dB.

The Windows build has been tried on few real computers so far, which is why it is called a beta. The long real-time runs
below were made with 1.0.1 and were not repeated on macOS.

## 1.0.2 (2026-12-24)

1.0.2 changes only where a shelf node is drawn. Checked on the release build (macOS, universal): core tests 47 cases,
all pass; pluginval strictness 10 (with the editor): pass; the output is identical to 1.0.1 (largest sample
difference 0.0). The full checks below were run on 1.0.1; the audio code is the same.

## Why 1.0.1

The same checks run on 1.0.0 found three faults, all fixed in 1.0.1 (details in [CHANGELOG.md](CHANGELOG.md)):

| Check on 1.0.0 | Found |
|---|---|
| Fuzzing | After a NaN or infinite input sample the filters stayed broken and the output was NaN until the plug-in was reloaded. |
| Damaged states | A saved value of `nan` or `inf` loaded as a parameter outside its range and made the output NaN. |
| Audio thread | Two lookup tables were built on first use under a lock, on the audio thread (once per session). |

1.0.1 sounds exactly like 1.0.0 with normal input: every test render matches.

## Systems

| | macOS | Linux |
|---|---|---|
| Machine | Apple M4, macOS 26 | GitHub Actions `ubuntu-latest` (x86_64) |
| Build | universal (arm64 + x86_64), minimum macOS 11, from this repository | Rocky Linux 8, GCC 12 (glibc 2.28), from this repository |
| Formats checked | VST3, AU, CLAP | VST3, CLAP |
| Intel | unit tests run as x86_64 (Rosetta 2); CLAP entry loaded as x86_64 | native x86_64 |

## Results

| Check | macOS | Linux |
|---|---|---|
| Unit tests (47 test cases, 131 433 checks, including bit-exact renders) | pass (arm64 and x86_64) | pass |
| pluginval, strictness 10, release VST3 | pass | pass |
| auval, release AU | pass | — |
| Audio thread: allocations, locks, system calls | 0 | 0 |
| AddressSanitizer + UndefinedBehaviorSanitizer | no reports | no reports |
| ThreadSanitizer | no reports | tests and fuzzing: no reports in Kern-Q (one JUCE framework report, see below); lifecycle and states: incomplete, see below |
| Fuzzing | pass | pass |
| Sample rate, buffer size and side-chain changes | pass | pass |
| Editor opened and closed 400 times, rescaled | pass | pass |
| 50 instances | pass | pass |
| Damaged, empty, old and future states | pass | pass |
| Long run with automation (real time) | 5 h 35 min, then cut off by a power loss: no failure | 5 h 30 min: no failure, memory flat |
| Long run with automation (accelerated, 12 h of audio, with and without the editor) | no failure, memory and processing time flat | — |
| Install by the guide, found and opened by a host | pass | pass |

### Audio thread
`tools/rtguard` is preloaded into the host (`DYLD_INSERT_LIBRARIES` / `LD_PRELOAD`) and replaces `malloc`, `free`,
`calloc`, `realloc`, aligned allocation, `pthread_mutex_*`, `pthread_rwlock_*`, `pthread_cond_*wait`,
`os_unfair_lock`, `sem_wait`, `sleep` calls, `read`, `write`, `open`, `fopen`, `close` and `mmap`. Inside the host's
audio callback each call is recorded with its stack. `plugstress rt` ran 108 configurations: 44.1, 48, 88.2, 96,
176.4 and 192 kHz × buffers of 16 to 4096 samples × side chain off and on, with variable block sizes and automation of
every parameter. Calls made inside Kern-Q's own processing: **0** on both systems.

The JUCE VST3 wrapper (framework code, not Kern-Q's) takes an uncontended lock once per block and once per host
parameter change. No code in Kern-Q takes that lock, so the audio thread never waits on it; this is the same in every
JUCE plug-in.

### Sanitizers
The same commit built with `-fsanitize=address,undefined` and with `-fsanitize=thread` (macOS: Apple clang; Linux:
clang 21), host and plug-in both instrumented: unit tests, `plugstress fuzz`, `life` and `state`, and pluginval at
strictness 10 (macOS: ASan, UBSan and TSan; Linux: ASan and UBSan). No reports from Kern-Q's code.

ThreadSanitizer on Linux is incomplete. Unit tests and fuzzing passed with no reports in every run. The lifecycle check
passed once (shortened, see below); in two other runs it stopped making progress under ThreadSanitizer and was ended by
GitHub's 60-minute step limit, the first time right after a ThreadSanitizer internal error (its lock table overflowed,
see below). The state check did not finish within that limit, and pluginval was not run under ThreadSanitizer on Linux.
The same lifecycle and state checks, at full length, finished with no reports under ThreadSanitizer on macOS, and
without sanitizers on Linux.

Sanitized code runs many times slower, so on Linux the lifecycle and state checks under the sanitizers are shorter
than the release-build runs: 100 rate and buffer changes, 40 editor openings, 3 s of audio per instance, and 20 audio
blocks after each of the 776 states. The full-length runs were made on the release builds and, on macOS, under the
sanitizers too. AddressSanitizer keeps freed memory in quarantine, so the process-size check is off under it; leaks
are checked by LeakSanitizer at exit.

ThreadSanitizer on Linux reports one "destroy of a locked mutex" inside JUCE's `MessageManager::Lock` when the plug-in
is released: when the calling thread already holds the message manager, the lock object returns without marking
itself acquired and is destroyed with its own entry mutex still locked. That mutex belongs to the one short-lived lock
object, so no thread can wait on it and nothing follows from it. It is suppressed by name in `tools/tsan.supp`;
every other report would still stop the run. Because those lock objects stay marked as held, hundreds of plug-in
releases and editor openings exceed the 128 held locks ThreadSanitizer's lock-order checker can track; for the
lifecycle check on Linux that checker (`detect_deadlocks`) is off, while race detection stays on.

### Fuzzing
`plugstress fuzz`, 30 minutes of audio on macOS and 15 on Linux, blocks of 1 to 512 samples: random and extreme values
and jumps of every parameter, block-wise automation; input noise, tones, silence, denormals (1e-40), +24 dBFS, NaN,
+inf, -inf and single NaN samples. Required: finite output for finite input, and normal output again within one
second after a non-finite input. macOS: 1266 non-finite input segments, recovery every time; Linux: 638, every time.
With the most extreme settings (24 bands boosting one frequency, Gain Scale 200 %, +24 dBFS input) the output becomes
very loud, as the settings ask; if the numbers overflow, that block is muted and the filters start again.

### Lifecycle
`plugstress life`: 300 changes of sample rate (44.1–192 kHz), buffer size (16–4096, variable blocks) and side-chain
layout (connected / disconnected) while playing; the editor created and destroyed 400 times, each time rescaled to
0.75, 1, 1.25, 1.5 and 2 and painted, while audio ran on another thread (memory after 400 openings: macOS +1.9 MB,
Linux +0.1 MB); 50 instances playing at once (0.51 % of one core per instance on the M4).

### States
`plugstress state`: 776 states per run — empty, 200 random byte strings up to 70 kB, 200 truncated, 300 with flipped
bits, and 75 edited copies of a real state: every value `nan`, `inf`, `-inf`, `1e300`, out of range, empty or text;
model versions 0 to 999 and negative; no parameters; wrong root; missing or absurd attributes; random values. Required:
no crash, every parameter inside its range, finite output. A good state then loads back within float rounding
(largest relative change 4e-7) and a second save and load is byte-identical.

### Long run
`plugstress soak`, at real-time pace: 48 kHz, 128-sample blocks, side chain on, editor open, slow sweeps of several
parameters every block, a parameter jump about every 2 s and a new set of bands every 5 minutes. A log line every
5 minutes: time, memory, average and worst time per block, load, non-finite blocks. On macOS the run was started as its
own process under `caffeinate -dims`.

**Real time, macOS.** Planned for 12 hours, started 2026-12-23 16:41. After 5 h 35 min (335 minutes of audio,
7.5 million blocks) the machine lost power and restarted, which ended the run and the script meant to restart it.
Up to that point: 0 non-finite output blocks, no crash; process memory 27.5 MB after 5 minutes, 26.7 MB after
30 minutes, 30.1 MB at the end. The slow memory rise was traced (below).

**Real time, macOS, second run** (version 1.0.1, the plug-in code that 1.0.2 also ships): started 2026-12-24 12:18,
ended 2026-12-25 00:18, the full 12 hours (720 minutes of audio, 16.2 million blocks), one attempt, no restart.
0 non-finite output blocks, no crash, 0 failed checks. Memory in use by the heap 13.75 MB in the first log line and
13.69 MB in the last (13.66 to 13.75 MB over the whole run); process memory 43.6 MB after 10 minutes and 33.0 MB at
the end. Mean processing time per hour follows the settings of that hour (88 to 326 µs per block at `nice -n 15` on a
shared machine).

**Real time, Linux** (GitHub Actions, a job ends at 6 hours): 5 h 30 min, 7.4 million blocks, 0 non-finite blocks,
process memory 19.4 MB after 5 minutes and 19.6 MB from the first hour to the end.

**Accelerated, macOS.** The same run without waiting between blocks: 12 hours of audio in about 40 minutes, once with
the editor open and once without. The 12 sets of bands repeat every hour, so the first and the last hour can be
compared like for like. Memory in use by the heap (from the allocator, not the process size): 6.04 → 6.04 MB without
the editor and 13.74 → 13.67 MB with it; process memory 20.8 → 21.1 MB and 43.4 → 43.5 MB; 0 non-finite blocks. Mean
processing time per hour follows the settings of that hour and is the same in the first and the last hour (57.4 and
57.4 µs per block with the editor). `leaks` at exit finds no leaks.

The memory rise in the real-time macOS run came from the test host, not the plug-in: a snapshot comparison showed
the only growing allocation was JUCE's message queue, which the host emptied only while repainting the editor. The
host now runs its message loop as a DAW does (the accelerated runs above use it), and memory stays flat.

Processing time depends on the set of bands: a run of 24 dynamic high-order bands costs much more than a few static
bells. Average load in the real-time runs ranged from 0.3 % to 19 % of real time per 5-minute set on the M4. Worst
single blocks include the low priority the run had on a shared machine (`nice -n 15`); they are a stability record,
not a benchmark.

### Install on a clean system
macOS: a fresh home folder; the archive marked with the quarantine flag the way a browser marks downloads; the steps
of [docs/install-macos.md](docs/install-macos.md) followed literally; after step 4 no quarantine flag is left; a host
scan of the standard plug-in folders (`plugstress scan`, as a DAW scans them) finds Kern-Q 1.0.1, opens it, plays it
and shows the editor. The CLAP entry point and factory load on arm64 and x86_64. AU: `auval -v aufx Krnq Acln`.
Linux: a fresh Ubuntu runner; the steps of [docs/install-linux.md](docs/install-linux.md); pluginval and
`plugstress state` load the plug-in from `~/.vst3`.

## Not covered
- Windows (no build yet).
- Hosts were not driven by hand for this release; the host checks are pluginval, auval and `plugstress`, which loads
  the plug-in through JUCE's VST3 and AU hosting code, as many DAWs do.
- ThreadSanitizer: on Linux only the unit tests, fuzzing and one shortened lifecycle run completed (see Sanitizers);
  pluginval under ThreadSanitizer ran on macOS only.
- The real-time long run lasted 5 h 30 min on Linux and 5 h 35 min on macOS, not 12 hours; 12 hours of audio were
  covered by the accelerated runs. A new 12-hour real-time run on macOS was started after release; its result will be
  added here.

## Repeating the checks
```
cmake -S . -B build -DKERNQ_BUILD_CHECKS=ON && cmake --build build --target plugstress rtguard
P=build/tools/plugstress/plugstress_artefacts/Release/plugstress
DYLD_INSERT_LIBRARIES=build/tools/rtguard/librtguard.dylib $P --plugin Kern-Q.vst3 --scope KernqAudioProcessor rt   # Linux: LD_PRELOAD=.../librtguard.so
$P --plugin Kern-Q.vst3 --seconds 900 fuzz
$P --plugin Kern-Q.vst3 life
$P --plugin Kern-Q.vst3 state
tools/plugstress/soak.sh "$PWD/Kern-Q.vst3" 12 soak-logs
```
The Linux checks run in [.github/workflows/build.yml](.github/workflows/build.yml).
