#include <catch2/catch_test_macros.hpp>

#include "alloc_guard.h"
#include "deq_processor.h"

#include <cmath>
#include <complex>
#include <random>
#include <vector>

using namespace deq;

namespace {
std::vector<float> noise(int n, unsigned seed) {
    std::mt19937 g(seed);
    std::normal_distribution<float> d(0.f, 0.1f);
    std::vector<float> v(static_cast<size_t>(n));
    for (auto& x : v) x = d(g);
    return v;
}
double rmsDiffDb(const std::vector<float>& a, const std::vector<float>& b) {
    double e = 0, s = 0;
    for (size_t i = 0; i < a.size(); ++i) { e += (a[i] - b[i]) * double(a[i] - b[i]); s += double(a[i]) * a[i]; }
    return 10 * std::log10(e / s + 1e-300);
}

// The renders of the models before 17 were made on arm64 macOS. In a few of them two filter sections have the same Q, so
// their order follows the rounding of the platform's math library (the current model fixes the order); elsewhere such
// a render can differ while the band glides. Exact there, and a looser bound on other platforms.
#if defined(__APPLE__) && defined(__aarch64__)
constexpr bool kRenderPlatform = true;
#else
constexpr bool kRenderPlatform = false;
#endif
constexpr double kOlderModelElsewhereDb = -30.0;
// a dynamic band at rest sounds as the band without dynamics: bit for bit with the Apple toolchain, within -140 dB elsewhere
bool restsExactly(const std::vector<float>& a, const std::vector<float>& b) {
#if defined(__APPLE__)
    return a == b;
#else
    return rmsDiffDb(a, b) < -140;
#endif
}
}  // namespace

TEST_CASE("no bands: output equals input", "[processor]") {
    Processor p; p.prepare(48000);
    auto l = noise(4096, 1), r = noise(4096, 2), l0 = l, r0 = r;
    p.process(l.data(), r.data(), 4096);
    CHECK(l == l0);
    CHECK(r == r0);
}

TEST_CASE("0 dB bands and M/S at neutral settings are transparent", "[processor]") {
    Processor p; p.prepare(48000);
    BandParams b; b.used = true; b.shape = Shape::Bell; b.gain = 0; b.placement = Placement::Mid;
    p.setBand(0, b);
    b.placement = Placement::Side; b.shape = Shape::HighShelf; p.setBand(1, b);
    auto l = noise(8192, 3), r = noise(8192, 4), l0 = l, r0 = r;
    p.process(l.data(), r.data(), 8192);
    CHECK(rmsDiffDb(l0, l) < -120);
    CHECK(rmsDiffDb(r0, r) < -120);
}

TEST_CASE("Left placement leaves the right channel untouched", "[processor]") {
    Processor p; p.prepare(48000);
    BandParams b; b.used = true; b.shape = Shape::Bell; b.gain = 9; b.placement = Placement::Left;
    p.setBand(3, b);
    auto l = noise(4096, 5), r = noise(4096, 6), r0 = r;
    p.process(l.data(), r.data(), 4096);
    CHECK(r == r0);
}

TEST_CASE("gain ramp follows the 32-sample tick rule", "[processor]") {
    // 0 -> 12 dB: ramp length 20 + 130*(1-12/18)^2 ms = 34.44 ms = 1653 samples at 48 kHz, first step after 32 samples
    CHECK(std::abs(rampMs(12) - 34.4444) < 1e-3);
    CHECK(rampMs(0) == 150.0);
    CHECK(rampMs(18) == 20.0);
    CHECK(rampMs(40) == 20.0);
    Processor p; p.prepare(48000);
    BandParams b; b.used = true; b.shape = Shape::Bell; b.freq = 12000; b.gain = 0;
    p.setBand(0, b);
    std::vector<float> l(4096), r(4096);
    for (size_t i = 0; i < l.size(); ++i) l[i] = r[i] = float(0.1 * std::sin(0.5 * 3.14159265358979 * double(i) + 0.3));
    auto in = l;
    b.gain = 12; p.setBand(0, b);
    p.process(l.data(), r.data(), 4096);
    auto gainAt = [&](int n) {  // tone at fs/4: amplitude from two neighbouring samples
        return 20 * std::log10(std::hypot(double(l[size_t(n)]), double(l[size_t(n + 1)])) / std::hypot(double(in[size_t(n)]), double(in[size_t(n + 1)])));
    };
    CHECK(std::abs(gainAt(10)) < 1e-6);                        // first tick: old value
    CHECK(std::abs(gainAt(32 + 20) - 12 * 32 / 1653.0) < 0.02);  // one step after 32 samples (plus filter transient)
    CHECK(std::abs(gainAt(1700) - 12) < 1e-3);                 // done after ~1653 samples
}

TEST_CASE("auto gain: measured reference values and placement rule", "[processor][autogain]") {
    Processor p; p.prepare(48000);
    BandParams b; b.used = true; b.shape = Shape::Bell; b.freq = 1000; b.gain = 12; b.q = 1;
    p.setBand(0, b); p.setAutoGain(true);
    std::vector<float> l(256, 0.f), r(256, 0.f);
    p.process(l.data(), r.data(), 256);
    CHECK(std::abs(p.autoGainTargetDb() - (-4.1979)) < 2e-3);
    b.placement = Placement::Left; p.setBand(0, b);
    p.process(l.data(), r.data(), 256);
    CHECK(std::abs(p.autoGainTargetDb() - (-2.0990)) < 2e-3);   // half of the stereo value
    b.placement = Placement::Stereo; b.shape = Shape::LowCut; b.freq = 100; b.gain = 0; p.setBand(0, b);
    p.process(l.data(), r.data(), 256);
    CHECK(std::abs(p.autoGainTargetDb() - 0.9953) < 2e-3);
    p.setGainScale(50); b.shape = Shape::Bell; b.freq = 1000; b.gain = 12; p.setBand(0, b);
    p.process(l.data(), r.data(), 256);
    CHECK(std::abs(p.autoGainTargetDb() - (-1.8424)) < 2e-3);   // = bell +6 dB at 100 %
}

TEST_CASE("output level ramps linearly in amplitude over 150 ms", "[processor]") {
    Processor p; p.prepare(48000);
    const int n = 9600;
    std::vector<float> l(size_t(n), 0.5f), r(size_t(n), 0.5f);
    std::vector<float> w(64, 0.f), w2(64, 0.f);
    p.process(w.data(), w2.data(), 64);   // already playing: the level moves (before the first sound it is simply set, see below)
    p.setOutputGain(-6.0206);
    p.process(l.data(), r.data(), n);
    CHECK(std::abs(l[0] - 0.5f * (1 - 0.5f / 7200)) < 1e-6);
    CHECK(std::abs(l[3599] - 0.375f) < 1e-5);    // half way
    CHECK(std::abs(l[7199] - 0.25f) < 1e-5);     // done after 7200 samples
    CHECK(std::abs(l[9000] - 0.25f) < 1e-6);
}

