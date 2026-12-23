#include <random>
#include <catch2/catch_test_macros.hpp>

#include "alloc_guard.h"
#include "deq_design.h"

#include <cmath>
#include <complex>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace deq;

namespace {
double magDb(const Design& d, double f, double fs) {
    double re, im;
    response(d, f, fs, re, im);
    return 20 * std::log10(std::max(std::hypot(re, im), 1e-12));
}
bool stable(const Design& d) {
    for (int i = 0; i < d.n; ++i) {
        const Biquad& q = d.sec[size_t(i)];
        // both poles inside the unit circle (Jury conditions for z^2 + a1 z + a2)
        if (!(std::abs(q.a2) < 1 && std::abs(q.a1) < 1 + q.a2)) return false;
        if (!std::isfinite(q.b0) || !std::isfinite(q.b1) || !std::isfinite(q.b2)) return false;
    }
    return true;
}
}  // namespace

TEST_CASE("design matches the golden response vectors", "[design]") {
    std::ifstream in(std::string(DEQ_GOLDEN_DIR) + "/design_mag.txt");
    REQUIRE(in.good());
    std::string line;
    int rows = 0;
    double worst = 0;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        std::istringstream ss(line);
        int shape, slope;
        double f0, g, q, fs;
        ss >> shape >> slope >> f0 >> g >> q >> fs;
        BandSettings bs{Shape(shape), Slope(slope), f0, g, q};
        bs.steepLegacy = true;  // steep bells and notches as before model 13
        bs.lcLegacy = true;  // these vectors come from the model before the measured resonant low cuts (model 11)
        Design d = design(bs, fs);
        REQUIRE(d.supported);
        REQUIRE(stable(d));
        for (int k = 0; k < 24; ++k) {
            double ref;
            ss >> ref;
            double f = 15 * std::pow(0.499 * fs / 15, double(k) / 23);
            if (ref < -80) continue;  // deep stop band: relative error is meaningless
            double e = std::abs(magDb(d, f, fs) - ref);
            worst = std::max(worst, e);
            INFO("row " << rows << " shape " << shape << " slope " << slope << " f0 " << f0 << " g " << g << " Q " << q
                        << " fs " << fs << " f " << f << " ref " << ref);
            CHECK(e < 1e-3);
        }
        ++rows;
    }
    CHECK(rows == 320);
    INFO("worst " << worst);
    CHECK(worst < 1e-3);
}

TEST_CASE("basic shape properties", "[design]") {
    const double fs = 48000;
    SECTION("bell gain at f0") {
        for (double g : {-24.0, -6.0, 3.0, 18.0})
            CHECK(std::abs(magDb(bell(1000, g, 1, fs), 1000, fs) - g) < 1e-6);
    }
    SECTION("zero gain is flat") {
        for (Shape s : {Shape::Bell, Shape::LowShelf, Shape::HighShelf, Shape::TiltShelf}) {
            Design d = design({s, Slope::s12, 1000, 0, 1}, fs);
            for (double f : {20.0, 1000.0, 20000.0}) CHECK(std::abs(magDb(d, f, fs)) < 1e-6);
        }
    }
    SECTION("shelves reach full gain far from f0") {
        CHECK(std::abs(magDb(shelf(false, 1000, 12, 1, fs, 2), 10, fs) - 12) < 1e-3);
        CHECK(std::abs(magDb(shelf(true, 1000, -9, 1, fs, 4), 23000, fs) + 9) < 0.05);
    }
    SECTION("cuts: -3 dB at f0 for Q=1 12 dB/oct, passband unity") {
        CHECK(std::abs(magDb(cut(true, 1000, 1, fs, 2), 1000, fs) + 3.0103) < 0.01);
        CHECK(std::abs(magDb(cut(true, 1000, 1, fs, 2), 20, fs)) < 1e-3);
        CHECK(std::abs(magDb(cut(false, 1000, 1, fs, 2), 20000, fs)) < 0.01);
    }
    SECTION("notch is deep at f0, band pass is unity at f0") {
        CHECK(magDb(notch(1000, 2, fs), 1000, fs) < -40);
        CHECK(std::abs(magDb(bandPass(1000, 2, fs), 1000, fs)) < 1e-6);
    }
    SECTION("negative tilt is the inverse of positive tilt") {
        Design p = tilt(800, 7, 2, fs, 2), n = tilt(800, -7, 2, fs, 2);
        for (double f : {30.0, 800.0, 5000.0}) CHECK(std::abs(magDb(p, f, fs) + magDb(n, f, fs)) < 1e-9);
    }
    SECTION("flat tilt is reported as not supported yet") {
        CHECK_FALSE(design({Shape::FlatTilt, Slope::s12, 1000, 3, 1}, fs).supported);
    }
}

