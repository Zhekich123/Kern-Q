#include "deq_autogain.h"
#include "deq_tables.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>

namespace deq {
namespace {

using cd = std::complex<double>;
constexpr int kGrid = 1200;
const double kPsh = std::log(32.0) / std::log(1600.0);

struct Grid {
    std::array<double, kGrid> f{}, w{};
    double wsum = 0;
    Grid() {
        const double l0 = std::log(20.0), l1 = std::log(20000.0);
        for (int i = 0; i < kGrid; ++i) {
            const double lf = l0 + (l1 - l0) * double(i) / double(kGrid - 1);
            f[size_t(i)] = std::exp(lf);
            // ln w interpolated linearly in ln f between knots
            const double* kh = tables::ag_knot_hz;
            int k = 0;
            while (k < tables::ag_knots - 2 && std::log(kh[k + 1]) < lf) ++k;
            const double a = std::log(kh[k]), b = std::log(kh[k + 1]);
            const double t = std::clamp((lf - a) / (b - a), 0.0, 1.0);
            w[size_t(i)] = std::exp(tables::ag_knot_lnw[k] + t * (tables::ag_knot_lnw[k + 1] - tables::ag_knot_lnw[k]));
            wsum += w[size_t(i)];
        }
    }
};
const Grid& grid() { static const Grid g; return g; }  // built once; first call happens outside the audio thread (prepare)

int butterQs(int n, double* qs) {
    int m = n / 2;
    for (int k = 0; k < m; ++k) qs[k] = 1.0 / (2.0 * std::sin(3.14159265358979323846 * double(2 * k + 1) / double(2 * n)));
    std::sort(qs, qs + m);
    return m;
}
double shelf2(bool high, double g, double Qp, cd s) {
    const double A = std::pow(10.0, g / 40), sA = std::sqrt(A);
    cd H;
    if (!high) H = A * (s * s + sA / Qp * s + A) / (A * s * s + sA / Qp * s + 1.0);
    else {
        const double cz = g < 0 ? std::max(sA / Qp, 1.0 / (20 * std::sqrt(2.0) * A)) : sA / Qp;
        H = A * (A * s * s + cz * s + 1.0) / (s * s + sA / Qp * s + A);
    }
    return std::abs(H);
}
double shelf1(bool high, double g, cd s) {
    const double r = std::sqrt(std::pow(10.0, g / 20));
    return std::abs(high ? (r * s + 1.0) / (s / r + 1.0) : (s + r) / (s + 1.0 / r));
}
double ellipLP(cd s) {
    cd H = tables::ell_gain;
    for (int i = 0; i < tables::ell_pairs; ++i) {
        const double wz2 = tables::ell_zero_im[i] * tables::ell_zero_im[i];
        const double pr = tables::ell_pole_re[i], pi = tables::ell_pole_im[i];
        H *= (s * s + wz2) / (s * s - 2 * pr * s + (pr * pr + pi * pi));
    }
    return std::abs(H) * std::pow(10.0, 0.025 / 20);
}
}  // namespace

double analogMagnitude(const BandParams& b, double f, double gainScale) {
    const double gs = b.gain * gainScale, g = b.openGain ? gs : std::clamp(gs, -30.0, 30.0), f0 = b.freq, Q = b.q;
    const cd s(0, f / f0);
    const int n = slopeOrder(b.slope);
    switch (b.shape) {
        case Shape::Bell: {
            auto bellAn = [&] (double gg, int M) {
                const double A = std::pow(10.0, gg / 40), Qp = Q / std::sqrt(2.0);
                const double H1 = std::abs((s * s + s * (A / Qp) + 1.0) / (s * s + s / (A * Qp) + 1.0));
                if (M == 1 || std::abs(gg) < 1e-9) return H1;
                // higher orders: same half-gain points, P_M = (sqrt(G) Y^M + G) / (sqrt(G) Y^M + 1), Y = X / sqrt(G)
                const double G = A * A * A * A, rg = A * A, P1 = H1 * H1;
                const double X = (G - P1) / (P1 - 1);
                if (! std::isfinite(X)) return H1;
                const double YM = std::pow(std::abs(X / rg), M) * (X < 0 && M % 2 ? -1 : 1);
                return std::sqrt(std::max((rg * YM + G) / (rg * YM + 1), 0.0));
            };
            if (n == 3 || n == 5) {
                const double a = bellSplitShare(n == 5, g);
                return bellAn(a * g, n == 5 ? 2 : 1) * bellAn((1 - a) * g, n == 5 ? 3 : 2);
            }
            return bellAn(g, n >= 4 && n % 2 == 0 ? n / 2 : 1);
        }
        case Shape::LowShelf:
        case Shape::HighShelf: {
            const bool high = b.shape == Shape::HighShelf;
            const int o = n == 0 ? 16 : n;
            if (o == 1) return shelf1(high, g, s);
            double qs[8]; const int m = butterQs(o, qs);
            qs[m - 1] *= std::pow(Q, kPsh);
            double H = 1;
            for (int i = 0; i < m; ++i) H *= shelf2(high, 2 * g / o, qs[i], s);
            if (o % 2) H *= shelf1(high, g / o, s);
            return H;
        }
        case Shape::LowCut:
        case Shape::HighCut: {
            const bool high = b.shape == Shape::HighCut;
            if (n == 0) return high ? ellipLP(s) : ellipLP(1.0 / s);
            double H = 1;
            if (n >= 2) {
                double qs[8]; const int m = butterQs(n, qs);
                qs[m - 1] *= Q;
                for (int i = 0; i < m; ++i) {
                    const cd d = s * s + s / qs[i] + 1.0;
                    H *= std::abs(high ? 1.0 / d : s * s / d);
                }
            }
            if (n % 2) H *= std::abs(high ? 1.0 / (s + 1.0) : s / (s + 1.0));
            return H;
        }
        case Shape::Notch: {
            const double Qp = Q / std::sqrt(2.0);
            return std::abs((s * s + 1.0) / (s * s + s / Qp + 1.0));
        }
        case Shape::BandPass: {
            const double Qp = Q / std::sqrt(2.0);
            return std::abs((s / Qp) / (s * s + s / Qp + 1.0));
        }
        case Shape::TiltShelf: {
            const double ga = std::abs(g);
            double H;
            if (n == 1) { const double A = std::pow(10.0, ga / 20); H = std::abs(A * (s + 1.0 / A) / (s + A)); }
            else H = shelf2(true, 2 * ga, std::pow(Q, kPsh) / std::sqrt(2.0), s) * std::pow(10.0, -ga / 20);
            return g < 0 ? 1.0 / H : H;
        }
        case Shape::FlatTilt: return 1.0;
    }
    return 1.0;
}

double autoGainDb(const BandParams* bands, int count, double gainScale) {
    const Grid& G = grid();
    // curves: 0 = stereo bands, 1..4 = Left, Right, Mid, Side bands (each without the stereo part)
    std::array<bool, 5> have{};
    std::array<double, 5> sum{};
    for (int i = 0; i < kGrid; ++i) {
        const double f = G.f[size_t(i)];
        std::array<double, 5> c{1, 1, 1, 1, 1};
        for (int k = 0; k < count; ++k) {
            const BandParams& b = bands[k];
            if (!b.used || !b.enabled || b.shape == Shape::FlatTilt) continue;
            const int idx = int(b.placement);
            c[size_t(idx)] *= analogMagnitude(b, f, gainScale);
            have[size_t(idx)] = true;
        }
        sum[0] += G.w[size_t(i)] * c[0];
        for (int p = 1; p < 5; ++p) sum[size_t(p)] += G.w[size_t(i)] * c[0] * c[size_t(p)];
    }
    auto ag = [&](double s) { return -20 * std::log10(s / G.wsum); };
    const double base = ag(sum[0]);
    double r = base;
    for (int p = 1; p < 5; ++p)
        if (have[size_t(p)]) r += 0.5 * (ag(sum[size_t(p)]) - base);
    return r;
}

}  // namespace deq
