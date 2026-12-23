// deq — filter design: turns band settings into a cascade of biquads.
// All rules are described in deq/docs/model.md. No allocations: results live in fixed-size arrays,
// so the functions may be called from the audio thread when a parameter changes.
#pragma once
#include <array>
#include <cstdint>

namespace deq {

struct Biquad {           // H(z) = (b0 + b1 z^-1 + b2 z^-2) / (1 + a1 z^-1 + a2 z^-2)
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    bool singular = false;  // matching equations without a solution: zero and pole cancel at an arbitrary place
};

enum class Shape : uint8_t { Bell, LowShelf, HighShelf, LowCut, HighCut, Notch, BandPass, TiltShelf, FlatTilt };

// Slope index as offered by the band: 6, 12, 18, 24, 30, 36, 48, 72, 96 dB/oct and brickwall.
enum class Slope : uint8_t { s6, s12, s18, s24, s30, s36, s48, s72, s96, Brickwall };
int slopeOrder(Slope s);  // 1..16 (brickwall: 0 for cuts; shelves use 16)

constexpr int kMaxSections = 9;

struct Design {
    std::array<Biquad, kMaxSections> sec{};
    std::array<double, kMaxSections> level{};  // set by the steep bell, notch and band pass: the analog value the section is scaled by (0 = none)
    int n = 0;
    bool supported = true;  // false for shapes whose discretisation is still open (flat tilt)
};

// the parts of the bell design that do not depend on the gain, kept between redesigns of a dynamic band
struct BellCache {
    bool edge = true;  // edgeLegacy the cache was built with
    double f0 = -1, Q = -1, fs = -1, fl = 0, fc = 0, r1 = 0, r2 = 0, fa = 0, e0 = 0, k = 0, p0 = 0, pn[5]{};
    double w1[4]{}, w2[4]{}, lc[3][3]{};  // gain-independent weights of the five-point solve (see bellSolve)
};

struct BandSettings {
    Shape shape = Shape::Bell;
    Slope slope = Slope::s12;
    double freq = 1000.0;  // Hz
    double gain = 0.0;     // dB
    double q = 1.0;        // displayed Q
    bool iterRoots = false; // models up to 6: steep bells from the iterative root finder (round-off at extreme settings)
    BellCache* bellCache = nullptr;  // optional (the band's own); the result is the same with or without it
    bool bwLegacy = false;  // models up to 9: brickwall zero pairs in reverse order (same static response, other ramps)
    bool bpLegacy = false;  // models up to 11: steep band pass from powers of the single section, brickwall as 12 dB/oct
    bool steepLegacy = false;  // models up to 12: steep bells and notches from powers of the single section, brickwall as 12 dB/oct
    bool edgeLegacy = false;  // models up to 14: resonant shelves near Nyquist and the 6 dB/oct band pass far below f0
    bool lcLegacy = false;  // models up to 10: resonant low-cut sections from the approximation (asymptote + analog peak)
    bool chainLegacy = false;  // models up to 16: level and order of the sections of steep bells, notches and band passes (same static response, other ramps)
};

// How many pole or zero pairs of the band are real (notch 18 dB/oct, band pass 6 and 18 dB/oct; 0 for the others). When this
// changes while the band runs, the filter memory starts again from the first input sample (measured).
int realRoots(const BandSettings& s);

// Dead zone around 0 dB for gain shapes: for |g| < 0.05 dB the band's output is (1 - a) * input + a * filter(input),
// a = |g| / 0.05 (so the gain at the centre is about g|g|/0.05). Returns a (1 outside the dead zone and for other shapes).
double deadZoneMix(Shape shape, double g);

// Design a band at sample rate fs.
// Deterministic, no allocations, no I/O. Gain shapes at 0 dB return identity sections (same count as the shape uses).
Design design(const BandSettings& s, double fs);

// Individual shapes (exposed for tests).
Design bell(double f0, double g, double Q, double fs, BellCache* cache = nullptr, bool edgeLegacy = true);
Design shelf(bool high, double f0, double g, double Q, double fs, int order, bool legacy = false, bool edgeLegacy = false);
Design cut(bool high, double f0, double Q, double fs, int order, bool legacyBrickwall = false, bool legacyLowCut = false, bool uncappedQ = false, bool edgeLegacy = false);   // order 0 = brickwall
Design notch(double f0, double Q, double fs, bool edgeLegacy = true);
Design bandPass(double f0, double Q, double fs, bool edgeLegacy = true);
Design tilt(double f0, double g, double Q, double fs, int order, bool legacy = false, bool edgeLegacy = true);   // order 1, 2 or higher (shelf sections)
Design bellN(double f0, double g, double Q, double fs, int M, bool iterRoots = false, BellCache* cache = nullptr);  // M = slope / 12 dB/oct, half-gain points kept
double bellSplitShare(bool thirtyDb, double g);                 // 18 / 30 dB/oct bell: gain share of the lower order
Design notchN(double f0, double Q, double fs, int M);    // M = slope / 12 dB/oct Butterworth band stop
Design steepBell(double f0, double g, double Q, double fs, int n, BellCache* cache = nullptr, bool edgeLegacy = false);   // resonance by resonance (model 13), n = slope / 6 dB/oct
Design steepNotch(double f0, double Q, double fs, int n, bool edgeLegacy = false);
Design bandPassSteps(double f0, double Q, double fs, int n, bool edgeLegacy = false);  // 6, 18, 30 dB/oct band pass (n = 1, 3, 5), resonance by resonance
Design bandPassN(double f0, double Q, double fs, int M, bool edgeLegacy = true, bool chainLegacy = true); // M = slope / 12 dB/oct Butterworth band pass, section by section
Design bandPassPow(double f0, double Q, double fs, int M); // the same order from powers of the single section (models up to 11)

// Complex response of a design at frequency f (for tests and the UI curve).
void response(const Design& d, double f, double fs, double& re, double& im);

}  // namespace deq