TEST_CASE("levels set before the first sound apply from the first sample", "[processor]") {
    // a project just loaded: prepare, then the saved levels, then sound; no glide from the defaults
    BandParams b; b.used = true; b.shape = Shape::Bell; b.freq = 1000; b.gain = 6;
    auto run = [&](bool warm) {
        Processor p; p.prepare(48000);
        auto set = [&] { p.setBand(0, b); p.setOutputGain(-12.0); p.setGainScale(50.0); };
        if (warm) { std::vector<float> z(64, 0.f), z2(64, 0.f); set(); p.process(z.data(), z2.data(), 64); p.prepare(48000); }
        auto l = noise(24000, 5), r = noise(24000, 6);
        set(); p.process(l.data(), r.data(), 24000);
        return l;
    };
    const auto cold = run(false), known = run(true);
    double d = 0; for (size_t i = 0; i < cold.size(); ++i) d = std::max(d, double(std::abs(cold[i] - known[i])));
    CHECK(d == 0.0);
}

TEST_CASE("process does not allocate", "[processor][realtime]") {
    Processor p; p.prepare(48000);
    p.setAutoGain(true);
    for (int i = 0; i < kMaxBands; ++i) {
        BandParams b; b.used = true; b.shape = Shape(i % 8); b.slope = Slope(i % 10); b.freq = 50.0 * (i + 1); b.gain = 3; b.q = 1.5;
        b.placement = Placement(i % 5);
        b.dyn.enabled = (i % 3) != 0; b.dyn.range = (i % 2) ? -12 : 9; b.dyn.threshold = -40; b.dyn.manual = (i % 4) == 1;
        p.setBand(i, b);
    }
    auto l = noise(1024, 7), r = noise(1024, 8);
    allocguard::violations = 0;
    {
        allocguard::ScopedForbid guard;
        for (int k = 0; k < 8; ++k) {
            for (int i = 0; i < kMaxBands; ++i) {
                BandParams b = p.band(i); b.gain = -b.gain; b.freq *= (k % 2 ? 20.0 : 0.05); p.setBand(i, b);
            }
            p.setGainScale(k % 2 ? 150 : 80); p.setOutputGain(k % 2 ? -3 : 2);
            p.process(l.data(), r.data(), 128);
        }
    }
    CHECK(allocguard::violations == 0);
}

TEST_CASE("dynamics: the state-variable path continues the static filter without a click", "[processor][dynamics]") {
    // a band with dynamics on but no range sounds like the same band without dynamics, also when dynamics are toggled
    BandParams b; b.used = true; b.shape = Shape::Bell; b.freq = 700; b.gain = -6; b.q = 2;
    auto l0 = noise(48000, 21), r0 = noise(48000, 22);
    auto run = [&](bool toggle) {
        Processor p; p.prepare(48000);
        BandParams c = b; p.setBand(0, c);
        std::vector<float> l = l0, r = r0;
        for (int pos = 0; pos < 48000; pos += 512) {
            if (toggle) { c.dyn.enabled = ((pos / 512) % 3) == 1; c.dyn.range = 0; c.dyn.threshold = -60; p.setBand(0, c); }
            p.process(l.data() + pos, r.data() + pos, std::min(512, 48000 - pos));
        }
        return l;
    };
    const auto ref = run(false), tog = run(true);
    CHECK(rmsDiffDb(ref, tog) < -120.0);
}

TEST_CASE("dynamics: a dynamic bell follows its gain and settles at the static curve", "[processor][dynamics]") {
    // steady tone above the threshold: the band settles at gain + range limited by the knee (1:1 above threshold)
    Processor p; p.prepare(48000);
    BandParams b; b.used = true; b.shape = Shape::Bell; b.freq = 1000; b.gain = 0; b.q = 1;
    b.dyn.enabled = true; b.dyn.range = -24; b.dyn.threshold = -30;
    p.setBand(0, b);
    const int n = 96000;
    std::vector<float> l(n), r(n);
    for (int i = 0; i < n; ++i) l[i] = r[i] = float(std::pow(10.0, -10.0 / 20) * std::sin(2 * 3.14159265358979 * 1000 * i / 48000.0));
    p.process(l.data(), r.data(), n);
    double a = 0;
    for (int i = n - 4800; i < n; ++i) a = std::max(a, double(std::abs(l[i])));
    const double grDb = 20 * std::log10(a / std::pow(10.0, -10.0 / 20));
    CHECK(std::abs(grDb - (-20.0)) < 0.2);   // level -10 dB peak, 20 dB above the threshold, range not reached
}

TEST_CASE("dynamics: Auto threshold settles at the measured steady-tone values", "[processor][dynamics]") {
    // reference: steady 1 kHz tone, range -24: -60 dB -> -6.1 dB of gain change, -50 dB -> -14.0 dB (threshold -64 dB)
    for (auto [lvl, want] : {std::pair{-60.0, -6.10}, std::pair{-50.0, -14.02}}) {
        Processor p; p.prepare(48000);
        BandParams b; b.used = true; b.shape = Shape::Bell; b.freq = 1000; b.gain = 0; b.q = 1;
        b.dyn.enabled = true; b.dyn.range = -24; b.dyn.autoThreshold = true;
        p.setBand(0, b);
        const int n = 96000;
        std::vector<float> l(n), r(n);
        for (int i = 0; i < n; ++i) l[i] = r[i] = float(std::pow(10.0, lvl / 20) * std::sin(2 * 3.14159265358979 * 1000 * i / 48000.0));
        p.process(l.data(), r.data(), n);
        double a = 0;
        for (int i = n - 4800; i < n; ++i) a = std::max(a, double(std::abs(l[i])));
        CHECK(std::abs(20 * std::log10(a / std::pow(10.0, lvl / 20)) - want) < 0.15);
    }
}