TEST_CASE("all shapes stay stable across the parameter range", "[design]") {
    int count = 0;
    for (double fs : {44100.0, 48000.0, 96000.0, 192000.0})
        for (double f0 : {10.0, 30.0, 300.0, 3000.0, 15000.0, 21000.0, 30000.0})
            for (double q : {0.025, 0.1, 1.0, 10.0, 40.0})
                for (double g : {-30.0, -1.0, 0.0, 30.0})
                    for (int sh = 0; sh <= 7; ++sh)
                        for (int sl = 0; sl <= 9; ++sl) {
                            if (f0 >= 0.5 * fs) continue;
                            Design d = design({Shape(sh), Slope(sl), f0, g, q}, fs);
                            INFO("shape " << sh << " slope " << sl << " f0 " << f0 << " g " << g << " q " << q << " fs " << fs);
                            CHECK(stable(d));
                            ++count;
                        }
    CHECK(count > 1000);
}

TEST_CASE("design does not allocate", "[design][realtime]") {
    allocguard::violations = 0;
    {
        allocguard::ScopedForbid guard;
        for (int sh = 0; sh <= 8; ++sh)
            for (int sl = 0; sl <= 9; ++sl) {
                volatile int n = design({Shape(sh), Slope(sl), 2000, -20, 8}, 48000).n;
                (void)n;
            }
    }
    CHECK(allocguard::violations == 0);
}

TEST_CASE("slope acts on the notch, the band pass and the tilt shelf", "[design]") {
    const double fs = 48000, f0 = 300, q = 1, Qp = q / std::sqrt(2.0);
    for (int sl : {3, 5, 6, 8}) {  // 24, 36, 48, 96 dB/oct: Butterworth band stop / band pass of order slope / 12
        const int M = slopeOrder(Slope(sl)) / 2;
        Design dn = design({Shape::Notch, Slope(sl), f0, 0, q}, fs), db = design({Shape::BandPass, Slope(sl), f0, 0, q}, fs);
        CHECK(dn.n == M);
        CHECK(db.n == M);
        for (double f : {60.0, 150.0, 250.0, 380.0, 600.0, 1500.0}) {
            const double u = (f / f0) * (f / f0), W = std::sqrt(u) / (Qp * std::abs(1 - u));
            const double an = -10 * std::log10(1 + std::pow(W, 2 * M)), ab = -10 * std::log10(1 + std::pow(1 / W, 2 * M));
            INFO("slope " << sl << " f " << f);
            if (an > -40) CHECK(std::abs(magDb(dn, f, fs) - an) < 0.05);
            if (ab > -40) CHECK(std::abs(magDb(db, f, fs) - ab) < 0.05);
        }
    }
    // tilt shelf: steeper transition with the order, same end levels
    double prev = 0;
    for (int sl : {1, 3, 6, 8}) {
        Design d = design({Shape::TiltShelf, Slope(sl), 1000, 6, 1}, fs);
        CHECK(std::abs(magDb(d, 20, fs) + 6) < 0.05);
        CHECK(std::abs(magDb(d, 1000, fs)) < 0.1);
        const double at800 = magDb(d, 800, fs);
        CHECK(at800 < prev);
        prev = at800;
    }
    // 6 dB/oct on the notch is the 12 dB/oct notch
    Design a = design({Shape::Notch, Slope::s6, 1000, 0, 2}, fs), b = design({Shape::Notch, Slope::s12, 1000, 0, 2}, fs);
    CHECK(std::abs(magDb(a, 900, fs) - magDb(b, 900, fs)) < 1e-9);
}

