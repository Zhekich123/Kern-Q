# deq — digital parametric equalizer: model notes

Product name **Kern-Q** (code name `deq`). A digital mixing and mastering equalizer with up to 24 bands, per-band dynamics, per-band stereo
placement, automatic gain compensation and a spectrum analyzer. This file describes the model in our own words;
it does not refer to any other product.

## Per-band compressor
Each band's dynamics has two modes. Auto (default): detector timing and threshold are set automatically.
Manual: the band exposes Threshold (dB), Attack (ms) and Release (ms), optionally Ratio and Knee. Switching
modes is click-free. Manual-mode parameters are additions with new IDs; the defaults reproduce Auto exactly.

## Scope (stage 1)
- Zero-latency (minimum-phase IIR) processing only. Linear-phase and "natural" phase modes are deferred.
- Mono and stereo; no surround speaker routing.

## Parameters
| Parameter | Range | Mapping |
|---|---|---|
| Band count | up to 24 | — |
| Frequency | 10 Hz – 30 kHz | logarithmic: f = 10 · 3000^r |
| Gain | −30 … +30 dB | linear |
| Q | 0.025 – 40 | logarithmic: Q = 0.025 · 1600^r (r = 0.5 → Q = 1) |
| Type | bell, low shelf, low cut, high shelf, high cut, notch, band pass, tilt shelf, flat tilt | — |
| Slope (cuts, shelves) | 6, 12, 18, 24, 30, 36, 48, 72, 96 dB/oct, brickwall | — |
| Stereo placement | stereo, left, right, mid, side | — |
| Dynamic range | −30 … +30 dB | linear |
| Threshold | −90 … 0 dB or automatic | — |
| External sidechain | per band | — |
| Gain scale | 0 – 200 % | scales the gain of all bands |
| Output level | −inf … +36 dB | — |
| Auto gain | on / off | — |

The dynamics have no user attack/release controls: the time constants are automatic and are to be identified from
tone-burst measurements as a function of band frequency and level.

## Filter design
Bell (measured, 12.12): the analog prototype is the standard second-order peaking section
H(s) = (s² + s·A/Q' + 1) / (s² + s/(A·Q') + 1), s = jf/f0, A = 10^(gain/40), with Q' = Q/√2 (the displayed Q is
√2 times the prototype Q). Boost and cut are mirror images. At 500 Hz this prototype matches to 0.0001–0.03 dB; the
remainder grows with bandwidth and gain and comes from the discretisation described below. The design is not a plain
bilinear transform: near Nyquist a bilinear bell differs by 5–8 dB, while the measured bell stays close to the analog shape.

Bell discretisation (measured, 12.12). The digital bell is a single biquad at the host rate (no oversampling, zero
latency). Its squared magnitude, written as a ratio of quadratics in phi = sin²(w/2), has five free coefficients; they are
fixed by matching the analog prototype exactly at five frequencies:
- DC and f0;
- r1·f0 and r2·f0, with r1 = clamp(1 − 1/Q − 2500·max(0, f0/fs − 0.4)⁴, 0.2, 0.9) and r2 = 1 − 0.05·(1 − r1);
- Nyquist, which takes the analog value at fa = clamp(1.2·f0, 0.45·fs, 0.5·fs).
For cuts, the Nyquist value is additionally kept above a floor that depends on f0/fs, the cut depth and Q (a measured
table; it only matters for deep and very wide cuts above roughly 0.065·fs). Numerator and denominator are then factored
into minimum-phase sections in the phi domain, which stays well conditioned down to 20 Hz at 192 kHz (factoring the
quartic in z directly loses about 1 dB there).
Check against the measured target on 7704 settings (20 Hz–30 kHz, 44.1–192 kHz, gain ±30 dB, Q 0.025–40): median error
5·10⁻⁶ dB, 7702 within ±0.01 dB and ±1°; the worst is 0.014 dB for the widest boost (Q 0.025) near 0.37·fs.