TEST_CASE("dynamics: the gain shown moves evenly for any block size and does not touch the sound", "[processor][dynamics]") {
    // drum-like bursts, 60 pictures a second. Shown block by block, the gain jumped once per block.
    const int n = 96000, len = 3360;
    auto run = [&](int block, DynTrace* tr, uint32_t start, std::vector<float>& l) {
        Processor p; p.prepare(48000);
        BandParams b; b.used = true; b.shape = Shape::Bell; b.freq = 1000; b.q = 1;
        b.dyn.enabled = true; b.dyn.range = -24; b.dyn.threshold = -30;
        p.setBand(3, b);
        l.resize(n); auto r = l;
        for (int i = 0; i < n; ++i) l[i] = r[i] = float(0.5 * std::exp(-double(i % 12000) / 1500) * std::sin(2 * 3.14159265358979 * 1000 * i / 48000.0));
        for (int pos = 0; pos < n; pos += block) {
            p.setDynTrace(tr, start + uint32_t(pos));
            p.process(l.data() + pos, r.data() + pos, std::min(block, n - pos));
        }
    };
    std::vector<float> plain, noted;
    run(2048, nullptr, 0, plain);
    std::vector<double> first;
    for (int block : {32, 100, 512, 2048, 8192}) {
        CAPTURE(block);
        DynTrace tr(kMaxBands);
        const uint32_t start = uint32_t(0) - 48000u;   // the sample count wraps in the middle
        run(block, &tr, start, noted);
        if (block == 2048) CHECK(noted == plain);
        std::vector<double> g;
        for (int end = n - 48000; end <= n; end += 800) g.push_back(tr.shown(3, start + uint32_t(end), len));
        double lo = 0, hi = -99, turn = 0;
        for (size_t i = 0; i < g.size(); ++i) {
            lo = std::min(lo, g[i]); hi = std::max(hi, g[i]);
            if (i > 1) turn = std::max(turn, std::abs(g[i] - 2 * g[i - 1] + g[i - 2]));   // a jerk: the change of the step
        }
        CHECK(hi - lo > 4.0);          // it does move
        CHECK(turn < 0.4 * (hi - lo));   // even a sudden drop over the whole way is spread over four pictures or more
        if (first.empty()) first = g;
        for (size_t i = 0; i < g.size(); ++i) CHECK(std::abs(g[i] - first[i]) < 0.35);
        CHECK(tr.shown(0, start + uint32_t(n), len) == 0.0f);
    }
}

#include "golden_render.h"
#include <fstream>

TEST_CASE("the whole processor still sounds the same as the golden renders", "[processor]") {
  for (int t = 1; t <= 4; ++t) {  // 4: model 11 (timing set 3, measured resonant low cuts)
    std::ifstream in(std::string(DEQ_GOLDEN_DIR) + (t == 1 ? "/processor_render.f32" : t == 2 ? "/processor_render_t2.f32" : t == 3 ? "/processor_render_t3.f32" : "/processor_render_m11.f32"), std::ios::binary);
    REQUIRE(in.good());
    for (int c = 0; c < deq::golden::kConfigs; ++c) {
        const auto v = deq::golden::render(c, t < 4 ? t : 3, t < 4);
        std::vector<float> g(v.size());
        in.read(reinterpret_cast<char*>(g.data()), std::streamsize(g.size() * sizeof(float)));
        REQUIRE(in.good());
        double e = 0, s = 0;
        for (size_t i = 0; i < v.size(); ++i) { e += (double(v[i]) - g[i]) * (double(v[i]) - g[i]); s += double(g[i]) * g[i]; }
        const double db = 10 * std::log10(e / s + 1e-60);
        INFO("timing set " << t << ", configuration " << c << ": " << db << " dB");
        CHECK(db < -120.0);
    }
  }
}

TEST_CASE("with no active band only the output level acts, exactly", "[processor]") {
    deq::Processor p; p.prepare(48000); p.reset();
    p.setOutputGain(-6.0);
    std::vector<float> l(4096), r(4096), l0, r0;
    for (int i = 0; i < 4096; ++i) { l[size_t(i)] = float(0.3 * std::sin(0.01 * i)); r[size_t(i)] = float(0.2 * std::cos(0.013 * i)); }
    l0 = l; r0 = r;
    // first blocks: the level settles (ramp from the default); then compare a settled block
    for (int k = 0; k < 40; ++k) { auto a = l0, b = r0; p.process(a.data(), b.data(), 4096); }
    auto a = l0, b = r0; p.process(a.data(), b.data(), 4096);
    const double og = std::pow(10.0, -6.0 / 20.0);
    for (int i = 0; i < 4096; ++i) {
        REQUIRE(a[size_t(i)] == float(double(l0[size_t(i)]) * og));
        REQUIRE(b[size_t(i)] == float(double(r0[size_t(i)]) * og));
    }
    // a disabled band changes nothing either
    deq::BandParams bp; bp.used = true; bp.enabled = false; bp.shape = deq::Shape::Bell; bp.freq = 1000; bp.gain = 6; bp.q = 1;
    p.setBand(0, bp);
    auto c = l0, d = r0; p.process(c.data(), d.data(), 4096);
    CHECK(c == a); CHECK(d == b);
}

#include "alloc_guard.h"
TEST_CASE("dynamic bands (all timing sets) process without allocating; the peak level is steady on a tone", "[processor][realtime]") {
    for (int t = 1; t <= 4; ++t) {
        deq::Processor p; p.prepare(48000); p.reset();
        for (int k = 0; k < 3; ++k) {
            deq::BandParams b; b.used = true; b.enabled = true; b.shape = deq::Shape::Bell; b.freq = 60.0 * (k + 1) * (k + 1); b.gain = 0; b.q = 1;
            b.dyn.enabled = true; b.dyn.range = -24; b.dyn.threshold = -40; b.dyn.autoThreshold = k == 2; b.dyn.timingSet = t;
            p.setBand(k, b);
        }
        std::vector<float> l(512), r(512);
        allocguard::violations = 0;
        double lo = 1e9, hi = -1e9;
        for (int blk = 0; blk < 400; ++blk) {
            for (int i = 0; i < 512; ++i) l[size_t(i)] = r[size_t(i)] = float(0.3 * std::sin(2 * 3.141592653589793 * 60.0 * (blk * 512 + i) / 48000.0));
            { allocguard::ScopedForbid guard; p.process(l.data(), r.data(), 512); }
            if (blk > 300) { lo = std::min(lo, p.bandDynDb(0)); hi = std::max(hi, p.bandDynDb(0)); }
        }
        CHECK(allocguard::violations == 0);
        INFO("timing set " << t << ": dynamic gain spread on a steady tone " << hi - lo << " dB");
        if (t == 3) CHECK(hi - lo < 1e-6);
    }
}

TEST_CASE("brickwall cuts: zero pairs change only the frequency moves; both pairings keep their sound", "[processor]") {
    // static: the two pairings give the same response
    for (int high = 0; high < 2; ++high) {
        const Design a = cut(high != 0, 700, 1, 48000, 0, false), b = cut(high != 0, 700, 1, 48000, 0, true);
        for (double f = 20; f < 23000; f *= 1.07) {
            const std::complex<double> z1 = std::polar(1.0, -2 * 3.141592653589793 * f / 48000), z2 = z1 * z1;
            std::complex<double> ha = 1, hb = 1;
            for (int i = 0; i < a.n; ++i) {
                const Biquad& p = a.sec[size_t(i)]; const Biquad& q = b.sec[size_t(i)];
                ha *= (p.b0 + p.b1 * z1 + p.b2 * z2) / (1.0 + p.a1 * z1 + p.a2 * z2);
                hb *= (q.b0 + q.b1 * z1 + q.b2 * z2) / (1.0 + q.a1 * z1 + q.a2 * z2);
            }
            CHECK(std::abs(ha - hb) <= 1e-9 * std::max(1.0, std::abs(ha)));
        }
    }
    std::ifstream in(std::string(DEQ_GOLDEN_DIR) + "/processor_brickwall.f32", std::ios::binary);
    REQUIRE(in.good());
    for (int c = 0; c < 4; ++c) {
        const auto v = deq::golden::renderBrickwall(c);
        std::vector<float> g(v.size());
        in.read(reinterpret_cast<char*>(g.data()), std::streamsize(g.size() * sizeof(float)));
        REQUIRE(in.good());
        double e = 0, s = 0;
        for (size_t i = 0; i < v.size(); ++i) { e += (double(v[i]) - g[i]) * (double(v[i]) - g[i]); s += double(g[i]) * g[i]; }
        INFO("brickwall render " << c << ": " << 10 * std::log10(e / s + 1e-60) << " dB");
        CHECK(10 * std::log10(e / s + 1e-60) < -120.0);
    }
}