TEST_CASE("slope acts on the bell: half-gain points kept, flatter top, stable", "[design]") {
    const double fs = 48000, f0 = 300, q = 1, Qp = q / std::sqrt(2.0);
    for (double g : {12.0, -12.0, 3.0, -24.0}) {
        const double A = std::pow(10.0, g / 40), G = A * A * A * A, rg = A * A;
        for (int sl : {3, 5, 6, 8}) {  // 24, 36, 48, 96 dB/oct: order M = slope / 12
            const int M = slopeOrder(Slope(sl)) / 2;
            Design d = design({Shape::Bell, Slope(sl), f0, g, q}, fs);
            CHECK(d.n == M);
            for (double f : {60.0, 150.0, 250.0, 300.0, 380.0, 600.0, 1500.0}) {
                const double u = (f / f0) * (f / f0);
                const double P1 = (std::pow(1 - u, 2) + u * std::pow(A / Qp, 2)) / (std::pow(1 - u, 2) + u * std::pow(1 / (A * Qp), 2));
                const double X = (G - P1) / (P1 - 1);
                const double YM = std::isfinite(X) ? std::pow(X / rg, M) : 0.0;
                const double want = std::isfinite(X) ? 10 * std::log10((rg * YM + G) / (rg * YM + 1)) : g;
                INFO("g " << g << " slope " << sl << " f " << f);
                CHECK(std::abs(magDb(d, f, fs) - want) < 0.05);
            }
        }
    }
    // 6, 12 and 18 dB/oct on the bell: the plain bell
    Design a = design({Shape::Bell, Slope::s6, 1000, 6, 2}, fs), b = design({Shape::Bell, Slope::s12, 1000, 6, 2}, fs);
    CHECK(std::abs(magDb(a, 900, fs) - magDb(b, 900, fs)) < 1e-9);
    // stable everywhere: every pole radius below 1
    for (double sr : {44100.0, 96000.0, 192000.0})
        for (double fr : {20.0, 1000.0, 10000.0, 19000.0})
            for (double qq : {0.1, 1.0, 10.0, 40.0})
                for (double gg : {-30.0, -0.06, 0.06, 30.0})
                    for (int sl : {3, 6, 8}) {
                        Design d = design({Shape::Bell, Slope(sl), fr, gg, qq}, sr);
                        for (int i = 0; i < d.n; ++i) {
                            const auto& s = d.sec[size_t(i)];
                            INFO("fs " << sr << " f " << fr << " q " << qq << " g " << gg << " slope " << sl);
                            CHECK(std::isfinite(s.b0 + s.b1 + s.b2 + s.a1 + s.a2));
                            CHECK(std::abs(s.a2) < 1.0);
                            CHECK(std::abs(s.a1) < 1.0 + s.a2);
                        }
                    }
}