Shelves, 12 dB/oct (measured, 12.12). Analog prototypes:
LS(s) = A·(s² + s·√A/Q' + A)/(A·s² + s·√A/Q' + 1), HS(s) = A·(A·s² + s·√A/Q' + 1)/(s² + s·√A/Q' + A),
s = jf/f0, A = 10^(gain/40). The shelf Q maps to the prototype on a log scale: Q' = Q^p/√2, p = ln 32/ln 1600
(Q' runs 0.125–4; Q = 1 gives the Butterworth-like 1/√2). At low frequencies the digital shelf equals this prototype on the
frequency axis W² = (fs/π)²·φ/(1 − φ/3), a Padé approximation of the identity that is exact to fourth order and maps
Nyquist to 0.78·fs/2.
- Non-resonant shelves (Q ≤ 1), both kinds: five-point match as for the bell, with the points at DC, 0.5·f0·r1,
  0.5·f0·r2 and 0.5·f0, where r1 = clamp(1 − 1/(√2·Q), 0.2, 0.9) and r2 = 1 − 0.05·(1 − r1). Nyquist takes the analog value
  at fs/2. If that target cannot be realised (a pole or zero would reach the unit circle), Nyquist is moved to the point
  where the 5×5 system becomes singular, and the system is solved there in exact rational arithmetic. Error is about
  10⁻⁶ dB; the worst is 0.02 dB at ±30 dB, Q 0.3, f0 > 0.3·fs.
- Resonant shelves (Q > 1), both kinds. Let fl and fu be the lower and upper extrema of the analog response
  (fl·fu = f0²) and x = fu/fs. Then r1 = clamp(1 − 1/(2Q') − 2500·max(0, min(x, 0.5) − 0.4)⁴, 0.2, 0.9), with the same
  high-frequency correction as the bell, and r2 = 1 − 0.05·(1 − r1).
  - x < 0.475: the match points are DC, r2·fl, fl and min(fu, 0.415·fs). Nyquist takes the analog value at
    fa = (fs/2)·max(0.7796, 0.77 + 0.7738·x²), where 0.7796 is the Padé value.
  - x ≥ 0.475: the match points are DC, r1·fl, r2·fl and fl. Nyquist takes the analog value at fs/2.
  Checked on 5760 settings (both kinds, 44.1–96 kHz, f0 100 Hz–21 kHz, ±3…30 dB, Q 1.1–40): the typical error is
  0.001 dB, and 32 settings fall outside 0.01 dB. All 32 have f0 above about 0.33·fs, gain within ±6 dB and Q 20–40; there
  the fourth match point sits above 0.415·fs by a rule not yet known, giving errors up to 0.8 dB.
- High-shelf cuts limit the damping of the zeros: ζz ≥ A^(−3/2)/(40·√2). In the prototype the middle numerator
  coefficient becomes max(√A/Q', 1/(20·√2·A)); the poles and the zero frequency are unchanged. The limit takes effect
  around −23 dB at Q 40 and −28 dB at Q 20. Low shelves have no such limit.

Cuts, 12 dB/oct (measured, 12.12). The prototypes use the same Q mapping as the bell, Q' = Q/√2:
high cut 1/(s² + s/Q' + 1), low cut s²/(s² + s/Q' + 1).
- High cut: the numerator is free, so the match is five-point: DC, 0.5·m, m, f0, and Nyquist taking the analog value at
  fs/2. Here m = f0·max(0.5, √(1 − 1/Q²)): the analog peak when there is one (Q > 2/√3), otherwise 0.5·f0. Unrealisable
  targets fall back to the singular point, as for shelves. Checked on 360 settings: 4 fall outside 0.01 dB, all at
  Q 0.025 right next to Nyquist or at 20 kHz with 44.1 kHz.
- Low cut: both zeros sit exactly at z = 1, so only three conditions remain: c = min(f0, 0.35·fs), r·c and Nyquist
  (analog value at fs/2), with r = clamp(0.3028 − 0.02569/Q², 0.02, 0.2). This is exact (about 10⁻⁶ dB) for Q ≤ 1. For Q > 1
  Nyquist no longer follows the analog value at fs/2, and the rule is still open.
- Measurement note: for low cuts at low f0/fs, a biquad fitted to a float32 impulse response is unreliable. Fit the
  denominator with the numerator fixed against the complex spectrum of a long impulse response instead.

Steeper cuts (measured, 12.12). A slope of n·6 dB/oct is an order-n Butterworth cascade. At Q = 1 it is exactly
Butterworth. The user's Q multiplies the Q of the highest-Q section only; for the 12 dB/oct case this is the Q/√2 above.
- Second-order sections use the 12 dB/oct high-cut rule with their own Q.
- The odd first-order part (and the 6 dB/oct slope itself) is a biquad with fixed zeros that do not depend on f0 or fs:
  high cut −0.667164 and −0.091036; low cut 1 and −0.585711. The three remaining conditions are:
  high cut: DC, 0.45·fs and Nyquist; low cut: 0.046·fs, 0.45·fs and Nyquist (all analog values at the true frequency).
- High cuts 18–96 dB/oct, Q 0.5–4, f0 300–9000 Hz at 48 kHz: within about 10⁻⁴ dB, up to 0.03 dB at 15 kHz. Evaluate the
  cascade as a product of sections, not as one expanded polynomial.
- Steep low cuts need the resonant low-cut rule, which is still open.

Notch (measured, 12.12). Prototype (s² + 1)/(s² + s/Q' + 1), Q' = Q/√2.
- The zeros sit slightly inside the unit circle, so the notch depth is finite: about 1.02·10⁻³·Q·f0/fs. Their position
  depends only on f0/fs (about 1 − |z| ≈ 4.5·10⁻³·(f0/fs)² at low frequency, angle slightly below ω0). No closed form has
  been found yet; it is kept as a table over f0/fs.
- Three conditions for the poles: DC value and slope, plus Nyquist taking the analog value at
  clamp(1.2·f0, 0.475·fs, 0.5·fs).
- Typically within 3·10⁻⁴ dB (complex difference −90 to −130 dB). Weaker near f0 ≈ 0.40–0.42·fs, where the zero table
  has a kink.

Band pass (measured, 12.12). Prototype (s/Q')/(s² + s/Q' + 1), Q' = Q/√2. The zeros are 1 and a second real zero.
Four linear conditions on |H|² = φ(n0 + n1·φ)/(1 + d1·φ + d2·φ²):
- the low-frequency asymptote n0 = (fs/(π·f0·Q'))², i.e. the analog asymptote at the true frequency;
- unity gain at f0;
- the analog value at r·f0, with r = 1 − max(0.5·(1 − Q)², 0.001) for Q < 1 and r = 0.999 otherwise;
- Nyquist taking the analog value at clamp(1.25·f0, 0.425·fs, 0.5·fs).
These four conditions reproduce the second zero exactly (it comes out of n0/n1). On a 44.1/48/96 kHz grid with
Q 0.025–40 the error is within 10⁻³ dB, except at 100 Hz, where the float32 measurement sets the limit.

Tilt shelf (measured, 12–13.12).
- 12 dB/oct: a high shelf with gain 2g scaled by 10^(−g/20), so the low end sits at −g and the high end at +g. Q maps as
  for shelves. A negative tilt is the exact inverse of the positive one (zeros and poles swap), and the high-shelf zero
  clamp does not apply here.
  - Q ≤ 1: points DC, 0.05·c, 0.5·c, c, and Nyquist taking the analog value at fs/2, with c = min(f0, 0.3·fs).
  - Q > 1: always the upper-regime shelf scheme: DC, r1·fl, r2·fl, fl, and Nyquist at fs/2. Here fl and fu are the
    extrema of the 2g shelf, r1 = clamp(1 − 1/(2Q') − 2500·max(0, min(fu/fs, 0.5) − 0.4)⁴, 0.2, 0.9) and
    r2 = 1 − 0.05·(1 − r1).
  - 1001 of 1008 settings fall within 0.01 dB. The misses are ±30 dB at Q 0.1 next to Nyquist.
- 6 dB/oct: A·(s + ω0/A)/(s + ω0·A) with A = 10^(g/20), independent of Q. It is realised as a biquad with a
  near-cancelling pair around −0.586, as in the 6 dB/oct cuts. Conditions: DC value and slope, 0.045·fs, 0.45·fs, and
  Nyquist at fs/2. Error is about 10⁻⁵ dB.

Brickwall (measured, 13.12). A 12th-order elliptic filter with 0.025 dB passband ripple, 90 dB stopband attenuation
and its passband edge at f0. It is the standard bilinear design prewarped at f0, with the gain raised by 0.025 dB so the
ripple lies between 0 and +0.025 dB. It is minimum phase, independent of Q, and within 10⁻³ dB on a 44.1/48/96 kHz grid.
Its six sections go from the lowest pole Q up, and each pole pair takes the zero pair nearest to it (the sharpest pole
gets the zero just past the band edge). The pairing does not change the static response, but it decides what the section
states carry over while the frequency moves: with the reverse pairing (models up to 9) a moving brickwall differed by
-30...-45 dB, with this one by -106...-126 dB (model 10, 13.12). Found by recovering the frequency per tick from the
measured output: no single frequency fitted (-10...-45 dB), so the difference had to be in the sections themselves.

Steep low cuts and resonant low cuts (measured, 13.12). Steep low cuts use the same Butterworth cascade as high cuts.
- Sections whose user-equivalent Q is ≤ 1 use the exact Q ≤ 1 rule. The odd section is the 6 dB/oct low cut, which
  matches at 0.045·fs.
- Resonant sections (model 11, 13.12): the analog poles mapped by z = e^{sT}, corrected by the measured deviation -
  relative change of the log radius and of the angle, and the gain against the low-frequency asymptote (1/(πx))⁴ - from
  a table over (ln x, ln Q), x = f0/fs (it depends on x only: the same at 44.1, 48 and 96 kHz), bicubic between nodes,
  fading as x² below x = 0.002. Measured on 56 × 18 single sections; on 60 held-out settings the response differs by
  median 2·10⁻⁴ dB, at most 3·10⁻³ dB. Steep low cuts against the measurements (24/48/96 dB/oct, 40 Hz - 9 kHz):
  median -75.5 -> -105.9 dB, worst -26 -> -41.5 dB (96 dB/oct, 9 kHz, Q 4). The exact rule behind the table is open
  (no five-point rule of the kind the bells and high cuts use fits; the deviation changes sign near x = 0.1-0.17).
  Models up to 10 keep the earlier approximation (asymptote plus analog peak, up to 0.1-0.3 dB at high f0).

Flat tilt (measured, 13.12). It is independent of Q and slope, and f0 only sets the pivot. The slope is 0.2·g dB per
octave with no shelving at the ends, and the filter is minimum phase.
- It is a cascade of exactly six first-order shelving sections. Their analog centres are c_k = 20·2^(−1.25)·2^(2.5k) Hz
  (8.41 Hz up to 48.7 kHz, every 2.5 octaves). Each section has its zero at c/√ρ and its pole at c·√ρ, with ρ = 2^(g/12),
  so each contributes g/2 dB.
- The sections are discretised jointly. The low ones are close to an unwarped bilinear map; the high ones are not. The
  rule is open, and a table of the twelve roots over (fs, g) is the fallback.

Shelf slopes (measured, 13.12). A slope of n·6 dB/oct is a cascade of shelves at the same f0.
- n/2 second-order sections each use the 12 dB/oct shelf rule, with prototype Q' set to the order-n Butterworth Q values
  and gain 2g/n. Odd n adds a first-order section with gain g/n.
- The user's Q multiplies the Q' of the highest-Q section by Q^p (the same exponent as for single shelves).
- Brickwall shelves are the 16th-order case, identical to 96 dB/oct.
- The first-order shelf has half its gain at f0. It is realised as a biquad matched at DC (value and slope), 0.045·fs,
  0.45·fs and Nyquist, which gives about 10⁻⁶ dB.
- Implementation note: the section with Q' = 1/√2 corresponds to a user Q of exactly 1 and must take the Q ≤ 1 branch.
- 1044 of 1080 grid settings fall within 0.01 dB. The rest are high-order, high-Q shelves above 15 kHz at 44.1/48 kHz,
  which is the same open corner as resonant shelves near Nyquist.

## Processing (measured, 13.12)

Structure:
- Bands run in series as direct-form-I biquads in double precision.
- In a cascade, the second-order sections are ordered from highest to lowest Q, and the first-order section comes last.
  The order matters only while coefficients are changing.
- Bands placed on Stereo, Left or Right run first; Mid and Side bands run after them. With mixed placements the
  result does not depend on the band order.
- Mid/Side use M = (L+R)/2 and S = (L-R)/2.
- Phase matches the reference to within 0.001°: every section is minimum phase.

Dead zone around 0 dB:
- For |g| < 0.05 dB a gain-type band outputs (1-a)·x + a·H_g(x), with a = |g|/0.05. The gain at the centre is
  therefore about g·|g|/0.05.
- Inside the dead zone the filter itself never runs below 0.01 dB: for |g| < 0.01 it is designed at ±0.01 dB, so its
  state matches what the next tick expects. The output is still almost dry because of the mix.
  - At numerically 0 dB during a gain ramp, the sign is the direction of the ramp; otherwise it is positive.

Parameter changes:
- Parameters are smoothed in ticks of 32 samples, counted from the start of every host block.
- On each tick the filter is redesigned from the current values: a coefficient staircase, not per-sample interpolation.
- Each parameter follows a linear ramp in its own unit:
  - gain in dB;
  - frequency in octaves;
  - Q in plain Q units.
- The ramp length depends on the size of the change, expressed as u = |Δgain dB|, 4·|Δoctaves| or 1.5·|ΔQ|:
  T = 20 ms + 130 ms·(1 - u/18)² for u < 18, otherwise 20 ms (150 ms for the smallest change).
  - The length in samples is floor(T·fs/1000).
  - T is the same in milliseconds at every sample rate; the tick stays 32 samples.
  - The three ramps are independent.
- A new target restarts the ramp from the current value:
  - the running ramp takes its step on the current tick first;
  - the new ramp makes its first step one tick later.
  - Fast automation therefore lags noticeably, for example a 0→12 dB move over 100 ms reaches only 5.3 dB by its end.
- Fast frequency ramps get one extra coefficient update inside a tick:
  - this happens when the frequency moves more than about 0.115 octave within the tick (the step to the end of the
    tick, or to the end of the ramp if that comes first);
  - the update falls at sample p, a multiple of 4 and at least 16: the largest p for which the frequency has moved no
    more than about 0.12 octave since the tick began;
  - the coefficients at p use the ramp values at that exact sample.
  - This only shows up at 44.1 and 48 kHz on jumps of about 4 octaves or more.
- Open:
  - host blocks that are not multiples of 32 samples;
  - changes of shape, slope or placement.

## Output, gain scale, auto gain (measured, 13.12)

Output level:
- A linear ramp in amplitude, always 150 ms, whatever the size of the change.

Gain scale:
- Multiplies every band gain in dB: 50 % halves the dB.
- It ramps like a band parameter with u = 0.3·|Δ%|.
- It also enters the dead-zone test and the auto-gain estimate.

Auto gain:
- A static correction computed from the band settings, not from the signal:
  AG = -20·log10( Σ w(f)·|H(f)| / Σ w(f) ).
  - The sum runs over a logarithmic grid from 20 Hz to 20 kHz.
  - |H| is the analog prototype magnitude of the whole curve; the mean is of linear magnitude.
  - w(f) is a smooth weight: about 1 from 100 Hz to 6 kHz, falling to 0.6 at 50 Hz, 0.2 at 30 Hz, 0.7 at 12 kHz,
    0.5 at 16 kHz and 0.14 at 20 kHz (table in deq_tables.h).
  - It is computed from the target settings, not from the smoothed ones.
- Bands on Left, Right, Mid or Side count half:
  - AG = AG(stereo bands) + Σ over each placement p of ½·[AG(stereo bands · bands on p) - AG(stereo bands)];
  - both channels always get the same correction.
- The correction moves as a linear ramp in amplitude. Its length depends on the amplitude change d = |Δ linear gain|:
  T = 10 + 1556·(0.3 - d)² ms for d < 0.3, otherwise 10 ms (150 ms for d → 0).
  - On the first block after a reset it is applied at once.

## Band dynamics (measured, 13.12; first version)

Per band:
- dynamics on/off;
- range: −30…+30 dB, the gain added at full action;
- threshold: −90…0 dB, or Auto;
- external side chain.

There are no attack or release controls; the timing is fixed and automatic.

Static curve, measured with a steady tone at the band frequency:
- Above the threshold the band gain follows the detector level 1:1 (the output stays at the threshold) until the
  range is used up.
- The knee is quadratic: y = (x + W/2)²/(2W) for |x| < W/2, with x the detector level above the threshold.
  - The width grows with the range: W = 3.93 + 0.0467·range² dB.
  - It does not depend on the band gain.
  - Accuracy: 0.012 dB for ranges from 3 to 30 dB.
- Under dynamics the band keeps its shape: a bell at the momentary gain, to within about 0.05 dB.

Detector:
- It listens to the plugin input, not to the output of earlier bands.
- Stereo bands are linked: the louder channel drives both.
- It is a band-pass at the band frequency:
  - for bells with Q ≥ 1 its Q is about 1.075·Q, capped near 7.14;
  - for wider bells the shape departs from a plain band-pass and the gain at the band frequency rises, up to +2 dB at
    the widest Q. A table is used for now.

Detector and timing (fourth version, 13.12):
- envelope: the band-pass output goes through a quadrature allpass pair (two chains of four second-order allpasses);
  power = (i² + q²)/2, so a steady tone gives no ripple bias;
- the louder channel's power is converted to dB and smoothed:
  - attack = max(0, 0.12 ms + 0.035 period − 0.94·Qd/(π f)), in practice almost instant;
  - release: practically instant;
- the knee maps the level onto a target gain change;
- the release depends on the program, through two gain paths in series:
  - a slow path follows the target with 46.6 ms attack and 233 ms release;
  - a fast path follows the target with an attack lag and releases with 71.4 ms toward the larger of the target and the
    slow path.
- The attack lag of the fast path is the main time constant of the onset. It falls with frequency and with Q:
  ln(lag/ms) = 1.132 − 0.140·L − 0.544·s − 0.028·s·L, with L = log2(f/1 kHz) and s = log2(Q) clipped to [−1, 1].
  This gives about 3.1 ms at 1 kHz Q 1, 5 ms at 100 Hz and 1.9 ms at 8 kHz. Fitted case by case it follows this law to
  within 11 % on held-out cases.
- After a short burst the slow path has hardly charged, so the gain comes back quickly. After compression of 200 ms or
  more it has fully charged: the release starts with a plateau of about 50 ms and then falls with about 250 ms.
  Measured with 1 kHz bursts of 5–3000 ms: at 100 ms after a 50 ms burst the gain has recovered to −11.5 dB, and after a
  burst of 200 ms or longer to −16.1 dB.
- Filter structure under dynamics:
  - A band with dynamics runs as a state-variable (trapezoidal) realisation of the same biquads: the poles set g and
    k, and the zeros set the mix of the high-, band- and low-pass outputs.
  - The detector runs over each 32-sample tick of input first. The band is then redesigned for the gain at the end of
    the tick, and g, k and the mix move linearly, sample by sample, from the previous design.
  - The reference shows no 8/16/32/64-sample stepping, and its gain starts moving within 0.5 ms of an onset.
  - Direct form I with gliding coefficients is rejected: it overshoots by up to +1 dB while the gain falls quickly,
    which the reference does not do.
  - Switching dynamics on derives the state-variable state from the direct-form history (same zero-input response).
    The state-variable path keeps that history up to date, so switching off is exact. Toggling is click-free: it
    matches the static band to better than −120 dB.
- A parallel form, with the gain taken as the larger of the two paths, gives a kink after short bursts and fits worse
  (rejected).
- Fitted to the output residual of the engine against the reference: 32 tone steps, 10 bursts and 4 noise signals with
  a moving level, with 20 % of the cases held out.
- Residual on noise: −48…−61 dB (held-out case −60.9; the 80 Hz case is the weakest at −48).
- Tone steps from −50 dB with 24 dB of range: −21…−52 dB, worst at 50–100 Hz with low Q.

Envelope diagnostics (13.12, second pass):
- The squared band-pass output carries a large ripple at twice the tone frequency. A 1 ms attack in dB catches its
  peaks and over-reads the level on low tones: 1.6 dB too much gain change at 50 Hz in the first version.
- The reference's steady gain is the same from 50 Hz to 1 kHz (−12.14…−12.22 dB in the test case). Its detector
  therefore reads the true mean power with no ripple bias.
- A small ripple still reaches the gain: the third harmonic of a compressed tone is −57 dB at 50 Hz, −67 at 100 Hz,
  −80 at 300 Hz and −97 at 1 kHz, falling about 10 dB per octave.
- Rejected: the envelope of a state-variable band-pass, using its band-pass and low-pass outputs as a quadrature pair.
  Its static shape misses the measured detector response by 1–16 dB, against 0.01–0.1 dB for a plain band-pass.
- With an ideal (non-causal) analytic envelope, a separate power smoother is no longer needed. The level attack then
  follows "total time minus the band-pass's own response": about 1.6 ms + 0.8 period, minus Qd/(π f).
- The level release grows slowly toward low frequencies.

Open:
- the onset at low frequencies (50–100 Hz steps with low Q; 80 Hz noise at −48 dB);
- Auto threshold (for a steady tone it acts like about −52 dB);
- detectors of shelves, cuts and the other shapes;
- the side chain;
- Mid/Side detection.

Still to be filled in from measurements: the fourth match point of resonant shelves at high f0 with low gain, resonant
low cuts (and with them steep low cuts), a closed form for the notch zeros, and the discretisation of the flat tilt.

## Auto threshold (13.12)

Measured on steady and stepped tones and on noise:
- the threshold is a peak tracker minus |range|: `thr = track − |range|`;
- the tracker follows the instantaneous squared band-pass output (the detector's band-pass, same Q, louder channel), not the smoothed envelope. It rises instantly; even a 2 ms burst sets it fully;
- it falls at 1.87 dB/s and never drops below −40 dB (so the lowest threshold is −40 − |range|);
- out-of-band tones count only through the band-pass response.

Rejected: a tracker on the smoothed envelope (−30 dB residual on noise); extra power smoothing on the tracker input (best at 0.07 ms, still −35…−40); a wider or narrower tracker band-pass (×1.08 helps a little on noise, but the gain is within the scatter between cases, so Q is kept equal to the detector's).

Residual versus the reference with Auto: noise cases −35…−40 dB, step case −40 dB (fixed-threshold cases are unchanged).

Plug-in: new parameter `b<N>_thrAuto` (added in 0.2.0, on by default). Projects saved before it existed load with Auto off, so they keep their fixed threshold and their sound.

## Steady curve against band width and frequency (13.12)

Steady 1 kHz-tone curves for Q 0.025…10, range ±6…24 dB, and 30 Hz…20 kHz show:
- at the top of the curve the gain change equals the overshoot for every Q (no level offset). The old per-Q detector offset (Gd) was wrong: it only imitated the softer low-level part for wide bands, and it over-compressed loud signals by up to 1.2 dB (Q 0.3);
- the knee width is `3.93 + 0.0467·range² + ΔW(Q, f)`. ΔW does not depend on the range: +14.1 dB for Q ≤ 0.1, +11.2 (Q 0.25), +5.3 (0.5), +2.7 (0.7), 0 (1), −0.92 for Q ≥ 1.4. Near the ends of the audio band, wide bands lose part of it (towards the high-Q value);
- a small level offset rises at low frequencies (−0.12 dB at 30 Hz);
- tones at exact divisors of the sample rate (fs/12, fs/8, …) read 0.17–0.35 dB low. This is a tone-only artifact: off-divisor tones read normally, so it is not modelled.

Implementation: two tables over (Q, f), bilinear in log Q and log f, at 48 kHz. Built from the reference grid plus one correction pass against the clone's own reading. Result: static level difference rms 0.008 dB (max 0.035), knee width rms 0.06 dB.
Tone-step residual after 400 ms: 50 Hz −36 → −49 dB, 100 Hz Q 0.5 −21 → −57 dB. The attack phase (first 30 ms) now dominates.

## Slope on the notch, the band pass and the tilt shelf (model 2, 13.12)
- Tilt shelf, orders above 2: Butterworth section Qs (as the shelves: highest section Q scaled by Q^p), each section
  designed as the second-order tilt with gain 2g/order, plus a first-order tilt of g/order for odd orders. Matches the
  reference to < 0.001 dB at every order and frequency checked (100 Hz – 15 kHz, Q 0.5 – 4).
- Notch and band pass, 24 dB/oct and steeper (even multiples of 12): magnitude is the Butterworth band stop / band pass
  of order M = slope / 12, |H|^2 = 1 / (1 + W^2M), W = w / (Qp (1 - w^2)) (inverse for the band pass), Qp = Q / sqrt 2.
  At low frequency the reference's poles equal the analog Butterworth poles mapped by z = e^{sT} to 5 digits; its zeros
  are per section and slightly apart (not the single section's zero repeated).
- Realisation now: the matched 12 dB/oct section H1 = N/D raised to the Butterworth order in the power domain,
  |H_M|^2 = |N|^2M / (|N|^2M + (|D|^2 - |N|^2)^M); the denominator polynomial in phi is factored (Aberth roots,
  poles chosen inside the unit circle, conjugates paired in z) into M sections, numerator N in each; gain from the
  well-conditioned single-section form. Stable by construction (scan 44.1–192 kHz, Q 0.025–40: no unstable section).
- Accuracy against the reference: 100 Hz residual −48…−81 dB; 1 kHz −29…−53 dB (0.01–0.5 dB); 8–15 kHz several dB off.
  Open: the reference's own per-section design (zeros and high-frequency matching). Rejected: identical cascade
  (2–8 dB off), analog sections with the single-section matching points (unstable above Nyquist, no better at 1 kHz).
- 6 dB/oct on the notch equals 12 dB/oct. Odd steps (band pass 6 and 18, notch 18, 30) are fractional orders in the
  reference (band pass 6 falls about 3 dB/oct); still the 12 dB/oct section here (open).
- Projects saved with model 1 keep the old behaviour (slope ignored on notch / band pass, tilt 6 or 12 only).

## Slope on the bell (model 3, 13.12)
- 6, 12 and 18 dB/oct give the plain bell; from 24 dB/oct on the bell has order M = slope / 12.
- With the matched bell section written as P1 = (X + G) / (X + 1) (P1 its power response, G the centre power gain), the
  order-M bell is P_M = (sqrt(G) Y^M + G) / (sqrt(G) Y^M + 1) with Y = X / sqrt(G). The frequencies where the gain is half
  the centre gain in dB do not move; the top gets flatter and the sides steeper. No fitted constant: the width follows
  from the gain.
- Realisation: numerator and denominator are polynomials of degree 2M in phi = sin^2(w/2); each is split into M
  minimum-phase sections (same root finder as the notch); zeros and poles are paired by angle; the gain is set at the
  centre from the single section.
- Accuracy against the measured response: residual -94 to -127 dB at 100 Hz, -46 to -77 dB at 1 kHz, -18 to -54 dB at
  8 to 15 kHz (up to 2 dB there: near Nyquist the per-section design is still open, as for the notch).
- Open: 18 and 30 dB/oct (fractional orders) currently use the plain bell (0.4 and 1.2 dB off).
- Load: a dynamic bell at 96 dB/oct redesigns every tick with two degree-16 root searches: 2.95 % of a core
  (12 dB/oct: 0.27 %). To be reduced.
- Projects saved with model 1 or 2 keep a bell without slope.

## Bell at 18 and 30 dB/oct (model 4, 13.12)
- Between the integer orders the bell is a chain of the two neighbouring orders (1 and 2 for 18 dB/oct, 2 and 3 for
  30 dB/oct) at the same frequency and Q, sharing the gain: the lower order takes a(|g|), the higher 1 - a(|g|).
  a is tabulated over |g| = 0.25 ... 30 dB (fitted to the measured response; about 0.52 / 0.39 at small gains, rising
  to 0.78 / 0.80 at 30 dB).
- Error against the measured response: within 0.01 dB at 2 dB of gain, 0.1 dB at 12 dB, 0.4 to 0.5 dB at 30 dB. The
  measured shapes are not a fractional power of the bell variable either (best fractional orders 1.36 and 2.54 leave
  about 0.1 dB at 12 dB), so the exact construction is still open.
- Projects saved with model 3 keep the plain bell at 18 and 30 dB/oct.

## Interface: band panel and dynamics controls (13.12)
- The analyser and curves fill the window; a band's controls float in a panel at the bottom when the band is selected
  (click on the empty display closes it). Output, gain scale and auto gain sit in a fixed bar below.
- The band's dynamic range is the outer ring of the gain knob (drag on the ring; double-click on it clears the range).
- Threshold knob: -90 ... 0 dB, fully right is Auto (the threshold follows the signal), as the parameter set offers it.
- The dynamics button opens the dynamics section and switches the band's dynamics on. Auto mode shows the threshold
  only; Manual adds attack, release, ratio and knee.

## Notch and band pass at 18 and 30 dB/oct (model 5, 13.12)
- Identified from the measured impulse responses (a rational model of 4 / 6 poles reproduces them to -146 ... -165 dB):
  the shapes are the band-pass / band-stop transform of a low-pass prototype with "half-order" Butterworth poles and one
  real zero, the same prototype for both shapes and for any frequency and Q:
  - 18 dB/oct: P(s) = (s + sqrt 2) / (sqrt 2 (s^2 + sqrt 3 s + 1)) - poles at 150 deg;
  - 30 dB/oct: P(s) = (s + phi) / (phi (s + 1)(s^2 + 2 cos 54 deg s + 1)), phi = (1 + sqrt 5) / 2 - poles at 126 deg and -1.
  The zero puts |P(j1)| at -3 dB. Far from the centre the band pass falls at 6 / 12 dB/oct, close to it it is steeper.
- Realisation as for the Butterworth orders: x = W^2 of the matched single section, |H|^2 = |P(j sqrt x)|^2 as polynomials
  in phi, the denominator split into minimum-phase sections, the numerator the single section's numerator (zeros at
  infinity of the prototype) plus one section per prototype zero.
- Against the measured response: 100 Hz -75 to -80 dB (notch), -47 to -56 dB (band pass); 1 kHz -37 to -50 dB. Above
  8 kHz the same open point as the Butterworth orders (per-section digitisation near Nyquist).
- 6 dB/oct band pass (model 6): the band-pass transform of a half-order ladder prototype - interleaved real poles and
  zeros, falling at 3 dB/oct over the audio range. Poles -1, -5.7015, -34.693, -301.46; zeros -2.3757, -13.783, -93.795,
  -1463.1 (identified at 1 and 2 kHz). Within 0.04 to 0.3 dB of the measured response; the measured ladder shifts
  slightly with frequency and Q (the outer steps), so the exact rule is still open.
- Projects saved before model 5 keep 12 dB/oct for these.

## Interface update (0.4.3)
- Neutral graphite-black palette (no blue tint); analyser in soft silver.
- Band panel: the band's on/off is a power icon in the band's colour in the top-left corner; the cross in the top-right
  corner removes the band; a click on an empty spot of the display closes the panel.
- Dynamic range: the ring around the gain knob is drawn in the band's colour with a glow, a faint track of where it can go
  and a handle; the range value is shown in the band's colour under the gain knob. The gain knob's component is larger by
  the ring's width on every side (the knob itself drawn the same size as the others), so the ring is never cut off.

## Steep bells in closed form (model 7) and load
- The order-M bell's numerator and denominator in phi, rg a^M + G b^M and rg a^M + b^M (a, b quadratics of the single
  section), have their roots in closed form: (a / b)^M = -rg (or -1 / rg), i.e. M quadratics a - c b = 0 with
  c = rg^(+-1/M) e^(i pi (2k + 1) / M). Roots k and M - 1 - k are conjugate, so each pair gives two sections directly.
  This replaces the iterative root finder on the expanded degree-2M polynomial, which lost accuracy at extreme settings
  (up to tens of dB at 96 dB/oct, high Q, near Nyquist) and was slow: a dynamic band redesigns every 32 samples.
  Projects saved before model 7 keep the iterative version (BandSettings::iterRoots).
- Load without a change of sound: static sections of a stereo band run on both channels at once (two-lane vectors);
  the state-variable sections of a dynamic band run as a wavefront (section s on sample t - s), so neighbouring
  sections overlap; complex square root / division without library guards, angle order by cosine instead of the arc
  cosine. Checked by golden renders of the whole processor (tests/golden/processor_render.f32, 9 configurations,
  bit-exact or below -200 dB).

## Dynamics detector timing 2 (model 8, 13.12)
- On steady noise in wide bands the level attack constant (0.117 ms) smoothed away the fast peaks of the envelope, so the
  band acted up to 0.9 dB less than measured (2.5 kHz, Q 0.7). Timing set 2 drops that constant: the level attack is
  `max(0, attB * period - attK * tbp)`; everything else is unchanged. Projects saved before model 8 keep timing set 1.
- Rejected on the way: power smoothing before the logarithm (the noise offset grows to 1.5-2.3 dB), a wider detector band
  (the detector shape on tones matches within 0.1 dB, off the centre the model even acts slightly more), a refit of all
  timing constants with steady noise added (noise 1-2 dB better, but step release tails 7-10 dB worse; the level release
  then sits on its lower bound, which points to a missing mechanism rather than wrong numbers).
- Auto threshold: the peak tracker matches after noise of any length (0.1-0.2 dB) and right after bursts; the equivalent
  fixed threshold during steady noise matches within 0.35 dB. The remaining difference in Auto on noise is in the knee
  region (0.3-0.5 dB less action at 200 Hz, Q 0.7), the same as with a fixed threshold there.
- Low end, open: the all-pass quadrature pair lags the ideal envelope at the onset of low tones (100 Hz: -15.7 against
  -6.7 dB after 2 ms; 50 Hz: -22.9 against -9.7). The measured gain starts earlier and settles more smoothly; the model
  starts later and overshoots the steady value by up to 1.6 dB. Rejected: a quadrature pair tuned for less low-frequency lag
  (it lags almost as much in the first 2 ms and ripples by 0.1-7.8 dB on steady tones; the measured gain has no ripple).

## Steep bells above a few kHz: what the measurements show (13.12, open)
- Size of the gap (48 kHz, gain +-12): 24 dB/oct up to 1.5 dB, 48 dB/oct up to 2.5 dB, 96 dB/oct up to 4 dB (8-15 kHz,
  high Q); wide bells too (96 dB/oct, Q 0.5 at 2 kHz: 1.1 dB at 6.5 kHz). At 100-250 Hz the model matches within 0.02 dB,
  so the prototype is right and the difference is in the digitisation.
- The measured steep bell does not reach the set gain at f0: 24 dB/oct, Q 4, +12 dB gives +11.99 at 1 kHz, +11.88 at
  3 kHz, +11.39 at 8 kHz; the shortfall grows about as (f0/fs)^2 and with Q, and the peak moves up by an amount that
  scales with the bandwidth (1.065 f0 at Q 2, 1.011 f0 at Q 16, 8 kHz). The model's composition P_M(Y) always gives
  exactly G at f0.
- Identified sections (24 dB/oct = two sections): poles and zeros are the matched-z images (z = e^{sT}) of the analog
  prototype's roots, apart from a damping correction that grows as (f0/fs)^2 and acts mostly on the lower pole pair:
  lower pole Q -0.3 % (1 kHz), -2.5 % (3 kHz), -12.6 % (8 kHz); upper pole Q -0.01 / -0.08 / -0.5 %; frequencies
  -0.06 % / -0.32 % (lower, 3 / 8 kHz). The upper section is within 0.002 dB of its analog section at its pole, the
  lower one 0.19 dB (3 kHz) and 1 dB (8 kHz) low. The whole response equals the analog one only at DC, Nyquist and one
  or two crossings, so it is not a point-matched design.
- Rejected as the digitisation rule: the analog shape itself, plain matched-z (with DC normalisation), matched-z poles
  with a numerator fitted to the analog shape, the single-bell five-point rule applied to each analog section, the
  band-pass frequency warp used for steep notches / band passes, bilinear with each root prewarped at its own frequency.
- Further rejected (13.12): the measured steep bell is exactly of order 2M (an order-2M fit leaves -155...-160 dB), but
  it is NOT a composition P_M(Y) of any single-section shape: no quadratic-over-quadratic Y(phi) puts all its poles and
  zeros on the composition's level sets (relative residual 1e-8 at 1.5 kHz growing to 1e-3 at 8-12 kHz; the model's own
  bells give 1e-16). A matched-z image of the analog prototype at a changed centre / Q / gain does not fit the roots
  either (residual falls by 20-50 % only), and the five-point section rule fails with every zero-pole pairing
  (best 0.9 dB at 8 kHz). The deviation from the matched-z roots is root-specific: for 24 dB/oct, Q 4 the lower pole is
  turned towards more damping by about 0.57 (f0/fs)^2 rad, the upper pole by about 0.03 (f0/fs)^2; for +g and -g the
  roles of poles and zeros swap exactly.

## Dynamics detector timing 3 (model 9, 13.12)
- Diagnosis: the measured output of a dynamic band was inverted tick by tick through the model's own filter (the
  state-variable section with gliding coefficients): the gain value per 32-sample tick that reproduces the measured
  output. The fit leaves -45...-70 dB, so the filter structure is right and the differences were in the detector. The
  recovered gain curves (tone steps, 40 Hz - 4 kHz, Q 0.5 - 3, range +-12 / -24) show an attack that is close to one
  time constant in dB from the first sample; the previous detector (band-pass, quadrature pair, level smoothing, lag)
  was S-shaped: late at the start (the pair lags at low frequencies) and sharp at the end.
- Level: the largest band-pass output power (of both channels) over a sliding window of max(half a period of the band
  frequency, 0.7 ms) - no lag, no ripple on a steady tone (the window always holds a whole cycle of the power), no
  quadrature pair. Release of the level: none (the window), the gain paths release as before.
- Attack: one time constant on the gain in dB after the static curve, ln(tau / ms) = 1.2271 - 0.1698 L + 0.0102 L^2
  - 0.4315 S - 0.0320 S L + 0.0539 S^2, L = log2(f / 1 kHz), S = log2(Q): about 10 ms at 40 - 100 Hz, 1.5 - 4 ms at
  4 kHz; narrower bands act faster.
- Placement tested: smoothing the level in dB, power or amplitude before the static curve fits worse than smoothing
  after it. The window length does not matter for tones (any length of at least half a period), only for noise: one
  period pressed 0.4 - 0.7 dB too much at 100 Hz and 0.6 - 0.9 dB too little at 5 kHz; a window tied to the band-pass
  time constant made wide high bands press too little. Rejected: an envelope from two samples (exact for a tone at
  the band frequency, but far too high on noise).
- Engine residual against measurements (model 8 -> 9): tone steps 100 Hz -26 -> -37 dB, 1 kHz -37 -> -47, 12 kHz
  -28 -> -39...-49, bursts 100 - 300 Hz -22...-26 -> -32...-36, Auto on noise 200 Hz -36 -> -47, Auto steps -40 -> -49,
  three bands -49 -> -53; mean over the whole set -36.1 -> -43.0 (fitted cases), -42.3 -> -44.4 (held-out cases).
  Worse: short bursts at 3 kHz with Q 2 (-30 -> -25, release after a short burst), Q 2 steps at 1 kHz (held-out,
  -37 -> -35). Old projects keep timing 1 or 2.

## Steep band pass section by section (model 12, 17.12)
- The band pass of order M = slope / 12 is a cascade of the analog resonances of the Butterworth band-pass transform
  (w, q in units of f0), each matched separately with the single band pass's method: low-frequency asymptote, the
  analog value at fr = w f0 and at (1 - eps) fr, Nyquist taking the analog value at clamp(1.5 fr, 0.45 fs, 0.495 fs).
  eps = 0.5 (1 - Q)^2 + 0.001 for Q < 1 and 0.001 otherwise, Q of the whole band, for all sections. The real pole of an
  odd order is the single band pass itself (Nyquist point clamp(1.25 f0, 0.425 fs, 0.5 fs)).
- Resonances above 0.49 fs: first point at 0.49 fs, second at min((1 - eps) min(fr, 0.5 fs), 0.995 * 0.49 fs). In a
  narrow range just above Nyquist the four conditions have no minimum-phase solution; then the Nyquist value gives way
  and the denominator at Nyquist is set instead (0.984 for eps <= 0.025, growing with eps).
- eps holds for the single band pass as well (the sum, not the larger of the two terms as in models up to 11).
- Brickwall on the band pass is the 96 dB/oct one (models up to 11 had 12 dB/oct there).
- Accuracy: 160 random settings (12 - 96 dB/oct, 44.1 / 48 / 96 kHz, Q 0.05 - 35, up to 0.49 fs) median -105 dB, before
  -15...-60 dB. The former power-domain form lost all accuracy for narrow steep bands (a polynomial of degree 16).
- 6 / 18 / 30 dB/oct and the steep notches: model 13 below.
  Found for notch sections so far: upper resonance with zeros exactly on the circle and Nyquist from
  clamp(1.8 f0, 0.415 fs, 0.5 fs); lower resonance with Nyquist from 0.415 fs, value and slope at
  t f0, t = 1 - 1 / max(Q + 0.5, 2), and a fourth point below it (f0-independent, 0 for Q <= 1).

## Steep bells and notches, resonance by resonance (model 13, 17.12)

Replaces every "open" note above about steep bells, steep notches and the 6 / 18 / 30 dB/oct band passes and notches.
All frequencies below are in units of f0, x0 = f0 / fs, e is the place where the analog section has its extremum.

- Chain: a steep bell or notch is a chain of analog resonances, each turned into one digital biquad of its own. A biquad
  is fixed by four equalities of |H|^2 in sin^2(pi f / fs): three points near the extremum (r1 e, r2 e, e) and Nyquist, which
  takes the analog value at clamp(1.8 e x0, 0.415, 0.5) fs; DC is 1. The lower extremum is used, the upper one when the
  lower is too shallow (| |H|^2 - 1 | below 2.5e-6 up to 24 dB/oct; steeper: 1e-4 while 2 pi x0 < 0.5, 1e-5 above). Without a usable one (also when
  the only extremum lies more than 1.3 times above f0) the points stand at clamp(Q, 0.5, 1) and Nyquist follows f0. Near Nyquist the points stop at 0.499 fs.
- Bell of order n = slope / 6: pole and zero resonances at s = (sqrt 2 / Q) 10^(-+g / (40 order)) e^{i a}, a from the Butterworth
  angles of n / 2, every one giving a pair w, 1 / w of equal Q. An odd number of pairs adds the plain 12 dB/oct bell of the
  same Q with its share of the gain. Brickwall on the bell and the notch is the 96 dB/oct one (models up to 12 had 12 dB/oct).
- 30 dB/oct: one pair at 54 degrees and the plain bell with a fifth of the gain. 18 dB/oct: one pair, whose angle depends on the
  gain only: cos 2a = sqrt 2 cosh(ln 10 g / 80) - 1 (cos 2a = sqrt 2 - 1 for small gains, 30 degrees at 12 dB).
- Notch, every section alike: equality at t, r2 t and r1 t (units of f0) with r2 = min(Q^2, 1) - 0.001 and
  r1 = 0.9943 - 0.9 / Q^2 for Q >= 1, 0.0943 Q^2 below. If the analog section has an extremum below f0 (deeper than 2e-6), t is
  there, not below 0.5, and Nyquist takes the analog value at clamp(1.8 t x0, 0.415, 0.5); without one Nyquist uses x0 itself and
  t = clamp(Q, 0.5, 0.9998) for the upper resonance, 1 - 1 / (2 Q + 0.57) for the lower one (fitted, 0.5 below Q 0.88).
- Merging zeros: when the solution wants two different zeros on the unit circle, they become one double zero; the values at DC
  and Nyquist stay, and the denominator is solved again with equality at t. This is why notch zeros sit next to f0 and not
  exactly on it (Q < 1), and it replaces the table of matching points tried before.
- Shared root: when numerator and denominator are both negative at Nyquist they share a root; a first-order section through the
  two upper points is left, its zero not beyond Nyquist.
- Band pass 6 dB/oct: a ladder of six real pole-zero pairs, 7.5 dB each, so that the floor is exactly -45 dB. 18 dB/oct: a
  band-pass resonance and a section with real zeros; 30 dB/oct: two band-pass resonances and a section with real zeros.
- Cuts: a section is never sharper than Q = 40 / sqrt 2 (the 12 dB/oct cut at the top of the Q range), so steep cuts stop growing
  a higher peak from some Q on: 24 dB/oct at 21.6, 48 at 11, 96 at 5.5. Bells, shelves, notches and band passes show no such limit.
- Gently resonant low-cut sections (1 < Q < 2): equality at t and 0.2 t, t = 2 / (1 + 1 / Q^2) up to Q 1.155 and a smooth curve
  above, t x0 not above 0.5 - 0.15 / Q^2; Nyquist takes the analog value at a point that depends only on the place of the
  resonance peak (same curve for every Q). Below 0.002 dB up to 17 kHz; the model 11 table, up to 1 dB off here, stays for Q >= 2.
- The minimum-phase polynomial of a section comes straight from its values at DC and Nyquist and b0 b2 (no complex roots);
  checked against 60-digit arithmetic, up to four digits better than the former route for poles far below f0.
- f0 above Nyquist is not matched yet: the design is taken as it comes, or just below Nyquist when there is no solution.

## Band listening (0.9.0, 17.12)
- While a band is listened to, the output is the plug-in input through a filter for the region the band works on; the
  equalizer keeps running behind it, unheard. Other bands, gain scale, automatic level and the band's on / off state have
  no effect; the output level has. The filter depends on shape, slope, frequency, Q (for the bell also on the gain).
- Bell: band pass of the band's slope with Q (1 + 24 / slope) (slope in dB/oct, at least 12 in this formula) times a
  96 dB/oct band pass with 0.4 Q; level = the gain if positive, 0 dB otherwise. Notch: the same with 0.9 Q, 0 dB.
- Low shelf: high cut at f0 k, high shelf: low cut at f0 / k, Q 1, slope max(48, slope);
  k = d/2 + sqrt(1 + d^2/4), d = sqrt 2 * 12 / slope / Q^p, p = ln 32 / ln 1600 (6 dB/oct: without Q).
- Low cut: high cut of the same frequency and slope, Q 1 (what is removed); high cut: the opposite. Band pass: itself.
  Flat tilt: band pass with Q 1. Tilt shelf: itself.
- Left / right bands are heard on their side only, mid on both, side in opposite polarity. Fade 20 ms, linear.
- Accuracy over 137 random settings: median -109 dB; the worst ones are the 6 / 18 / 30 dB/oct band passes.
- Shelves and tilts: the damping of every resonance has the limit 1/(20·√2) that the cuts have. In the section forms
  (s² + c·s + A) / (A·s² + c·s + 1) (low shelf) and (A·s² + c·s + 1) / (s² + c·s + A) (high shelf, A = 10^(g/40)) the limits are
  c >= lim and A·lim (low: numerator, denominator), lim/A and lim (high). Only the sharpest section of a 96 dB/oct shelf with
  Q above about 30 reaches them. In a tilt both c have the limit lim; a negative tilt
  is designed as the inverse of a positive one, where the limit then reads A·lim.
- A touching double zero is accepted with a tolerance that grows with the size of the coefficients (1e-12 + 4e-15·|c1|). With
  a fixed tolerance up to 44 % of the steep notches around 100 Hz went to an ill-conditioned substitute and peaked.

## Gain limit and the display (model 14, 17.12)
- The gain a band runs at is clamp((gain + dynamic gain)·gain scale, ±30 dB) for every gain shape, static bands included; the
  static level correction (Auto Gain) uses the limited gain too. Models up to 13 run without the limit.
- Narrow steep notches of old projects (48 dB/oct from Q 8, 72 from 1.5, 96 from 1) use the present design: the earlier one was
  ill-conditioned there and could peak by tens of dB. That is the only change to the sound of old projects.
- Display: the dB scale (±3, 6, 12, 30) ends above the band panel, so nodes and dynamic ranges within the scale are never behind
  it. Dragging a node, a gain or a range out of the scale widens it; the same drag back narrows it again; after the drag it stays.
  The end of a dynamic range has a pair of arrows that can be dragged; Alt + wheel over a node changes the range.

## Near and above Nyquist (model 15, 17.12)
x = f / fs, x0 the band's frequency. Every section is matched to its analog curve at a few points; what changes near the top is
where the points and the Nyquist value sit.
- Resonant shelf sections: the fourth match point is min(fu, max(0.415, 0.50125 - 0.471233 (fu - fl) / fs) fs), fl and fu the
  two extrema (measured to 2e-6). Replaces the open rule above 0.415 fs.
- Resonant low-cut sections: one closed form for every Q > 1 instead of the table: equality at t f0 and 0.2 t f0, s = 1 / Q^2,
  1 / t^2 = 1 - s + c s^2 with s not below 1 / 400; t x0 not above max(0.35, 1 - t x0), 0.49 and 0.5 - 0.15 s; Nyquist takes
  the analog value at max(pk, 0.3925 + 0.7716 (pk - 0.15)^2), pk the peak / fs, 0.5 for a peak above Nyquist.
- 6 dB/oct band pass: poles exactly 2^(5k/2), zeros 7.5 dB above them.
- Steep bell sections (18 - 96 dB/oct) by the extrema of the section's own analog curve. One extremum: the last point at
  min(ex, 1) min(Q, 1) f0, Nyquist from 1.8 ex f0. Two: both from the lower one; if that one is shallow (under 1e-4 while
  2 pi x0 < 0.5, under 1e-5 above) from the upper one. Q < 0.3, or Q < 0.5 with a shallow lower extremum or with none: the
  lower section stands at e(Q) f0, the upper one at min(1 / e, 0.25 / x0) f0. No extremum and Q >= 0.5: min(Q, 1) f0.
  Where no positive solution exists the numerator and the denominator share a root: the section falls to first order.
- Steep notches: first point (0.99401 - 0.9 / Q^2) of the last one; the last one of the upper section at
  0.9998 - 5 (x0 - 0.4)^4 above 0.4 fs; Nyquist follows the extremum itself. The middle section of 30 dB/oct is matched at
  0.999 f0 and f0.
- Gentle notches (6, 12 dB/oct): the zeros do not depend on Q; they bend where 1.2 f0 reaches 0.475 fs and fs / 2 and at
  0.49043 fs, so they are tabulated between these bends. Above the last bend the direct match gives them.
- A band above fs / 2 keeps its frequency (earlier models held it at 0.4999 fs). The same points serve, held back from
  Nyquist: the lower ones count from min(f, fs / 2), the last one stops at 0.49 fs (0.499 fs in the steep bell and notch
  sections), the point just below a band-pass centre or a high-cut peak at 0.48755 fs. The brickwall edge stops at
  tan(pi x0) = 200, 0.4984 fs.
- Known remainder: notches with f0 in 0.5 - 0.505 fs, up to 1 dB; single settings of steep bells, shelves and notches between
  22 and 30 kHz, mostly 0.1 - 0.5 dB at the very edge.
- Legacy numerics: a very narrow steep notch held at 0.4999 fs (models up to 14) depends on compiler rounding at -85 dB.
- Very wide steep bells (found 22.12): the upper sections of the wide rule below Q 0.3 do not take the general lower points
  (r1, r2 of the bell) but one point at 0.1 of the last point and a second one by Q: 0.56 at Q 0.03, 0.44 at 0.05, 0.29 at
  0.07, 0.14 at 0.09, through 0.1 near Q 0.094 and close to DC from Q 0.1 (measured table). The lower sections keep the general
  points (the new ones there cost up to 0.007 dB for f0 near fs / 4). With them e(Q) is exactly 0.05 up to Q 0.1636 and the
  table above changes only a little (0.0511 -> 0.05127 at Q 0.165 ... 0.17373 -> 0.17371 at 0.28). Fitting single points had
  pointed at a cap of 0.264 fs for the first section; that was this rule seen through the wrong parameter (residual 0.005 -
  0.03 dB, and of the other sign at 96 kHz). With the new points: 0.36 -> 0.0001 dB (Q 0.05, 768 Hz), 0.11 -> 0.0002 (Q 0.165).
  Held-out random wide bells (3 x 240, 18 - 96 dB/oct, 44.1 / 48 / 96 kHz): over 0.01 dB 29 / 24 / 20 -> 1 / 1 / 1 (the ones
  left are 24 dB/oct bands near Nyquist), out of tolerance 3 / 3 / 2 -> 0, none worse by more than 0.002 dB.
  Rejected on the way: other caps of the upper point, the Nyquist point of the first section, first-order reduction by other
  points or a threshold. Open: Q below 0.04 still leaves up to 0.06 dB (Q 0.03 at 20 kHz).
- 12 dB/oct cut tilt without a section through the Nyquist target (found 22.12; f0 above 0.3 fs, Q about 0.09 - 0.3, |g|
  about 20 - 28 dB): the cut is not the inverse of the boost here. It is designed directly through the same four points
  (their inverses), and the fifth condition is not a Nyquist magnitude but the denominator of the section at Nyquist:
  1 + c3 + c4 = 8787.5 in the sin^2 form (measured 8787.0 - 8791.5 over f0, Q, gain and 44.1 / 48 / 96 kHz; the response
  hardly depends on it, 8787 and 8789 both give 0.00002 dB). As an offset of the Nyquist target the same choice looked
  scattered (0.008 - 0.12 dB). The boost keeps the old fallback (its offsets are only 2e-5 - 9e-5 dB, below 0.01 dB already).
  Random cut and boost tilts in this region (500 settings): over 0.01 dB 7 -> 1 (a boost at 96 kHz, 0.011), the full
  response audit 2877 -> 2878 in tolerance; dynamics unchanged (640 cases, no change over 1 dB).

## Dynamics, automatic timing (model 16, detector timing 4, 17.12)
Replaces the windowed level, the offset tables and the earlier automatic threshold for new instances. Measured sample by sample:
with a sine on one channel and a cosine on the other the ratio of the two moduli is the band gain at every moment; with a loud
tone on one channel and an impulse on the other the impulse response is the filter the band runs at that moment.
1. Detector: a second-order filter on the plug-in input, the louder channel's instantaneous power, no window, no smoothing.
   Bell and tilt: band-pass; low shelf: low-pass; high shelf: high-pass (frequency not above 10 kHz). Slope does not matter.
   Qd = min(0.75·√2·Q, 5·√2); the band-pass keeps its analog width ((w0 / 2) / tan(w0 / 2)).
2. Static curve: soft knee centred on the threshold, width 3 + 0.14 r² / 3 + X dB (r = |range|). Bell: X = clamp(min(s / 2,
   c·log2(f / 28.25)) + min(s / 2, c·log2(10527 / f)), 0, 15), s = c·log2(1 / Q² + 0.235), c = 2.9975. Low shelf:
   c·log2(f / 160.4), high shelf: c·log2(3743 / f), both within 0..15. A tilt uses the bell law with an equivalent Q (table).
3. Times: the curve output is held - up at once, down with the hold time (6.3 - 15 ms) toward the present value. The slow path
   charges from the held value (52.13 ms up, 243.1 ms down). The fast path moves toward the larger of the two: attack from the
   table over frequency and Q, release 46.8 + 2602 / √(lo·hi) ms, not above 72.8, lo and hi the band edges.
4. Automatic threshold: |range| below an amplitude follower of the detector filter output. Up at once, down with 4368 ms toward
   the present modulus, not below −40 dB. (Earlier models: a constant fall of 1.87 dB/s.)
5. Filter: designed only at gains a whole number of dB away from the static gain (at the gain scale in force). Between two nodes
   g, k and the three output weights of the state-variable sections move on straight lines with the gain, sample by sample.
   Where the total gain passes 0 dB the nodes start again at ±0.01 dB; the last node stands at the ±30 dB limit.
   In a steep bell every section but the first is 1 at Nyquist, the first carries the level, and in each pair of resonances the
   lower one comes first. Only motion shows this; the static response is the same.
6. Where the matching equations of a gentle shelf have no solution, a pole and a zero cancel at a place that is rounding noise in
   the reference. Here that root moves onto the other pole, so the path to the next node stays smooth. Such settings (about
   1 in 100, Q near 0.45) keep a residual of −20 … −30 dB on noise.
- The tick is cut at the nodes and where the gain leaves a straight line by more than 0.0005 dB.
- Rejected: a level window, release toward a scaled value, a slow path from the fast output, interpolation of direct-form
  coefficients or of g², a gain-scaled threshold decay in dB or in power.
- Manual mode keeps the earlier windowed level. Models up to 15 keep their detector and filter path (golden renders).

## Moving and switching bands (model 17, 17.12)
The static response does not change; these rules are heard only while a band moves or switches.
1. Level of the sections. Each section of a steep bell or notch is 1 far above in the analog prototype, each section of a band
   pass is 1 at f0; the discrete section is divided by that analog value, not by its own value at Nyquist or at f0. In a pair of
   resonances the lower one comes first. (Before, the order of a steep band-pass pair hung on rounding: the sections changed
   places while Q moved, with bursts of tens of dB.)
2. Real roots. Where a pole or zero pair turns from complex to real the filter memory starts again: all past inputs and outputs
   of every section become the first input sample. Notch 18 dB/oct at Q = 0.5; band pass 18 at Q = 1; band pass 6 at
   Q = z / √2 for z = 1, 2.371, 5.657, 13.41 … Decided once per block of at most 256 samples (the host's blocks, cut), from the
   Q of the last tick, and done at the first sample of the block. At that moment the sound depends on the host's block size.
3. A new shape or slope starts the memory the same way, from the first sample of the block.
4. Placement, on / off, adding and removing a band: each channel of the band goes in or out on a straight line of 20 ms
   (dry + w · (filtered − dry)). Two filter memories: left or mid, right or side. They are kept when the placement changes;
   a channel that comes in starts from zero. Side = (right − left) / 2, which matters only for the kept memory.
5. Nothing fades and nothing refills before the first block after a reset.
- Rejected: scaling by the digital value at Nyquist, at f0 or at the peak; clearing or permuting the memory at the real-root
  point; swapped section order on one side of it.
- Open: a few steep shelves near 6 kHz in gain moves (about −49 … −55 dB), one notch 18 dB/oct case (−40 dB).

## Cancelling pair of singular shelf sections in dynamics (18.12)
Where the matching equations of a shelf section are singular, a real pole and a zero cancel; where they sit does not change
the static response, but in the nodes of a dynamic band it shapes the path between nodes. The reference puts the pair so that
the two poles of the section, as a state-variable filter (g^2 = t(r) t(o), t(z) = (1 - z) / (1 + z)), have the natural
frequency gn * f0: gn = 0.07399 + 0.05745 x^2 for the low and high shelf, 0.08999 + 0.1865 x^2 for the tilt shelf (x = f0 / fs),
independent of gain and Q, and for the falling tilt as well (so it belongs to the dynamics, not to the design). Measured on 64
settings with one singular node each (residual with the measured place -68 ... -118 dB). The reference repeats itself on these
settings to -77 ... -141 dB when the frequency moves by 1e-6, so the place is not rounding noise.
Rejected: a fixed offset of the singular Nyquist target, the error of a linear search on a 0.02 dB grid, one more matching point.
Open: steep bells with Q 4 - 6.5 (dynamics).
Open (23.12): a few tilt shelves whose dynamic gain starts at 0 dB (tilt 36 dB/oct at 14.1 kHz, Q 5.1: -51 dB) want the pair
on the other pole (r = o), which brings that setting to -77.5 dB; the same rule spoils other tilt settings (to -24 dB), and
on 96 random tilt shelves the natural-frequency rule wins about 10 to 2. Both ends of a node span must follow one rule.
The detector band and the static curve match there to 0.01 dB; only the first span next to 0 dB differs (0.1 - 0.2 dB).

## External side chain (0.15, 18.12)
Each band can let its dynamics hear the plug-in's second (side-chain) input instead of its own signal (band menu: Side chain).
Measured on the reference with a fixed threshold:
1. The side-chain detector has no band filter: a tone of the same level drives the band the same from 60 Hz to 16 kHz (the
   last 0.5 dB at 16 kHz is the sampled peak of an unfiltered tone). The normal detector hears the band's region only.
2. It takes the louder side-chain channel sample by sample, whatever the band's placement (left, right, mid or side bands as
   well); a mono side chain counts as both channels.
3. Silence on the side chain, or no side chain connected, leaves the band at its static gain.
4. Times, static curve and knee are those of the band (frequency and Q), as without the side chain.
With these rules the side-chain renders match the reference at -50 dB or lower in 156 of 160 random settings (median -84 dB).
Difference by choice: with the automatic threshold the reference ignores the side chain; here the automatic threshold follows
the side chain too (the amplitude follower hears the same unfiltered louder channel).
The window draws the side-chain spectrum (amber) while a band hears a connected side chain.

## Brickwall on the tilt shelf (18.12)
The brickwall setting of the tilt shelf is its 96 dB/oct design: the measured impulse responses are identical (44.1, 48 and
96 kHz, any frequency, Q and gain). It used to fall back to 12 dB/oct here (up to 27 dB off).

## 6 dB/oct high cut at very low cutoff (18.12)
Above f0/fs = 0.0008327 the first-order high cut keeps its fixed zeros (−0.667164, −0.091036). Below that, the measured
zeros and the second (fast) pole move smoothly with f0/fs only; below f0/fs = 0.00031935 the first zero sits at Nyquist.
The design reads z1, z2, p2 from tables over f0/fs and sets the gain and the slow pole so that the level is exact at DC
and at 0.45·fs (closed form: a quadratic in the pole). Checked against measurements away from the table points at 44.1,
48 and 96 kHz: within 10⁻⁴ dB; the 18 and 30 dB/oct cuts that contain this section stay within 0.01 dB.

## Dynamic nodes never sit at 0 dB (18.12)
Nodes stand 1 dB apart from the static gain. A whole-dB static gain whose dynamic path reaches 0 dB (for example +2 dB with
a −4 dB range) used to put a node exactly at 0 dB, which is the plain identity design; the coefficient path to it was
wrong and clicked. A span that reaches 0 dB now counts from zero (nodes at ±0.01 dB and on), like one that crosses it.
On recorded stems this took the residual of an ordinary dynamic setting from about −30 dB to −78…−93 dB.

## A mid or side band turns the whole chain to mid/side for the detectors (18.12)
When any band of the plugin is set to Mid or Side (whatever its shape and gain, and also when it is switched off, as long
as it exists), the detector of a Stereo band hears the louder of (L+R)/2 and (L−R)/2 instead of the louder of L and R
(measured: a left-only tone then reads 6 dB lower). Left and Right bands, and the external side chain, keep their
inputs. Before this, a stereo dynamic band next to any mid/side band was off by −10…−20 dB on recorded stems; now
−74…−92 dB.

## A dynamic band resting at exactly 0 dB forgets what it passed (18.12)
While a dynamic band's gain is exactly 0 dB (static gain 0 and no dynamic gain yet), its filter memory is emptied at the start
of every block (the host's blocks, cut to 256 samples). When the band then starts to move, the filter builds up from nothing,
so a narrow low band reacts a few milliseconds later than one that had kept ringing with the quiet signal (measured with tone
steps: 77 Hz, Q 12, about 5 ms; 40 Hz about 12 ms; the delay follows Q / f). A static gain even 0.01 dB away from 0, or a
band already moving, keeps its memory. The same at host blocks of 128, 256 and 512 samples.
- Rejected on the way: a lower cap on the detector Q and a scaled attack or hold time (each tone step needs another value);
  a node exactly at 0 dB; a 0 dB node that freezes the memory; a 0 dB node with poles of a fixed Q (0.3 ... 1.5); clearing
  at every 32-sample tick while the gain is 0 (wrong where the signal began a fraction of a millisecond before the band
  moved); clearing only at 8192-sample blocks.

## Tilt shelf times above Q 4 (19.12)
A dynamic tilt shelf times like a bell of an equivalent Q. Above Q 4 the equivalent Q grows about as 1.9 sqrt(Q), independent
of frequency: 4.27 at Q 5, 4.79 at 6, 5.51 at 8, 6.06 at 10, 6.45 at 12, 6.95 at 14, 7.4 at 16, 8.9 at 20, 11.0 at 28, 13.3 at 40,
proportional to sqrt(Q) beyond (measured on tone bursts and hits from 60 Hz to 4 kHz). Earlier models used the Q itself above 4,
which also made the times jump at Q 4. Above Q about 2 only the attack matters: the knee term is zero there and the fast release
does not show.
Rejected (measured): another cap of the detector Q (5, 9, 12, none: all worse); a tilt time table of its own (attack over
frequency and Q, hold and release over frequency) fitted on one test signal: worse on 84 of 112 random settings.
Open: near Q 4 low tilts (about 125 Hz) want a slightly longer attack than the table gives, 30 Hz at Q 7 a shorter one.

## Nodes past the +-30 dB limit count from the turn (23.12; replaces the open note of 19.12)
Measured with a tone at the centre of the band (sine left, cosine right, so the band gain reads at every sample), static 10.9
dB, range 19.62 dB, manual threshold:
- coming up from silence the nodes count from the static gain as everywhere else, with the last one at the limit;
- after the dynamic gain turned back from a point where static + dynamic lay past the limit, the nodes count from that turn:
  one node at the turn (designed at the limit), the next 1 dB below, and so on. The settled gain after a fall from 19.62 /
  19.4 / 19.25 dB of dynamic gain climbs 0.48 / 0.70 / 0.85 dB per dB - exactly (31 - static - turn) - and it stays so while
  the level rests;
- later small turns (rises of 0.002 to 0.2 dB and back) leave the nodes where they are; a higher turn past the limit takes
  over; a rise from below the first node under the turn, or a return to rest, counts from the static gain again;
- turns inside the limit change nothing (a fall from 9.5 dB at 5 dB static: exact to 0.001 dB on the static nodes).
A level swaying at the limit: manual threshold -46 .. -50 -> -101 .. -125 dB, automatic -42 .. -58 -> -90 dB. This also
explains the beating-tone note of 19.12 (two tones at the limit read 0.1 to 0.2 dB below it).
Rejected on the way: nodes counted from the end of the range at every fall (right for falls from the end only, wrong at rest
and for lower peaks), from every turn including small ones (moves the nodes on rounding wiggles), from troughs on the way up.

## Steep bells: the cancelling pair of a first order section (21.12)
Above some gain a far section of a steep bell (48 dB/oct and steeper, high f0) has no second order solution and keeps a real
pole that a zero cancels exactly. Statically its place changes nothing, but between dynamic nodes, where the state-variable
coefficients are interpolated, it shapes the path. The shelves' rule (the section's two poles, seen as a state-variable filter,
have natural frequency gn * f0, gn = 0.07399 + 0.05745 x^2) fits these sections: Bell 48 f15294 Q0.45 attack 0.52 -> 0.02 dB,
Bell 48 f12000 Q0.4 4.05 -> 0.30 dB, Bell 96 f5299 Q0.34 3.71 -> 0.77 dB; 48 random singular settings 3 better, none worse;
full dynamics audit (640 cases) 2 better, none worse.
Open: the first pair of sections. There the best place scatters from -0.8 to 0.998 between settings with no single law yet, so
it keeps the pair at 0.

## Bell attack and hold table: 7 more Q columns (21.12)
The attack of the fast path is the smaller of an upper limit that depends on Q only (11.11 ms at Q 0.17, 10.59 at 0.23,
10.04 at 0.3, 9.46 at 0.4) and a time that falls with frequency. Where the two meet between two columns of the grid, the
bilinear interpolation cut the bend (f 250 Hz, Q 0.26: 10.144 ms instead of the measured 10.315). Measured 7 more columns at
all 28 frequencies (Q 0.2, 0.26, 0.35, 3, 5.5, 10, 14; 196 points, fit residual <= 5 mdB); the old grid missed by up to 6 %
(20 Hz, Q 14). Bell 96 f255 Q0.26: -53 -> -77 dB; full dynamics audit: 52 cases better by more than 1 dB, 10 worse (all
already better than -75 dB).
A tilt's equivalent Q was measured through the old grid, so a tilt reads only the old columns (its times stay as measured;
with the new columns 53 tilt cases got worse).