TEST_CASE("band passes: models up to 11 and model 12 keep their sound", "[processor]") {
    std::ifstream in(std::string(DEQ_GOLDEN_DIR) + "/processor_bandpass.f32", std::ios::binary);
    REQUIRE(in.good());
    for (int c = 0; c < 8; ++c) {
        const auto v = deq::golden::renderBandPass(c);
        std::vector<float> g(v.size());
        in.read(reinterpret_cast<char*>(g.data()), std::streamsize(g.size() * sizeof(float)));
        REQUIRE(in.good());
        INFO("band pass render " << c << ": " << rmsDiffDb(g, v) << " dB");
        CHECK(rmsDiffDb(g, v) < (kRenderPlatform ? -120.0 : kOlderModelElsewhereDb));
    }
}

TEST_CASE("steep bells and notches: models up to 12 and model 13 keep their sound", "[processor]") {
    std::ifstream in(std::string(DEQ_GOLDEN_DIR) + "/processor_steep.f32", std::ios::binary);
    REQUIRE(in.good());
    for (int c = 0; c < 2 * deq::golden::kSteepConfigs; ++c) {
        const auto v = deq::golden::renderSteep(c);
        std::vector<float> g(v.size());
        in.read(reinterpret_cast<char*>(g.data()), std::streamsize(g.size() * sizeof(float)));
        REQUIRE(in.good());
        INFO("steep render " << c);
        CHECK(rmsDiffDb(g, v) < -120.0);
    }
}

TEST_CASE("bands near and above half the sample rate: models up to 14 and model 15 keep their sound", "[processor]") {
    std::ifstream in(std::string(DEQ_GOLDEN_DIR) + "/processor_edge.f32", std::ios::binary);
    REQUIRE(in.good());
    for (int c = 0; c < 2 * deq::golden::kEdgeConfigs; ++c) {
        const auto v = deq::golden::renderEdge(c);
        std::vector<float> g(v.size());
        in.read(reinterpret_cast<char*>(g.data()), std::streamsize(g.size() * sizeof(float)));
        REQUIRE(in.good());
        INFO("edge render " << c << ": " << rmsDiffDb(g, v) << " dB");
        CHECK(rmsDiffDb(g, v) < (kRenderPlatform ? -120.0 : kOlderModelElsewhereDb));
    }
}

TEST_CASE("dynamics of model 16 keep their sound; block sizes do not change it", "[processor]") {
    std::ifstream in(std::string(DEQ_GOLDEN_DIR) + "/processor_dyn16.f32", std::ios::binary);
    REQUIRE(in.good());
    for (int c = 0; c < deq::golden::kDynConfigs; ++c) {
        const auto v = deq::golden::renderDyn(c);
        std::vector<float> g(v.size());
        in.read(reinterpret_cast<char*>(g.data()), std::streamsize(g.size() * sizeof(float)));
        REQUIRE(in.good());
        INFO("dynamics render " << c);
        CHECK(rmsDiffDb(g, v) < -120.0);
    }
    // the same band in odd blocks
    auto run = [](int step) {
        deq::Processor p; p.prepare(48000); p.reset();
        deq::BandParams b; b.used = true; b.shape = deq::Shape::Bell; b.freq = 400; b.q = 1; b.dyn.enabled = true; b.dyn.range = -12; b.dyn.autoThreshold = true;
        p.setBand(0, b);
        auto l = deq::golden::signal(0), r = deq::golden::signal(1);
        for (int s = 0, n = int(l.size()); s < n; s += step) p.process(l.data() + s, r.data() + s, std::min(step, n - s));
        return l;
    };
    const auto a = run(128);
    CHECK(rmsDiffDb(a, run(37)) < -100.0);
    CHECK(rmsDiffDb(a, run(1)) < -100.0);
}

TEST_CASE("moves and switches of model 17 keep their sound, without bursts", "[processor]") {
    std::ifstream in(std::string(DEQ_GOLDEN_DIR) + "/processor_move17.f32", std::ios::binary);
    REQUIRE(in.good());
    for (int c = 0; c < deq::golden::kMoveConfigs; ++c) {
        const auto v = deq::golden::renderMove(c);
        std::vector<float> g(v.size());
        in.read(reinterpret_cast<char*>(g.data()), std::streamsize(g.size() * sizeof(float)));
        REQUIRE(in.good());
        INFO("move render " << c);
        CHECK(rmsDiffDb(g, v) < -120.0);
        float pk = 0, pi = 0;
        const auto l = deq::golden::signal(0), r = deq::golden::signal(1);
        for (float x : v) pk = std::max(pk, std::abs(x));
        for (float x : l) pi = std::max(pi, std::abs(x));
        for (float x : r) pi = std::max(pi, std::abs(x));
        CHECK(pk < 4 * pi);
        // the blocks of the host matter only where the filter memory starts again at a Q threshold
        if (c >= 6 || c < 2) CHECK(rmsDiffDb(v, deq::golden::renderMove(c, 32)) < -120.0);
    }
}

TEST_CASE("every shape and slope up to 30 kHz at 44.1 and 48 kHz: finite and stable", "[design]") {
    uint32_t seed = 11; auto rnd = [&] { seed = seed * 1664525u + 1013904223u; return double(seed >> 8) / double(1u << 24); };
    const Shape sh[] = {Shape::Bell, Shape::LowShelf, Shape::HighShelf, Shape::LowCut, Shape::HighCut, Shape::Notch, Shape::BandPass, Shape::TiltShelf};
    const Slope sl[] = {Slope::s6, Slope::s12, Slope::s18, Slope::s24, Slope::s30, Slope::s36, Slope::s48, Slope::s72, Slope::s96, Slope::Brickwall};
    for (int i = 0; i < 80000; ++i) {
        const double fs = i % 2 ? 44100 : 48000;
        BandSettings b; b.shape = sh[(i / 2) % 8]; b.slope = sl[(i / 16) % 10];
        b.freq = 8000 * std::pow(3.75, rnd()); b.q = 0.025 * std::pow(1600.0, rnd()); b.gain = -30 + 60 * rnd();
        const Design d = design(b, fs);
        INFO("shape " << int(b.shape) << " slope " << int(b.slope) << " f0 " << b.freq << " g " << b.gain << " Q " << b.q << " fs " << fs);
        bool ok = true;
        for (int k = 0; k < d.n; ++k) {
            const Biquad& q = d.sec[size_t(k)];
            ok = ok && std::isfinite(q.b0 + q.b1 + q.b2) && std::abs(q.a2) < 1 && std::abs(q.a1) < 1 + q.a2;
        }
        if (!ok) CHECK(ok);
    }
    CHECK(true);
}

