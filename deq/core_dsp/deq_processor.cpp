#include "deq_processor.h"
#include "deq_simd.h"
#include "deq_autogain.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>

namespace deq {

double rampMs(double u) {
    u = std::abs(u);
    const double r = u < 18.0 ? 1.0 - u / 18.0 : 0.0;
    return 20.0 + 130.0 * r * r;  // 150 ms for the smallest change, 20 ms from u = 18 on
}

void Ramp::retarget(double t, double u, double fs) {
    if (t == target) return;
    start = value;
    target = t;
    length = std::max(1.0, std::floor(rampMs(u) * fs / 1000.0));  // whole samples, rounded down (measured)
    elapsed = 0;
    active = true;
}

void Ramp::advance(double samples) {
    if (!active) return;
    elapsed += samples;
}

namespace {
// value of a ramp at the start of a tick
inline double evalRamp(Ramp& r) {
    if (!r.active) return r.value;
    double t = r.elapsed / r.length;
    if (t >= 1.0) { r.value = r.target; r.active = false; }
    else r.value = r.start + (r.target - r.start) * t;
    return r.value;
}
// Fast frequency ramps (measured): if the frequency moves more than kFastStep octaves in one tick, the tick gets one
// extra update at sample p (a multiple of 4, at least 16): the largest p whose part of the step stays within kSplitStep.
constexpr double kFastStep = 0.1154;
constexpr double kMinGain = 0.01;  // dB
constexpr double kSplitStep = 0.120;
inline int splitPos(double octPerTick) {
    if (octPerTick <= kFastStep) return kTick;
    int p = 28;
    while (p > 16 && p * octPerTick / kTick > kSplitStep) p -= 4;
    return p;
}
// bands above half the sample rate keep their frequency: what is left of them below it stays; up to model 14 they stopped there
inline double clampFreq(double f, double fs, bool edgeLegacy) { return std::clamp(f, 1.0, edgeLegacy ? 0.4999 * fs : 30000.0); }
}  // namespace

void Processor::prepare(double sampleRate) {
    fs_ = sampleRate;
    BandParams probe;
    (void)autoGainDb(&probe, 1, 1.0);  // builds the auto-gain weight grid outside the audio thread
    for (auto& b : bands_) b.det.prepare(sampleRate);
    reset();
}

void Processor::setOutputGain(double dB) {
    if (dB == outDb_) return;
    outDb_ = dB;
    if (fresh_) { outAmp_.snap(std::pow(10.0, dB / 20.0)); return; }  // nothing heard yet (a project just loaded): no ramp
    outAmp_.retarget(std::pow(10.0, dB / 20.0), 0.150 * fs_);  // always 150 ms
}

void Processor::setGainScale(double percent) {
    if (percent == scalePct_) return;
    if (fresh_) { scale_.snap(percent); scalePct_ = percent; agDirty_ = true; return; }
    evalRamp(scale_);
    scale_.retarget(percent, 0.3 * (percent - scale_.value), fs_);
    scalePct_ = percent;
    agDirty_ = true;
}

void Processor::setAutoGain(bool on) {
    if (on == autoGain_) return;
    autoGain_ = on;
    agDirty_ = true;
}

void Processor::reset() {
    maybeLive_ = (1u << kMaxBands) - 1;
    fresh_ = true;
    soloBand_ = -1; soloMix_.snap(0.0);
    scale_.snap(scalePct_);
    outAmp_.snap(std::pow(10.0, outDb_ / 20.0));
    agDirty_ = true;
    {
        std::array<BandParams, kMaxBands> ps;
        for (int i = 0; i < kMaxBands; ++i) ps[size_t(i)] = bands_[size_t(i)].p;
        agTargetDb_ = autoGain_ ? autoGainDb(ps.data(), kMaxBands, scalePct_ / 100.0) : 0.0;
        agAmp_.snap(std::pow(10.0, agTargetDb_ / 20.0));
        agDirty_ = false;
    }
    for (auto& b : bands_) {
        b.det.reset(); b.dynDb = 0; b.turnPrev = 0; b.turnPeak = 0; b.turnDir = 0; b.turnId = 0;
        b.st = {}; b.svValid = false; b.refill = 0;
        if (b.haveParams) {
            updateFades(b);
            b.gain.snap(b.p.gain);
            b.logf.snap(std::log2(b.p.freq));
            b.q.snap(b.p.q);
        }
        b.dirty = true;
    }
}

// which channels the band works on now; a channel that comes in starts from empty filter memory (measured)
void Processor::updateFades(BandState& b) {
    const bool on = b.p.used && b.p.enabled;
    const Placement pl = b.p.placement;
    const bool to[2] = {on && (pl == Placement::Stereo || pl == Placement::Left || pl == Placement::Mid),
                        on && (pl == Placement::Stereo || pl == Placement::Right || pl == Placement::Side)};
    for (int c = 0; c < 2; ++c) {
        if (to[c] && b.fade[size_t(c)] == 0 && !fresh_) { b.st[size_t(c)] = {}; b.svValid = false; }
        b.fadeTo[size_t(c)] = to[c];
        if (fresh_) b.fade[size_t(c)] = to[c];  // nothing heard yet: no fade
    }
}

void Processor::setBand(int index, const BandParams& p) {
    if (index < 0 || index >= kMaxBands) return;
    maybeLive_ |= 1u << index;
    BandState& b = bands_[size_t(index)];
    {
        const BandParams& o = b.p;
        if (!b.haveParams || o.used != p.used || o.enabled != p.enabled || o.shape != p.shape || o.slope != p.slope ||
            o.placement != p.placement || o.freq != p.freq || o.gain != p.gain || o.q != p.q)
            agDirty_ = true;
    }
    if (!b.haveParams || !b.p.used) {
        // a band that appears starts at its values without a ramp
        b.p = p;
        b.haveParams = true;
        b.gain.snap(p.gain);
        b.logf.snap(std::log2(p.freq));
        b.q.snap(p.q);
        b.st = {}; b.svValid = false;
        b.dirty = true;
        updateFades(b);
        return;
    }
    if (p.shape != b.p.shape || p.slope != b.p.slope) {
        // structure changes: the filter memory starts again from the first sample of the block (models up to 16: from zero)
        b.st = {}; b.svValid = false; b.refill = p.chainLegacy || fresh_ ? 0 : 3;
    }
    if (p.chainLegacy && (p.placement != b.p.placement || (p.enabled && !b.p.enabled))) b.st = {};
    // the step of the running ramp at this tick happens first; the new ramp starts from that value
    evalRamp(b.gain); evalRamp(b.logf); evalRamp(b.q);
    b.dirty = true;
    const double lf = std::log2(p.freq);
    b.gain.retarget(p.gain, p.gain - b.gain.value, fs_);
    b.logf.retarget(lf, 4.0 * (lf - b.logf.value), fs_);
    b.q.retarget(p.q, 1.5 * (p.q - b.q.value), fs_);
    b.p = p;
    updateFades(b);
}

// gain, dynamics and gain scale together stay within +-30 dB (measured: the limit acts on the scaled sum)
static double totalGain(const BandParams& p, double g) { return p.openGain ? g : std::clamp(g, -30.0, 30.0); }

double (*g_freqHook)(int band, double freq) = nullptr;

BandSettings Processor::settingsAt(BandState& b, double g) const {
    BandSettings s{b.p.shape, b.p.slope, clampFreq(std::exp2(b.logf.value), fs_, b.p.edgeLegacy), g, b.q.value, b.p.iterRoots, &b.bellCache};
    s.bwLegacy = b.p.bwLegacy; s.lcLegacy = b.p.lcLegacy; s.bpLegacy = b.p.bpLegacy; s.steepLegacy = b.p.steepLegacy; s.edgeLegacy = b.p.edgeLegacy; s.chainLegacy = b.p.chainLegacy;
    if (g_freqHook) s.freq = g_freqHook(int(&b - bands_.data()), s.freq);
    return s;
}

// Model 16, dynamic bands: steep bells carry their level in the first section: the others are 1 at Nyquist (measured on the coefficient paths of
// dynamic bands; the product does not change)
static void levelFirst(Design& d) {
    double k = 1;
    for (int i = 0; i < d.n; ++i) {
        Biquad& q = d.sec[size_t(i)];
        const double c = (q.b0 - q.b1 + q.b2) / (1 - q.a1 + q.a2);
        if (i > 0 && std::abs(c) > 1e-12) { q.b0 /= c; q.b1 /= c; q.b2 /= c; k *= c; }
    }
    Biquad& q = d.sec[0]; q.b0 *= k; q.b1 *= k; q.b2 *= k;
    // in every pair of resonances the lower one comes first (matters only while the coefficients move)
    for (int i = 0; i + 1 < d.n; i += 2) std::swap(d.sec[size_t(i)], d.sec[size_t(i + 1)]);
}

void Processor::redesign(BandState& b) {
    double g = totalGain(b.p, (b.gain.value + b.dynDb) * scale_.value / 100.0);
    // gain shapes never run below 0.01 dB inside: the dead-zone mix makes the output dry, the filter state keeps
    // following a +-0.01 dB curve (measured)
    if (deadZoneMix(b.p.shape, g) < 1.0 && std::abs(g) < kMinGain) {
        // at (numerically) 0 dB inside a gain ramp the sign is the ramp direction; otherwise positive
        const bool neg = std::abs(g) < 1e-9 ? (b.gain.active && b.gain.target < b.gain.start) : g < 0;
        g = neg ? -kMinGain : kMinGain;
    }
    const BandSettings s = settingsAt(b, g);
    if (b.p.dyn.enabled) b.det.setBand(s.freq, s.q, s.shape == Shape::LowShelf ? 1 : s.shape == Shape::HighShelf ? 2 : s.shape == Shape::TiltShelf ? 3 : 0);
    b.d = design(s, fs_);
    if (s.chainLegacy && b.p.dyn.enabled && b.det.perSample(b.p.dyn) && b.p.shape == Shape::Bell && b.d.n > 1) levelFirst(b.d);
    for (auto& nd : b.nodes) nd.key = kNoNode;
    if (b.d.n != b.lastSections) {
        for (int c = 0; c < 2; ++c)
            for (int i = b.lastSections; i < kMaxSections; ++i) b.st[size_t(c)][size_t(i)] = {};
        b.lastSections = b.d.n;
        b.svValid = false;
    }
    b.dirty = false;
}

namespace {
// state-variable (TPT) realisation of a biquad: poles -> g, k; zeros -> mix of the high-, band- and low-pass outputs
using SvfCoef = Processor::SvfCoef;
SvfCoef toSvf(const Biquad& q, bool firstOrder = false) {
    SvfCoef c{};
    const double sp = 1 + q.a1 + q.a2, sm = 1 - q.a1 + q.a2;
    if (!firstOrder && std::abs(q.a2) < 1e-15 && std::abs(q.b2) < 1e-15) { c.ok = false; return c; }  // first-order section
    if (sp <= 0 || sm <= 0) { c.ok = false; return c; }
    c.g = std::sqrt(sp / sm);
    const double D = 4.0 / sm;
    c.k = (1 - q.a2) * D / (2 * c.g);
    c.chp = D * (q.b0 - q.b1 + q.b2) / 4;
    c.cbp = D * (q.b0 - q.b2) / (2 * c.g);
    c.clp = D * (q.b0 + q.b1 + q.b2) / (4 * c.g * c.g);
    c.ok = true;
    return c;
}
Biquad fromSvf(const SvfCoef& c) {
    const double g = c.g, g2 = g * g, i = 1 / (1 + g * c.k + g2);
    Biquad q;
    q.b0 = (c.chp + c.cbp * g + c.clp * g2) * i; q.b1 = 2 * (c.clp * g2 - c.chp) * i; q.b2 = (c.chp - c.cbp * g + c.clp * g2) * i;
    q.a1 = 2 * (g2 - 1) * i; q.a2 = (1 - g * c.k + g2) * i;
    return q;
}
// SVF state that continues a DF1 history (x1, x2, y1, y2) with the same zero-input response
Processor::SvfState svfFromDf1(const Biquad& q, const SvfCoef& c, double x1, double x2, double y1, double y2) {
    // DF1 zero-input outputs
    const double z0 = q.b1 * x1 + q.b2 * x2 - q.a1 * y1 - q.a2 * y2;
    const double z1 = q.b2 * x1 - q.a1 * z0 - q.a2 * y1;
    auto resp = [&](double s1, double s2, double& o0, double& o1) {
        for (int i = 0; i < 2; ++i) {
            const double hp = (-(c.k + c.g) * s1 - s2) / (1 + c.k * c.g + c.g * c.g);
            const double bp = c.g * hp + s1; s1 = c.g * hp + bp;
            const double lp = c.g * bp + s2; s2 = c.g * bp + lp;
            (i == 0 ? o0 : o1) = c.chp * hp + c.cbp * bp + c.clp * lp;
        }
    };
    double m00, m10, m01, m11;
    resp(1, 0, m00, m10);
    resp(0, 1, m01, m11);
    const double det = m00 * m11 - m01 * m10;
    if (std::abs(det) < 1e-300) return {};
    return {(z0 * m11 - m01 * z1) / det, (m00 * z1 - m10 * z0) / det};
}
}  // namespace

bool g_dynSvf = true;
double (*g_dynHook)(int band, double detectorDb) = nullptr;

// model 16: shortest piece of a tick with its own design, and the largest deviation of the gain from a straight line (dB)
int g_minPiece = 1; double g_pieceDb = 0.0005;  // measurement tools may change them
#define kMinPiece g_minPiece
#define kPieceDb g_pieceDb
// one direct-form section over n samples (gliding the coefficients from the previous design when the band glides)
void Processor::runDf1(const BandState& b, int s, double* x, Df1& z, int n) {
    const Biquad& q = b.d.sec[size_t(s)];
    double x1 = z.x1, x2 = z.x2, y1 = z.y1, y2 = z.y2;
    if (b.glide) {
        const Biquad& p = b.d0.sec[size_t(s)];
        const double k = 1.0 / n;
        for (int i = 0; i < n; ++i) {
            const double t = (i + 1) * k, u = 1.0 - t;
            const double xn = x[i];
            const double yn = (u * p.b0 + t * q.b0) * xn + (u * p.b1 + t * q.b1) * x1 + (u * p.b2 + t * q.b2) * x2 -
                              (u * p.a1 + t * q.a1) * y1 - (u * p.a2 + t * q.a2) * y2;
            x2 = x1; x1 = xn; y2 = y1; y1 = yn;
            x[i] = yn;
        }
    } else {
        for (int i = 0; i < n; ++i) {
            const double xn = x[i];
            const double yn = (q.b0 * xn + q.b1 * x1 + q.b2 * x2 - q.a2 * y2) - q.a1 * y1;  // y1 last: one step in the recursion
            x2 = x1; x1 = xn; y2 = y1; y1 = yn;
            x[i] = yn;
        }
    }
    auto fl = [](double v) { return std::abs(v) < 1e-30 ? 0.0 : v; };
    z = {fl(x1), fl(x2), fl(y1), fl(y2)};
}

// one direct-form section on both channels at once (same coefficients; the same arithmetic per channel as runDf1)
void Processor::runDf1Stereo(const BandState& b, int s, double* l, double* r, Df1& zl, Df1& zr, int n) {
    const Biquad& q = b.d.sec[size_t(s)];
    V2 x1 = {zl.x1, zr.x1}, x2 = {zl.x2, zr.x2}, y1 = {zl.y1, zr.y1}, y2 = {zl.y2, zr.y2};
    if (b.glide) {
        const Biquad& p = b.d0.sec[size_t(s)];
        const double k = 1.0 / n;
        for (int i = 0; i < n; ++i) {
            const double t = (i + 1) * k, u = 1.0 - t;
            const V2 xn = {l[i], r[i]};
            const V2 yn = splat(u * p.b0 + t * q.b0) * xn + splat(u * p.b1 + t * q.b1) * x1 + splat(u * p.b2 + t * q.b2) * x2 -
                          splat(u * p.a1 + t * q.a1) * y1 - splat(u * p.a2 + t * q.a2) * y2;
            x2 = x1; x1 = xn; y2 = y1; y1 = yn;
            l[i] = yn[0]; r[i] = yn[1];
        }
    } else {
        const V2 b0 = splat(q.b0), b1 = splat(q.b1), b2 = splat(q.b2), a1 = splat(q.a1), a2 = splat(q.a2);
        for (int i = 0; i < n; ++i) {
            const V2 xn = {l[i], r[i]};
            const V2 yn = (b0 * xn + b1 * x1 + b2 * x2 - a2 * y2) - a1 * y1;  // y1 last: one step in the recursion
            x2 = x1; x1 = xn; y2 = y1; y1 = yn;
            l[i] = yn[0]; r[i] = yn[1];
        }
    }
    auto fl = [](double v) { return std::abs(v) < 1e-30 ? 0.0 : v; };
    zl = {fl(x1[0]), fl(x2[0]), fl(y1[0]), fl(y2[0])};
    zr = {fl(x1[1]), fl(x2[1]), fl(y1[1]), fl(y2[1])};
}

void Processor::runBand(BandState& b, double* l, double* r, int n, bool stereo) {
    bool allSvf = b.d.n > 0;
    const bool nm = b.nodeMode;
    auto coef1 = [&](int s) { return nm ? b.n1c[size_t(s)] : toSvf(b.d.sec[size_t(s)]); };
    auto coef0 = [&](int s, const SvfCoef& c1) { return !b.glide ? c1 : nm ? b.n0c[size_t(s)] : toSvf(b.d0.sec[size_t(s)]); };
    auto start = [&](int s) { return nm ? fromSvf(b.glide ? b.n0c[size_t(s)] : b.n1c[size_t(s)]) : b.glide ? b.d0.sec[size_t(s)] : b.d.sec[size_t(s)]; };
    const int refill = b.refill; b.refill = 0;
    auto run = [&](double* x, std::array<Df1, kMaxSections>& st) {
        if (refill & (&st == &b.st[0] ? 1 : 2)) { st.fill({x[0], x[0], x[0], x[0]}); b.svValid = false; }
        auto& sv = b.sv[&st == &b.st[0] ? 0 : 1];
        for (int s = 0; s < b.d.n; ++s) {
            if (g_dynSvf && b.p.dyn.enabled) {
                const SvfCoef c1 = coef1(s);
                const SvfCoef c0 = coef0(s, c1);
                if (c1.ok && c0.ok) {
                    SvfState& z = sv[size_t(s)];
                    Df1& h = st[size_t(s)];
                    if (!b.svValid) z = svfFromDf1(start(s), c0, h.x1, h.x2, h.y1, h.y2);
                    double s1 = z.s1, s2 = z.s2;
                    double hx1 = h.x1, hx2 = h.x2, hy1 = h.y1, hy2 = h.y2;
                    const double kk = 1.0 / n;
                    for (int i = 0; i < n; ++i) {
                        const double t = b.glide ? (i + 1) * kk : 1.0, u = 1.0 - t;
                        const double g = u * c0.g + t * c1.g, k = u * c0.k + t * c1.k;
                        const double inv = 1.0 / (1 + k * g + g * g);  // off the recursion
                        const double hp = (x[i] - (k + g) * s1 - s2) * inv;
                        const double bp = g * hp + s1; s1 = g * hp + bp;
                        const double lp = g * bp + s2; s2 = g * bp + lp;
                        const double yn = (u * c0.chp + t * c1.chp) * hp + (u * c0.cbp + t * c1.cbp) * bp + (u * c0.clp + t * c1.clp) * lp;
                        hx2 = hx1; hx1 = x[i]; hy2 = hy1; hy1 = yn;   // DF1 history: exact way back when dynamics stop
                        x[i] = yn;
                    }
                    if (std::abs(s1) < 1e-30) s1 = 0;
                    if (std::abs(s2) < 1e-30) s2 = 0;
                    z = {s1, s2};
                    h = {hx1, hx2, hy1, hy2};
                    continue;
                }
            }
            allSvf = false;
            const Biquad& q = b.d.sec[size_t(s)];
            Df1& z = st[size_t(s)];
            double x1 = z.x1, x2 = z.x2, y1 = z.y1, y2 = z.y2;
            if (b.glide) {
                // dynamics: the coefficients move linearly, sample by sample, from the previous design to this one
                const Biquad& p = b.d0.sec[size_t(s)];
                const double k = 1.0 / n;
                for (int i = 0; i < n; ++i) {
                    const double t = (i + 1) * k, u = 1.0 - t;
                    const double xn = x[i];
                    const double yn = (u * p.b0 + t * q.b0) * xn + (u * p.b1 + t * q.b1) * x1 + (u * p.b2 + t * q.b2) * x2 -
                                      (u * p.a1 + t * q.a1) * y1 - (u * p.a2 + t * q.a2) * y2;
                    x2 = x1; x1 = xn; y2 = y1; y1 = yn;
                    x[i] = yn;
                }
            } else
            for (int i = 0; i < n; ++i) {
                const double xn = x[i];
                const double yn = (q.b0 * xn + q.b1 * x1 + q.b2 * x2 - q.a2 * y2) - q.a1 * y1;  // y1 last: one step in the recursion
                x2 = x1; x1 = xn; y2 = y1; y1 = yn;
                x[i] = yn;
            }
            // flush denormals
            if (std::abs(y1) < 1e-30) y1 = 0;
            if (std::abs(y2) < 1e-30) y2 = 0;
            if (std::abs(x1) < 1e-30) x1 = 0;
            if (std::abs(x2) < 1e-30) x2 = 0;
            z = {x1, x2, y1, y2};
        }
    };
    // dead zone around 0 dB: dry/wet mix of the band
    const double a1 = deadZoneMix(b.p.shape, totalGain(b.p, (b.gain.value + b.dynDb) * scale_.value / 100.0));
    const double a0 = nm ? b.mix0 : a1;   // between nodes the mix moves with the samples as well
    b.mix0 = a1;
    const double a = std::min(a0, a1), da = (a1 - a0) / n;
    auto wet = [&](int i) { return a0 + da * (i + 1); };
    auto runMix = [&](double* x, std::array<Df1, kMaxSections>& st) {
        if (a >= 1.0) { run(x, st); return; }
        double dry[kTick];
        for (int i = 0; i < n; ++i) dry[i] = x[i];
        run(x, st);
        for (int i = 0; i < n; ++i) { const double w = wet(i); x[i] = (1.0 - w) * dry[i] + w * x[i]; }
    };
    if (!stereo) { runMix(l, b.st[0]); b.svValid = allSvf; return; }
    if (b.p.placement == Placement::Stereo && g_dynSvf && b.p.dyn.enabled) {
        // dynamic band on both channels: the state-variable sections run on the two channels at once (same coefficients)
        double dryL[kTick], dryR[kTick];
        if (refill & 1) b.st[0].fill({l[0], l[0], l[0], l[0]});
        if (refill & 2) b.st[1].fill({r[0], r[0], r[0], r[0]});
        if (refill) b.svValid = false;
        if (a < 1.0) for (int i = 0; i < n; ++i) { dryL[i] = l[i]; dryR[i] = r[i]; }
        // wavefront: section s works on sample t - s at step t, so neighbouring sections run side by side (independent
        // chains) instead of one after another; each section does exactly the same arithmetic as below
        const int ns = b.d.n;
        SvfCoef C0[kMaxSections], C1[kMaxSections];
        bool wave = ns > 1;
        for (int s = 0; s < ns && wave; ++s) {
            C1[s] = coef1(s);
            C0[s] = coef0(s, C1[s]);
            wave = C1[s].ok && C0[s].ok;
        }
        if (wave) {
            V2 S1[kMaxSections], S2[kMaxSections], HX1[kMaxSections], HX2[kMaxSections], HY1[kMaxSections], HY2[kMaxSections];
            for (int s = 0; s < ns; ++s) {
                Df1& hl = b.st[0][size_t(s)];
                Df1& hr = b.st[1][size_t(s)];
                SvfState& zl = b.sv[0][size_t(s)];
                SvfState& zr = b.sv[1][size_t(s)];
                if (!b.svValid) {
                    const Biquad q0 = start(s);
                    zl = svfFromDf1(q0, C0[s], hl.x1, hl.x2, hl.y1, hl.y2);
                    zr = svfFromDf1(q0, C0[s], hr.x1, hr.x2, hr.y1, hr.y2);
                }
                S1[s] = V2{zl.s1, zr.s1}; S2[s] = V2{zl.s2, zr.s2};
                HX1[s] = V2{hl.x1, hr.x1}; HX2[s] = V2{hl.x2, hr.x2}; HY1[s] = V2{hl.y1, hr.y1}; HY2[s] = V2{hl.y2, hr.y2};
            }
            const double kk = 1.0 / n;
            // the gliding coefficients of every section and sample first (no recursion: vectorises), then the recursion
            alignas(16) double CG[kMaxSections][kTick], CKG[kMaxSections][kTick], CI[kMaxSections][kTick],
                CH[kMaxSections][kTick], CB[kMaxSections][kTick], CL[kMaxSections][kTick];
            for (int s = 0; s < ns; ++s) {
                const SvfCoef& c0 = C0[s];
                const SvfCoef& c1 = C1[s];
                for (int i = 0; i < n; ++i) {
                    const double t = b.glide ? (i + 1) * kk : 1.0, u = 1.0 - t;
                    const double g = u * c0.g + t * c1.g, k = u * c0.k + t * c1.k;
                    CG[s][i] = g; CKG[s][i] = k + g; CI[s][i] = 1.0 / (1 + k * g + g * g);
                    CH[s][i] = u * c0.chp + t * c1.chp; CB[s][i] = u * c0.cbp + t * c1.cbp; CL[s][i] = u * c0.clp + t * c1.clp;
                }
            }
            for (int st = 0; st < n + ns - 1; ++st) {
                const int sLo = std::max(0, st - n + 1), sHi = std::min(ns - 1, st);
                for (int s = sLo; s <= sHi; ++s) {
                    const int i = st - s;
                    const double g = CG[s][i];
                    const V2 xi = {l[i], r[i]};
                    const V2 hp = (xi - splat(CKG[s][i]) * S1[s] - S2[s]) * splat(CI[s][i]);
                    const V2 bp = splat(g) * hp + S1[s]; S1[s] = splat(g) * hp + bp;
                    const V2 lp = splat(g) * bp + S2[s]; S2[s] = splat(g) * bp + lp;
                    const V2 yn = splat(CH[s][i]) * hp + splat(CB[s][i]) * bp + splat(CL[s][i]) * lp;
                    HX2[s] = HX1[s]; HX1[s] = xi; HY2[s] = HY1[s]; HY1[s] = yn;
                    l[i] = yn[0]; r[i] = yn[1];
                }
            }
            auto fl = [](double v) { return std::abs(v) < 1e-30 ? 0.0 : v; };
            for (int s = 0; s < ns; ++s) {
                b.sv[0][size_t(s)] = {fl(S1[s][0]), fl(S2[s][0])};
                b.sv[1][size_t(s)] = {fl(S1[s][1]), fl(S2[s][1])};
                b.st[0][size_t(s)] = {HX1[s][0], HX2[s][0], HY1[s][0], HY2[s][0]};
                b.st[1][size_t(s)] = {HX1[s][1], HX2[s][1], HY1[s][1], HY2[s][1]};
            }
            if (a < 1.0)
                for (int i = 0; i < n; ++i) { const double w = wet(i); l[i] = (1.0 - w) * dryL[i] + w * l[i]; r[i] = (1.0 - w) * dryR[i] + w * r[i]; }
            b.svValid = true;
            return;
        }
        for (int s = 0; s < b.d.n; ++s) {
            const SvfCoef c1 = coef1(s);
            const SvfCoef c0 = coef0(s, c1);
            Df1& hl = b.st[0][size_t(s)];
            Df1& hr = b.st[1][size_t(s)];
            if (!(c1.ok && c0.ok)) {
                allSvf = false;
                runDf1(b, s, l, hl, n);
                runDf1(b, s, r, hr, n);
                continue;
            }
            SvfState& zl = b.sv[0][size_t(s)];
            SvfState& zr = b.sv[1][size_t(s)];
            if (!b.svValid) {
                const Biquad q0 = start(s);
                zl = svfFromDf1(q0, c0, hl.x1, hl.x2, hl.y1, hl.y2);
                zr = svfFromDf1(q0, c0, hr.x1, hr.x2, hr.y1, hr.y2);
            }
            V2 s1 = {zl.s1, zr.s1}, s2 = {zl.s2, zr.s2};
            V2 hx1 = {hl.x1, hr.x1}, hx2 = {hl.x2, hr.x2}, hy1 = {hl.y1, hr.y1}, hy2 = {hl.y2, hr.y2};
            const double kk = 1.0 / n;
            for (int i = 0; i < n; ++i) {
                const double t = b.glide ? (i + 1) * kk : 1.0, u = 1.0 - t;
                const double g = u * c0.g + t * c1.g, k = u * c0.k + t * c1.k;
                const double inv = 1.0 / (1 + k * g + g * g);
                const V2 xi = {l[i], r[i]};
                const V2 hp = (xi - splat(k + g) * s1 - s2) * splat(inv);
                const V2 bp = splat(g) * hp + s1; s1 = splat(g) * hp + bp;
                const V2 lp = splat(g) * bp + s2; s2 = splat(g) * bp + lp;
                const V2 yn = splat(u * c0.chp + t * c1.chp) * hp + splat(u * c0.cbp + t * c1.cbp) * bp +
                              splat(u * c0.clp + t * c1.clp) * lp;
                hx2 = hx1; hx1 = xi; hy2 = hy1; hy1 = yn;   // DF1 history: exact way back when dynamics stop
                l[i] = yn[0]; r[i] = yn[1];
            }
            auto fl = [](double v) { return std::abs(v) < 1e-30 ? 0.0 : v; };
            zl = {fl(s1[0]), fl(s2[0])}; zr = {fl(s1[1]), fl(s2[1])};
            hl = {hx1[0], hx2[0], hy1[0], hy2[0]}; hr = {hx1[1], hx2[1], hy1[1], hy2[1]};
        }
        if (a < 1.0)
            for (int i = 0; i < n; ++i) { const double w = wet(i); l[i] = (1.0 - w) * dryL[i] + w * l[i]; r[i] = (1.0 - w) * dryR[i] + w * r[i]; }
        b.svValid = allSvf;
        return;
    }
    switch (b.p.placement) {
        case Placement::Stereo: {
            double dryL[kTick], dryR[kTick];
            if (a < 1.0) for (int i = 0; i < n; ++i) { dryL[i] = l[i]; dryR[i] = r[i]; }
            if (refill & 1) b.st[0].fill({l[0], l[0], l[0], l[0]});
            if (refill & 2) b.st[1].fill({r[0], r[0], r[0], r[0]});
            for (int s = 0; s < b.d.n; ++s) runDf1Stereo(b, s, l, r, b.st[0][size_t(s)], b.st[1][size_t(s)], n);
            if (a < 1.0)
                for (int i = 0; i < n; ++i) { const double w = wet(i); l[i] = (1.0 - w) * dryL[i] + w * l[i]; r[i] = (1.0 - w) * dryR[i] + w * r[i]; }
            allSvf = false;
            break;
        }
        case Placement::Left: runMix(l, b.st[0]); break;
        case Placement::Right: runMix(r, b.st[1]); break;
        case Placement::Mid:
        case Placement::Side: {
            double m[kTick], sd[kTick];
            const double sg = b.p.chainLegacy ? 1 : -1;  // the side is right minus left (measured; heard only when the placement changes)
            for (int i = 0; i < n; ++i) { m[i] = 0.5 * (l[i] + r[i]); sd[i] = 0.5 * (sg * l[i] - sg * r[i]); }
            if (b.p.placement == Placement::Mid) runMix(m, b.st[0]); else runMix(sd, b.st[b.p.chainLegacy ? 0 : 1]);
            for (int i = 0; i < n; ++i) { l[i] = m[i] + sg * sd[i]; r[i] = m[i] - sg * sd[i]; }
            break;
        }
    }
    b.svValid = allSvf;
}

void Processor::setSolo(int index, double levelDb) {
    soloReq_ = index >= 0 && index < kMaxBands && bands_[size_t(index)].haveParams && bands_[size_t(index)].p.used ? index : -1;
    if (levelDb != soloDb_) {
        soloDb_ = levelDb;
        soloAmp_.retarget(std::pow(10.0, levelDb / 20.0), 0.020 * fs_);
    }
}

// block start: takes over the asked band (a running one fades out first) and the band's current settings
void Processor::soloBegin() {
    const double fade = 0.020 * fs_;
    if (soloBand_ >= 0 && soloBand_ != soloReq_) {
        if (soloMix_.target != 0.0) soloMix_.retarget(0.0, fade);
        if (soloMix_.value > 0.0) return;
        soloBand_ = -1;
    }
    if (soloReq_ < 0) return;
    const BandParams& p = bands_[size_t(soloReq_)].p;
    const double lf = std::log2(p.freq);
    if (soloBand_ < 0) {
        soloBand_ = soloReq_;
        soloGain_.snap(p.gain); soloLogf_.snap(lf); soloQ_.snap(p.q);
        soloFilter_.reset();
        soloAmp_.snap(std::pow(10.0, soloDb_ / 20.0));
        soloMix_.snap(0.0);
        soloDirty_ = true;
    } else {
        soloDirty_ = soloDirty_ || p.shape != soloP_.shape || p.slope != soloP_.slope;
        evalRamp(soloGain_); evalRamp(soloLogf_); evalRamp(soloQ_);
        soloGain_.retarget(p.gain, p.gain - soloGain_.value, fs_);
        soloLogf_.retarget(lf, 4.0 * (lf - soloLogf_.value), fs_);
        soloQ_.retarget(p.q, 1.5 * (p.q - soloQ_.value), fs_);
    }
    soloP_ = p;
    if (soloMix_.target != 1.0) soloMix_.retarget(1.0, fade);
}

void Processor::soloTick(double* l, double* r, int n, bool stereo) {
    if (soloGain_.active || soloLogf_.active || soloQ_.active || soloDirty_) {
        evalRamp(soloGain_); evalRamp(soloLogf_); evalRamp(soloQ_);
        soloFilter_.set(soloDesign(soloP_.shape, soloP_.slope, clampFreq(std::exp2(soloLogf_.value), fs_, true), soloGain_.value,
                                   soloQ_.value, fs_));
        soloDirty_ = false;
    }
    soloGain_.advance(n); soloLogf_.advance(n); soloQ_.advance(n);
    // a band on one side or on the middle / the sides is listened to alone
    const Placement pl = stereo ? soloP_.placement : Placement::Stereo;
    const bool ms = pl == Placement::Mid || pl == Placement::Side;
    if (ms) for (int i = 0; i < n; ++i) l[i] = 0.5 * (pl == Placement::Mid ? l[i] + r[i] : l[i] - r[i]);
    if (pl == Placement::Right) for (int i = 0; i < n; ++i) l[i] = 0.0;
    if (pl == Placement::Left) for (int i = 0; i < n; ++i) r[i] = 0.0;
    soloFilter_.process(l, n, 0);
    if (ms) for (int i = 0; i < n; ++i) r[i] = pl == Placement::Mid ? l[i] : -l[i];
    else if (stereo) soloFilter_.process(r, n, 1);
}

// A real pole that a zero cancels exactly (shelves whose matching equations are singular) may lie anywhere without changing the
// static response; in the nodes of a dynamic band it shapes the path between nodes. The reference puts it where the two poles
// of the section, seen as a state-variable filter, have the natural frequency gn * f0 (measured on 64 single singular nodes:
// gn = 0.07399 + 0.05745 x^2 for the low and high shelf, 0.08999 + 0.1865 x^2 for the tilt shelf, x = f0 / fs).
int g_calm = 3; double g_root = .97;
int g_bellCalm = 1, g_bellAtZero = 0, g_bellFirstPair = 0; double g_bellRoot = 0;  // 0: off, 1: shelf rule; measurement only: 2 = gn given, 3 = place given
static void calmRoot(Biquad& q, double gn, double f0, double fs) {
    const double dp = q.a1 * q.a1 - 4 * q.a2, b1 = q.b1 / q.b0, b2 = q.b2 / q.b0, dz = b1 * b1 - 4 * b2;
    if (!(dp > 0) || !(dz > 0)) return;
    const double p[2] = {(-q.a1 + std::sqrt(dp)) / 2, (-q.a1 - std::sqrt(dp)) / 2}, z[2] = {(-b1 + std::sqrt(dz)) / 2, (-b1 - std::sqrt(dz)) / 2};
    for (int i = 0; i < 2; ++i)
        for (int j = 0; j < 2; ++j)
            if (std::abs(p[i] - z[j]) < 1e-3) {
                const double o = p[1 - i], zo = z[1 - j];
                double r = o;
                if (g_calm == 2) r = g_root;
                else if (g_calm == 3) {
                    const double g = std::tan(3.14159265358979323846 * gn * f0 / fs), to = (1 - o) / (1 + o);
                    if (!(to > 0)) return;
                    const double tr = g * g / to;
                    r = (1 - tr) / (1 + tr);
                }
                q.a1 = -(o + r); q.a2 = o * r; q.b1 = -q.b0 * (zo + r); q.b2 = q.b0 * zo * r;
                return;
            }
}

const Processor::BandState::Node& Processor::node(BandState& b, int key, double g) {
    BandState::Node& nd = b.nodes[size_t(key & (kNodes - 1))];
    if (nd.key == key) return nd;
    Design d = design(settingsAt(b, totalGain(b.p, g)), fs_);
    if (b.p.chainLegacy && b.p.shape == Shape::Bell && d.n > 1) levelFirst(d);
    // a steep bell section whose pole and zero cancel exactly (its matching has no second order solution there) takes the
    // shelves' rule (measured on 48 random singular bell settings: 3 better, none worse; full dynamics audit: 2 better, none worse)
    if (g_bellCalm && b.p.shape == Shape::Bell)
        for (int i = g_bellFirstPair ? 0 : 2; i < d.n; ++i) {  // the first pair keeps its root at 0 (open: no single rule fits it)
            Biquad& q = d.sec[size_t(i)];
            const double dp = q.a1 * q.a1 - 4 * q.a2, b1 = q.b1 / q.b0, b2 = q.b2 / q.b0, dz = b1 * b1 - 4 * b2;
            if (!(dp >= 0) || !(dz >= 0)) continue;
            const double pc[2] = {(-q.a1 + std::sqrt(dp)) / 2, (-q.a1 - std::sqrt(dp)) / 2}, zc[2] = {(-b1 + std::sqrt(dz)) / 2, (-b1 - std::sqrt(dz)) / 2};
            for (int u = 0; u < 2; ++u)
                for (int v = 0; v < 2; ++v) {
                    if (!(std::abs(pc[u] - zc[v]) < 1e-7) || (g_bellAtZero && std::abs(pc[u]) > 1e-9)) continue;
                    const double o = pc[1 - u], zo = zc[1 - v], x = b.p.freq / fs_;
                    const double gn = g_bellCalm == 2 ? g_bellRoot : 0.07399 + 0.05745 * x * x;
                    double r = g_bellRoot;
                    if (g_bellCalm != 3) {
                        const double gg = std::tan(3.14159265358979323846 * gn * x), to = (1 - o) / (1 + o);
                        if (!(to > 0)) { u = v = 2; break; }
                        const double tr = gg * gg / to;
                        r = (1 - tr) / (1 + tr);
                    }
                    q.a1 = -(o + r); q.a2 = o * r; q.b1 = -q.b0 * (zo + r); q.b2 = q.b0 * zo * r;
                    u = v = 2;
                }
        }
    for (int i = 0; i < d.n; ++i) if (d.sec[size_t(i)].singular && g_calm) {
        const double x = b.p.freq / fs_, gn = b.p.shape == Shape::TiltShelf ? 0.08999 + 0.1865 * x * x : 0.07399 + 0.05745 * x * x;
        calmRoot(d.sec[size_t(i)], gn, b.p.freq, fs_);
    }
    nd.key = key; nd.n = d.supported ? d.n : -1;
    for (int i = 0; i < d.n; ++i) {
        nd.c[size_t(i)] = toSvf(d.sec[size_t(i)], true);
        if (!nd.c[size_t(i)].ok) nd.n = -1;
    }
    return nd;
}

// Model 16: the gain of a dynamic band acts sample by sample (gains[i]: dynamic gain at sample i). Nodes stand 1 dB apart
// counted from the static gain; past 0 dB they start again at +-0.01 dB. The tick is cut at the nodes and where the gain
// bends (attacks); between two cuts the coefficients move on straight lines.
bool Processor::runNodes(BandState& b, const double* gains, int n, bool stereo) {
    const double sc = scale_.value / 100.0, g0 = b.gain.value * sc;
    struct Span { int ka, kb; double ga, gb; double w = 0; };  // w > 0: the place moves with the dynamic gain over this width
    // Past the +-30 dB limit the reference counts the nodes from where the dynamic gain turned (measured, band 208 at 10.9 dB
    // static, manual threshold): after a fall from 19.62 / 19.4 / 19.25 dB of dynamic gain the settled gain climbs 0.48 / 0.70
    // / 0.85 dB per dB - one node at the turn, the next 1 dB below, those past the limit designed at it - and stays so at rest.
    //  - the turn is taken only when the static gain plus the peak lies past the limit, and only while no turn holds or the
    //    new peak is higher (later small rises and falls, 0.002 .. 0.2 dB, leave the nodes where they are);
    //  - a rise from a trough below the first node under the turn, or a return to rest, counts from the static gain again;
    //  - rising from rest and turns inside the limit keep the nodes counted from the static gain (exact to 0.001 dB).
    // Swaying level at the limit: manual -46 .. -50 -> -101 .. -125 dB, automatic threshold -42 .. -58 -> -90 dB.
    constexpr double kTurnDb = 1e-3;   // smaller wiggles are no turn
    const double rs = b.p.dyn.range < 0 ? -1.0 : 1.0;
    const bool limited = !b.p.openGain && b.p.dyn.range != 0;
    std::array<double, kTick> turnAt; std::array<int, kTick> turnKey;
    for (int i = 0; i < n; ++i) {
        const double u = rs * gains[i] * sc;
        // turnPrev: the extreme of the running motion (highest while rising, lowest while falling)
        if (b.turnDir >= 0) {
            if (u >= b.turnPrev) b.turnPrev = u;
            else if (u < b.turnPrev - kTurnDb) {
                b.turnDir = -1;
                if (limited && rs * g0 + b.turnPrev > 30.0 && (b.turnPeak <= 0.0 || b.turnPrev > b.turnPeak)) {
                    b.turnPeak = b.turnPrev; b.turnId = (b.turnId & 0xFFFFF) + 1;
                }
                b.turnPrev = u;
            }
        } else {
            if (u <= b.turnPrev) b.turnPrev = u;
            else if (u > b.turnPrev + kTurnDb) {
                if (b.turnPrev < b.turnPeak - 1.0 - 1e-9) b.turnPeak = 0.0;
                b.turnDir = 1; b.turnPrev = u;
            }
        }
        if (u <= 0.0) b.turnPeak = 0.0;
        const bool past = limited && b.turnPeak > 0.0 && rs * g0 + b.turnPeak > 30.0;
        turnAt[size_t(i)] = past ? b.turnPeak : -1.0; turnKey[size_t(i)] = b.turnId;
    }
    auto place = [&](int i, Span& sp) {   // span that holds the dynamic gain of sample i; returns the place inside it
        const double d = gains[i];
        if (const double pk = turnAt[size_t(i)]; pk >= 0) {
            const double u = std::min(rs * d * sc, pk);
            const int m = std::max(0, int(std::floor(pk - u + 1e-12)));
            const double hi = pk - m, lo = std::max(hi - 1.0, 0.0);
            const double ga = totalGain(b.p, g0 + rs * lo), gb = totalGain(b.p, g0 + rs * hi);
            if (g0 * ga > 0 && g0 * gb > 0 && hi > lo) {
                const int key = (1 << 26) + turnKey[size_t(i)] * 64 + 2 * std::min(m, 31);
                sp = {key + 1, key, ga, gb, hi - lo};
                return std::clamp((u - lo) / sp.w, 0.0, 1.0);
            }
        }
        const double g = totalGain(b.p, g0 + d * sc), ds = g - g0;
        const double sg = g < 0 ? -1.0 : 1.0;
        const int base = g < 0 ? 128 : 64;
        auto fromZero = [&] {
            const double v = std::max(std::abs(g) - kMinGain, 0.0); const int j = int(v);
            sp = {base + j, base + j + 1, sg * (kMinGain + j), totalGain(b.p, sg * (kMinGain + j + 1))};
            return (v - j) / std::max(std::abs(sp.gb - sp.ga), 1e-9);
        };
        // a node exactly at 0 dB would be the plain (identity) design: a span that reaches 0 dB counts from zero as well
        if (g0 * g <= 0 || std::abs(g0) < kMinGain) return fromZero();
        const double v = std::abs(ds), s = ds < 0 ? -1.0 : 1.0; const int k = int(v + 1e-9);
        const double ga = g0 + s * k, gb = totalGain(b.p, g0 + s * (k + 1));   // the last node stands at the +-30 dB limit
        if (g0 * gb <= 0) return fromZero();
        const int off = ds < 0 ? 256 : 0;
        sp = {off + k, off + k + 1, ga, gb};
        return (v - k) / std::max(std::abs(gb - ga), 1e-9);
    };
    const double dPrev = b.dynDb;
    double d0 = dPrev;
    int i0 = 0;
    while (i0 < n) {
        Span sp; const double tEnd = place(i0, sp);
        int len = 1; double t1 = tEnd;
        while (i0 + len < n) {
            Span q; const double t = place(i0 + len, q);
            if (q.ka != sp.ka) break;
            t1 = t; ++len;
        }
        // cut where the gain leaves the straight line
        while (len > kMinPiece) {
            double dev = 0;
            const double e = gains[i0 + len - 1];
            for (int q = 1; q < 4; ++q) {
                const int at = len * q / 4;
                if (at == 0) continue;  // pieces shorter than four samples
                dev = std::max(dev, std::abs(gains[i0 + at - 1] - (d0 + (e - d0) * at / len)));
            }
            if (dev <= kPieceDb) break;
            len = (len + 1) / 2;
        }
        const double d1 = gains[i0 + len - 1];
        t1 = place(i0 + len - 1, sp);
        // the start of the piece on the same line (the previous sample may lie in another span)
        const double gEnd = totalGain(b.p, g0 + d1 * sc), gStart = totalGain(b.p, g0 + d0 * sc);
        const double span = sp.gb - sp.ga;
        const double t0 = sp.w > 0 ? t1 + rs * (d0 - d1) * sc / sp.w : std::abs(span) > 1e-9 ? t1 + (gStart - gEnd) / span : t1;
        const BandState::Node& A = node(b, sp.ka, sp.ga);   // neighbours never share a slot
        const BandState::Node& B = node(b, sp.kb, sp.gb);
        if (A.n <= 0 || A.n != B.n || A.n != b.d.n) {
            // no path between these nodes (the number of sections differs): the plain way from the next tick on
            if (i0 == 0) return false;
            b.glide = false; b.nodeMode = true;
            runBand(b, bufL_.data() + i0, bufR_.data() + i0, n - i0, stereo);
            b.nodeMode = false;
            return true;
        }
        const int ns = b.d.n;
        for (int s = 0; s < ns; ++s) {
            const SvfCoef &p = A.c[size_t(s)], &q = B.c[size_t(s)];
            auto at = [&](double t) {
                return SvfCoef{p.g + t * (q.g - p.g), p.k + t * (q.k - p.k), p.chp + t * (q.chp - p.chp), p.cbp + t * (q.cbp - p.cbp),
                               p.clp + t * (q.clp - p.clp), true};
            };
            b.n0c[size_t(s)] = at(t0); b.n1c[size_t(s)] = at(t1);
        }
        b.dynDb = d1;
        b.glide = std::abs(d1 - d0) > 1e-9;
        b.nodeMode = true; b.nodeStale = true;
        runBand(b, bufL_.data() + i0, bufR_.data() + i0, len, stereo);
        b.nodeMode = false;
        d0 = d1; i0 += len;
    }
    return true;
}

// The Q of the last tick of a block decides for the whole block whether pole or zero pairs turn real or complex; if they do,
// the filter memory starts again at the first sample of the block (measured: the blocks are the host's, cut to 256 samples)
constexpr int kRootBlock = 256;
constexpr double kFadeSeconds = 0.020;
// A dynamic band whose gain is exactly 0 dB (static and dynamic) starts every block (the host's, cut to 256 samples) with
// an empty filter memory: whatever it passed untouched leaves no trace once it starts to move (measured: tone steps)
void Processor::clearRestingMemory() {
    for (int k = 0; k < numLive_; ++k) {
        BandState& b = bands_[size_t(live_[size_t(k)])];
        if (!b.p.dyn.enabled || b.p.dyn.timingSet < 4 || b.p.chainLegacy || b.dynDb != 0 || b.gain.active) continue;
        if (totalGain(b.p, b.gain.value * scale_.value / 100.0) != 0.0) continue;
        b.st = {}; b.svValid = false;
    }
}
void Processor::updateRootKinds(int blockLength) {
    for (int k = 0; k < numLive_; ++k) {
        BandState& b = bands_[size_t(live_[size_t(k)])];
        if (b.p.chainLegacy || (b.p.shape != Shape::Notch && b.p.shape != Shape::BandPass && b.rootKind == 0)) continue;
        BandSettings s; s.shape = b.p.shape; s.slope = b.p.slope; s.q = b.q.value;
        if (b.q.active) {
            const double t = (b.q.elapsed + (blockLength - 1) / kTick * kTick) / b.q.length;
            s.q = t >= 1.0 ? b.q.target : b.q.start + (b.q.target - b.q.start) * t;
        }
        const int kind = realRoots(s);
        if (kind != b.rootKind) { if (b.lastSections > 0 && !fresh_) b.refill = 3; b.rootKind = kind; }
    }
}

// every working band is a plain stereo one with nothing moving, switching or waiting, fully wet
bool Processor::atRest() {
    if (g_dynHook || g_freqHook) return false;
    for (int k = 0; k < numLive_; ++k) {
        BandState& b = bands_[size_t(live_[size_t(k)])];
        if (b.p.placement != Placement::Stereo || b.p.dyn.enabled || b.dynDb != 0 || b.dirty || b.nodeStale || b.refill || !b.d.supported ||
            b.gain.active || b.logf.active || b.q.active || (!b.p.chainLegacy && b.fading()) ||
            deadZoneMix(b.p.shape, totalGain(b.p, b.gain.value * scale_.value / 100.0)) < 1.0) return false;
    }
    for (int k = 0; k < numLive_; ++k) { BandState& b = bands_[size_t(live_[size_t(k)])]; b.glide = false; b.svValid = false; b.mix0 = 1.0; }
    return true;
}

void Processor::process(float* left, float* right, int numSamples) {
    const bool stereo = right != nullptr;
    const uint32_t shownFrom = tracePos_;
    if (trace_) {   // bands at rest keep their gain over the block; the ones at work note it tick by tick below
        tracePos_ += uint32_t(numSamples);
        for (int i = 0; i < kMaxBands; ++i) trace_->put(i, shownFrom, tracePos_, float(bands_[size_t(i)].dynDb));
    }
    // a non-finite input sample (from a broken source upstream) is taken as silence: in the filter memory it would stay
    // for good and the band would put out nothing but NaN from then on
    for (int i = 0; i < numSamples; ++i) if (!std::isfinite(left[i])) left[i] = 0.0f;
    if (stereo) for (int i = 0; i < numSamples; ++i) if (!std::isfinite(right[i])) right[i] = 0.0f;
    if (soloReq_ >= 0 || soloBand_ >= 0) soloBegin();
    const bool solo = soloBand_ >= 0;
    if (agDirty_) {
        // target parameters, not the smoothed ones (measured)
        std::array<BandParams, kMaxBands> ps;
        for (int i = 0; i < kMaxBands; ++i) ps[size_t(i)] = bands_[size_t(i)].haveParams ? bands_[size_t(i)].p : BandParams{};
        const double db = autoGain_ ? autoGainDb(ps.data(), kMaxBands, scalePct_ / 100.0) : 0.0;
        if (db != agTargetDb_ || !autoGain_) {
            agTargetDb_ = db;
            const double t = std::pow(10.0, db / 20.0);
            const double da = std::abs(t - agAmp_.value);
            const double ms = da < 0.3 ? 10.0 + 140.0 * (1 - da / 0.3) * (1 - da / 0.3) : 10.0;
            if (fresh_) agAmp_.snap(t);  // first block after reset: no ramp (measured)
            else if (t != agAmp_.target) agAmp_.retarget(t, ms * fs_ / 1000.0);
        }
        agDirty_ = false;
    }
    fresh_ = false;
    // the bands at work in this block (a band can only leave the list by its fade ending)
    numLive_ = 0;
    for (uint32_t m = maybeLive_; m != 0; m &= m - 1) {
        const int i = std::countr_zero(m);
        if (bands_[size_t(i)].live()) live_[size_t(numLive_++)] = i; else maybeLive_ &= ~(1u << i);
    }
    // the copies of the input that the detectors listen to: only when a dynamic band is active
    bool detIn = false, detMs = false, detSc = false;
    for (int k = 0; k < numLive_; ++k)
        if (const BandState& b = bands_[size_t(live_[size_t(k)])]; b.p.dyn.enabled) {
            detIn = true;
            detSc = detSc || b.p.dyn.external;
            detMs = detMs || b.p.placement == Placement::Mid || b.p.placement == Placement::Side;
        }
    // with any mid or side band in the plugin (switched off counts too) the whole chain runs as mid and side: a stereo band's
    // detector then hears the louder of (L+R)/2 and (L-R)/2 (measured: a left-only tone reads 6 dB lower)
    bool msChain = false;
    for (const auto& b : bands_)
        msChain = msChain || (b.haveParams && b.p.used && (b.p.placement == Placement::Mid || b.p.placement == Placement::Side));
    detMs = detMs || (detIn && msChain);
    // nothing to filter and the levels settled: only the output level (the same numbers as the full path)
    const bool anyBand = numLive_ > 0;
    if (!solo && !anyBand && !scale_.active && outAmp_.pos >= outAmp_.length && agAmp_.pos >= agAmp_.length) {
        outAmp_.value = outAmp_.target; agAmp_.value = agAmp_.target;
        const double og = outAmp_.target * agAmp_.target;
        if (og != 1.0) {
            for (int i = 0; i < numSamples; ++i) left[i] = float(double(left[i]) * og);
            if (stereo) for (int i = 0; i < numSamples; ++i) right[i] = float(double(right[i]) * og);
        }
        return;
    }
    if (numSamples > 0) updateRootKinds(std::min(kRootBlock, numSamples));  // may ask for a refill, so before the question below
    // plain bands at rest on both channels, levels settled: longer pieces, the same arithmetic as below
    if (!solo && stereo && !scale_.active && outAmp_.pos >= outAmp_.length && agAmp_.pos >= agAmp_.length && atRest()) {
        outAmp_.value = outAmp_.target; agAmp_.value = agAmp_.target;
        const double og = outAmp_.target * agAmp_.target;
        alignas(16) double l[kRootBlock], r[kRootBlock];
        for (int pos = 0; pos < numSamples; pos += kRootBlock) {
            const int n = std::min(kRootBlock, numSamples - pos);
            for (int i = 0; i < n; ++i) { l[i] = left[pos + i]; r[i] = right[pos + i]; }
            for (int k = 0; k < numLive_; ++k) {
                BandState& b = bands_[size_t(live_[size_t(k)])];
                for (int s = 0; s < b.d.n; ++s) runDf1Stereo(b, s, l, r, b.st[0][size_t(s)], b.st[1][size_t(s)], n);
            }
            for (int i = 0; i < n; ++i) { left[pos + i] = float(l[i] * og); right[pos + i] = float(r[i] * og); }
        }
        return;
    }
    for (int pos = 0; pos < numSamples; pos += kTick) {
        if (pos > 0 && pos % kRootBlock == 0) updateRootKinds(std::min(kRootBlock, numSamples - pos));
        if (pos % kRootBlock == 0) clearRestingMemory();
        const int n = std::min(kTick, numSamples - pos);
        for (int i = 0; i < n; ++i) {
            bufL_[size_t(i)] = left[pos + i];
            bufR_[size_t(i)] = stereo ? right[pos + i] : 0.0;
        }
        double soL[kTick], soR[kTick];
        if (solo) {
            for (int i = 0; i < n; ++i) { soL[i] = bufL_[size_t(i)]; soR[i] = bufR_[size_t(i)]; }
            soloTick(soL, soR, n, stereo);
        }
        if (detIn)
            for (int i = 0; i < n; ++i) { inL_[size_t(i)] = bufL_[size_t(i)]; inR_[size_t(i)] = bufR_[size_t(i)]; }
        if (detSc)   // side chain: a missing input is silence
            for (int i = 0; i < n; ++i) {
                const float a = scInL_ ? scInL_[pos + i] : 0.0f;
                scL_[size_t(i)] = std::isfinite(a) ? double(a) : 0.0;
                const float c = scInR_ ? scInR_[pos + i] : a;
                scR_[size_t(i)] = std::isfinite(c) ? double(c) : 0.0;
            }
        if (detMs)
            for (int i = 0; i < n; ++i) {
                inM_[size_t(i)] = 0.5 * (inL_[size_t(i)] + inR_[size_t(i)]);
                inS_[size_t(i)] = 0.5 * (inL_[size_t(i)] - inR_[size_t(i)]);
            }
        if (scale_.active) {
            evalRamp(scale_);
            for (auto& b : bands_) b.dirty = true;
        }
        // Stereo / Left / Right bands first, then Mid / Side bands (the reference's result does not depend on band order)
        for (int pass = 0; pass < 2; ++pass)
        for (int k = 0; k < numLive_; ++k) {
            BandState& b = bands_[size_t(live_[size_t(k)])];
            if (!b.live()) continue;
            const bool ms = b.p.placement == Placement::Mid || b.p.placement == Placement::Side;
            if (ms != (pass == 1)) continue;
            const Placement placement = b.p.placement;
            const bool fading = !b.p.chainLegacy && b.fading();
            double dry[2][kTick];
            if (fading) {  // both channels of the band's pair run, each with its own share
                if (ms && stereo) for (int i = 0; i < n; ++i) {
                    const double l = bufL_[size_t(i)], r = bufR_[size_t(i)];
                    bufL_[size_t(i)] = 0.5 * (l + r); bufR_[size_t(i)] = 0.5 * (r - l);  // the side is right minus left (measured)
                }
                for (int i = 0; i < n; ++i) { dry[0][i] = bufL_[size_t(i)]; dry[1][i] = bufR_[size_t(i)]; }
                b.p.placement = Placement::Stereo;
            }
            do {  // "continue" leaves this block
            if (b.p.dyn.enabled) {
                // the detector hears the plugin input (measured: input tap, linked); the gain it reaches by the end of the tick
                // already shapes this tick (the reference reacts without delay)
                const double* a = inL_.data(); const double* c = stereo ? inR_.data() : nullptr;
                switch (stereo ? placement : Placement::Stereo) {
                    case Placement::Stereo: if (msChain) { a = inM_.data(); c = inS_.data(); } break;
                    case Placement::Left: c = nullptr; break;
                    case Placement::Right: a = inR_.data(); c = nullptr; break;
                    case Placement::Mid: a = inM_.data(); c = nullptr; break;
                    case Placement::Side: a = inS_.data(); c = nullptr; break;
                }
                // external side chain (measured): the louder side-chain channel, whatever the placement
                if (b.p.dyn.external) { a = scL_.data(); c = scR_.data(); }
                b.det.setTimingSet(b.p.dyn.timingSet);
                // timing 4: the detector knows the band before it hears the first samples (earlier models: one tick later)
                const bool still = b.det.perSample(b.p.dyn) && !(b.gain.active || b.logf.active || b.q.active) && !g_dynHook && !g_freqHook;
                if (still && b.dirty) { redesign(b); b.nodeStale = false; }
                double tr[kTick];
                const bool fine = b.det.perSample(b.p.dyn);
                double d = b.det.process(a, c, n, b.p.dyn, fine ? tr : nullptr);
                if (still) {
                    if (runNodes(b, tr, n, stereo)) continue;
                    b.dirty = true;
                }
                if (g_dynHook) d = g_dynHook(int(&b - bands_.data()), d);  // measurement hook (render library only)
                if (std::abs(d - b.dynDb) > 1e-9) { b.dynDb = d; b.dirty = true; }
            } else if (b.dynDb != 0) {
                b.dynDb = 0; b.det.reset(); b.dirty = true; b.turnPrev = 0; b.turnPeak = 0; b.turnDir = 0; b.turnId = 0;
            }
            const bool moving = b.gain.active || b.logf.active || b.q.active;
            if (moving) {
                evalRamp(b.gain); evalRamp(b.logf); evalRamp(b.q);
                b.dirty = true;
            }
            b.glide = false;
            if (g_freqHook) b.dirty = true;
            if (b.dirty) {
                const bool canGlide = b.p.dyn.enabled && b.d.n > 0;
                if (b.nodeStale) for (int s = 0; s < b.d.n; ++s) b.d.sec[size_t(s)] = fromSvf(b.n1c[size_t(s)]);
                b.nodeStale = false;
                if (canGlide) b.d0 = b.d;
                const int n0 = b.d.n;
                redesign(b);
                b.glide = canGlide && b.d.n == n0 && (n == kTick || b.det.perSample(b.p.dyn));
            }
            // fast frequency ramps: one extra update inside the tick, with the ramp values at that sample (measured)
            const int n1 = (b.logf.active && n == kTick)
                               ? splitPos(std::abs(b.logf.target - b.logf.start) *
                                          (std::min(b.logf.elapsed + kTick, b.logf.length) - b.logf.elapsed) / b.logf.length)
                               : n;
            if (b.d.supported) runBand(b, bufL_.data(), bufR_.data(), n1, stereo);
            b.gain.advance(n1); b.logf.advance(n1); b.q.advance(n1);
            if (n1 < n) {
                evalRamp(b.gain); evalRamp(b.logf); evalRamp(b.q);
                b.glide = false;
                redesign(b);
                if (b.d.supported) runBand(b, bufL_.data() + n1, bufR_.data() + n1, n - n1, stereo);
                b.gain.advance(n - n1); b.logf.advance(n - n1); b.q.advance(n - n1);
                b.dirty = true;
            }
            } while (false);
            if (fading) {
                b.p.placement = placement;
                const double step = 1.0 / std::round(kFadeSeconds * fs_);
                for (int c = 0; c < 2; ++c) {
                    const double w0 = b.fade[size_t(c)], to = b.fadeTo[size_t(c)], up = to > w0 ? step : -step;
                    double* x = c ? bufR_.data() : bufL_.data();
                    for (int i = 0; i < n; ++i) {
                        const double w = w0 == to ? to : std::clamp(w0 + up * i, 0.0, 1.0);
                        x[i] = dry[c][i] + w * (x[i] - dry[c][i]);
                    }
                    if (w0 != to) { const double w = std::clamp(w0 + up * n, 0.0, 1.0); b.fade[size_t(c)] = std::abs(w - to) < 1e-9 ? to : w; }
                }
                if (ms && stereo) for (int i = 0; i < n; ++i) {
                    const double m = bufL_[size_t(i)], s = bufR_[size_t(i)];
                    bufL_[size_t(i)] = m - s; bufR_[size_t(i)] = m + s;
                }
            }
        }
        if (trace_)
            for (int k = 0; k < numLive_; ++k)
                trace_->put(live_[size_t(k)], shownFrom + uint32_t(pos), shownFrom + uint32_t(pos + n), float(bands_[size_t(live_[size_t(k)])].dynDb));
        scale_.advance(n);
        if (solo) {
            // listening: output level applies, automatic level correction does not (measured)
            for (int i = 0; i < n; ++i) {
                const double o = outAmp_.next(), ag = agAmp_.next(), m = soloMix_.next(), sg = soloAmp_.next();
                left[pos + i] = float(o * ((1.0 - m) * ag * bufL_[size_t(i)] + m * sg * soL[i]));
                if (stereo) right[pos + i] = float(o * ((1.0 - m) * ag * bufR_[size_t(i)] + m * sg * soR[i]));
            }
        } else if (outAmp_.pos >= outAmp_.length && agAmp_.pos >= agAmp_.length) {
            // both levels settled: the same product every sample (next() would return the targets)
            outAmp_.value = outAmp_.target; agAmp_.value = agAmp_.target;
            const double og = outAmp_.target * agAmp_.target;
            for (int i = 0; i < n; ++i) left[pos + i] = float(bufL_[size_t(i)] * og);
            if (stereo) for (int i = 0; i < n; ++i) right[pos + i] = float(bufR_[size_t(i)] * og);
        } else
        for (int i = 0; i < n; ++i) {
            const double og = outAmp_.next() * agAmp_.next();
            left[pos + i] = float(bufL_[size_t(i)] * og);
            if (stereo) right[pos + i] = float(bufR_[size_t(i)] * og);
        }
    }
    // a filter that overflowed (gains stacked beyond the range of the numbers) starts again from empty memory, with the
    // block silent, instead of staying broken
    bool finite = true;
    for (int i = 0; i < numSamples; ++i) finite &= std::isfinite(left[i]);
    if (stereo) for (int i = 0; i < numSamples; ++i) finite &= std::isfinite(right[i]);
    if (!finite) {
        reset();
        for (int i = 0; i < numSamples; ++i) left[i] = 0.0f;
        if (stereo) for (int i = 0; i < numSamples; ++i) right[i] = 0.0f;
    }
}

}  // namespace deq