TEST_CASE("18 and 30 dB/oct on the notch and the band pass: half-order prototype", "[design]") {
    const double fs = 48000, f0 = 300;
    for (double q : {0.5, 1.0, 4.0})
        for (int sl : {2, 4}) {  // 18, 30 dB/oct
            const bool five = sl == 4;
            const double Qp = q / std::sqrt(2.0);
            auto proto2 = [&](double x) {  // |P(j sqrt x)|^2, normalised to 1 at x = 0
                const double c = five ? 2 * std::cos(2 * 3.141592653589793 * 54 / 180) : 2 * std::cos(2 * 3.141592653589793 / 6);
                const double z2 = five ? std::pow((1 + std::sqrt(5.0)) / 2, 2) : 2.0;
                double v = (x + z2) / z2 / (x * x + c * x + 1);
                if (five) v /= x + 1;
                return v;
            };
            Design dn = design({Shape::Notch, Slope(sl), f0, 0, q}, fs), db = design({Shape::BandPass, Slope(sl), f0, 0, q}, fs);
            CHECK(dn.n == (five ? 3 : 2));
            CHECK(db.n == (five ? 3 : 2));
            for (double f : {60.0, 150.0, 250.0, 290.0, 320.0, 380.0, 600.0, 1500.0}) {
                const double u = (f / f0) * (f / f0), W2 = u / (Qp * Qp * (1 - u) * (1 - u));
                const double ab = 10 * std::log10(proto2(1 / W2)), an = 10 * std::log10(proto2(W2));
                INFO("q " << q << " slope " << sl << " f " << f);
                if (ab > -40) CHECK(std::abs(magDb(db, f, fs) - ab) < 0.05);
                if (an > -40) CHECK(std::abs(magDb(dn, f, fs) - an) < 0.05);
            }
        }
}

TEST_CASE("half-order notch and band pass are stable everywhere", "[design]") {
    for (double sr : {44100.0, 48000.0, 96000.0, 192000.0})
        for (double fr : {10.0, 40.0, 1000.0, 10000.0, 19000.0, 21000.0})
            for (double qq : {0.025, 0.1, 1.0, 10.0, 40.0})
                for (int sh : {5, 6})
                    for (int sl : {0, 2, 4}) {
                        Design d = design({Shape(sh), Slope(sl), fr, 0, qq}, sr);
                        for (int i = 0; i < d.n; ++i) {
                            const auto& s = d.sec[size_t(i)];
                            INFO("fs " << sr << " f " << fr << " q " << qq << " shape " << sh << " slope " << sl);
                            CHECK(std::isfinite(s.b0 + s.b1 + s.b2 + s.a1 + s.a2));
                            CHECK(std::abs(s.a2) < 1.0);
                            CHECK(std::abs(s.a1) < 1.0 + s.a2);
                        }
                    }
}

TEST_CASE("6 dB/oct band pass: unity at the centre, about 3 dB/oct on the skirts", "[design]") {
    const double fs = 48000;
    for (double q : {0.5, 1.0, 4.0}) {
        Design d = design({Shape::BandPass, Slope::s6, 1000, 0, q}, fs);
        CHECK(std::abs(magDb(d, 1000, fs)) < 0.01);
        const double lo = magDb(d, 1000.0 / 16, fs) - magDb(d, 1000.0 / 32, fs), hi = magDb(d, 4000, fs) - magDb(d, 8000, fs);
        INFO("q " << q);
        CHECK(std::abs(lo - 3.0) < 0.6);
        CHECK(std::abs(hi - 3.0) < 0.6);
    }
}

TEST_CASE("resonant low cut (model 11) follows the measured table", "[design]") {
    // reference values: the same table evaluated independently (private tool), 12 dB/oct, 48 kHz
    struct P { double f0, q, a1, a2, b0; };
    const P pts[] = {
#include "golden/lc_points.inc"
    };
    for (const P& p : pts) {
        const Design d = cut(false, p.f0, p.q, 48000, 2, false, false, true);  // the table of models 11 and 12
        REQUIRE(d.n == 1);
        INFO("f0 " << p.f0 << " Q " << p.q);
        CHECK(std::abs(d.sec[0].a1 - p.a1) < 1e-9);
        CHECK(std::abs(d.sec[0].a2 - p.a2) < 1e-9);
        CHECK(std::abs(d.sec[0].b0 - p.b0) < 1e-9 * p.b0);
    }
}