TEST_CASE("steep bells and notches over the whole range: finite, stable, centre gain, fixed section count", "[design]") {
    uint32_t seed = 7; auto rnd = [&] { seed = seed * 1664525u + 1013904223u; return double(seed >> 8) / double(1u << 24); };
    const Slope sl[] = {Slope::s18, Slope::s24, Slope::s30, Slope::s36, Slope::s48, Slope::s72, Slope::s96, Slope::Brickwall};
    for (int i = 0; i < 20000; ++i) {
        const double fs = i % 3 == 0 ? 44100 : i % 3 == 1 ? 48000 : 96000;
        BandSettings b; b.shape = i % 5 == 0 ? Shape::BandPass : i % 2 ? Shape::Bell : Shape::Notch; b.slope = b.shape == Shape::BandPass && i % 10 == 0 ? Slope::s6 : sl[i % 8];
        b.freq = std::min(10 * std::pow(3000.0, rnd()), 0.62 * fs); b.q = 0.025 * std::pow(1600.0, rnd()); b.gain = -30 + 60 * rnd();
        const Design d = design(b, fs);
        INFO("shape " << int(b.shape) << " slope " << int(b.slope) << " f0 " << b.freq << " g " << b.gain << " Q " << b.q << " fs " << fs);
        bool ok = true;
        for (int k = 0; k < d.n; ++k) {
            const Biquad& q = d.sec[size_t(k)];
            ok = ok && std::isfinite(q.b0 + q.b1 + q.b2) && std::abs(q.a2) < 1 && std::abs(q.a1) < 1 + q.a2;
        }
        CHECK(ok);
        if (b.shape != Shape::Bell) continue;
        b.gain = 0; CHECK(design(b, fs).n == d.n);
        b.gain = 8; b.freq = std::min(b.freq, 0.03 * fs); b.q = std::clamp(b.q, 0.5, 10.0);  // higher up the centre falls a little short (measured)
        double re, im; response(design(b, fs), b.freq, fs, re, im);
        CHECK(std::abs(10 * std::log10(re * re + im * im) - 8) < 0.1);
    }
}

TEST_CASE("steep band passes follow the Butterworth band pass, also narrow and low", "[design]") {
    for (double fs : {44100.0, 48000.0, 96000.0})
        for (Slope sl : {Slope::s24, Slope::s36, Slope::s48, Slope::s72, Slope::s96, Slope::Brickwall})
            for (double f0 : {60.0, 200.0, 1000.0})
                for (double q : {0.7, 1.0, 9.0, 40.0}) {
                    const int M = sl == Slope::Brickwall ? 8 : slopeOrder(sl) / 2;
                    const Design d = design(BandSettings{Shape::BandPass, sl, f0, 0, q}, fs);
                    for (double o : {-1.0, -0.6, -0.3, 0.0, 0.3, 0.6, 1.0}) {
                        const double f = f0 * std::exp2(o / std::max(q, 1.0)), u = f / f0;
                        const double W = std::abs(1 - u * u) * q / std::sqrt(2.0) / u, want = -10 * std::log10(1 + std::pow(W, 2 * M));
                        double re, im; response(d, f, fs, re, im);
                        INFO("fs " << fs << " slope " << int(sl) << " f0 " << f0 << " Q " << q << " at " << f);
                        CHECK(std::abs(20 * std::log10(std::hypot(re, im)) - want) < 0.08);  // the digital skirts differ a little from the analog ones
                    }
                }
}

namespace {
double soloDb(const BandParams& b, double f, double level = 0) {  // level of a tone while band 0 is listened to
    Processor p; p.prepare(48000); p.setBand(0, b); p.setSolo(0, level);
    const int n = 96000;
    std::vector<float> l(size_t(n), 0.f), r;
    for (int i = 0; i < n; ++i) l[size_t(i)] = float(0.1 * std::sin(2 * 3.141592653589793 * f * i / 48000));
    r = l;
    for (int s = 0; s < n; s += 480) p.process(l.data() + s, r.data() + s, 480);
    double c = 0, q = 0;
    for (int i = n / 2; i < n; ++i) { c += l[size_t(i)] * std::cos(2 * 3.141592653589793 * f * i / 48000); q += l[size_t(i)] * std::sin(2 * 3.141592653589793 * f * i / 48000); }
    return 20 * std::log10(std::hypot(c, q) / (n / 4) / 0.1);
}
}  // namespace

TEST_CASE("listening passes the region of the band (measured levels)", "[processor][solo]") {
    BandParams b; b.used = true; b.freq = 1000; b.q = 1; b.gain = 6;
    CHECK(std::abs(soloDb(b, 1000) - 5.98) < 0.02);
    CHECK(std::abs(soloDb(b, 500) + 4.47) < 0.02);
    CHECK(std::abs(soloDb(b, 4000) + 17.85) < 0.02);
    CHECK(std::abs(soloDb(b, 1000, -10) + 4.02) < 0.02);
    b.gain = -12;
    CHECK(std::abs(soloDb(b, 1000) + 0.02) < 0.02);
    b.enabled = false;
    CHECK(std::abs(soloDb(b, 2000) + 10.53) < 0.02);
    b.enabled = true; b.shape = Shape::LowShelf;
    CHECK(std::abs(soloDb(b, 2000) + 4.38) < 0.02);
    b.slope = Slope::s96;
    CHECK(std::abs(soloDb(b, 1250) + 18.80) < 0.02);
    b.slope = Slope::s12; b.shape = Shape::LowCut; b.q = 3;
    CHECK(std::abs(soloDb(b, 2000) + 12.30) < 0.02);
    b.shape = Shape::HighCut;
    CHECK(std::abs(soloDb(b, 500) + 12.30) < 0.02);
    b.shape = Shape::Notch; b.q = 1; b.slope = Slope::s24;
    CHECK(std::abs(soloDb(b, 500) + 14.97) < 0.02);
    b.shape = Shape::BandPass; b.slope = Slope::s24;
    CHECK(std::abs(soloDb(b, 2000) + 3.56) < 0.02);
}

