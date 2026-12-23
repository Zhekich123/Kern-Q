#include <cmath>
// C interface to the deq engine for offline lab scripts (ctypes). Not part of the plug-in.
#include "deq_processor.h"

static bool g_renderLcLegacy = false, g_renderBpLegacy = false, g_renderSteepLegacy = false, g_renderChainLegacy = false;
extern "C" {
void deq_set_render_lc_legacy(int on) { g_renderLcLegacy = on != 0; }
void deq_set_render_bp_legacy(int on) { g_renderBpLegacy = on != 0; }
void deq_set_render_steep_legacy(int on) { g_renderSteepLegacy = on != 0; }
void deq_set_render_chain_legacy(int on) { g_renderChainLegacy = on != 0; }
void* deq_create(double fs) { auto* p = new deq::Processor(); p->prepare(fs); return p; }
void deq_destroy(void* h) { delete static_cast<deq::Processor*>(h); }
void deq_reset(void* h) { static_cast<deq::Processor*>(h)->reset(); }
void deq_set_band(void* h, int idx, int used, int enabled, int shape, int slope, int placement, double freq, double gain, double q) {
    deq::BandParams p;
    p.used = used != 0; p.enabled = enabled != 0;
    p.shape = deq::Shape(shape); p.slope = deq::Slope(slope); p.placement = deq::Placement(placement);
    p.freq = freq; p.gain = gain; p.q = q; p.lcLegacy = g_renderLcLegacy; p.bpLegacy = g_renderBpLegacy; p.steepLegacy = g_renderSteepLegacy; p.chainLegacy = g_renderChainLegacy;
    static_cast<deq::Processor*>(h)->setBand(idx, p);
}
void deq_set_output_gain(void* h, double db) { static_cast<deq::Processor*>(h)->setOutputGain(db); }
void deq_set_solo(void* h, int idx, double db) { static_cast<deq::Processor*>(h)->setSolo(idx, db); }
void deq_process(void* h, float* l, float* r, int n) { static_cast<deq::Processor*>(h)->process(l, r, n); }
void deq_process_sc(void* h, float* l, float* r, const float* sl, const float* sr, int n) {
    auto* p = static_cast<deq::Processor*>(h); p->setSidechain(sl, sr); p->process(l, r, n); p->setSidechain(nullptr, nullptr);
}
void deq_set_band_sc(void* h, int idx, int on) { auto* p = static_cast<deq::Processor*>(h); auto b = p->band(idx); b.dyn.external = on != 0; p->setBand(idx, b); }
}
extern "C" {
double deq_band_dyn_db(void* h, int idx) { return static_cast<deq::Processor*>(h)->bandDynDb(idx); }
void deq_set_gain_scale(void* h, double pct) { static_cast<deq::Processor*>(h)->setGainScale(pct); }
void deq_set_auto_gain(void* h, int on) { static_cast<deq::Processor*>(h)->setAutoGain(on != 0); }
double deq_auto_gain_db(void* h) { return static_cast<deq::Processor*>(h)->autoGainTargetDb(); }
}
extern "C" {
static int g_renderTimingSet = 4;
void deq_set_render_timing_set(int t) { g_renderTimingSet = t; }
void deq_set_band_dyn(void* h, int idx, int enabled, double range, double threshold) {
    auto* pr = static_cast<deq::Processor*>(h);
    deq::BandParams p = pr->band(idx);
    p.dyn.enabled = enabled != 0; p.dyn.range = range; p.dyn.timingSet = g_renderTimingSet;
    p.dyn.autoThreshold = std::isnan(threshold); p.dyn.threshold = std::isnan(threshold) ? -30.0 : threshold;
    pr->setBand(idx, p);
}
}
namespace deq { extern bool g_dynSvf; extern double g_trackShiftDb; }
extern "C" void deq_set_track_shift(double d) { deq::g_trackShiftDb = d; }
namespace deq { extern double g_qdCap; }
namespace deq { extern int g_bellCalm, g_bellAtZero, g_bellFirstPair; extern double g_bellRoot; }
extern "C" void deq_set_bell_first_pair(int on) { deq::g_bellFirstPair = on; }
extern "C" void deq_set_bell_at_zero(int on) { deq::g_bellAtZero = on; }
extern "C" void deq_set_bell_root(int on, double r) { deq::g_bellCalm = on; deq::g_bellRoot = r; }
extern "C" void deq_set_qd_cap(double c) { deq::g_qdCap = c; }
namespace deq { extern double g_attackScale, g_holdScale; }
extern "C" void deq_set_time_scales(double a, double h) { deq::g_attackScale = a; deq::g_holdScale = h; }
namespace deq { extern double g_tiltTq, g_tiltTqKnee, g_tqMulA, g_tqMulH, g_tqMulR; }
extern "C" void deq_set_tilt_tq_muls(double a, double h, double r) { deq::g_tqMulA = a; deq::g_tqMulH = h; deq::g_tqMulR = r; }
extern "C" void deq_set_tilt_tq(double q) { deq::g_tiltTq = q; }
extern "C" void deq_set_tilt_tq_knee(double q) { deq::g_tiltTqKnee = q; }
namespace deq { extern int g_slopeVariant; }
extern "C" {
void deq_set_slope_variant(int v) { deq::g_slopeVariant = v; }
void deq_set_dyn_svf(int on) { deq::g_dynSvf = on != 0; }
// measurement tools only: override the Auto timing for processors created afterwards
void deq_set_dyn_timing(double a, double b, double k, double r0, double r1, double tg) {
    auto& t = deq::dynTiming();
    t.attA = a; t.attB = b; t.attK = k; t.relR0 = r0; t.relR1 = r1; t.gainReleaseMs = tg;
}
void deq_set_dyn_slow(double sa, double sr, double ga) {
    auto& t = deq::dynTiming();
    t.slowAttackMs = sa; t.slowReleaseMs = sr; t.gainAttackMs = ga;
}
void deq_set_dyn_held(double ms) { auto& t = deq::dynTiming(); t.targetReleaseMs = ms; t.timeTables = false; }
void deq_set_dyn_slow_series(int on) { deq::dynTiming().slowSeries = on != 0; }
void deq_set_dyn_lag(double c0, double c1, double c2, double c3) {
    auto& t = deq::dynTiming();
    t.lagC0 = c0; t.lagC1 = c1; t.lagC2 = c2; t.lagC3 = c3;
}
void deq_set_dyn_peak(double per, double minMs) { auto& t = deq::dynTiming(); t.pkPeriods = per; t.pkMinMs = minMs; }
void deq_set_dyn_tau(double c0, double c1, double c2, double c3, double c4, double c5) { auto& t = deq::dynTiming(); const double c[6] = {c0, c1, c2, c3, c4, c5}; for (int i = 0; i < 6; ++i) t.tauC[i] = c[i]; }
void deq_set_dyn_power(double p0, double p1) {
    auto& t = deq::dynTiming();
    t.powP0 = p0; t.powP1 = p1;
}
}