// A notch only removes: no setting may lift the neighbourhood of f0 (rounding in the section solution once sent steep narrow
// notches around 100 Hz to an ill-conditioned substitute with peaks of tens of dB).
TEST_CASE("steep notch never peaks", "[design]") {
    std::mt19937 rng(7);
    std::uniform_real_distribution<double> U(0, 1);
    for (Slope sl : {Slope::s18, Slope::s24, Slope::s30, Slope::s36, Slope::s48, Slope::s72, Slope::s96})
        for (int i = 0; i < 3000; ++i) {
            const double fs = i % 3 == 0 ? 44100 : i % 3 == 1 ? 48000 : 96000;
            const double f0 = 10 * std::pow(2000.0, i % 2 ? U(rng) : 0.2 + 0.25 * U(rng)), q = 0.1 * std::pow(400.0, U(rng));
            BandSettings bs{Shape::Notch, sl, f0, 0, q};
            bs.steepLegacy = i % 4 >= 2;  // projects of earlier models too
            const Design d = design(bs, fs);
            double worst = 0;
            for (int j = -40; j <= 40; ++j) {
                const double f = f0 * std::pow(2.0, j / 40.0 * std::min(3.0, 3 / q));
                if (f >= 0.5 * fs) continue;
                const std::complex<double> z = std::polar(1.0, -2 * 3.14159265358979323846 * f / fs);
                std::complex<double> h = 1;
                for (int n = 0; n < d.n; ++n) { const Biquad& c = d.sec[size_t(n)]; h *= (c.b0 + z * (c.b1 + z * c.b2)) / (1.0 + z * (c.a1 + z * c.a2)); }
                worst = std::max(worst, std::abs(h));
            }
            INFO("f0 " << f0 << " Q " << q << " fs " << fs << " order " << int(sl));
            REQUIRE(worst < 1.05);
        }
}

TEST_CASE("very wide steep bells: upper sections below Q 0.3 have their own lower points (measured 22.12)", "[design]") {
    // measured values of the reference response; before the rule the first two missed by 0.36 and 0.12 dB
    struct C { double f0, g, Q, fs, f, db, tol; } cs[] = {
        {768, 12, 0.05, 48000, 20000, 12.3766, 0.003},  {768, 12, 0.05, 48000, 12000, 11.9989, 0.001},
        {1318, -12, 0.165, 96000, 12000, -1.5586, 0.001}, {1318, -12, 0.165, 96000, 20000, 0.0234, 0.001},
        {500, -26.3, 0.03, 48000, 20000, -26.4134, 0.07},  // below Q 0.04 still open (was 0.76 dB off)
    };
    for (const auto& c : cs) {
        const Design d = steepBell(c.f0, c.g, c.Q, c.fs, 16);
        INFO("f0 " << c.f0 << " Q " << c.Q << " at " << c.f);
        CHECK(std::abs(magDb(d, c.f, c.fs) - c.db) < c.tol);
    }
}

TEST_CASE("12 dB/oct cut tilt without a section through the Nyquist target: the cut's denominator at Nyquist is fixed (22.12)", "[design]") {
    // measured values of the reference response; before the rule these missed by up to 0.14 dB
    struct C { double f0, g, Q, fs, f, db; } cs[] = {
        {14470, -25.4, 0.118, 48000, 7999.512, 5.9784}, {14470, -25.4, 0.118, 48000, 15000.0, -0.3901},
        {14470, -25.4, 0.118, 48000, 19999.512, -3.3194}, {17000, -27, 0.11, 44100, 15000.568, 1.278},
        {17000, -27, 0.11, 44100, 20000.308, -1.4554},
    };
    for (const auto& c : cs) {
        const Design d = tilt(c.f0, c.g, c.Q, c.fs, 2, false, false);
        INFO("f0 " << c.f0 << " Q " << c.Q << " at " << c.f);
        CHECK(std::abs(magDb(d, c.f, c.fs) - c.db) < 0.002);
    }
}