TEST_CASE("listening: placement, clean return, no allocation, bounded while the frequency is dragged", "[processor][solo][realtime]") {
    BandParams b; b.used = true; b.freq = 500; b.q = 4; b.gain = 6;
    for (Placement pl : {Placement::Left, Placement::Mid, Placement::Side}) {
        Processor p; p.prepare(48000); b.placement = pl; p.setBand(0, b); p.setSolo(0, 0);
        auto l = noise(48000, 7), r = noise(48000, 8);
        p.process(l.data(), r.data(), 48000);
        bool ok = true;
        for (size_t i = 4800; i < l.size(); ++i)
            ok = ok && (pl == Placement::Left ? r[i] == 0.f : pl == Placement::Mid ? l[i] == r[i] : l[i] == -r[i]);
        CHECK(ok);
    }
    b.placement = Placement::Stereo;
    // the equalizer runs on behind the listening: after it the output is again exactly the one without it
    Processor p, q; p.prepare(48000); q.prepare(48000); p.setBand(0, b); q.setBand(0, b);
    auto l = noise(48000, 9), r = noise(48000, 10), l1 = l, r1 = r;
    allocguard::violations = 0;
    float peak = 0;
    for (int s = 0; s < 48000; s += 64) {
        const int k = s / 64;
        if (k == 100) p.setSolo(0, 3);
        if (k == 400) p.setSolo(-1, 3);
        if (k > 120 && k < 380) { b.freq = 500 * std::exp2(std::sin(k * 0.2) * 5); p.setBand(0, b); q.setBand(0, b); }
        { allocguard::ScopedForbid guard; p.process(l.data() + s, r.data() + s, 64); }
        q.process(l1.data() + s, r1.data() + s, 64);
        for (int i = 0; i < 64; ++i) peak = std::max(peak, std::abs(l[size_t(s + i)]));
    }
    CHECK(allocguard::violations == 0);
    CHECK(peak < 2.0f);
    CHECK(std::equal(l.begin(), l.begin() + 6400, l1.begin()));
    CHECK(std::equal(l.begin() + 30000, l.end(), l1.begin() + 30000));
    CHECK(std::equal(r.begin() + 30000, r.end(), r1.begin() + 30000));
}

TEST_CASE("gain times gain scale stays within 30 dB; models up to 13 do not have the limit", "[processor]") {
    const double fs = 48000;
    auto tone = [&](double gain, double scale, bool open, bool autoGain) {
        Processor p; p.prepare(fs); p.setGainScale(scale); p.setAutoGain(autoGain);
        BandParams b; b.used = true; b.shape = Shape::Bell; b.freq = 1000; b.gain = gain; b.q = 1; b.openGain = open; p.setBand(0, b); p.reset();
        std::vector<float> l(48000), r;
        for (size_t i = 0; i < l.size(); ++i) l[i] = float(0.1 * std::sin(2 * 3.14159265358979323846 * 1000 * double(i) / fs));
        r = l;
        for (size_t i = 0; i < l.size(); i += 480) p.process(l.data() + i, r.data() + i, 480);
        double e = 0; for (size_t i = 24000; i < l.size(); ++i) e += double(l[i]) * l[i];
        return 20 * std::log10(std::sqrt(e / 24000) / (0.1 / std::sqrt(2.0)));
    };
    CHECK(std::abs(tone(-20, 200, false, false) + 30) < 0.01);
    CHECK(std::abs(tone(-20, 200, true, false) + 40) < 0.05);
    CHECK(std::abs(tone(20, 200, false, false) - 30) < 0.01);
    CHECK(std::abs(tone(-20, 200, false, true) - tone(-30, 100, false, true)) < 1e-6);
    CHECK(std::abs(tone(-20, 50, false, false) + 10) < 0.01);
}

TEST_CASE("side chain: off keeps the sound, silence holds the dynamics, the louder channel at any frequency drives them", "[processor][sidechain][realtime]") {
    BandParams b; b.used = true; b.freq = 1000; b.q = 2; b.gain = 3;
    b.dyn.enabled = true; b.dyn.range = -12; b.dyn.threshold = -40;
    const int n = 48000;
    auto run = [&](const BandParams& bp, const float* sl, const float* sr, std::vector<float>& l, std::vector<float>& r) {
        Processor p; p.prepare(48000); p.setBand(0, bp);
        allocguard::violations = 0;
        for (int s = 0; s < n; s += 128) {
            allocguard::ScopedForbid guard;
            p.setSidechain(sl ? sl + s : nullptr, sr ? sr + s : nullptr);
            p.process(l.data() + s, r.data() + s, 128);
        }
        CHECK(allocguard::violations == 0);
    };
    const auto x0 = noise(n, 21), x1 = noise(n, 22);
    std::vector<float> loud(n), quiet(n, 0.0f);
    for (int i = 0; i < n; ++i) loud[size_t(i)] = 0.5f * float(std::sin(2 * 3.14159265358979 * 60.0 * i / 48000.0));  // far below the band
    // switch off: a connected side chain changes nothing
    { auto l = x0, r = x1, l1 = x0, r1 = x1; run(b, loud.data(), loud.data(), l, r); run(b, nullptr, nullptr, l1, r1); CHECK(l == l1); CHECK(r == r1); }
    BandParams st = b; st.dyn.enabled = false;
    std::vector<float> sl0 = x0, sr0 = x1; run(st, nullptr, nullptr, sl0, sr0);   // the band without dynamics
    for (bool autoThr : {false, true}) {
        BandParams e = b; e.dyn.external = true; e.dyn.autoThreshold = autoThr;
        // silence on the side chain, or no side chain at all: the band rests at its static gain
        { auto l = x0, r = x1; run(e, quiet.data(), quiet.data(), l, r); INFO("quiet side chain: " << rmsDiffDb(sl0, l) << " / " << rmsDiffDb(sr0, r) << " dB"); CHECK(restsExactly(sl0, l)); CHECK(restsExactly(sr0, r)); }
        { auto l = x0, r = x1; run(e, nullptr, nullptr, l, r); INFO("no side chain: " << rmsDiffDb(sl0, l) << " / " << rmsDiffDb(sr0, r) << " dB"); CHECK(restsExactly(sl0, l)); CHECK(restsExactly(sr0, r)); }
        // a loud 60 Hz tone on one channel of the side chain (no band filter): the band is pulled down
        auto l = x0, r = x1; run(e, quiet.data(), loud.data(), l, r);
        double el = 0, e0 = 0;
        for (int i = n / 2; i < n; ++i) { el += double(l[size_t(i)]) * l[size_t(i)]; e0 += double(sl0[size_t(i)]) * sl0[size_t(i)]; }
        CHECK(el < 0.95 * e0);
        // a mono side chain is the same as the same signal on both channels
        auto lm = x0, rm = x1; run(e, loud.data(), nullptr, lm, rm);
        auto ls = x0, rs = x1; run(e, loud.data(), loud.data(), ls, rs);
        CHECK(lm == ls);
    }
}