// design inspection (measurement tools): sections of a band or of one single second-order design, as b0 b1 b2 a1 a2 rows
extern "C" {
int deq_design_sections(int shape, int slope, double freq, double gain, double q, double fs, double* out) {
    const auto d = deq::design({(deq::Shape) shape, (deq::Slope) slope, freq, gain, q}, fs);
    for (int i = 0; i < d.n; ++i) {
        const auto& s = d.sec[size_t(i)];
        out[5 * i] = s.b0; out[5 * i + 1] = s.b1; out[5 * i + 2] = s.b2; out[5 * i + 3] = s.a1; out[5 * i + 4] = s.a2;
    }
    return d.n;
}
int deq_single_section(int kind, double freq, double gain, double q, double fs, double* out) {  // 0 bell, 1 notch, 2 band pass
    const auto d = kind == 0 ? deq::bell(freq, gain, q, fs) : kind == 1 ? deq::notch(freq, q, fs) : deq::bandPass(freq, q, fs);
    const auto& s = d.sec[0];
    out[0] = s.b0; out[1] = s.b1; out[2] = s.b2; out[3] = s.a1; out[4] = s.a2;
    return d.n;
}
}
// detector alone (measurement): its value after each 32-sample tick of the input
extern "C" int deq_det_trace(double fs, double f0, double q, double range, double thr, int autoThr, const float* l, const float* r, int n, double* out) {
    static deq::DynDetector d;
    d.prepare(fs); d.setBand(f0, q); d.reset();
    deq::DynParams p; p.enabled = true; p.range = range; p.threshold = thr; p.autoThreshold = autoThr != 0;
    double a[32], b[32]; int k = 0;
    for (int s = 0; s + 32 <= n; s += 32, ++k) {
        for (int i = 0; i < 32; ++i) { a[i] = l[s + i]; b[i] = r ? r[s + i] : 0.0; }
        out[k] = d.process(a, r ? b : nullptr, 32, p);
    }
    return k;
}

namespace deq { extern int g_minPiece; extern double g_pieceDb; }
extern "C" void deq_set_dyn_piece(int n, double db) { deq::g_minPiece = n; deq::g_pieceDb = db; }
namespace deq { extern double g_levelOverride, g_kneeOverride; }
extern "C" void deq_set_dyn_static(double level, double knee) { deq::g_levelOverride = level; deq::g_kneeOverride = knee; }
extern "C" void deq_band_onoff(void* h, int i, int used, int en) { auto* p = static_cast<deq::Processor*>(h); auto b = p->band(i); b.used = used; b.enabled = en; p->setBand(i, b); }
namespace deq { extern int g_calm; extern double g_root; }
extern "C" void deq_set_calm(int v) { deq::g_calm = v; }
extern "C" void deq_set_root(double r) { deq::g_calm = 2; deq::g_root = r; }
