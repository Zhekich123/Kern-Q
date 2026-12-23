// Renders of the whole processor on fixed synthetic signals, for the "the sound did not change" check: a set of band
// configurations (static, dynamic, steep, manual, auto threshold, mid / side, a gain move during the render).
#pragma once
#include "deq_processor.h"

#include <cmath>
#include <cstdint>
#include <vector>

namespace deq::golden {
constexpr int kConfigs = 9;
constexpr int kLen = 12000;  // samples per configuration, 48 kHz
inline bool gLcLegacy = true;  // resonant low cuts as before model 11 (processor_render_m11.f32: false)
inline int gTimingSet = 1;   // detector timing set of the dynamic bands (processor_render.f32: 1, processor_render_t2.f32: 2, processor_render_t3.f32: 3)

inline std::vector<float> signal(int ch) {
    // noise (fixed generator) with level steps every 1500 samples, so that the dynamics act and release
    std::vector<float> x(kLen);
    uint32_t s = 12345u + 777u * uint32_t(ch);
    for (int i = 0; i < kLen; ++i) {
        s = s * 1664525u + 1013904223u;
        const double u = (double(s >> 8) / double(1u << 24)) - 0.5;
        const double lvl = (i / 1500) % 2 ? 0.5 : 0.02;
        x[size_t(i)] = float(lvl * u + 0.1 * lvl * std::sin(2 * 3.141592653589793 * 220.0 * i / 48000.0));
    }
    return x;
}

inline BandParams bell(double f, double g, double q, Slope sl = Slope::s12) {
    BandParams b; b.used = true; b.shape = Shape::Bell; b.slope = sl; b.freq = f; b.gain = g; b.q = q; b.steepLegacy = true; return b;
}
inline BandParams dynBell(double f, double g, double q, Slope sl, double range, double thr) {
    BandParams b = bell(f, g, q, sl); b.dyn.enabled = true; b.dyn.timingSet = gTimingSet; b.dyn.range = range; b.dyn.threshold = thr; return b;
}

inline void setup(Processor& p, int c) {
    switch (c) {
        case 0: p.setBand(0, bell(80, 4, 1)); p.setBand(1, bell(700, -5, 2)); p.setBand(2, bell(4000, 3, 0.7)); p.setBand(3, bell(12000, -2, 1.5)); break;
        case 1: {
            BandParams a; a.used = true; a.shape = Shape::LowCut; a.slope = Slope::s48; a.freq = 60; a.q = 0.7; a.lcLegacy = gLcLegacy; a.steepLegacy = true; p.setBand(0, a);
            BandParams b; b.used = true; b.shape = Shape::HighShelf; b.slope = Slope::s24; b.freq = 6000; b.gain = 4; b.q = 1; p.setBand(1, b);
            BandParams n; n.used = true; n.shape = Shape::Notch; n.slope = Slope::s18; n.freq = 1000; n.q = 4; n.steepLegacy = true; p.setBand(2, n);
            BandParams t; t.used = true; t.shape = Shape::TiltShelf; t.slope = Slope::s12; t.freq = 800; t.gain = -3; t.q = 1; p.setBand(3, t);
            break;
        }
        case 2: p.setBand(0, dynBell(120, 0, 1, Slope::s12, -6, -30)); p.setBand(1, dynBell(2500, 2, 2, Slope::s12, 6, -35)); break;
        case 3: p.setBand(0, dynBell(300, -2, 1, Slope::s30, -8, -30)); p.setBand(1, dynBell(5000, 0, 1, Slope::s96, -6, -32)); break;
        case 4: {
            BandParams b = dynBell(900, 0, 1, Slope::s12, -10, -30); b.dyn.manual = true; b.dyn.attackMs = 3; b.dyn.releaseMs = 80; b.dyn.ratio = 6; b.dyn.kneeDb = 4;
            p.setBand(0, b); break;
        }
        case 5: { BandParams b = dynBell(1500, 0, 1, Slope::s24, -6, -30); b.dyn.autoThreshold = true; p.setBand(0, b); break; }
        case 6: { BandParams b = dynBell(400, 3, 1, Slope::s12, -6, -30); b.placement = Placement::Side; p.setBand(0, b);
                  BandParams m = bell(3000, -4, 1); m.placement = Placement::Mid; p.setBand(1, m); break; }
        case 7: p.setBand(0, bell(1000, 0, 1, Slope::s96)); break;  // gain moves during the render (below)
        case 8: p.setBand(0, dynBell(80, 0, 0.7, Slope::s12, -8, -34)); p.setBand(1, dynBell(100, 0, 1, Slope::s48, -6, -34)); break;
    }
}

// renders configuration c: stereo, blocks of 128 (the last one shorter), interleaved l, r per sample
inline std::vector<float> render(int c, int timingSet = 1, bool lcLegacy = true) {
    gTimingSet = timingSet; gLcLegacy = lcLegacy;
    Processor p; p.prepare(48000); p.reset();
    setup(p, c);
    std::vector<float> l = signal(0), r = signal(1);
    for (int s = 0; s < kLen; s += 128) {
        if (c == 7 && s == kLen / 2) p.setBand(0, bell(1000, -9, 1, Slope::s96));
        p.process(l.data() + s, r.data() + s, std::min(128, kLen - s));
    }
    std::vector<float> out(size_t(2 * kLen));
    for (int i = 0; i < kLen; ++i) { out[size_t(2 * i)] = l[size_t(i)]; out[size_t(2 * i + 1)] = r[size_t(i)]; }
    return out;
}

// brickwall cuts with a frequency move mid-render (models up to 9: legacy zero pairs; model 10 on): c = shape (0 low cut,
// 1 high cut) + 2 * legacy
inline std::vector<float> renderBrickwall(int c) {
    Processor p; p.prepare(48000); p.reset();
    BandParams b; b.used = true; b.shape = c % 2 ? Shape::HighCut : Shape::LowCut; b.slope = Slope::Brickwall; b.freq = 300; b.q = 0.8;
    b.bwLegacy = c >= 2;
    p.setBand(0, b);
    std::vector<float> l = signal(0), r = signal(1);
    for (int s = 0; s < kLen; s += 128) {
        if (s == 3072) { b.freq = 1500; p.setBand(0, b); }
        p.process(l.data() + s, r.data() + s, std::min(128, kLen - s));
    }
    std::vector<float> out(size_t(2 * kLen));
    for (int i = 0; i < kLen; ++i) { out[size_t(2 * i)] = l[size_t(i)]; out[size_t(2 * i + 1)] = r[size_t(i)]; }
    return out;
}

// band passes with a frequency move mid-render: 0..3 as in models up to 11, 4..7 section by section (model 12)
inline std::vector<float> renderBandPass(int c) {
    Processor p; p.prepare(48000); p.reset();
    const Slope sl[4] = {Slope::s12, Slope::s18, Slope::s48, Slope::Brickwall};
    BandParams b; b.used = true; b.shape = Shape::BandPass; b.slope = sl[c % 4]; b.freq = 900; b.q = c % 4 == 2 ? 2.0 : 0.6;
    b.bpLegacy = c < 4; b.steepLegacy = true; b.chainLegacy = true;
    p.setBand(0, b);
    std::vector<float> l = signal(0), r = signal(1);
    for (int s = 0; s < kLen; s += 128) {
        if (s == 5120) { b.freq = 3000; p.setBand(0, b); }
        p.process(l.data() + s, r.data() + s, std::min(128, kLen - s));
    }
    std::vector<float> out(size_t(2 * kLen));
    for (int i = 0; i < kLen; ++i) { out[size_t(2 * i)] = l[size_t(i)]; out[size_t(2 * i + 1)] = r[size_t(i)]; }
    return out;
}

// steep and in-between slopes with a move mid-render: the first half as in models up to 12, the second half model 13
constexpr int kSteepConfigs = 13;
inline std::vector<float> renderSteep(int c) {
    Processor p; p.prepare(48000); p.reset();
    const struct { Shape sh; Slope sl; double f, g, q; } k[kSteepConfigs] = {
        {Shape::Bell, Slope::s18, 900, 6, 1.2}, {Shape::Bell, Slope::s30, 5000, -8, 2}, {Shape::Bell, Slope::s48, 9000, 10, 0.8},
        {Shape::Bell, Slope::Brickwall, 400, 5, 3}, {Shape::Notch, Slope::s18, 900, 0, 1}, {Shape::Notch, Slope::s24, 6000, 0, 2},
        {Shape::Notch, Slope::Brickwall, 2000, 0, 4}, {Shape::BandPass, Slope::s6, 1500, 0, 1}, {Shape::BandPass, Slope::s18, 3000, 0, 0.6},
        {Shape::Bell, Slope::s36, 1200, 0, 1}, {Shape::LowCut, Slope::s12, 9000, 0, 1.2}, {Shape::LowCut, Slope::s48, 8000, 0, 0.8},
        {Shape::HighCut, Slope::s96, 1500, 0, 18}};
    const auto& a = k[c % kSteepConfigs];
    BandParams b; b.used = true; b.shape = a.sh; b.slope = a.sl; b.freq = a.f; b.gain = a.g; b.q = a.q;
    b.steepLegacy = c < kSteepConfigs; b.edgeLegacy = true; b.chainLegacy = true;
    if (c % kSteepConfigs == 9) { b.dyn.enabled = true; b.dyn.timingSet = 3; b.dyn.range = -8; b.dyn.threshold = -32; }
    p.setBand(0, b);
    std::vector<float> l = signal(0), r = signal(1);
    for (int s = 0; s < kLen; s += 128) {
        if (s == 5120) { b.freq *= 1.6; b.gain = -0.7 * b.gain; p.setBand(0, b); }
        p.process(l.data() + s, r.data() + s, std::min(128, kLen - s));
    }
    std::vector<float> out(size_t(2 * kLen));
    for (int i = 0; i < kLen; ++i) { out[size_t(2 * i)] = l[size_t(i)]; out[size_t(2 * i + 1)] = r[size_t(i)]; }
    return out;
}

// near and above half the sample rate with a move mid-render: even c as in models up to 14, odd c model 15
constexpr int kEdgeConfigs = 14;
inline std::vector<float> renderEdge(int c) {
    Processor p; p.prepare(48000); p.reset();
    const struct { Shape sh; Slope sl; double f, g, q, f2; } k[kEdgeConfigs] = {
        {Shape::Bell, Slope::s12, 21000, 9, 1.5, 26000}, {Shape::Bell, Slope::s48, 13000, -12, 0.35, 19000}, {Shape::Bell, Slope::s30, 8000, 10, 0.45, 25000},
        {Shape::LowShelf, Slope::s24, 15000, 9, 6, 24500}, {Shape::HighShelf, Slope::s36, 17000, -9, 10, 28000}, {Shape::LowCut, Slope::s12, 12000, 0, 4, 27000},
        {Shape::LowCut, Slope::s48, 9000, 0, 1.3, 20000}, {Shape::HighCut, Slope::s24, 23000, 0, 5, 29000}, {Shape::HighCut, Slope::Brickwall, 22000, 0, 1, 28000},
        {Shape::BandPass, Slope::s6, 14000, 0, 1, 23000}, {Shape::BandPass, Slope::s36, 20000, 0, 0.5, 25500}, {Shape::Notch, Slope::s12, 19000, 0, 3, 25000},
        {Shape::Notch, Slope::s48, 15000, 0, 2, 27000}, {Shape::TiltShelf, Slope::s24, 16000, 8, 4, 29000}};
    const auto& a = k[c / 2];
    BandParams b; b.used = true; b.shape = a.sh; b.slope = a.sl; b.freq = a.f; b.gain = a.g; b.q = a.q;
    b.edgeLegacy = c % 2 == 0; b.chainLegacy = true;
    p.setBand(0, b);
    std::vector<float> l = signal(0), r = signal(1);
    for (int s = 0; s < kLen; s += 128) {
        if (s == 5120) { b.freq = a.f2; p.setBand(0, b); }
        p.process(l.data() + s, r.data() + s, std::min(128, kLen - s));
    }
    std::vector<float> out(size_t(2 * kLen));
    for (int i = 0; i < kLen; ++i) { out[size_t(2 * i)] = l[size_t(i)]; out[size_t(2 * i + 1)] = r[size_t(i)]; }
    return out;
}

// dynamics of model 16 (timing 4): every gain shape, the gain passing 0 dB and the 30 dB limit, automatic threshold, placements,
// a gain move mid-render
constexpr int kDynConfigs = 12;
inline std::vector<float> renderDyn(int c) {
    Processor p; p.prepare(48000); p.reset();
    const struct { Shape sh; Slope sl; double f, g, q, range, thr; bool au; Placement pl; } k[kDynConfigs] = {
        {Shape::Bell, Slope::s12, 250, 0, 1, -12, -36, false, Placement::Stereo}, {Shape::Bell, Slope::s12, 250, 3, 1, -12, 0, true, Placement::Stereo},
        {Shape::Bell, Slope::s48, 900, -4, 2, 15, -38, false, Placement::Stereo}, {Shape::Bell, Slope::s18, 2000, 5, 0.6, -14, -40, false, Placement::Mid},
        {Shape::LowShelf, Slope::s12, 300, 0, 0.8, 8, -34, false, Placement::Stereo}, {Shape::LowShelf, Slope::s36, 400, -3, 2, 9, 0, true, Placement::Left},
        {Shape::HighShelf, Slope::s12, 3000, 2, 0.5, -10, -42, false, Placement::Stereo}, {Shape::HighShelf, Slope::s96, 6000, 0, 1, 7, 0, true, Placement::Side},
        {Shape::TiltShelf, Slope::s12, 700, 0, 1, -8, -36, false, Placement::Stereo}, {Shape::TiltShelf, Slope::s24, 500, 4, 3, -11, 0, true, Placement::Right},
        {Shape::Bell, Slope::s24, 230, 22, 1.5, 14, -40, false, Placement::Stereo}, {Shape::LowShelf, Slope::s6, 200, 0, 1, -9, -36, false, Placement::Stereo}};
    const auto& a = k[c];
    BandParams b; b.used = true; b.shape = a.sh; b.slope = a.sl; b.freq = a.f; b.gain = a.g; b.q = a.q; b.placement = a.pl;
    b.chainLegacy = true;
    b.dyn.enabled = true; b.dyn.timingSet = 4; b.dyn.range = a.range; b.dyn.threshold = a.thr; b.dyn.autoThreshold = a.au;
    p.setBand(0, b);
    std::vector<float> l = signal(0), r = signal(1);
    for (int s = 0; s < kLen; s += 128) {
        if (s == 5120) { b.gain = -0.7 * b.gain + 1; p.setBand(0, b); }
        p.process(l.data() + s, r.data() + s, std::min(128, kLen - s));
    }
    std::vector<float> out(size_t(2 * kLen));
    for (int i = 0; i < kLen; ++i) { out[size_t(2 * i)] = l[size_t(i)]; out[size_t(2 * i + 1)] = r[size_t(i)]; }
    return out;
}

// model 17: steep bands whose Q and frequency move (also through the point where zeros turn real), and bands whose shape,
// slope or placement changes, or that go off and on, while they run
constexpr int kMoveConfigs = 16;
inline std::vector<float> renderMove(int c, int step = 128) {
    Processor p; p.prepare(48000); p.reset();
    const struct { Shape sh; Slope sl; double f, g, q, f2, g2, q2; } k[8] = {
        {Shape::Bell, Slope::s24, 400, 8, 0.6, 900, -5, 3}, {Shape::Bell, Slope::s96, 1500, -6, 2, 700, 7, 0.7},
        {Shape::Notch, Slope::s18, 1200, 0, 0.8, 1200, 0, 0.42}, {Shape::Notch, Slope::s48, 500, 0, 3, 2000, 0, 0.5},
        {Shape::BandPass, Slope::s6, 1200, 0, 0.6, 1200, 0, 2}, {Shape::BandPass, Slope::s18, 1200, 0, 0.6, 1500, 0, 1.5},
        {Shape::BandPass, Slope::s48, 700, 0, 0.5, 700, 0, 4}, {Shape::BandPass, Slope::s96, 160, 0, 0.4, 160, 0, 4}};
    BandParams b; b.used = true;
    if (c < 8) { const auto& a = k[c]; b.shape = a.sh; b.slope = a.sl; b.freq = a.f; b.gain = a.g; b.q = a.q; }
    else { b.shape = Shape::Bell; b.slope = Slope::s24; b.freq = 500; b.gain = 8; b.q = 1; if (c == 14) b.enabled = false; }
    p.setBand(0, b);
    std::vector<float> l = signal(0), r = signal(1);
    for (int s = 0; s < kLen; s += step) {
        if (s == 3072) {
            if (c < 8) { b.freq = k[c].f2; b.gain = k[c].g2; b.q = k[c].q2; }
            switch (c) {
                case 8: b.shape = Shape::HighShelf; break;
                case 9: b.slope = Slope::s96; break;
                case 10: b.placement = Placement::Mid; break;
                case 11: b.placement = Placement::Side; break;
                case 12: b.placement = Placement::Left; break;
                case 13: b.enabled = false; break;
                case 14: b.enabled = true; break;
                case 15: b.placement = Placement::Right; break;
            }
            p.setBand(0, b);
        }
        if (s == 6144 && c >= 10) { b.placement = c == 11 ? Placement::Right : Placement::Stereo; b.enabled = true; p.setBand(0, b); }
        p.process(l.data() + s, r.data() + s, std::min(step, kLen - s));
    }
    std::vector<float> out(size_t(2 * kLen));
    for (int i = 0; i < kLen; ++i) { out[size_t(2 * i)] = l[size_t(i)]; out[size_t(2 * i + 1)] = r[size_t(i)]; }
    return out;
}
}  // namespace deq::golden