TEST_CASE("dynamics: a node that falls exactly on 0 dB sounds as its neighbours (whole-dB gains)", "[processor]") {
    auto run = [](double gain) {
        deq::Processor p; p.prepare(48000); p.reset();
        deq::BandParams b; b.used = true; b.shape = deq::Shape::LowShelf; b.freq = 120; b.q = 0.7; b.gain = gain;
        b.dyn.enabled = true; b.dyn.range = -4; b.dyn.threshold = -30;
        p.setBand(0, b);
        const int n = 48000;
        std::vector<float> l(static_cast<size_t>(n)), r(static_cast<size_t>(n));
        for (int i = 0; i < n; ++i) {   // a low tone whose level swings through the threshold
            const double t = i / 48000.0, a = std::pow(10.0, (-25 + 15 * std::sin(2 * M_PI * 2 * t)) / 20);
            l[size_t(i)] = r[size_t(i)] = float(a * std::sin(2 * M_PI * 100 * t));
        }
        for (int s = 0; s < n; s += 128) p.process(l.data() + s, r.data() + s, std::min(128, n - s));
        return l;
    };
    for (double g : {2.0, 3.0, -2.0}) {
        INFO("gain " << g);
        CHECK(rmsDiffDb(run(g + 0.001 * (g > 0 ? 1 : -1)), run(g)) < -60.0);
    }
}

TEST_CASE("dynamics: with a mid or side band in the plugin a stereo band's detector hears mid and side", "[processor]") {
    const int n = 48000;
    std::vector<float> x(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        const double t = i / 48000.0;
        x[size_t(i)] = float(std::pow(10.0, (-25 + 15 * std::sin(2 * M_PI * 2 * t)) / 20) * std::sin(2 * M_PI * 250 * t));
    }
    // left = a * x, right = c * x; returns the left output
    auto run = [&](bool midBand, float a, float c) {
        deq::Processor p; p.prepare(48000); p.reset();
        deq::BandParams b; b.used = true; b.shape = deq::Shape::Bell; b.freq = 250; b.q = 1; b.gain = 0;
        b.dyn.enabled = true; b.dyn.range = -12; b.dyn.threshold = -30;
        p.setBand(0, b);
        if (midBand) { deq::BandParams m; m.used = true; m.shape = deq::Shape::Bell; m.freq = 7000; m.q = 1; m.gain = 0; m.placement = deq::Placement::Mid; p.setBand(1, m); }
        std::vector<float> l(static_cast<size_t>(n)), r(static_cast<size_t>(n));
        for (int i = 0; i < n; ++i) { l[size_t(i)] = a * x[size_t(i)]; r[size_t(i)] = c * x[size_t(i)]; }
        for (int s = 0; s < n; s += 128) p.process(l.data() + s, r.data() + s, std::min(128, n - s));
        return l;
    };
    // a left-only signal: mid and side are each half of it, so the detector reads it as a signal of half the level on both sides
    std::vector<float> half = run(false, 0.5f, 0.5f);
    for (auto& v : half) v *= 2;
    CHECK(rmsDiffDb(run(true, 1, 0), half) < -100.0);
    CHECK(rmsDiffDb(run(true, 1, 0), run(false, 1, 0)) > -60.0);
}

TEST_CASE("dynamics: a band resting at exactly 0 dB starts every 256-sample block with an empty filter memory", "[processor]") {
    // the side chain drives the band, so the detector is the same in both renders; the main input differs only before the
    // block start B (a tone the band passes untouched at 0 dB, or silence). After B the outputs must be the same.
    const int n = 48000, B = 256 * 70, onset = 256 * 75;
    std::vector<float> sc(static_cast<size_t>(n)), tone(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        const double t = i / 48000.0;
        tone[size_t(i)] = float(0.01 * std::sin(2 * M_PI * 77 * t));
        sc[size_t(i)] = i < onset ? 0.0f : float(0.3 * std::sin(2 * M_PI * 77 * t));
    }
    auto run = [&](bool early, double staticGain) {
        deq::Processor p; p.prepare(48000); p.reset();
        deq::BandParams b; b.used = true; b.shape = deq::Shape::Bell; b.freq = 77; b.q = 12; b.gain = staticGain;
        b.dyn.enabled = true; b.dyn.range = -6; b.dyn.threshold = -30; b.dyn.external = true;
        p.setBand(0, b);
        std::vector<float> l = tone, r = tone;
        if (!early) for (int i = 0; i < B; ++i) l[size_t(i)] = r[size_t(i)] = 0.0f;
        for (int s = 0; s < n; s += 128) { p.setSidechain(sc.data() + s, sc.data() + s); p.process(l.data() + s, r.data() + s, 128); }
        return std::vector<float>(l.begin() + B, l.end());
    };
    CHECK(rmsDiffDb(run(true, 0.0), run(false, 0.0)) < -140.0);
    // a band away from 0 dB keeps its memory (the earlier tone still rings in it)
    CHECK(rmsDiffDb(run(true, 0.5), run(false, 0.5)) > -100.0);
}

namespace deq { extern double g_tiltTq; }
TEST_CASE("dynamics: a tilt's times move smoothly through Q 4 (measured table above Q 4)", "[processor]") {
    // tone bursts in the tilt's region; Q 3.999 and 4.001 must sound the same. Up to 0.15.3 the times jumped at Q 4
    // (equivalent bell Q 3.826 below, the Q itself above).
    const int n = 96000;
    std::vector<float> x(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        const double t = i / 48000.0;
        const int seg = i / 6000;
        const double a = seg % 3 == 0 ? 0.003 : seg % 3 == 1 ? 0.5 : 0.08;
        x[size_t(i)] = float(a * std::sin(2 * M_PI * 250 * t));
    }
    auto run = [&](double q) {
        deq::Processor p; p.prepare(48000); p.reset();
        deq::BandParams b; b.used = true; b.shape = deq::Shape::TiltShelf; b.freq = 250; b.q = q;
        b.dyn.enabled = true; b.dyn.range = 10; b.dyn.threshold = -30;
        p.setBand(0, b);
        std::vector<float> l = x, r = x;
        for (int s = 0; s < n; s += 128) p.process(l.data() + s, r.data() + s, 128);
        return l;
    };
    const double now = rmsDiffDb(run(3.999), run(4.001));
    deq::g_tiltTq = 4.001;  // the old rule above Q 4, for the same signal
    const std::vector<float> old = run(4.001);
    deq::g_tiltTq = 0;
    const double before = rmsDiffDb(run(3.999), old);
    INFO("now " << now << " dB, old rule " << before << " dB");
    CHECK(now < before - 6);
}

namespace deq { extern int g_bellCalm; }
TEST_CASE("dynamics: a steep bell section that falls to first order places its cancelling pair by the shelves' rule", "[processor]") {
    // Bell 48 dB/oct at 15294 Hz, Q 0.45: above about 13.3 dB a far section has no second order solution and keeps a pole
    // that a zero cancels. Statically its place changes nothing; between dynamic nodes it shapes the path (measured: up to
    // 0.15.4 the attack missed by 0.5 dB, now 0.02 dB).
    const int n = 128 * 560;
    std::vector<float> x(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        const int seg = i / 9000;
        const double a = seg % 2 == 0 ? 0.002 : 0.4;
        x[size_t(i)] = float(a * std::sin(2 * M_PI * 12000 * i / 48000.0));
    }
    auto run = [&](double gain, double range, double thr) {
        deq::Processor p; p.prepare(48000); p.reset();
        deq::BandParams b; b.used = true; b.shape = deq::Shape::Bell; b.slope = deq::Slope::s48; b.freq = 15294; b.q = 0.45; b.gain = gain;
        b.dyn.enabled = true; b.dyn.range = range; b.dyn.threshold = thr;
        p.setBand(0, b);
        std::vector<float> l = x, r = x;
        for (int s = 0; s < n; s += 128) p.process(l.data() + s, r.data() + s, 128);
        return l;
    };
    deq::g_bellCalm = 0;
    const std::vector<float> stillOld = run(14, 4, 20), movingOld = run(5.9, 8.8, -40);
    deq::g_bellCalm = 1;
    const double still = rmsDiffDb(run(14, 4, 20), stillOld), moving = rmsDiffDb(run(5.9, 8.8, -40), movingOld);
    INFO("resting at 14 dB: " << still << " dB, moving: " << moving << " dB");
    CHECK(still < -100);   // the place of the pair does not change a resting node
    CHECK(moving > -70);   // it does change the path between nodes
}

TEST_CASE("dynamics: bell attack between the old Q columns follows the measured columns (21.12)", "[processor]") {
    // measured on the reference: the attack bends between Q 0.23 and 0.3 (an upper limit that depends on Q only meets a fall
    // with frequency); the old coarse grid cut the bend (f 250 Q 0.26: 10.144 ms instead of 10.315)
    const struct { double f, q, ms; } m[] = {{250, 0.26, 10.315}, {160, 0.2, 10.876}, {400, 0.35, 7.868}, {20, 14, 6.777}, {40, 5.5, 5.931}};
    for (const auto& k : m) {
        INFO("f " << k.f << " Q " << k.q);
        CHECK(std::abs(deq::bellAttackMs(k.f, k.q) / k.ms - 1) < 0.003);
    }
    CHECK(deq::bellAttackMs(250, 0.26, true) < 10.2);   // a tilt keeps the grid its equivalent Q was measured with
}

TEST_CASE("dynamics: past the 30 dB limit the way back counts its nodes from the turn and keeps them at rest (23.12)", "[processor]") {
    // measured on the reference (band of the random case 208 at 10.9 dB static, manual threshold -45 dB, tone at the centre
    // as sine left and cosine right): settled gain at -25.6 dBFS is 29.979 dB when the level comes up from silence, but
    // 29.872 dB after a loud start drove the dynamic gain to the end of its range and back
    auto settled = [](bool loudFirst) {
        deq::Processor p; p.prepare(48000); p.reset();
        deq::BandParams b; b.used = true; b.shape = deq::Shape::Bell; b.slope = deq::Slope::s48; b.freq = 648.4351143124865;
        b.q = 3.9326144075308793; b.gain = 10.9; b.dyn.enabled = true; b.dyn.range = 19.618752011236097; b.dyn.threshold = -45;
        p.setBand(0, b);
        const int n = 2 * 48000;
        std::vector<float> l(static_cast<size_t>(n)), r(static_cast<size_t>(n));
        std::vector<double> a(static_cast<size_t>(n));
        for (int i = 0; i < n; ++i) {
            const double t = i / 48000.0, w = 2 * M_PI * b.freq * t;
            a[size_t(i)] = std::pow(10.0, (loudFirst && t < 0.5 ? -15.0 : -25.6) / 20);
            l[size_t(i)] = float(a[size_t(i)] * std::sin(w)); r[size_t(i)] = float(a[size_t(i)] * std::cos(w));
        }
        for (int s = 0; s < n; s += 128) p.process(l.data() + s, r.data() + s, std::min(128, n - s));
        double g = 0; int c = 0;
        for (int i = n - 4800; i < n; ++i, ++c) g += 20 * std::log10(std::hypot(l[size_t(i)], r[size_t(i)]) / a[size_t(i)]);
        return g / c;
    };
    CHECK(std::abs(settled(false) - 29.979) < 0.005);
    CHECK(std::abs(settled(true) - 29.872) < 0.005);
}

TEST_CASE("non-finite input and overflow do not leave the processor broken (1.0.1)", "[processor][robust]") {
    const int n = 48000;
    BandParams b; b.used = true; b.shape = Shape::Bell; b.freq = 1000; b.q = 2; b.gain = 6;
    BandParams d = b; d.freq = 3000; d.dyn.enabled = true; d.dyn.range = -10; d.dyn.threshold = -40; d.dyn.external = true;
    auto finite = [](const std::vector<float>& v) { for (float x : v) if (!std::isfinite(x)) return false; return true; };
    for (float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity()}) {
        Processor p; p.prepare(48000); p.setBand(0, b); p.setBand(1, d);
        auto l = noise(n, 31), r = noise(n, 32);
        std::vector<float> sc(size_t(n), 0.1f);
        for (int i = 100; i < 140; ++i) { l[size_t(i)] = bad; sc[size_t(i)] = bad; }  // a burst in the main input and the side chain
        for (int s = 0; s < n; s += 256) { p.setSidechain(sc.data() + s, sc.data() + s); p.process(l.data() + s, r.data() + s, std::min(256, n - s)); }
        CHECK(finite(l)); CHECK(finite(r));
    }
    // 24 bands of +30 dB at one frequency, gain scale 200 %, +24 dBFS: the numbers overflow; the output is silent for
    // that block and the processor works again when the input is sane
    Processor p; p.prepare(48000);
    for (int k = 0; k < kMaxBands; ++k) { BandParams e; e.used = true; e.freq = 1000; e.q = 1; e.gain = 30; p.setBand(k, e); }
    p.setGainScale(200);
    std::vector<float> l(static_cast<size_t>(n)), r(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) l[size_t(i)] = r[size_t(i)] = 15.85f * float(std::sin(2 * 3.14159265358979 * 1000.0 * i / 48000.0));
    for (int s = 0; s < n; s += 256) p.process(l.data() + s, r.data() + s, std::min(256, n - s));
    CHECK(finite(l)); CHECK(finite(r));
    for (int k = 0; k < kMaxBands; ++k) { BandParams e; e.used = true; e.freq = 1000; e.q = 1; e.gain = 3; p.setBand(k, e); }
    p.setGainScale(100);
    auto x = noise(n, 33), y = noise(n, 34);
    for (int s = 0; s < n; s += 256) p.process(x.data() + s, y.data() + s, std::min(256, n - s));
    CHECK(finite(x)); CHECK(finite(y));
    double e = 0; for (int i = n / 2; i < n; ++i) e += double(x[size_t(i)]) * x[size_t(i)];
    CHECK(e > 0);
}
