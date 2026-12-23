// deq — filter design. See deq/docs/model.md for the rules and where each constant comes from.
#include "deq_design.h"
#include "deq_tables.h"
#include "deq_lc_table.h"

#include <algorithm>
#include <cmath>
#include <complex>

namespace deq {
namespace {

using cd = std::complex<double>;
constexpr double kPi = 3.14159265358979323846;

double phi(double f, double fs) { double s = std::sin(kPi * f / fs); return s * s; }

// ------------------------------------------------------------------ piecewise cubic tables
double table(const double* x, const double* c0, const double* c1, const double* c2, const double* c3, int n, double v) {
    v = std::clamp(v, x[0], x[n - 1]);
    int i = int(std::upper_bound(x, x + n, v) - x) - 1;
    i = std::clamp(i, 0, n - 2);
    double t = v - x[i];
    return ((c0[i] * t + c1[i]) * t + c2[i]) * t + c3[i];
}
#define DEQ_TABLE(name, v) table(tables::name##_x, tables::name##_c0, tables::name##_c1, tables::name##_c2, tables::name##_c3, tables::name##_n, v)

// ------------------------------------------------------------------ double-double arithmetic (for near-singular solves)
struct dd { double hi = 0, lo = 0; };
inline dd two_sum(double a, double b) { double s = a + b, bb = s - a; return {s, (a - (s - bb)) + (b - bb)}; }
inline dd two_prod(double a, double b) { double p = a * b; return {p, std::fma(a, b, -p)}; }
inline dd add(dd a, dd b) { dd s = two_sum(a.hi, b.hi); s.lo += a.lo + b.lo; return two_sum(s.hi, s.lo); }
inline dd neg(dd a) { return {-a.hi, -a.lo}; }
inline dd sub(dd a, dd b) { return add(a, neg(b)); }
inline dd mul(dd a, dd b) { dd p = two_prod(a.hi, b.hi); p.lo += a.hi * b.lo + a.lo * b.hi; return two_sum(p.hi, p.lo); }
inline dd div(dd a, dd b) {
    double q1 = a.hi / b.hi; dd r = sub(a, mul(b, {q1, 0}));
    double q2 = r.hi / b.hi; r = sub(r, mul(b, {q2, 0}));
    double q3 = r.hi / b.hi; dd q = two_sum(q1, q2); return add(q, {q3, 0});
}

// ------------------------------------------------------------------ small dense solves
using Mat5 = std::array<std::array<double, 5>, 5>;
using Vec5 = std::array<double, 5>;

// Gaussian elimination with partial pivoting; the size as a template parameter lets the compiler unroll the loops
// (the operations and their order are those of the plain version, so the results are identical)
template <int n> bool solveN(Mat5& A, Vec5& r, Vec5& x) {
    for (int c = 0; c < n; ++c) {
        int p = c;
        for (int i = c + 1; i < n; ++i) if (std::abs(A[i][c]) > std::abs(A[p][c])) p = i;
        if (A[p][c] == 0) return false;
        if (p != c) { std::swap(A[c], A[p]); std::swap(r[c], r[p]); }
        for (int i = c + 1; i < n; ++i) {
            double f = A[i][c] / A[c][c];
            for (int j = c; j < n; ++j) A[i][j] -= f * A[c][j];
            r[i] -= f * r[c];
        }
    }
    for (int i = n - 1; i >= 0; --i) {
        double s = r[i];
        for (int j = i + 1; j < n; ++j) s -= A[i][j] * x[j];
        x[i] = s / A[i][i];
    }
    return true;
}
// two independent systems in lockstep: the same operations as solveN on each, interleaved so that the processor can
// overlap the two dependency chains
bool solve2(Mat5& A, Vec5& r, Vec5& x, Mat5& B, Vec5& s, Vec5& y) {
    constexpr int n = 5;
    for (int c = 0; c < n; ++c) {
        int p = c, q = c;
        for (int i = c + 1; i < n; ++i) {
            if (std::abs(A[i][c]) > std::abs(A[p][c])) p = i;
            if (std::abs(B[i][c]) > std::abs(B[q][c])) q = i;
        }
        if (A[p][c] == 0 || B[q][c] == 0) return false;
        if (p != c) { std::swap(A[c], A[p]); std::swap(r[c], r[p]); }
        if (q != c) { std::swap(B[c], B[q]); std::swap(s[c], s[q]); }
        for (int i = c + 1; i < n; ++i) {
            const double f = A[i][c] / A[c][c], h = B[i][c] / B[c][c];
            for (int j = c; j < n; ++j) { A[i][j] -= f * A[c][j]; B[i][j] -= h * B[c][j]; }
            r[i] -= f * r[c]; s[i] -= h * s[c];
        }
    }
    for (int i = n - 1; i >= 0; --i) {
        double u = r[i], v = s[i];
        for (int j = i + 1; j < n; ++j) { u -= A[i][j] * x[j]; v -= B[i][j] * y[j]; }
        x[i] = u / A[i][i]; y[i] = v / B[i][i];
    }
    return true;
}
bool solve(Mat5 A, Vec5 r, Vec5& x, int n = 5) {
    if (n == 5) return solveN<5>(A, r, x);
    if (n == 4) return solveN<4>(A, r, x);
    if (n == 3) return solveN<3>(A, r, x);
    for (int c = 0; c < n; ++c) {
        int p = c;
        for (int i = c + 1; i < n; ++i) if (std::abs(A[i][c]) > std::abs(A[p][c])) p = i;
        if (A[p][c] == 0) return false;
        std::swap(A[c], A[p]); std::swap(r[c], r[p]);
        for (int i = c + 1; i < n; ++i) {
            double f = A[i][c] / A[c][c];
            for (int j = c; j < n; ++j) A[i][j] -= f * A[c][j];
            r[i] -= f * r[c];
        }
    }
    for (int i = n - 1; i >= 0; --i) {
        double s = r[i];
        for (int j = i + 1; j < n; ++j) s -= A[i][j] * x[j];
        x[i] = s / A[i][i];
    }
    return true;
}
bool solveDD(const Mat5& A0, const Vec5& r0, Vec5& x) {
    std::array<std::array<dd, 6>, 5> A;
    for (int i = 0; i < 5; ++i) { for (int j = 0; j < 5; ++j) A[i][j] = {A0[i][j], 0}; A[i][5] = {r0[i], 0}; }
    for (int c = 0; c < 5; ++c) {
        int p = c;
        for (int i = c + 1; i < 5; ++i) if (std::abs(A[i][c].hi) > std::abs(A[p][c].hi)) p = i;
        if (A[p][c].hi == 0) return false;
        std::swap(A[c], A[p]);
        for (int i = 0; i < 5; ++i) {
            if (i == c || (A[i][c].hi == 0 && A[i][c].lo == 0)) continue;
            dd f = div(A[i][c], A[c][c]);
            for (int j = c; j < 6; ++j) A[i][j] = sub(A[i][j], mul(f, A[c][j]));
        }
    }
    for (int i = 0; i < 5; ++i) { dd v = div(A[i][5], A[i][i]); x[i] = v.hi + v.lo; }
    return true;
}
double det5(Mat5 A) {
    double d = 1;
    for (int c = 0; c < 5; ++c) {
        int p = c;
        for (int i = c + 1; i < 5; ++i) if (std::abs(A[i][c]) > std::abs(A[p][c])) p = i;
        if (A[p][c] == 0) return 0;
        if (p != c) { std::swap(A[c], A[p]); d = -d; }
        d *= A[c][c];
        for (int i = c + 1; i < 5; ++i) {
            double f = A[i][c] / A[c][c];
            for (int j = c; j < 5; ++j) A[i][j] -= f * A[c][j];
        }
    }
    return d;
}

// ------------------------------------------------------------------ phi-domain factorisation
inline cd csqrtFast(cd z) {  // principal root without the library's overflow guards (moderate values)
    const double x = z.real(), y = z.imag(), m = std::sqrt(x * x + y * y);
    if (m == 0) return {0.0, y};
    if (x >= 0) { const double re = std::sqrt(0.5 * (m + x)); return {re, y / (2 * re)}; }
    const double im = std::copysign(std::sqrt(0.5 * (m - x)), y);
    return {y / (2 * im), im};
}
// c0 + c1 phi + c2 phi^2 -> minimum-phase [b0, b1, b2] with the same magnitude on the unit circle.
std::array<double, 3> minphase(double c0, double c1, double c2) {
    cd rts[2]; int nr;
    if (std::abs(c2) < 1e-300) { rts[0] = -c0 / c1; nr = 1; }
    else {
        const double disc = c1 * c1 - 4 * c2 * c0;  // the square root of a real number (as std::sqrt of a complex one gives)
        cd d = disc >= 0 ? cd(std::sqrt(disc), 0.0) : cd(0.0, std::sqrt(-disc));
        cd q = -0.5 * (cd(c1) + (c1 >= 0 ? 1.0 : -1.0) * d);
        rts[0] = q / c2; rts[1] = c0 * std::conj(q) / std::norm(q); nr = 2;
    }
    cd poly[3] = {1, 0, 0}; int deg = 0;
    for (int k = 0; k < nr; ++k) {
        cd t = 2.0 - 4.0 * rts[k];
        cd d = csqrtFast(t * t - 4.0);
        cd z1 = (t + d) / 2.0, z2 = (t - d) / 2.0;
        cd zi = std::norm(z1) <= std::norm(z2) ? z1 : z2;
        cd np_[3] = {poly[0], poly[1] - zi * poly[0], poly[2] - zi * poly[1]};
        poly[0] = np_[0]; poly[1] = np_[1]; poly[2] = np_[2]; ++deg;
    }
    double s = std::abs(poly[0] + poly[1] + poly[2]);
    double k = std::sqrt(c0) / s;
    std::array<double, 3> out{0, 0, 0};
    for (int i = 0; i <= deg; ++i) out[size_t(i)] = poly[i].real() * k;
    return out;
}
bool okq(double q0, double q1, double q2) {
    if (q0 <= 0 || q0 + q1 + q2 <= 0) return false;
    if (q2 != 0) {
        double v = -q1 / (2 * q2);
        if (v > 0 && v < 1 && q0 + q1 * v + q2 * v * v <= 0) return false;
    }
    return true;
}
bool feasible(const Vec5& c) { return okq(c[0], c[1], c[2]) && okq(1.0, c[3], c[4]); }

Biquad fromC(const Vec5& c) {
    auto b = minphase(c[0], c[1], c[2]);
    auto a = minphase(1.0, c[3], c[4]);
    Biquad q; q.b0 = b[0] / a[0]; q.b1 = b[1] / a[0]; q.b2 = b[2] / a[0]; q.a1 = a[1] / a[0]; q.a2 = a[2] / a[0];
    return q;
}

struct Pt { double f, G; };

void rows5(const Pt* pts, double c0, double fs, Mat5& M, Vec5& r, double& p0) {
    p0 = phi(c0, fs);
    for (int i = 0; i < 5; ++i) {
        double p = (pts[i].f >= fs / 2 ? 1.0 : phi(pts[i].f, fs)) / p0;
        M[size_t(i)] = {1, p, p * p, -pts[i].G * p, -pts[i].G * p * p};
        r[size_t(i)] = pts[i].G;
    }
}
Vec5 scaleC(const Vec5& x, double p0) {
    return {x[0], x[1] / p0, x[2] / (p0 * p0), x[3] / p0, x[4] / (p0 * p0)};
}

// Four base points plus Nyquist target T. If unrealisable, Nyquist moves to the singular point of the system ± delta.
// range/steps reproduce the scan of the reference implementation (shelves Q<=1: 15 dB / 1501, other shapes: 40 dB / 4001).
Biquad design5(const Pt base[4], double c0, double fs, double T, double range = 40, int steps = 4001, double delta = 1e-4) {
    Pt pts[5] = {base[0], base[1], base[2], base[3], {fs / 2, T}};
    Mat5 M; Vec5 r, x{}; double p0;
    rows5(pts, c0, fs, M, r, p0);
    solve(M, r, x);
    Vec5 c = scaleC(x, p0);
    if (feasible(c)) return fromC(c);
    auto detAt = [&](double xdb) {
        Pt q[5] = {base[0], base[1], base[2], base[3], {fs / 2, std::pow(10.0, xdb / 10)}};
        Mat5 MM; Vec5 rr; double pp; rows5(q, c0, fs, MM, rr, pp); return det5(MM);
    };
    // Only the Nyquist row depends on the target, and linearly: det(T) = d0 + d1*T, so the singular point is explicit.
    // (Equivalent to scanning +-range dB around the target for the nearest sign change, as the reference does.)
    double x0 = 10 * std::log10(T);
    double dA = detAt(x0), dB = detAt(x0 + 3.0103);  // T and 2T
    double d1 = (dB - dA) / T, Ts = d1 != 0 ? T - dA / d1 : -1;
    double best = 0; bool have = false;
    if (Ts > 0) {
        best = 10 * std::log10(Ts);
        have = std::abs(best - x0) <= range;
    }
    (void)steps;
    if (have) {
        for (int sg : {1, -1}) {
            Pt q[5] = {base[0], base[1], base[2], base[3], {fs / 2, std::pow(10.0, (best + sg * delta) / 10)}};
            Mat5 MM; Vec5 rr, xx{}; double pp; rows5(q, c0, fs, MM, rr, pp);
            solveDD(MM, rr, xx);
            c = scaleC(xx, pp);
            if (feasible(c)) break;
        }
    }
    Biquad q = fromC(c); q.singular = have;
    return q;
}

// Fixed numerator N (biquad); K, d1, d2 from three magnitude points.
Biquad fixedNum(const double N[3], const Pt pts[3], double fs) {
    Mat5 M{}; Vec5 r{}, x{};
    for (int i = 0; i < 3; ++i) {
        double p = pts[i].f >= fs / 2 ? 1.0 : phi(pts[i].f, fs), w = 2 * kPi * pts[i].f / fs;
        cd e1 = std::polar(1.0, -w), e2 = std::polar(1.0, -2 * w);
        double Nm = std::norm(N[0] + N[1] * e1 + N[2] * e2);
        M[size_t(i)][0] = Nm; M[size_t(i)][1] = -pts[i].G * p; M[size_t(i)][2] = -pts[i].G * p * p; r[size_t(i)] = pts[i].G;
    }
    solve(M, r, x, 3);
    auto a = minphase(1.0, x[1], x[2]);
    double a0 = a[0]; for (auto& v : a) v /= a0;
    double k = std::sqrt(x[0]) * std::abs(a[0] + a[1] + a[2]);
    Biquad q; q.b0 = N[0] * k; q.b1 = N[1] * k; q.b2 = N[2] * k; q.a1 = a[1]; q.a2 = a[2];
    return q;
}

void push(Design& d, const Biquad& q) { if (d.n < kMaxSections) d.sec[size_t(d.n++)] = q; }

int butterQs(int n, double* qs) {  // ascending Q of the second-order sections of an order-n Butterworth filter
    int m = n / 2;
    for (int k = 0; k < m; ++k) {
        double th = kPi * double(2 * k + 1) / double(2 * n);  // pole angle from the real axis complement
        qs[k] = 1.0 / (2.0 * std::sin(th));
    }
    std::sort(qs, qs + m);
    return m;
}

// ------------------------------------------------------------------ analog prototypes (|H|^2 at frequency f)
double sq(double v) { return v * v; }
const double kPsh = std::log(32.0) / std::log(1600.0);
double qsh(double Q) { return std::pow(Q, kPsh) / std::sqrt(2.0); }

// |a s^2 + b s + c|^2 at s = j*u^(1/2) as a quadratic in u = (f/f0)^2
struct Quad { double q2, q1, q0; double at(double u) const { return (q2 * u + q1) * u + q0; } };
Quad absq(double a, double b, double c) { return {a * a, b * b - 2 * a * c, c * c}; }

struct ShelfProto { Quad num, den; double scale2; };
// The damping of a resonance does not fall below 1 / (20 sqrt 2) (the limit the steep cuts have too): model 13 applies it to
// every resonance, earlier models only to the numerator of a high shelf cut.
ShelfProto shelfProto(bool high, double g, double Qp, bool legacy = true) {
    double A = std::pow(10.0, g / 40), sA = std::sqrt(A);
    ShelfProto p;
    const double c = sA / Qp, lim = 1.0 / (20 * std::sqrt(2.0));
    if (!legacy) {
        if (!high) { p.num = absq(1, std::max(c, lim), A); p.den = absq(A, std::max(c, lim * A), 1); }
        else { p.num = absq(A, std::max(c, lim / A), 1); p.den = absq(1, std::max(c, lim), A); }
    } else if (!high) { p.num = absq(1, sA / Qp, A); p.den = absq(A, sA / Qp, 1); }
    else {
        double cz = g < 0 ? std::max(sA / Qp, 1.0 / (20 * std::sqrt(2.0) * A)) : sA / Qp;
        p.num = absq(A, cz, 1); p.den = absq(1, sA / Qp, A);
    }
    p.scale2 = A * A;
    return p;
}
double shelfG(const ShelfProto& p, double f, double f0) { double u = sq(f / f0); return p.scale2 * p.num.at(u) / p.den.at(u); }
// Lower/upper extrema of a resonant shelf (roots of N'D - N D' = 0 in u).
void shelfExtrema(const ShelfProto& p, double f0, double& fl, double& fu) {
    const Quad &N = p.num, &D = p.den;
    double A2 = N.q2 * D.q1 - N.q1 * D.q2, B = 2 * (N.q2 * D.q0 - N.q0 * D.q2), C = N.q1 * D.q0 - N.q0 * D.q1;
    double disc = std::sqrt(std::max(0.0, B * B - 4 * A2 * C));
    double q = -0.5 * (B + (B >= 0 ? disc : -disc));
    double u1 = q / A2, u2 = C / q;
    if (u1 > u2) std::swap(u1, u2);
    // the extrema are searched within [0.01 f0, f0] and [f0, 100 f0]; just above Q = 1 they run to these bounds
    fl = std::clamp(f0 * std::sqrt(std::max(u1, 0.0)), 0.01 * f0, f0);
    fu = std::clamp(f0 * std::sqrt(std::max(u2, 0.0)), f0, 100 * f0);
}

// 12 dB/oct shelf section (both regimes).
Biquad shelf12(bool high, double f0, double g, double Q, double fs, bool legacy, bool edgeLegacy) {
    double Qp = qsh(Q);
    ShelfProto P = shelfProto(high, g, Qp, legacy);
    auto Ga = [&](double f) { return shelfG(P, f, f0); };
    if (Q <= 1) {
        double r1 = std::clamp(1 - 1 / (Q * std::sqrt(2.0)), 0.2, 0.9), r2 = 1 - 0.05 * (1 - r1), c0 = 0.5 * f0;
        Pt base[4] = {{1e-9 * f0, Ga(1e-9 * f0)}, {r1 * c0, Ga(r1 * c0)}, {r2 * c0, Ga(r2 * c0)}, {c0, Ga(c0)}};
        return design5(base, c0, fs, Ga(fs / 2), 15, 1501);
    }
    double fl, fu; shelfExtrema(P, f0, fl, fu);
    double x = fu / fs;
    double r1 = std::clamp(1 - 1 / (2 * Qp) - 2500 * std::pow(std::max(0.0, std::min(x, 0.5) - 0.4), 4), 0.2, 0.9);
    double r2 = 1 - 0.05 * (1 - r1);
    Pt pts[5];
    if (x < 0.475) {
        double fan = (fs / 2) * std::max(2 / kPi * std::sqrt(1.5), 0.77 + 0.773779 * x * x), 
                     fd = std::min(fu, (edgeLegacy ? 0.415 : std::max(0.415, 0.50125 - 0.471233 * (x - fl / fs))) * fs);
        pts[0] = {1e-9 * f0, Ga(1e-9 * f0)}; pts[1] = {r2 * fl, Ga(r2 * fl)}; pts[2] = {fl, Ga(fl)}; pts[3] = {fd, Ga(fd)};
        pts[4] = {fs / 2, Ga(fan)};
    } else {
        // past the edge the lower points follow min(fl, fs / 2) and the last one stops at 0.49 fs
        const double lo = edgeLegacy ? fl : std::min(fl, 0.5 * fs), last = edgeLegacy ? fl : std::min(fl, 0.49 * fs);
        pts[0] = {1e-9 * f0, Ga(1e-9 * f0)}; pts[1] = {r1 * lo, Ga(r1 * lo)}; pts[2] = {r2 * lo, Ga(r2 * lo)}; pts[3] = {last, Ga(last)};
        pts[4] = {fs / 2, Ga(fs / 2)};
    }
    Mat5 M; Vec5 r, xx{}; double p0; rows5(pts, edgeLegacy ? fl : std::min(fl, 0.49 * fs), fs, M, r, p0); solve(M, r, xx);
    return fromC(scaleC(xx, p0));
}

// First-order sections realised as biquads: match DC (value and slope), 0.045 fs, 0.45 fs and Nyquist.
template <class F> Biquad firstOrder(F Ga, double f0, double fs) {
    Pt pts[5] = {{1e-9 * f0, Ga(1e-9 * f0)}, {1e-3 * f0, Ga(1e-3 * f0)}, {0.045 * fs, Ga(0.045 * fs)}, {0.45 * fs, Ga(0.45 * fs)},
                 {fs / 2, Ga(fs / 2)}};
    Mat5 M; Vec5 r, x{}; double p0; rows5(pts, f0, fs, M, r, p0); solve(M, r, x);
    return fromC(scaleC(x, p0));
}
Biquad shelf6(bool high, double f0, double g, double fs) {
    double r = std::sqrt(std::pow(10.0, g / 20));
    auto Ga = [&](double f) {
        double u = sq(f / f0);
        return high ? (r * r * u + 1) / (u / (r * r) + 1) : (u + r * r) / (u + 1 / (r * r));
    };
    return firstOrder(Ga, f0, fs);
}

// Cut sections
Biquad hcSec(double f0, double Qs, double fs, bool edgeLegacy) {
    auto G = [&](double f) { double u = sq(f / f0); return 1.0 / (sq(1 - u) + u / (Qs * Qs)); };
    double m = f0 * std::max(0.5, std::sqrt(std::max(0.0, 1 - 1 / (2 * Qs * Qs))));
    if (!edgeLegacy && f0 > 0.49 * fs) {  // the points stop short of Nyquist
        const double p3 = 0.49 * fs, p2 = std::min(m, 0.48755 * fs), p1 = 0.5 * std::min(m, 0.5 * fs);
        Pt b[4] = {{1e-9 * f0, G(1e-9 * f0)}, {p1, G(p1)}, {p2, G(p2)}, {p3, G(p3)}};
        return design5(b, p3, fs, G(fs / 2));
    }
    Pt base[4] = {{1e-9 * f0, G(1e-9 * f0)}, {0.5 * m, G(0.5 * m)}, {m, G(m)}, {f0, G(f0)}};
    return design5(base, f0, fs, G(fs / 2));
}
// resonant low-cut section (Qs > 1 / sqrt 2): the analog poles mapped by z = e^{sT}, then the measured deviation of the
// reference from that (log radius, angle, gain against the low-frequency asymptote) from a table over (ln x, ln Q)
static Biquad lcResonant(double f0, double Qs, double fs) {
    const double x = f0 / fs, Q = Qs * std::sqrt(2.0);
    const double lx = std::log(x), lq = std::log(Q);
    const double sc = lx < tables::lc_lx0 ? sq(x / std::exp(tables::lc_lx0)) : 1.0;  // below the table: deviations fade as x^2
    const double u = (std::clamp(lx, tables::lc_lx0, tables::lc_lx0 + (tables::lc_nx - 1) * tables::lc_dlx) - tables::lc_lx0) / tables::lc_dlx;
    const double v = (std::clamp(lq, tables::lc_lq0, tables::lc_lq0 + (tables::lc_nq - 1) * tables::lc_dlq) - tables::lc_lq0) / tables::lc_dlq;
    const int i = std::min(int(u), tables::lc_nx - 2), j = std::min(int(v), tables::lc_nq - 2);
    const double a = u - i, b = v - j;
    auto cr = [](double p0, double p1, double p2, double p3, double t) {
        return p1 + 0.5 * t * (p2 - p0 + t * (2 * p0 - 5 * p1 + 4 * p2 - p3 + t * (3 * (p1 - p2) + p3 - p0)));
    };
    double dv[3];
    for (int c = 0; c < 3; ++c) {
        double r[4];
        for (int di = -1; di <= 2; ++di) {
            const int ii = std::clamp(i + di, 0, tables::lc_nx - 1);
            double p[4];
            for (int dj = -1; dj <= 2; ++dj) p[dj + 1] = tables::lc_tab[ii][std::clamp(j + dj, 0, tables::lc_nq - 1)][c];
            r[di + 1] = cr(p[0], p[1], p[2], p[3], b);
        }
        dv[c] = sc * cr(r[0], r[1], r[2], r[3], a);
    }
    const double w = 2 * kPi * x, re = -w / (2 * Qs) * (1 + dv[0]), im = w * std::sqrt(1 - 1 / (4 * Qs * Qs)) * (1 + dv[1]);
    const double rad = std::exp(re);
    Biquad q; q.a1 = -2 * rad * std::cos(im); q.a2 = rad * rad;
    const double k = (1 + q.a1 + q.a2) / (4 * kPi * kPi * x * x) * std::exp(dv[2]);
    q.b0 = k; q.b1 = -2 * k; q.b2 = k;
    return q;
}
// Gently resonant low-cut section (1 < Q < 2 in knob units, model 13): |H|^2 equals the analog one at t f0, 0.2 t f0 and, with the
// digital Nyquist value, at a point that depends only on where the resonance peak lies (table: peak / fs -> point / fs)
// Model 15: the same for every Q > 1. The Nyquist point is a parabola of the peak position (never below the peak, 0.5 above
// Nyquist), and the upper match point turns back at the edge (1 - t f0), never above 0.49 fs.
Biquad lcGentle(double f0, double Qu, double fs, bool edgeLegacy) {
    static const double P[16] = {0.1, 0.15, 0.2, 0.225, 0.25, 0.275, 0.3, 0.325, 0.35, 0.375, 0.4, 0.425, 0.45, 0.475, 0.4937, 0.5};
    static const double N[16] = {0.3944, 0.39248, 0.3944, 0.3968, 0.40016, 0.40449, 0.40977, 0.41601, 0.42319, 0.43131, 0.44035, 0.45016, 0.4604, 0.4764, 0.4939, 0.5};
    const double s = 1 / sq(Qu), x0 = f0 / fs, pk = x0 / std::sqrt(1 - s);
    double xN = 0.5;
    if (pk < 0.5) {
        const double v = std::max(pk, P[0]);
        int i = 0; while (i < 14 && v > P[i + 1]) ++i;
        auto slope = [&](int k) { return k == 0 ? -0.06 : k == 15 ? 0.95 : (N[k + 1] - N[k - 1]) / (P[k + 1] - P[k - 1]); };
        const double h = P[i + 1] - P[i], u = (v - P[i]) / h, a = slope(i) * h, b = slope(i + 1) * h, d = N[i + 1] - N[i];
        xN = N[i] + u * (a + u * (3 * d - 2 * a - b + u * (a + b - 2 * d)));
    }
    if (!edgeLegacy) xN = std::min(0.5, std::max(pk, 0.3925 + 0.7716 * sq(pk - 0.15)));
    const double s1 = std::max(s, 1.0 / 400), c1 = 1 + s1 * (-0.2516815 + s1 * (0.13939148 + s1 * (0.00111843 + s1 * 0.08093606)));
    const double t = !edgeLegacy && s < 0.55 ? 1 / std::sqrt(1 - s1 + c1 * s1 * s1) : s >= 0.75 ? 2 / (1 + s) : 1 / std::sqrt(1 - s + (0.912 + std::max(0.0, s - 0.7) * 0.0933) * s * s);
    const double xt = edgeLegacy ? std::min(t * x0, 0.5 - 0.15 * s) : std::min({t * x0, std::max(0.35, 1 - t * x0), 0.5 - 0.15 * s, 0.49});
    auto G = [&](double x) { const double u = sq(x / x0); return u * u / (sq(1 - u) + 2 * u * s); };
    const double pp[3] = {phi(xt, 1.0), phi(0.2 * xt, 1.0), 1.0}, g[3] = {G(xt), G(0.2 * xt), G(xN)};
    Mat5 M{}; Vec5 r{}, x{};
    for (int i = 0; i < 3; ++i) { M[size_t(i)][0] = pp[i] * pp[i]; M[size_t(i)][1] = -g[i] * pp[i]; M[size_t(i)][2] = -g[i] * pp[i] * pp[i]; r[size_t(i)] = g[i]; }
    solve(M, r, x, 3);
    const auto a = minphase(1.0, x[1], x[2]);
    const double k = std::sqrt(std::max(x[0], 0.0) / 16) * std::abs(a[0] + a[1] + a[2]) / a[0];
    return {k, -2 * k, k, a[1] / a[0], a[2] / a[0]};
}
Biquad lcSec(double f0, double Qs, double fs, bool legacy, bool tabled, bool edgeLegacy) {
    double Qu = Qs * std::sqrt(2.0);
    if (!legacy && !tabled && Qu > 1 + 1e-9 && (Qu < 2 || !edgeLegacy)) return lcGentle(f0, Qu, fs, edgeLegacy);
    if (!legacy && Qu > 1 + 1e-12) return lcResonant(f0, Qs, fs);
    auto G = [&](double f) { double u = sq(f / f0); return u * u / (sq(1 - u) + u / (Qs * Qs)); };
    double K, d1, d2;
    if (Qu <= 1 + 1e-12) {
        double c = std::min(f0, 0.35 * fs), rr = std::clamp(0.3028 - 0.02569 / (Qu * Qu), 0.02, 0.2);
        Pt pts[3] = {{c, G(c)}, {rr * c, G(rr * c)}, {fs / 2, G(fs / 2)}};
        Mat5 M{}; Vec5 r{}, x{};
        for (int i = 0; i < 3; ++i) {
            double p = pts[i].f >= fs / 2 ? 1.0 : phi(pts[i].f, fs);
            M[size_t(i)][0] = p * p; M[size_t(i)][1] = -pts[i].G * p; M[size_t(i)][2] = -pts[i].G * p * p; r[size_t(i)] = pts[i].G;
        }
        solve(M, r, x, 3); K = x[0]; d1 = x[1]; d2 = x[2];
    } else {  // approximation (open): low-frequency asymptote + analog peak with zero slope
        K = std::pow(fs / (kPi * f0), 4);
        double pk = std::min(f0 / std::sqrt(1 - 1 / (2 * Qs * Qs)), 0.4999 * fs), p0 = phi(pk, fs), G0 = G(pk);
        Mat5 M{}; Vec5 r{}, x{};
        M[0][0] = G0 * p0; M[0][1] = G0 * p0 * p0; r[0] = K * p0 * p0 - G0;
        M[1][0] = G0; M[1][1] = 2 * G0 * p0; r[1] = 2 * K * p0;
        solve(M, r, x, 2); d1 = x[0]; d2 = x[1];
    }
    auto a = minphase(1.0, d1, d2); double a0 = a[0]; for (auto& v : a) v /= a0;
    double k = std::sqrt(std::max(K, 0.0) / 16) * std::abs(a[0] + a[1] + a[2]);
    Biquad q; q.b0 = k; q.b1 = -2 * k; q.b2 = k; q.a1 = a[1]; q.a2 = a[2];
    return q;
}
Biquad cut6(bool high, double f0, double fs) {
    if (high && f0 / fs < tables::hc6_xu) {
        // very low f0: the zeros and the second pole follow measured tables (the first zero sits at Nyquist below hc6_xl);
        // the gain and the first pole then match DC and 0.45 fs exactly
        const double x = std::max(f0 / fs, 1e-7);
        double z1 = -1, z2, p2;
        if (x < tables::hc6_xl) { z2 = DEQ_TABLE(hc6_z2lo, x); p2 = DEQ_TABLE(hc6_p2lo, x); }
        else { z1 = DEQ_TABLE(hc6_z1hi, x); z2 = DEQ_TABLE(hc6_z2hi, x); p2 = DEQ_TABLE(hc6_p2hi, x); }
        const double w = 0.9 * kPi, c = std::cos(w), G = 1 / (1 + sq(0.45 / x));
        const cd e = std::polar(1.0, -w);
        const double A = std::norm((1.0 - z1 * e) * (1.0 - z2 * e)) * sq(1 - p2) / (sq(1 - z1) * sq(1 - z2) * std::norm(1.0 - p2 * e));
        // (A - G) p1^2 - 2 (A - G c) p1 + (A - G) = 0: roots p and 1/p, the one inside the unit circle
        const double qa = A - G, qb = -2 * (A - G * c), disc = std::max(qb * qb - 4 * qa * qa, 0.0);
        const double r = (-qb - std::copysign(std::sqrt(disc), qb)) / (2 * qa), p1 = std::abs(r) < 1 ? r : 1 / r;
        const double k = (1 - p1) * (1 - p2) / ((1 - z1) * (1 - z2));
        Biquad b; b.b0 = k; b.b1 = -k * (z1 + z2); b.b2 = k * z1 * z2; b.a1 = -(p1 + p2); b.a2 = p1 * p2;
        return b;
    }
    if (high) {
        const double z1 = -0.667164, z2 = -0.091036; double N[3] = {1, -(z1 + z2), z1 * z2};
        auto G = [&](double f) { return 1 / (1 + sq(f / f0)); };
        Pt pts[3] = {{1e-7 * f0, G(1e-7 * f0)}, {0.45 * fs, G(0.45 * fs)}, {fs / 2, G(fs / 2)}};
        return fixedNum(N, pts, fs);
    }
    const double z2 = -0.585711; double N[3] = {1, -(1 + z2), z2};
    auto G = [&](double f) { double u = sq(f / f0); return u / (1 + u); };
    Pt pts[3] = {{0.045 * fs, G(0.045 * fs)}, {0.45 * fs, G(0.45 * fs)}, {fs / 2, G(fs / 2)}};
    return fixedNum(N, pts, fs);
}

}  // namespace

// ================================================================== public
int slopeOrder(Slope s) {
    switch (s) {
        case Slope::s6: return 1; case Slope::s12: return 2; case Slope::s18: return 3; case Slope::s24: return 4;
        case Slope::s30: return 5; case Slope::s36: return 6; case Slope::s48: return 8; case Slope::s72: return 12;
        case Slope::s96: return 16; case Slope::Brickwall: return 0;
    }
    return 2;
}

static void bellSystem(double f0, double g, double Q, double fs, Mat5& M, Vec5& r, double& p0, BellCache* cache = nullptr, bool edgeLegacy = true) {
    double x = f0 / fs, Qp = Q / std::sqrt(2.0), A = std::exp(g * 0.057564627324851145);  // 10^(g/40)
    auto G = [&](double f) { double u = sq(f / f0); return (sq(1 - u) + u * sq(A / Qp)) / (sq(1 - u) + u * sq(1 / (A * Qp))); };
    BellCache local;
    BellCache& c = cache ? *cache : local;
    if (!(c.f0 == f0 && c.Q == Q && c.fs == fs && c.edge == edgeLegacy)) {
        // the gain-independent parts: matching frequencies, floor tables and the points' phi (as rows5 computes them)
        c.edge = edgeLegacy;
        // near and above Nyquist the two lower points follow min(f0, fs / 2) and the centre point stops at 0.49 fs
        c.fl = edgeLegacy ? f0 : std::min(f0, 0.5 * fs); c.fc = edgeLegacy ? f0 : std::min(f0, 0.49 * fs);
        c.r1 = std::clamp(1 - 1 / Q - 2500 * std::pow(std::max(0.0, c.fl / fs - 0.4), 4), 0.2, 0.9); c.r2 = 1 - 0.05 * (1 - c.r1);
        c.fa = std::min(std::max(0.9 * fs / 2, 1.2 * f0), fs / 2);
        c.e0 = DEQ_TABLE(bell_floor_e0, x); c.k = DEQ_TABLE(bell_floor_k, x);
        const double fr[5] = {1e-9 * f0, c.fc, c.r1 * c.fl, c.r2 * c.fl, fs / 2};
        c.p0 = phi(c.fc, fs);
        for (int i = 0; i < 5; ++i) c.pn[i] = (fr[i] >= fs / 2 ? 1.0 : phi(fr[i], fs)) / c.p0;
        // bellSolve: N(p_i) = G_i D(p_i) at the five points with N, D quadratic (D(0) = 1). A quadratic has zero third
        // divided differences, so the two over points {0,1,2,3} and {1,2,3,4} of G_i D(p_i) vanish: two linear equations
        // in the two denominator coefficients with weights fixed by the points. N then follows through points 0, 1, 4.
        const double* p = c.pn;
        for (int i = 0; i < 4; ++i) {
            double d1 = 1, d2 = 1;
            for (int j = 0; j < 4; ++j) if (j != i) { d1 *= p[i] - p[j]; d2 *= p[i + 1] - p[j + 1]; }
            c.w1[i] = 1 / d1; c.w2[i] = 1 / d2;
        }
        const int ix[3] = {0, 1, 4};
        for (int a = 0; a < 3; ++a) {
            const double pj = p[ix[(a + 1) % 3]], pk = p[ix[(a + 2) % 3]], den = (p[ix[a]] - pj) * (p[ix[a]] - pk);
            c.lc[a][0] = pj * pk / den; c.lc[a][1] = -(pj + pk) / den; c.lc[a][2] = 1 / den;
        }
        c.f0 = f0; c.Q = Q; c.fs = fs;
    }
    const double r1 = c.r1, r2 = c.r2;
    double An = G(c.fa);
    if (g < 0) {
        double Gl = A * A;  // 10^(g/20)
        double t = c.e0 - c.k * Gl * Q * Q;
        An = std::max(An, Gl * Gl + t * (1 - Gl * Gl));
    }
    const double Gs[5] = {G(1e-9 * f0), G(c.fc), G(r1 * c.fl), G(r2 * c.fl), An};
    p0 = c.p0;
    for (int i = 0; i < 5; ++i) {
        const double p = c.pn[i];
        M[size_t(i)] = {1, p, p * p, -Gs[i] * p, -Gs[i] * p * p};
        r[size_t(i)] = Gs[i];
    }
}
// the five-point system of bellSystem from the cached weights (r holds the gains G_i); false if degenerate
static bool bellSolve(const BellCache& c, const Vec5& r, Vec5& x) {
    if (c.f0 < 6e-4 * c.fs) return false;  // very low bells: the points crowd together, the pivoting solve keeps its exact rounding
    const double* p = c.pn;
    double s0 = 0, s1 = 0, s2 = 0, t0 = 0, t1 = 0, t2 = 0;
    for (int i = 0; i < 4; ++i) {
        const double u = c.w1[i] * r[size_t(i)], v = c.w2[i] * r[size_t(i + 1)];
        s0 += u; s1 += u * p[i]; s2 += u * p[i] * p[i];
        t0 += v; t1 += v * p[i + 1]; t2 += v * p[i + 1] * p[i + 1];
    }
    const double det = s1 * t2 - s2 * t1;
    if (!(std::abs(det) > 1e-300)) return false;
    const double c3 = (-s0 * t2 + s2 * t0) / det, c4 = (-s1 * t0 + s0 * t1) / det;
    const int ix[3] = {0, 1, 4};
    x = {0, 0, 0, c3, c4};
    for (int a = 0; a < 3; ++a) {
        const double q = p[ix[a]], n = r[size_t(ix[a])] * (1 + c3 * q + c4 * q * q);
        x[0] += n * c.lc[a][0]; x[1] += n * c.lc[a][1]; x[2] += n * c.lc[a][2];
    }
    for (double v : x) if (!std::isfinite(v)) return false;
    return true;
}
static void bellSolveOr(const BellCache& c, Mat5& M, Vec5& r, Vec5& x) { if (!bellSolve(c, r, x)) solve(M, r, x); }
Design bell(double f0, double g, double Q, double fs, BellCache* cache, bool edgeLegacy) {
    Mat5 M; Vec5 r, xx{}; double p0;
    BellCache local; BellCache& bc = cache ? *cache : local;
    bellSystem(f0, g, Q, fs, M, r, p0, &bc, edgeLegacy);
    bellSolveOr(bc, M, r, xx);
    Design d; push(d, fromC(scaleC(xx, p0))); return d;
}

Design shelf(bool high, double f0, double g, double Q, double fs, int order, bool legacy, bool edgeLegacy) {
    Design d;
    if (order <= 1) { push(d, shelf6(high, f0, g, fs)); return d; }
    double qs[8]; int m = butterQs(order, qs);
    qs[m - 1] *= std::pow(Q, kPsh);
    for (int i = m - 1; i >= 0; --i) {  // highest Q first (section order matters while coefficients change)
        double qu = std::pow(std::sqrt(2.0) * qs[i], 1 / kPsh);
        if (std::abs(qu - 1) < 1e-9) qu = 1.0;
        push(d, shelf12(high, f0, 2 * g / order, qu, fs, legacy, edgeLegacy));
    }
    if (order % 2) push(d, shelf6(high, f0, g / order, fs));
    return d;
}

static Design brickwall(bool high, double f0, double fs, bool legacyPairs, bool edgeLegacy) {
    // high cut = elliptic low-pass, low cut = elliptic high-pass. Sections from the lowest pole Q up; each pole pair
    // takes the zero pair nearest to it (the sharpest pole the zero just above the band edge) - measured from frequency
    // ramps, where the pairing decides what the section states carry over (model 10; earlier models paired in reverse)
    const bool lp = high;
    Design d;
    double t = std::tan(kPi * f0 / fs);
    if (!edgeLegacy && (t > 200 || f0 >= 0.5 * fs)) t = 200;  // the edge stops at 0.4984 fs
    for (int i = 0; i < tables::ell_pairs; ++i) {
        const int iz = legacyPairs ? i : tables::ell_pairs - 1 - i;
        // analog prototype section: (s^2 + wz^2) / (s^2 - 2 Re(p) s + |p|^2)
        double wz2 = sq(tables::ell_zero_im[iz]);
        double pr = tables::ell_pole_re[i], pi = tables::ell_pole_im[i], pm2 = pr * pr + pi * pi;
        double nb0, nb1, nb2, da0, da1, da2;
        if (lp) {  // s -> (1 - z^-1) / (t (1 + z^-1))
            double it = 1 / t, it2 = it * it;
            nb0 = it2 + wz2; nb1 = 2 * (wz2 - it2); nb2 = it2 + wz2;
            da0 = it2 - 2 * pr * it + pm2; da1 = 2 * (pm2 - it2); da2 = it2 + 2 * pr * it + pm2;
        } else {  // low-pass to high-pass: s -> t (1 + z^-1) / (1 - z^-1)
            double t2 = t * t;
            nb0 = t2 + wz2; nb1 = 2 * (t2 - wz2); nb2 = t2 + wz2;  // t^2 (1+z^-1)^2 + wz^2 (1-z^-1)^2
            da0 = t2 - 2 * pr * t + pm2; da1 = 2 * (t2 - pm2); da2 = t2 + 2 * pr * t + pm2;
        }
        Biquad q; q.b0 = nb0 / da0; q.b1 = nb1 / da0; q.b2 = nb2 / da0; q.a1 = da1 / da0; q.a2 = da2 / da0;
        // unity at DC (low-pass) or Nyquist (high-pass): passband peak of the ripple sits at 0..+0.025 dB overall
        double num = lp ? q.b0 + q.b1 + q.b2 : q.b0 - q.b1 + q.b2, den = lp ? 1 + q.a1 + q.a2 : 1 - q.a1 + q.a2;
        double s = den / num; q.b0 *= s; q.b1 *= s; q.b2 *= s;
        push(d, q);
    }
    return d;
}

Design cut(bool high, double f0, double Q, double fs, int order, bool legacyBrickwall, bool legacyLowCut, bool uncappedQ, bool edgeLegacy) {
    if (order == 0) return brickwall(high, f0, fs, legacyBrickwall, edgeLegacy);
    Design d;
    if (order >= 2) {
        double qs[8]; int m = butterQs(order, qs);
        qs[m - 1] *= Q;
        if (!uncappedQ) qs[m - 1] = std::min(qs[m - 1], 20 * std::sqrt(2.0));  // a section is never sharper than the 12 dB/oct one at Q 40
        for (int i = m - 1; i >= 0; --i) push(d, high ? hcSec(f0, qs[i], fs, edgeLegacy || uncappedQ) : lcSec(f0, qs[i], fs, legacyLowCut, uncappedQ, edgeLegacy || uncappedQ));  // highest Q first
    }
    if (order % 2) push(d, cut6(high, f0, fs));
    return d;
}

static bool notchPastEdge(double x, double Qp, Biquad& b);
Design notch(double f0, double Q, double fs, bool edgeLegacy) {
    double x = f0 / fs, Qp = Q / std::sqrt(2.0);
    if (!edgeLegacy && x > 0.490432) {  // the points stop at 0.49 fs
        Biquad b;
        if (notchPastEdge(x, Qp, b)) { Design d; push(d, b); return d; }
    }
    double rr = 1 - std::exp(DEQ_TABLE(notch_zr, x)) * x * x, th = 2 * kPi * x * (1 + DEQ_TABLE(notch_za, x) * x * x);
    double N[3] = {1, -2 * rr * std::cos(th), rr * rr};
    if (!edgeLegacy && x > 0.37) {  // the zeros bend where 1.2 f0 reaches 0.475 fs and fs / 2, and become real at the edge
        const double c2 = 1 - DEQ_TABLE(notch_hp, x), sum = (1 + DEQ_TABLE(notch_hs, x)) * 4 * sq(std::sin(kPi * x));
        N[1] = sum - 1 - c2; N[2] = c2;
    }
    auto G = [&](double f) { double u = sq(f / f0); return sq(1 - u) / (sq(1 - u) + u / (Qp * Qp)); };
    double fa = std::min(std::max(1.2 * f0, 0.475 * fs), 0.5 * fs);
    Pt pts[3] = {{1e-6 * f0, G(1e-6 * f0)}, {1e-3 * f0, G(1e-3 * f0)}, {fs / 2, G(fa)}};
    Design d; push(d, fixedNum(N, pts, fs)); return d;
}

// Band-pass section: zeros at DC and z2, denominator from the low-frequency asymptote n0 (|H|^2 ~ n0 phi) and three points.
template <class F> static Biquad bpSection(const F& G, double n0, double fr, double eps, double fa, double fs, bool edgeLegacy) {
    Mat5 M{}; Vec5 r{}, x{};
    M[0] = {1, 0, 0, 0, 0}; r[0] = n0;
    const bool past = !edgeLegacy && fr > 0.49 * fs;  // past the edge the points stop short of Nyquist, as in bpResonance
    const double f1 = past ? 0.49 * fs : fr, f2 = past ? std::min((1 - eps) * std::min(fr, 0.5 * fs), 0.48755 * fs) : (1 - eps) * fr;
    Pt pts[3] = {{f1, G(f1)}, {f2, G(f2)}, {fs / 2, G(fa)}};
    for (int i = 0; i < 3; ++i) {
        double p = pts[i].f >= fs / 2 ? 1.0 : phi(pts[i].f, fs);
        M[size_t(i + 1)] = {p, p * p, -pts[i].G * p, -pts[i].G * p * p, 0}; r[size_t(i + 1)] = pts[i].G;
    }
    const Mat5 M0 = M; const Vec5 r0 = r;
    solve(M, r, x, 4);
    if (!edgeLegacy && (x[0] + x[1] <= 0 || 1 + x[2] + x[3] <= 0)) {  // no solution: the denominator sum is given instead of Nyquist
        M = M0; r = r0;
        const double de = std::max(eps - 0.025, 0.0);
        M[3] = {0, 0, 1, 1, 0}; r[3] = -0.016 + de * (39.3 + 14.0 * de);
        solve(M, r, x, 4);
    }
    double m0 = x[0], m1 = x[1], d1 = x[2], d2 = x[3];
    double R = m0 / m1, c = 2 + 4 * R, z2 = (-c + std::sqrt(c * c - 4)) / 2;
    if (std::abs(z2) > 1) z2 = 1 / z2;
    auto a = minphase(1.0, d1, d2); double a0 = a[0]; for (auto& v : a) v /= a0;
    double k = std::sqrt(m0 / (4 * sq(1 + z2))) * std::abs(a[0] + a[1] + a[2]);
    Biquad q; q.b0 = k; q.b1 = k * (z2 - 1); q.b2 = -k * z2; q.a1 = a[1]; q.a2 = a[2];
    return q;
}

static Design bandPassEps(double f0, double Q, double fs, double eps, bool edgeLegacy = true) {
    const double Qp = Q / std::sqrt(2.0);
    auto G = [&](double f) { double u = sq(f / f0); return (u / (Qp * Qp)) / (sq(1 - u) + u / (Qp * Qp)); };
    const double fa = std::min(std::max(1.25 * f0, 0.425 * fs), 0.5 * fs);
    Design d; push(d, bpSection(G, sq(fs / (kPi * f0 * Qp)), f0, eps, fa, fs, edgeLegacy)); return d;
}
// distance of the second matching point below the centre, relative (models up to 11: without the sum)
static double bpEps(double Q) { return (Q < 1 ? 0.5 * sq(1 - Q) : 0.0) + 0.001; }
static double bpEpsOld(double Q) { return Q < 1 ? std::max(0.5 * sq(1 - Q), 0.001) : 0.001; }
Design bandPass(double f0, double Q, double fs, bool edgeLegacy) { return bandPassEps(f0, Q, fs, bpEps(Q), edgeLegacy); }

// Higher orders of the notch and the band pass: Butterworth band stop / band pass of order M = slope / 12 dB/oct, built
// from the matched second-order section H1 = N / D itself: with |H1|^2 = 1 / (1 + W^2), W^2 = (|D|^2 - |N|^2) / |N|^2,
// |H_M|^2 = |N|^2M / (|N|^2M + (|D|^2 - |N|^2)^M). The numerator is N repeated M times; the denominator, a polynomial of
// degree 2M in phi = sin^2(w/2) that is positive on [0, 1], is split into M minimum-phase sections, so the result is
// stable by construction and equals the single section for M = 1.
namespace {
struct Poly { double c[17]{}; int deg = 0; };
Poly polyMul(const Poly& a, const Poly& b) {
    Poly r; r.deg = a.deg + b.deg;
    for (int i = 0; i <= a.deg; ++i) for (int j = 0; j <= b.deg; ++j) r.c[i + j] += a.c[i] * b.c[j];
    return r;
}
Poly powerPoly(const Biquad& q, bool num) {  // |b0 + b1 z^-1 + b2 z^-2|^2 as a quadratic in phi
    double b0 = num ? q.b0 : 1.0, b1 = num ? q.b1 : q.a1, b2 = num ? q.b2 : q.a2;
    Poly p; p.deg = 2;
    p.c[0] = sq(b0 + b1 + b2); p.c[1] = -4 * (b0 * b1 + 4 * b0 * b2 + b1 * b2); p.c[2] = 16 * b0 * b2;
    return p;
}
cd polyAt(const Poly& p, cd x) { cd v = p.c[p.deg]; for (int i = p.deg - 1; i >= 0; --i) v = v * x + p.c[i]; return v; }
// all roots (Aberth iteration), deg <= 16
int polyRoots(const Poly& p, cd* r) {
    const int n = p.deg;
    Poly d; d.deg = n - 1; for (int i = 1; i <= n; ++i) d.c[i - 1] = i * p.c[i];
    double rad = 0; for (int i = 0; i < n; ++i) rad = std::max(rad, std::pow(std::abs(p.c[i] / p.c[n]), 1.0 / (n - i)));
    rad = std::max(rad, 1e-6);
    for (int k = 0; k < n; ++k) r[k] = std::polar(rad, 2 * kPi * (k + 0.25) / n);
    for (int it = 0; it < 500; ++it) {
        double mv = 0;
        for (int k = 0; k < n; ++k) {
            cd f = polyAt(p, r[k]), df = polyAt(d, r[k]);
            if (f == cd(0)) continue;
            cd ratio = f / df, s = 0;
            for (int j = 0; j < n; ++j) if (j != k) s += 1.0 / (r[k] - r[j]);
            cd w = ratio / (1.0 - ratio * s);
            r[k] -= w; mv = std::max(mv, std::abs(w) / std::max(1.0, std::abs(r[k])));
        }
        if (mv < 1e-15) break;
    }
    return n;
}
}  // namespace

// split a polynomial in phi that is positive on [0, 1] into monic minimum-phase sections 1 + a1 z^-1 + a2 z^-2
// (rad = largest root radius of each section); returns the number of sections
// principal square root and division of complex numbers without the overflow guards of the library versions (the values
// here are moderate): the same results to the last bits, several times faster (the design runs every 32 samples in
// dynamic bands)
static inline cd csqrt(cd z) { return csqrtFast(z); }
static inline cd cdiv(cd a, cd b) {
    const double d = b.real() * b.real() + b.imag() * b.imag();
    return {(a.real() * b.real() + a.imag() * b.imag()) / d, (a.imag() * b.real() - a.real() * b.imag()) / d};
}
static int phiSectionsOf(const cd* rt, int n, Biquad* out, double* rad);
static int phiSections(const Poly& Q, Biquad* out, double* rad) {
    cd rt[16]; const int n = polyRoots(Q, rt);
    return phiSectionsOf(rt, n, out, rad);
}
// the same from the roots in phi
static int phiSectionsOf(const cd* rt, int n, Biquad* out, double* rad) {
    // each root in phi maps to a z-plane pole inside the unit circle (t = 2 - 4 phi, z + 1/z = t)
    cd zr[16];
    for (int k = 0; k < n; ++k) {
        cd t = 2.0 - 4.0 * rt[k], dd = csqrt(t * t - 4.0);
        cd z1 = (t + dd) / 2.0, z2 = (t - dd) / 2.0;
        zr[k] = std::norm(z1) <= std::norm(z2) ? z1 : z2;
        const double rz = std::sqrt(std::norm(zr[k]));  // round-off guard for extreme settings (very high Q next to Nyquist)
        if (rz > 0.9999999) zr[k] *= 0.9999999 / rz;
    }
    // pair conjugate poles; real poles pairwise (sorted)
    bool used[16]{}; int ns = 0;
    int cidx[16], nc = 0; double reals[16]; int nr = 0;
    for (int k = 0; k < n; ++k) {
        if (std::abs(zr[k].imag()) < 1e-9 * std::max(1.0, std::sqrt(std::norm(zr[k])))) { reals[nr++] = zr[k].real(); used[k] = true; }
        else cidx[nc++] = k;
    }
    for (int i = 0; i < nc; ++i) {
        int k = cidx[i]; if (used[k] || zr[k].imag() < 0) continue;
        used[k] = true;
        int j = -1; double best = 1e300;
        for (int m = 0; m < nc; ++m) { int l = cidx[m]; if (!used[l]) { double e = std::norm(zr[l] - std::conj(zr[k])); if (e < best) { best = e; j = l; } } }
        if (j >= 0) used[j] = true;
        if (ns < 8) { Biquad q; q.a1 = -2 * zr[k].real(); q.a2 = std::norm(zr[k]); out[ns] = q; rad[ns] = std::sqrt(std::norm(zr[k])); ++ns; }
    }
    // unmatched complex roots with negative imaginary part (pair partner lost to round-off): treat as their conjugates
    for (int i = 0; i < nc; ++i) {
        int k = cidx[i]; if (used[k]) continue;
        used[k] = true;
        if (ns < 8) { Biquad q; q.a1 = -2 * zr[k].real(); q.a2 = std::norm(zr[k]); out[ns] = q; rad[ns] = std::sqrt(std::norm(zr[k])); ++ns; }
    }
    std::sort(reals, reals + nr);
    for (int i = 0; i + 1 < nr && ns < 8; i += 2) {
        Biquad q; q.a1 = -(reals[i] + reals[i + 1]); q.a2 = reals[i] * reals[i + 1]; out[ns] = q;
        rad[ns] = std::max(std::abs(reals[i]), std::abs(reals[i + 1])); ++ns;
    }
    return ns;
}

static Design butterOf(const Biquad& h1, int M, double phiRef) {
    Design d;
    if (M <= 1) { push(d, h1); return d; }
    Poly PN = powerPoly(h1, true), PD = powerPoly(h1, false), W; W.deg = 2;
    for (int i = 0; i <= 2; ++i) W.c[i] = PD.c[i] - PN.c[i];
    Poly A = PN, B = W;
    for (int i = 1; i < M; ++i) { A = polyMul(A, PN); B = polyMul(B, W); }
    Poly Q; Q.deg = 2 * M; for (int i = 0; i <= Q.deg; ++i) Q.c[i] = A.c[i] + B.c[i];
    Biquad out[8]; double rad[8];
    const int ns = phiSections(Q, out, rad);
    // numerators: the single section's numerator in every section; overall gain from |H_M|^2 at phiRef
    auto ev = [](const Poly& p, double x) { double v = 0; for (int i = p.deg; i >= 0; --i) v = v * x + p.c[i]; return v; };
    // |H_M|^2 = 1 / (1 + (W / |N|^2)^M), from the single section (well conditioned, unlike the expanded polynomials)
    const double wr0 = std::max(ev(W, phiRef) / ev(PN, phiRef), 0.0);
    const double target = 1 / std::sqrt(1 + std::pow(wr0, M));
    const double wref = 2 * std::asin(std::sqrt(std::clamp(phiRef, 0.0, 1.0)));
    const cd e1 = std::polar(1.0, -wref), e2 = std::polar(1.0, -2 * wref);
    double have = 1;
    for (int i = 0; i < ns; ++i)
        have *= std::abs(h1.b0 + h1.b1 * e1 + h1.b2 * e2) / std::abs(1.0 + out[i].a1 * e1 + out[i].a2 * e2);
    const double k = ns > 0 && have > 0 ? std::pow(target / have, 1.0 / ns) : 1.0;
    int idx[8]; for (int i = 0; i < ns; ++i) idx[i] = i;
    std::sort(idx, idx + ns, [&](int x, int y) { return rad[x] > rad[y]; });
    for (int i = 0; i < ns; ++i) {
        Biquad q = out[idx[i]]; q.b0 = h1.b0 * k; q.b1 = h1.b1 * k; q.b2 = h1.b2 * k;
        push(d, q);
    }
    return d;
}

// Higher orders of the bell: with the matched bell section H1 (power P1 = |N|^2 / |D|^2, centre power G) written as
// P1 = (X + G) / (X + 1), the order-M bell is P_M = (sqrt(G) Y^M + G) / (sqrt(G) Y^M + 1), Y = X / sqrt(G): the points
// at half the gain (in dB) stay where they are, the top gets flatter and the skirts steeper (measured). Numerator and
// denominator are polynomials of degree 2M in phi, each split into M minimum-phase sections.
// e^(i pi (2k + 1) / M), computed once per (M, k) (M <= 8)
// (filled when the library loads: a function-local static would be built on first use, under a lock, on the audio thread)
struct UnitRoots { cd v[9][8]; UnitRoots() { for (int m = 1; m <= 8; ++m) for (int j = 0; j < m; ++j) v[m][j] = std::polar(1.0, kPi * (2.0 * j + 1.0) / m); } };
static const UnitRoots kUnitRoots;
static cd unitRoot(int M, int k) { return kUnitRoots.v[M][k]; }
static Design bellNFrom(const Vec5& c, double f0, double g, double Q, double fs, int M, bool iterRoots);
static Vec5 bellC(double f0, double g, double Q, double fs, BellCache* cache) {  // the bell's power coefficients
    Mat5 Mx; Vec5 r, xx{}; double p0;
    BellCache local; BellCache& bc = cache ? *cache : local;
    bellSystem(f0, g, Q, fs, Mx, r, p0, &bc);
    bellSolveOr(bc, Mx, r, xx);
    return scaleC(xx, p0);
}
Design bellN(double f0, double g, double Q, double fs, int M, bool iterRoots, BellCache* cache) {
    return bellNFrom(bellC(f0, g, Q, fs, cache), f0, g, Q, fs, M, iterRoots);
}
// x^(1/M) for the orders the bells use, by square and cube roots (cheaper than pow)
static double rootM(double x, int M) {
    switch (M) {
        case 1: return x;
        case 2: return std::sqrt(x);
        case 3: return std::cbrt(x);
        case 4: return std::sqrt(std::sqrt(x));
        case 6: return std::cbrt(std::sqrt(x));
        case 8: return std::sqrt(std::sqrt(std::sqrt(x)));
        default: return std::pow(x, 1.0 / M);
    }
}
// c: the one-section bell as power coefficients (numerator c0 + c1 phi + c2 phi^2, denominator 1 + c3 phi + c4 phi^2);
// the steep bell needs only these (the section itself only as the fallback), so no spectral factoring here
static Design bellNFrom(const Vec5& c, double f0, double g, double Q, double fs, int M, bool iterRoots) {
    (void)Q;
    auto oneSection = [&] { Design d; push(d, fromC(c)); return d; };
    if (M <= 1) return oneSection();
    const double rg = std::exp(g * 0.11512925464970229), G = rg * rg;  // 10^(g/20), 10^(g/10)
    Poly PN, PD; PN.deg = PD.deg = 2;
    PN.c[0] = c[0]; PN.c[1] = c[1]; PN.c[2] = c[2]; PD.c[0] = 1.0; PD.c[1] = c[3]; PD.c[2] = c[4];
    Poly a, b; a.deg = b.deg = 2;
    for (int i = 0; i <= 2; ++i) { a.c[i] = G * PD.c[i] - PN.c[i]; b.c[i] = rg * (PN.c[i] - PD.c[i]); }
    Biquad zs[8], ps[8]; double rz[8], rp[8];
    // the roots in closed form (no iterative root finder, so a moving gain costs little): rg a^M + G b^M = 0 means
    // (a / b)^M = -rg, i.e. a - c b = 0 for the M values c = rg^(1/M) e^(i pi (2k + 1) / M) - one quadratic each;
    // for the denominator (a / b)^M = -1 / rg
    // the root k and the root M - 1 - k are complex conjugates, so each pair of quadratics gives two sections directly
    // (pole z and its conjugate); for odd M the middle quadratic is real and gives one section
    auto toPole = [](cd r) {
        const cd t = 2.0 - 4.0 * r, dd = csqrt(t * t - 4.0);
        const cd z1 = (t + dd) / 2.0, z2 = (t - dd) / 2.0;
        cd z = std::norm(z1) <= std::norm(z2) ? z1 : z2;
        const double nz2 = std::norm(z);
        if (nz2 > 0.9999999 * 0.9999999) z *= 0.9999999 / std::sqrt(nz2);  // round-off guard, as in phiSectionsOf (root only when it acts)
        return z;
    };
    auto closedSections = [&](double mag, Biquad* out, double* rad) {
        int ns = 0;
        const double cm = rootM(mag, M);
        for (int k = 0; k <= M - 1 - k; ++k) {
            const cd c = k == M - 1 - k ? cd(-cm, 0.0) : cm * unitRoot(M, k);
            const cd q2 = a.c[2] - c * b.c[2], q1 = a.c[1] - c * b.c[1], q0 = a.c[0] - c * b.c[0];
            if (std::norm(q2) < 1e-24 * sq(std::sqrt(std::norm(q1)) + std::sqrt(std::norm(q0)))) return -1;
            const cd dsc = csqrt(q1 * q1 - 4.0 * q2 * q0);
            // the root of larger size from the sign-matched sum, the other from the product (no cancellation)
            const cd s1 = std::norm(-q1 + dsc) >= std::norm(-q1 - dsc) ? -q1 + dsc : -q1 - dsc;
            if (std::norm(s1) == 0) return -1;
            const cd r[2] = {cdiv(s1, 2.0 * q2), cdiv(2.0 * q0, s1)};
            if (k == M - 1 - k) {  // real quadratic: its two roots make one section (as phiSectionsOf would make it)
                const cd z0 = toPole(r[0]), z1 = toPole(r[1]);
                auto isReal = [](cd z) { return std::abs(z.imag()) < 1e-9 * std::max(1.0, std::sqrt(std::norm(z))); };
                const bool re0 = isReal(z0), re1 = isReal(z1);
                Biquad q;
                if (re0 && re1) {
                    const double u = std::min(z0.real(), z1.real()), v = std::max(z0.real(), z1.real());
                    q.a1 = -(u + v); q.a2 = u * v; rad[ns] = std::max(std::abs(u), std::abs(v));
                } else if (!re0 && !re1) {
                    const cd z = z0.imag() > 0 ? z0 : z1.imag() > 0 ? z1 : z0;
                    q.a1 = -2 * z.real(); q.a2 = std::norm(z); rad[ns] = 0;  // radii are not used on this path
                } else {
                    const int m = phiSectionsOf(r, 2, out + ns, rad + ns);
                    if (m != 1) return -1;
                    ns += 1;
                    continue;
                }
                out[ns] = q; ++ns;
                continue;
            }
            for (const cd& v : r) {
                const cd z = toPole(v);
                Biquad q; q.a1 = -2 * z.real(); q.a2 = std::norm(z);
                out[ns] = q; rad[ns] = 0; ++ns;
            }
        }
        return ns;
    };
    int nz = -1, np = -1;
    if (! iterRoots && std::abs(g) > 1e-6) {
        nz = closedSections(rg, zs, rz);
        np = closedSections(1.0 / rg, ps, rp);
    }
    if (nz != M || np != M) {
        Poly A = a, B = b;
        for (int i = 1; i < M; ++i) { A = polyMul(A, a); B = polyMul(B, b); }
        Poly Nm, Dm; Nm.deg = Dm.deg = 2 * M;
        for (int i = 0; i <= 2 * M; ++i) { Nm.c[i] = rg * A.c[i] + G * B.c[i]; Dm.c[i] = rg * A.c[i] + B.c[i]; }
        nz = phiSections(Nm, zs, rz);
        np = phiSections(Dm, ps, rp);
    }
    if (nz != M || np != M) return oneSection();
    // pair zeros and poles by angle (each section stays a gentle bell, which keeps round-off low)
    // order by angle = by cosine, descending (no arc cosine needed)
    auto ang = [](const Biquad& q) { const double r = std::sqrt(std::max(q.a2, 1e-300)); return -std::clamp(-q.a1 / (2 * r), -1.0, 1.0); };
    int iz[8], ip[8]; for (int i = 0; i < M; ++i) iz[i] = ip[i] = i;
    std::sort(iz, iz + M, [&](int x, int y) { return ang(zs[x]) < ang(zs[y]); });
    std::sort(ip, ip + M, [&](int x, int y) { return ang(ps[x]) < ang(ps[y]); });
    // overall gain at the centre from the single section (well conditioned)
    auto ev = [](const Poly& p, double x) { double v = 0; for (int i = p.deg; i >= 0; --i) v = v * x + p.c[i]; return v; };
    const double pr = std::min(phi(f0, fs), 1.0);
    const double P1 = ev(PN, pr) / ev(PD, pr);
    const double Y = (G - P1) / (P1 - 1) / rg;
    double YM = 0.0;
    if (std::isfinite(Y)) { YM = 1.0; for (int i = 0; i < M; ++i) YM *= Y; }
    const double target = std::sqrt(std::max((rg * YM + G) / (rg * YM + 1), 1e-30));
    // e^{-i w} at the centre from phi = sin^2(w/2): cos w = 1 - 2 phi, sin w = 2 sqrt(phi (1 - phi))
    const cd e1(1 - 2 * pr, -2 * std::sqrt(std::max(pr * (1 - pr), 0.0))), e2 = e1 * e1;
    double have = 1;
    for (int i = 0; i < M; ++i)
        have *= std::sqrt(std::norm(1.0 + zs[i].a1 * e1 + zs[i].a2 * e2) / std::norm(1.0 + ps[i].a1 * e1 + ps[i].a2 * e2));
    const double k = have > 0 ? rootM(target / have, M) : 1.0;
    Design d;
    for (int i = 0; i < M; ++i) {
        const Biquad& z = zs[iz[i]]; const Biquad& p = ps[ip[i]];
        Biquad q; q.b0 = k; q.b1 = k * z.a1; q.b2 = k * z.a2; q.a1 = p.a1; q.a2 = p.a2;
        push(d, q);
    }
    return d;
}

// 18 and 30 dB/oct on the bell (between orders): a chain of the two neighbouring orders (1 + 2, 2 + 3) sharing the gain,
// the first taking a(|g|) of it (measured; within 0.1 dB up to 12 dB of gain, 0.4 dB at 30 dB - the exact rule is open)
double bellSplitShare(bool five, double g) {
    static const double gs[] = {0.25, 0.5, 1, 2, 3, 4, 6, 8, 10, 12, 15, 18, 21, 24, 27, 30};
    static const double a18[] = {0.5226, 0.5228, 0.5235, 0.5262, 0.5307, 0.5369, 0.5539, 0.5760,
                                 0.6014, 0.6283, 0.6673, 0.7013, 0.7288, 0.7504, 0.7669, 0.7796};
    static const double a30[] = {0.3896, 0.3899, 0.3911, 0.3956, 0.4031, 0.4137, 0.4438, 0.4844,
                                 0.5321, 0.5816, 0.6487, 0.7013, 0.7398, 0.7676, 0.7878, 0.8026};
    const double* a = five ? a30 : a18;
    const double x = std::clamp(std::abs(g), gs[0], gs[15]);
    int i = 0; while (i < 14 && x > gs[i + 1]) ++i;
    const double t = (x - gs[i]) / (gs[i + 1] - gs[i]);
    return a[i] + t * (a[i + 1] - a[i]);
}

// two bells of the same frequency and Q at two gains (the odd-slope chain), designed side by side
static void bellPairC(double f0, double g1, double g2, double Q, double fs, Vec5& c1, Vec5& c2, BellCache* cache) {
    Mat5 M1, M2; Vec5 r1, r2, x1{}, x2{}; double p1, p2;
    BellCache local; BellCache& bc = cache ? *cache : local;
    bellSystem(f0, g1, Q, fs, M1, r1, p1, &bc);
    bellSystem(f0, g2, Q, fs, M2, r2, p2, &bc);
    if (!bellSolve(bc, r1, x1) || !bellSolve(bc, r2, x2)) {
        if (!solve2(M1, r1, x1, M2, r2, x2)) { c1 = bellC(f0, g1, Q, fs, nullptr); c2 = bellC(f0, g2, Q, fs, nullptr); return; }
    }
    c1 = scaleC(x1, p1); c2 = scaleC(x2, p2);
}
static Design bellOdd(double f0, double g, double Q, double fs, int n, bool iterRoots, BellCache* cache) {
    const bool five = n == 5;
    const double a = bellSplitShare(five, g);
    Vec5 s1, s2;
    bellPairC(f0, a * g, (1 - a) * g, Q, fs, s1, s2, cache);
    Design d = bellNFrom(s1, f0, a * g, Q, fs, five ? 2 : 1, iterRoots), e = bellNFrom(s2, f0, (1 - a) * g, Q, fs, five ? 3 : 2, iterRoots);
    for (int i = 0; i < e.n; ++i) push(d, e.sec[size_t(i)]);
    return d;
}

int g_slopeVariant = 0;  // experiment switch (render API): 0 = Butterworth of the matched section, 1/2 = analog sections

static int bwSections(int M, double Qp, bool bandStop, double* wr, double* qr) {
    // each low-pass pole p (upper half plane, or real) gives s^2 + b s + 1 = 0 with b = -1 / (p Qp) (band stop) or
    // b = -p / Qp (band pass). A complex p with its conjugate gives two sections, a real p one section.
    int n = 0;
    for (int k = 0; k < M; ++k) {
        cd p = std::polar(1.0, kPi * (2.0 * k + M + 1) / (2.0 * M));
        if (p.imag() < -1e-12) continue;
        cd b = bandStop ? -1.0 / (p * Qp) : -p / Qp;
        cd d = std::sqrt(b * b - 4.0);
        cd r1 = (-b + d) / 2.0, r2 = (-b - d) / 2.0;
        if (std::abs(p.imag()) <= 1e-12) {
            double w = std::sqrt(std::abs(r1 * r2)), sum = -(r1 + r2).real();
            wr[n] = w; qr[n] = w / sum; ++n;
        } else {
            for (cd r : {r1, r2}) { wr[n] = std::abs(r); qr[n] = std::abs(r) / (-2 * r.real()); ++n; }
        }
    }
    for (int i = 0; i < n; ++i)
        for (int j = i + 1; j < n; ++j)
            if (qr[j] > qr[i]) { std::swap(qr[i], qr[j]); std::swap(wr[i], wr[j]); }
    return n;
}

// Between the Butterworth orders (18 and 30 dB/oct) the notch and the band pass come from a low-pass prototype P(s) with
// "half-order" Butterworth poles and one zero (measured): 18 dB/oct: poles at 150 deg, zero at -sqrt(2); 30 dB/oct: poles
// at 126 deg and -1, zero at -(1 + sqrt(5)) / 2 - the zero puts |P(j1)| at -3 dB. With x = W^2 of the matched single
// section (|H1|^2 = 1 / (1 + x), x = (|D|^2 - |N|^2) / |N|^2), |H|^2 = |P(j sqrt(x))|^2: numerator and denominator are
// polynomials in phi, the denominator split into minimum-phase sections, the numerator the single section's numerator
// (for the zeros at infinity) and one section per prototype zero.
struct Proto { int nz = 0; double z2[4]{}; int nr = 0; double pr2[4]{}; int nc = 0; double c2t[2]{}; };
static Proto halfOrderProto(int n) {
    Proto p;
    if (n == 3) { p.nc = 1; p.c2t[0] = 2 * std::cos(2 * kPi / 6); p.nz = 1; p.z2[0] = 2.0; }
    else { p.nr = 1; p.pr2[0] = 1.0; p.nc = 1; p.c2t[0] = 2 * std::cos(2 * kPi * 54 / 180); p.nz = 1; p.z2[0] = sq((1 + std::sqrt(5.0)) / 2); }
    return p;
}
// 6 dB/oct band pass: the prototype is a half-order ladder (falls at 3 dB/oct over the audio range) of interleaved real
// poles and zeros, measured: poles -1, -5.7015, -34.693, -301.46; zeros -2.3757, -13.783, -93.795, -1463.1
static Proto ladderProto() {
    Proto p;
    const double P[4] = {1.0, 5.7015, 34.693, 301.46}, Z[4] = {2.3757, 13.783, 93.795, 1463.1};
    p.nr = 4; p.nz = 4;
    for (int i = 0; i < 4; ++i) { p.pr2[i] = P[i] * P[i]; p.z2[i] = Z[i] * Z[i]; }
    return p;
}
static Design protoOf(const Biquad& h1, const Proto& P, double phiRef) {
    Design d;
    const Poly PN = powerPoly(h1, true), PD = powerPoly(h1, false);
    Poly Wn, Wd = PN; Wn.deg = 2;
    for (int i = 0; i <= 2; ++i) Wn.c[i] = PD.c[i] - PN.c[i];
    auto lin = [&](double a, double b) { Poly r; r.deg = 2; for (int i = 0; i <= 2; ++i) r.c[i] = a * Wn.c[i] + b * Wd.c[i]; return r; };
    Poly den; den.deg = 0; den.c[0] = 1;
    int dd = 0;
    for (int i = 0; i < P.nr; ++i) { den = polyMul(den, lin(1, P.pr2[i])); ++dd; }
    for (int i = 0; i < P.nc; ++i) {
        Poly q = polyMul(Wn, Wn), b = polyMul(Wn, Wd), c = polyMul(Wd, Wd);
        for (int k = 0; k <= 4; ++k) q.c[k] += P.c2t[i] * b.c[k] + c.c[k];
        den = polyMul(den, q); dd += 2;
    }
    Biquad ps[8], zs[8]; double rp[8], rz[8];
    const int np = phiSections(den, ps, rp);
    if (np != dd) { push(d, h1); return d; }
    // numerator sections: one per prototype zero, then the single section's numerator for the rest
    int nzs = 0;
    for (int i = 0; i < P.nz; ++i) {
        Biquad t[2]; double rr[2];
        if (phiSections(lin(1, P.z2[i]), t, rr) != 1) { push(d, h1); return d; }
        zs[nzs++] = t[0];
    }
    const double a0 = std::abs(h1.b0) > 1e-300 ? h1.b0 : 1.0;
    while (nzs < dd) { Biquad t; t.a1 = h1.b1 / a0; t.a2 = h1.b2 / a0; zs[nzs++] = t; }
    // gain from the prototype at phiRef (well conditioned: x from the single section)
    auto ev = [](const Poly& p, double x) { double v = 0; for (int i = p.deg; i >= 0; --i) v = v * x + p.c[i]; return v; };
    const double x = std::max(ev(Wn, phiRef), 0.0) / std::max(ev(Wd, phiRef), 1e-300);
    double num = 1, dn = 1, c0 = 1;
    for (int i = 0; i < P.nz; ++i) { num *= x + P.z2[i]; c0 /= P.z2[i]; }
    for (int i = 0; i < P.nr; ++i) { dn *= x + P.pr2[i]; c0 *= P.pr2[i]; }
    for (int i = 0; i < P.nc; ++i) dn *= x * x + P.c2t[i] * x + 1;
    const double target = std::sqrt(c0 * num / dn);
    const double wref = 2 * std::asin(std::sqrt(std::clamp(phiRef, 0.0, 1.0)));
    const cd e1 = std::polar(1.0, -wref), e2 = std::polar(1.0, -2 * wref);
    double have = 1;
    for (int i = 0; i < dd; ++i)
        have *= std::abs(1.0 + zs[i].a1 * e1 + zs[i].a2 * e2) / std::abs(1.0 + ps[i].a1 * e1 + ps[i].a2 * e2);
    const double k = have > 0 ? std::pow(target / have, 1.0 / dd) : 1.0;
    auto ang = [](const Biquad& q) { const double r = std::sqrt(std::max(std::abs(q.a2), 1e-300)); return std::acos(std::clamp(-q.a1 / (2 * r), -1.0, 1.0)); };
    int iz[8], ip[8]; for (int i = 0; i < dd; ++i) iz[i] = ip[i] = i;
    std::sort(iz, iz + dd, [&](int a, int b) { return ang(zs[a]) < ang(zs[b]); });
    std::sort(ip, ip + dd, [&](int a, int b) { return ang(ps[a]) < ang(ps[b]); });
    for (int i = 0; i < dd; ++i) {
        const Biquad& z = zs[iz[i]]; const Biquad& pp = ps[ip[i]];
        Biquad q; q.b0 = k; q.b1 = k * z.a1; q.b2 = k * z.a2; q.a1 = pp.a1; q.a2 = pp.a2;
        push(d, q);
    }
    return d;
}

Design notchHalf(double f0, double Q, double fs, int n) {
    return protoOf(notch(f0, Q, fs).sec[0], halfOrderProto(n), 0.0);
}
Design bandPassHalf(double f0, double Q, double fs, int n, bool legacy) {
    return protoOf(bandPassEps(f0, Q, fs, legacy ? bpEpsOld(Q) : bpEps(Q)).sec[0], n == 1 ? ladderProto() : halfOrderProto(n), std::min(phi(f0, fs), 1.0));
}

Design notchN(double f0, double Q, double fs, int M) {
    Design one = notch(f0, Q, fs);
    if (M <= 1) return one;
    if (g_slopeVariant == 0) return butterOf(one.sec[0], M, 0.0);
    const double* N = &one.sec[0].b0;  // the single notch's zeros (scaled; fixedNum re-normalises)
    double Nn[3] = {1, N[1] / N[0], N[2] / N[0]};
    double wr[8], qr[8]; int n = bwSections(M, Q / std::sqrt(2.0), true, wr, qr);
    Design d;
    for (int i = 0; i < n; ++i) {
        const double w = wr[i], qq = qr[i];
        auto G = [&](double f) { double u = sq(f / f0); return sq(w * w) * sq(1 - u) / (sq(w * w - u) + u * w * w / (qq * qq)); };
        const double fc = g_slopeVariant == 1 ? f0 : w * f0;
        double fa = std::min(std::max(1.2 * fc, 0.475 * fs), 0.5 * fs);
        Pt pts[3] = {{1e-6 * f0, G(1e-6 * f0)}, {1e-3 * f0, G(1e-3 * f0)}, {fs / 2, G(fa)}};
        push(d, fixedNum(Nn, pts, fs));
    }
    return d;
}

Design bandPassPow(double f0, double Q, double fs, int M) {
    Design one = bandPassEps(f0, Q, fs, bpEpsOld(Q));
    return M <= 1 ? one : butterOf(one.sec[0], M, std::min(phi(f0, fs), 1.0));
}

// One resonance of the band-pass transform, matched like the single band pass (measured): the low-frequency asymptote,
// the value at the resonance and a little below it (eps comes from the Q of the whole band), and Nyquist taking the
// analog value from 1.5 resonance frequencies within 0.45 .. 0.495 fs. A resonance above 0.49 fs is matched at 0.49 fs.
// When these conditions have no minimum-phase solution (resonance just above Nyquist), the Nyquist value gives way.
static Biquad bpResonance(double w, double qq, double f0, double eps, double fs) {
    const double wq = sq(w / qq), w2 = w * w, fr = w * f0;
    auto G = [&](double f) { const double u = sq(f / f0); return u * wq / (sq(w2 - u) + u * wq); };
    const double p1 = std::min(fr, 0.49 * fs);
    const double p2 = fr <= 0.49 * fs ? (1 - eps) * fr : std::min((1 - eps) * std::min(fr, 0.5 * fs), 0.48755 * fs);
    const double gN = G(std::clamp(1.5 * fr, 0.45 * fs, 0.495 * fs));
    Mat5 M{}; Vec5 r{}, x{};
    M[0] = {1, 0, 0, 0, 0}; r[0] = sq(fs / (kPi * fr * qq));
    const double pts[2] = {p1, p2};
    for (size_t i = 0; i < 2; ++i) {
        const double p = phi(pts[i], fs), g = G(pts[i]);
        M[i + 1] = {p, p * p, -g * p, -g * p * p, 0}; r[i + 1] = g;
    }
    M[3] = {1, 1, -gN, -gN, 0}; r[3] = gN;
    solve(M, r, x, 4);
    if (x[0] + x[1] <= 0 || 1 + x[2] + x[3] <= 0) {
        const double de = std::max(eps - 0.025, 0.0);
        M[3] = {0, 0, 1, 1, 0}; r[3] = -0.016 + de * (39.3 + 14.0 * de);
        solve(M, r, x, 4);
    }
    const double m0 = x[0], m1 = x[1], c = 2 + 4 * m0 / m1;
    double z2 = (-c + std::sqrt(std::max(c * c - 4, 0.0))) / 2;
    if (std::abs(z2) > 1) z2 = 1 / z2;
    auto a = minphase(1.0, x[2], x[3]); const double a0 = a[0]; for (auto& v : a) v /= a0;
    const double k = std::sqrt(m0 / (4 * sq(1 + z2))) * std::abs(a[0] + a[1] + a[2]);
    Biquad q; q.b0 = k; q.b1 = k * (z2 - 1); q.b2 = -k * z2; q.a1 = a[1]; q.a2 = a[2];
    return q;
}

Design bandPassN(double f0, double Q, double fs, int M, bool edgeLegacy, bool chainLegacy) {
    if (M <= 1) return bandPass(f0, Q, fs, edgeLegacy);
    const double Qp = Q / std::sqrt(2.0), eps = bpEps(Q);
    double wr[8], qr[8]; const int n = bwSections(M, Qp, false, wr, qr);
    if (!chainLegacy)
        for (int i = 0; i + 1 < n; ++i)  // the two resonances of a pair have one Q: the lower first, whatever the rounding says
            if (std::abs(qr[i] / qr[i + 1] - 1) < 1e-9) { if (wr[i] > wr[i + 1]) std::swap(wr[i], wr[i + 1]); ++i; }
    Design d;
    for (int i = 0; i < n; ++i) {
        // the real pole of an odd order is the single band pass itself
        const bool mid = M % 2 == 1 && std::abs(wr[i] - 1) < 1e-9 && std::abs(qr[i] / Qp - 1) < 1e-9;
        Biquad q = mid && (!edgeLegacy || f0 < 0.499 * fs) ? bandPass(f0, Q, fs, edgeLegacy).sec[0] : bpResonance(wr[i], qr[i], f0, eps, fs);
        const double k = qr[i] / (wr[i] * Qp);
        q.b0 *= k; q.b1 *= k; q.b2 *= k;
        const double wq = sq(wr[i] / qr[i]);
        d.level[size_t(d.n)] = k * std::sqrt(wq / (sq(sq(wr[i]) - 1) + wq));  // the gain at f0
        push(d, q);
    }
    return d;
}

static constexpr double kTiltCutDen = 8787.5;
// cutProto: the inverse of this positive tilt is wanted, so the damping limits are those of the cut, seen from the inverse
static Design tiltUp(double f0, double g, double Q, double fs, int order, bool legacy, bool cutProto, bool edgeLegacy);
Design tilt(double f0, double g, double Q, double fs, int order, bool legacy, bool edgeLegacy) {
    if (g < 0) {  // exact inverse of the positive tilt
        Design p = tiltUp(f0, -g, Q, fs, order, legacy, true, edgeLegacy);
        for (int i = 0; i < p.n; ++i) {
            Biquad& s = p.sec[size_t(i)];
            double b0 = s.b0, b1 = s.b1, b2 = s.b2, a1 = s.a1, a2 = s.a2;
            s.b0 = 1 / b0; s.b1 = a1 / b0; s.b2 = a2 / b0; s.a1 = b1 / b0; s.a2 = b2 / b0;
        }
        return p;
    }
    return tiltUp(f0, g, Q, fs, order, legacy, false, edgeLegacy);
}
static Design tiltUp(double f0, double g, double Q, double fs, int order, bool legacy, bool cutProto, bool edgeLegacy) {
    Design d;
    if (order >= 3) {  // Butterworth sections, each designed as a second-order tilt (and a first-order tilt for odd orders)
        double qs[8]; int m = butterQs(order, qs);
        qs[m - 1] *= std::pow(Q, kPsh);
        for (int i = m - 1; i >= 0; --i) {
            double qu = std::pow(std::sqrt(2.0) * qs[i], 1 / kPsh);
            if (std::abs(qu - 1) < 1e-9) qu = 1.0;
            Design t = tiltUp(f0, 2 * g / order, qu, fs, 2, legacy, cutProto, edgeLegacy);
            push(d, t.sec[0]);
        }
        if (order % 2) { Design t = tiltUp(f0, g / order, Q, fs, 1, legacy, cutProto, edgeLegacy); push(d, t.sec[0]); }
        return d;
    }
    if (order == 1) {
        double A = std::pow(10.0, g / 20);
        auto Ga = [&](double f) { double u = sq(f / f0); return A * A * (u + 1 / (A * A)) / (u + A * A); };
        push(d, firstOrder(Ga, f0, fs));
        return d;
    }
    double Qp = qsh(Q), sc = std::pow(10.0, -g / 20);
    ShelfProto P = shelfProto(true, 2 * g, Qp);
    if (!legacy) {  // both resonances have the same damping here, limited like those of the shelves (a cut: seen from its inverse)
        const double A = std::pow(10.0, g / 20), c = std::max(std::sqrt(A) / Qp, (cutProto ? A : 1.0) / (20 * std::sqrt(2.0)));
        P.num = absq(A, c, 1); P.den = absq(1, c, A);
    }
    auto Ga = [&](double f) { return shelfG(P, f, f0); };
    Biquad q;
    if (Q <= 1) {
        double c0 = std::min(f0, 0.3 * fs);
        Pt base[4] = {{1e-9 * f0, Ga(1e-9 * f0)}, {0.05 * c0, Ga(0.05 * c0)}, {0.5 * c0, Ga(0.5 * c0)}, {c0, Ga(c0)}};
        q = design5(base, f0, fs, Ga(fs / 2));
        if (q.singular && !legacy && cutProto) {
            // no realisable section through the Nyquist target. The cut is then designed directly through the same
            // four points (inverted), its denominator at Nyquist fixed at kTiltCutDen (measured 8787 - 8789 over f0, Q, gain
            // and fs); the boost is its inverse
            Pt pts[5] = {{base[0].f, 1 / base[0].G}, {base[1].f, 1 / base[1].G}, {base[2].f, 1 / base[2].G}, {base[3].f, 1 / base[3].G}, {fs / 2, 1}};
            Mat5 M; Vec5 r, x{}; double p0;
            rows5(pts, f0, fs, M, r, p0);
            M[4] = {0, 0, 0, 1 / p0, 1 / (p0 * p0)}; r[4] = kTiltCutDen - 1;
            solve(M, r, x);
            const Vec5 c = scaleC(x, p0);
            if (feasible(c)) {
                const Biquad k = fromC(c);
                q.b0 = 1 / k.b0; q.b1 = k.a1 / k.b0; q.b2 = k.a2 / k.b0; q.a1 = k.b1 / k.b0; q.a2 = k.b2 / k.b0;
            }
        }
    } else {
        double fl, fu; shelfExtrema(P, f0, fl, fu);
        double xt = 2500 * std::pow(std::max(0.0, std::min(fu / fs, 0.5) - 0.4), 4);
        double r1 = std::clamp(1 - 1 / (2 * Qp) - xt, 0.2, 0.9), r2 = 1 - 0.05 * (1 - r1);
        const double lo = edgeLegacy ? fl : std::min(fl, 0.5 * fs), last = edgeLegacy ? fl : std::min(fl, 0.49 * fs);  // as the shelves
        Pt base[4] = {{1e-9 * f0, Ga(1e-9 * f0)}, {r1 * lo, Ga(r1 * lo)}, {r2 * lo, Ga(r2 * lo)}, {last, Ga(last)}};
        q = design5(base, edgeLegacy ? f0 : std::min(f0, 0.49 * fs), fs, Ga(fs / 2));
    }
    q.b0 *= sc; q.b1 *= sc; q.b2 *= sc;
    push(d, q);
    return d;
}

double deadZoneMix(Shape shape, double g) {
    const bool gainShape = shape == Shape::Bell || shape == Shape::LowShelf || shape == Shape::HighShelf ||
                           shape == Shape::TiltShelf || shape == Shape::FlatTilt;
    return gainShape ? std::min(std::abs(g) / 0.05, 1.0) : 1.0;
}

// Steep bells and notches, resonance by resonance (model 13, measured; docs/model.md). The analog band of order M is a
// chain of second-order sections, each a pair of zeros and a pair of poles:
//   |H|^2 = N(u) / D(u), u = (f / f0)^2, N = 1 + za1 u + za2 u^2, D = 1 + pa1 u + pa2 u^2.
// Every section is matched on its own: DC, three frequencies x[0..2] (in fs) and Nyquist taking the analog value at xN.
namespace {
struct SectionPoints { double x[3], xN; };
struct AnalogSection { double za1, za2, pa1, pa2; };
bool allStable(const Design& d) {
    for (int i = 0; i < d.n; ++i) { const Biquad& q = d.sec[size_t(i)]; if (!(std::abs(q.a2) < 1 && std::abs(q.a1) < 1 + q.a2)) return false; }
    return true;
}
double nyquistPoint(double x) { return std::clamp(1.8 * x, 0.415, 0.5); }
AnalogSection resonancePair(double wz, double qz, double wp, double qp) {
    const double iz = 1 / sq(wz), ip = 1 / sq(wp);
    return {(1 / sq(qz) - 2) * iz, iz * iz, (1 / sq(qp) - 2) * ip, ip * ip};
}
// true when 1 + c1 p + c2 p^2 > 0 on [0, 1], a touching double root included: c1 comes from values of the size of c2, so
// its rounding error - and the tolerance - grow with |c1| (about 1 / p of the root, 1e4 .. 1e6 for low frequencies)
bool positiveOnUnit(double c1, double c2) {
    if (!(1 + c1 + c2 > 0)) return false;
    return !(c2 > 0 && c1 < 0 && -c1 < 2 * c2) || c1 * c1 <= 4 * c2 * (1 + 1e-12 + 4e-15 * std::abs(c1));
}
// 1 + c1 phi + c2 phi^2 -> minimum-phase b0 + b1 z^-1 + b2 z^-2 with b0 + b1 + b2 = 1, directly from the values at DC and
// Nyquist: b0 + b1 + b2 = 1, b0 - b1 + b2 = sqrt(1 + c1 + c2), 16 b0 b2 = c2 (the larger root is b0)
struct MinPhase { double b0, b1, b2; };
MinPhase unitQuad(double c1, double c2) {
    const double n = std::sqrt(1 + c1 + c2), h = 0.5 * (1 + n), b0 = 0.5 * (h + std::sqrt(std::max(h * h - 0.25 * c2, 0.0)));
    return {b0, 0.5 * (1 - n), c2 / (16 * b0)};
}
// sin^2(pi x) for 0 <= x <= 0.5 (series to x^21, about 1e-16 relative)
double phiFast(double x) {
    const double t = sq(kPi * x);
    double p = 1.0 / 51090942171709440000.0;
    for (double c : {-1.0 / 121645100408832000.0, 1.0 / 355687428096000.0, -1.0 / 1307674368000.0, 1.0 / 6227020800.0, -1.0 / 39916800.0,
                     1.0 / 362880.0, -1.0 / 5040.0, 1.0 / 120.0, -1.0 / 6.0, 1.0}) p = p * t + c;
    return t * p * p;
}
bool unityDc(double n1, double n2, double d1, double d2, Biquad& out) {
    if (!positiveOnUnit(n1, n2) || !positiveOnUnit(d1, d2)) return false;
    const MinPhase b = unitQuad(n1, n2), a = unitQuad(d1, d2);
    const double k = 1 / a.b0;
    out = {b.b0 * k, b.b1 * k, b.b2 * k, a.b1 * k, a.b2 * k};
    return std::isfinite(out.b0 + out.b1 + out.b2 + out.a1 + out.a2);
}
// steep notches: the two lower points as fractions of the last one
double notchFirst(double Q, bool edgeLegacy) { const double c = edgeLegacy ? 0.9943 : 0.99401; return std::max(1e-4, Q >= 1 ? c - 0.9 / (Q * Q) : (c - 0.9) * Q * Q); }
double notchSecond(double Q) { return std::max(2e-3, std::min(Q * Q, 1.0) - 0.001); }
bool matchSection(const AnalogSection& s, const SectionPoints& pt, double x0, Biquad& out, const double* dSum = nullptr, bool reduce = false) {
    // N(p_i) = G_i D(p_i) at four points, N(0) = D(0) = 1: with e = G - 1, (n1 - d1) + (n2 - d2) p = e / p + e (d1 + d2 p);
    // the left side is linear in p, so the second divided differences of the right side vanish - two equations in d1, d2
    const double ix = 1 / sq(x0), s0 = ix;  // only a scale
    double p[4], e[4];
    for (int i = 0; i < 4; ++i) {
        const double x = i < 3 ? pt.x[i] : pt.xN, u = x * x * ix;
        p[i] = (i < 3 && x < 0.5 ? phiFast(x) : 1.0) * s0;
        e[i] = u * ((s.za1 - s.pa1) + (s.za2 - s.pa2) * u) / (1 + u * (s.pa1 + s.pa2 * u));
    }
    double A[2][3];
    for (int r = 0; r < 2; ++r) {
        const double pa = p[r], pb = p[r + 1], pc = p[r + 2];
        const double w[3] = {1 / ((pa - pb) * (pa - pc)), 1 / ((pb - pa) * (pb - pc)), 1 / ((pc - pa) * (pc - pb))};
        A[r][0] = A[r][1] = A[r][2] = 0;
        for (int i = 0; i < 3; ++i) { const double we = w[i] * e[r + i]; A[r][0] += we; A[r][1] += we * p[r + i]; A[r][2] -= we / p[r + i]; }
    }
    if (dSum) { A[1][0] = s0; A[1][1] = s0 * s0; A[1][2] = *dSum; }  // Nyquist gives way: the denominator there is fixed instead
    const double det = A[0][0] * A[1][1] - A[0][1] * A[1][0];
    if (det == 0) return false;
    const double d1 = (A[0][2] * A[1][1] - A[0][1] * A[1][2]) / det, d2 = (A[0][0] * A[1][2] - A[0][2] * A[1][0]) / det;
    auto left = [&](int i) { return e[i] / p[i] + e[i] * (d1 + d2 * p[i]); };
    const int last = dSum ? 2 : 3;
    const double l0 = left(0), l3 = left(last), m2 = (l3 - l0) / (p[last] - p[0]), m1 = l0 - m2 * p[0];
    const double n1 = (m1 + d1) * s0, n2 = (m2 + d2) * s0 * s0, c1 = d1 * s0, c2 = d2 * s0 * s0, n = 1 + n1 + n2;
    if (reduce && n <= 0 && 1 + c1 + c2 <= 0) {
        // numerator and denominator share a root on the unit circle: a first-order section through the two upper points is
        // left; its zero does not pass Nyquist
        const double fa = p[1] / s0, fb = p[2] / s0, Ea = e[1] / fa, Eb = e[2] / fb;
        double q1 = (Ea - Eb) / (e[2] - e[1]), m = Eb + (1 + e[2]) * q1;
        if (!(m > -1)) { m = -1 + 1e-15; q1 = ((1 - fb) / (1 + e[2]) - 1) / fb; }
        return unityDc(m, 0, q1, 0, out);
    }
    if (n > 0 && sq(1 + std::sqrt(n)) < n2) {
        // the numerator has two different zeros on the unit circle: they merge (DC and Nyquist stay), and the denominator
        // keeps its Nyquist value and takes the equality at the last point again
        const double f = p[2] / s0, N = sq(1 - (1 + std::sqrt(n)) * f), g = 1 + e[2];
        if (g <= 0 || f >= 1) return false;
        const double dn = c1 + c2, e2 = (N / g - 1) / f, q2 = (dn - e2) / (1 - f), k = 1 + std::sqrt(n);
        return unityDc(-2 * k, k * k, dn - q2, q2, out);
    }
    return unityDc(n1, n2, c1, c2, out);
}
// extrema of the analog section over u > 0, ascending; returns how many
int extrema(const AnalogSection& s, double* x) {
    const double a = s.za2 * s.pa1 - s.pa2 * s.za1, b = 2 * (s.za2 - s.pa2), c = s.za1 - s.pa1, q = b * b - 4 * a * c;
    if (!(q >= 0)) return 0;
    const double t = -0.5 * (b + (b >= 0 ? std::sqrt(q) : -std::sqrt(q)));
    double r[2]; int n = 0;
    if (a != 0 && t / a > 0) r[n++] = t / a;
    if (t != 0 && c / t > 0) r[n++] = c / t;
    if (n == 2 && r[0] > r[1]) std::swap(r[0], r[1]);
    for (int i = 0; i < n; ++i) x[i] = std::sqrt(r[i]);
    return n;
}
double sectionDepth(const AnalogSection& s, double x) {  // | |H|^2 - 1 |
    const double u = x * x; return std::abs(u * ((s.za1 - s.pa1) + (s.za2 - s.pa2) * u) / (1 + u * (s.pa1 + s.pa2 * u)));
}
// the resonance s^2 - S s + 1 = 0 (Re S < 0): frequency of the upper root (the lower one is its reciprocal) and their Q
void resonance(cd S, double& w, double& q) {
    const cd d = csqrtFast(S * S - 4.0), s1 = (S + d) * 0.5, s2 = (S - d) * 0.5, s = std::norm(s1) >= std::norm(s2) ? s1 : s2;
    w = std::sqrt(std::norm(s)); q = w / (-2 * s.real());
}
// The order n (slope / 6 dB/oct, 3..16) as resonance pairs at w and 1 / w plus, for some orders, one resonance at f0.
// |S| = sqrt(2) / Q times a gain part; the direction of pair k is that of a Butterworth low-pass of order n / 2, half
// orders included (18 dB/oct: one pair at 30 deg; 30 dB/oct: one pair at 54 deg and the resonance at f0).
struct OrderLayout { int pairs; bool middle; double order; };  // order n / 2 (18 dB/oct: 2); each pair takes 2 / order of the gain in dB, the middle the rest
OrderLayout layoutOf(int n) {
    if (n == 3) return {1, false, 2.0};
    if (n == 5) return {1, true, 2.5};  // the middle: 1 - 2 / 2.5 = 1 / 5
    return {n / 4, (n / 2) % 2 == 1, 0.5 * n};
}
// filled when the library loads (see kUnitRoots)
struct PairDirections { cd v[17][4]; PairDirections() { for (int m = 3; m <= 16; ++m) for (int j = 0; j < 4; ++j) v[m][j] = -std::polar(1.0, kPi * 0.5 * (1 - (2.0 * j + 1) / (0.5 * m))); } };
const PairDirections kPairDirections;
cd pairDirection(int n, int k) { return kPairDirections.v[n][k]; }
}  // namespace

// one section of a bell: points at its extremum, just below it and lower down (by the Q of the band)
// model 15: without an extremum the points of wide bells (Q < 0.5) leave f0: the lower section at e f0, the upper one at
// f0 / e but not above fs / 4; e depends on Q only (measured: exactly 0.05 up to Q 0.1636, then rising)
static double tableLerp(const double* q, const double* v, int n, double Q) {
    if (Q <= q[0]) return v[0];
    if (Q >= q[n - 1]) return v[n - 1];
    int i = 0; while (i < n - 2 && Q > q[i + 1]) ++i;
    return v[i] + (v[i + 1] - v[i]) * (Q - q[i]) / (q[i + 1] - q[i]);
}
static double wideBellPoint(double Q) {
    static const double q[16] = {0.1636, 0.165, 0.17, 0.18, 0.2, 0.22, 0.25, 0.28, 0.29, 0.3, 0.32, 0.35, 0.4, 0.42, 0.45, 0.5};
    static const double e[16] = {0.05, 0.05127, 0.05596, 0.06572, 0.08639, 0.10779, 0.14082, 0.17371, 0.1845, 0.19512, 0.21609, 0.24644, 0.2936, 0.31123, 0.3364, 0.373};
    return tableLerp(q, e, 16, Q);
}
// the two lower points of an upper wide section below Q 0.3 (fractions of its last point): one at 0.1, the other one by Q (measured;
// it passes 0.1 near Q 0.094 and comes close to DC at Q 0.1)
static double wideLowPoint(double Q) {
    static const double q[14] = {0.03, 0.04, 0.05, 0.06, 0.07, 0.08, 0.085, 0.088, 0.091, 0.093, 0.095, 0.097, 0.099, 0.1};
    static const double r[14] = {0.5597, 0.5011, 0.4413, 0.3679, 0.2933, 0.2170, 0.1777, 0.1531, 0.1275, 0.1093, 0.0896, 0.0673, 0.0379, 0.005};
    return tableLerp(q, r, 14, Q);
}
static bool bellLikeSection(const AnalogSection& s, double Q, double shallow, double x0, Biquad& b, int wideSide = -1) {  // wideSide: 0 upper, 1 lower, -1 up to model 14
    const double r2 = 0.999 - std::max(0.0, 1 - Q * Q);
    const double r1 = std::max(Q >= 1 ? 1 - 0.5 / Q - 0.006 + 0.00057 / Q : 0.5 * Q * Q - 0.00543 + 0.0159 * (0.5 - 0.5 * Q * Q), 1e-3 * r2);
    double ex[2]; const int ne = extrema(s, ex);
    if (wideSide >= 0) {  // model 15: where the last point stands (t) and what Nyquist follows (a)
        const double e = wideBellPoint(Q), wide = wideSide ? e : std::min(1 / e, 0.25 / x0);
        auto fit = [&](double t, double a, bool wideRule = false) {
            const bool low = wideRule && wideSide == 0 && Q < 0.3;  // upper sections of the wide rule below Q 0.3: own lower points
            const double p1 = low ? 0.1 : r1, p2 = low ? wideLowPoint(Q) : r2;
            const double x = std::min(t * x0, 0.499), hi = std::max(0.0, x - 0.4);
            return matchSection(s, {{p1 * (1 - 1000 * sq(sq(hi))) * x, p2 * x, x}, nyquistPoint(std::min(a * x0, 0.499))}, x0, b, nullptr, true);
        };
        const bool lone = ne == 1 && ex[0] > 0.1, deep = ne == 2 && sectionDepth(s, ex[0]) >= shallow;
        if (lone) { if (fit(std::min(ex[0], 1.0) * std::min(Q, 1.0), ex[0])) return true; }
        else if (ne == 2) {
            if (Q < 0.3 || (Q < 0.5 && !deep)) { if (fit(wide, ex[0], true)) return true; }
            if (deep && fit(ex[0], ex[0])) return true;
            if (fit(ex[1], ex[1])) return true;
        }
        return fit(Q < 0.5 ? wide : std::min(Q, 1.0), 1.0, Q < 0.5);
    }
    double cand[3]; int nc = 0;  // the lower extremum unless too shallow (or alone and far above f0), then the upper one, then Q f0 up to f0
    if (ne > 0 && sectionDepth(s, ex[0]) >= shallow && !(ne == 1 && ex[0] > 1.3)) cand[nc++] = ex[0];
    if (ne == 2) cand[nc++] = ex[1];
    cand[nc++] = std::clamp(Q, 0.5, 1.0);
    for (int i = 0; i < nc; ++i) {
        const double x = std::min(cand[i] * x0, 0.499), hi = std::max(0.0, x - 0.4);
        if (matchSection(s, {{r1 * (1 - 1000 * sq(sq(hi))) * x, r2 * x, x}, nyquistPoint(i == nc - 1 ? std::min(x0, 0.499) : x)}, x0, b)) return true;
    }
    return false;
}
static bool bellSections(double f0, double g, double Q, double fs, int n, Design& d, BellCache* cache, bool edgeLegacy) {
    const OrderLayout lay = layoutOf(n);
    const double x0 = f0 / fs, kap = std::sqrt(2.0) / Q, r = std::exp(g * 0.05756462732485115 / lay.order);  // 10^(g / (40 order))
    const double shallow = n <= 4 && edgeLegacy ? 2.5e-6 : 2 * kPi * x0 < 0.5 ? 1e-4 : 1e-5;
    for (int k = 0; k < lay.pairs; ++k) {
        cd dir = pairDirection(n, k) * kap;
        if (n == 3) {  // between 12 and 24 dB/oct the direction depends on the gain: cos 2a = sqrt(2) cosh(ln 10 g / 80) - 1
            const double c = std::min(0.5 * std::sqrt(2.0) * (r + 1 / r) - 1, 1.0);
            dir = cd(-std::sqrt(0.5 * (1 + c)), -std::sqrt(0.5 * (1 - c))) * kap;
        }
        double wz, qz, wp, qp; resonance(dir * r, wz, qz); resonance(dir / r, wp, qp);
        for (int side = 0; side < 2; ++side) {
            Biquad b;
            const AnalogSection as = side ? resonancePair(1 / wz, qz, 1 / wp, qp) : resonancePair(wz, qz, wp, qp);
            if (!bellLikeSection(as, Q, shallow, x0, b, edgeLegacy ? -1 : side)) return false;
            d.level[size_t(d.n)] = std::sqrt(as.za2 / as.pa2);  // the gain far above
            push(d, b);
        }
    }
    if (lay.middle) push(d, bell(f0, g * (1 - 2 * lay.pairs / lay.order), Q, fs, cache, edgeLegacy).sec[0]);  // the plain bell with its share of the gain
    return true;
}

// where the upper resonances of the notch meet the analog curve, as u = (f / f0)^2 (may be negative): a measured function
// of Q and f0 / fs only, the same for every order
// one section of a steep notch: equality at t f0 and two points below it. With an extremum of the analog section below f0, t
// is there (not below 0.5) and Nyquist follows it; otherwise t = alt and Nyquist follows f0
static bool notchPastEdge(double x, double Qp, Biquad& b) {
    const AnalogSection s = {-2, 1, 1 / (Qp * Qp) - 2, 1};
    if (matchSection(s, {{1e-3 * x, 0.999 * 0.49, 0.49}, 0.5}, x, b)) return true;
    auto G = [&](double f) { const double u = sq(f / x); return sq(1 - u) / (sq(1 - u) + u / (Qp * Qp)); };
    const Pt base[4] = {{1e-9 * x, 1}, {1e-3 * x, G(1e-3 * x)}, {0.999 * 0.49, G(0.999 * 0.49)}, {0.49, G(0.49)}};
    b = design5(base, 0.49, 1.0, G(0.5));
    return std::isfinite(b.b0 + b.b1 + b.b2 + b.a1 + b.a2);
}
static bool notchSection(const AnalogSection& s, double Q, double alt, double x0, Biquad& out, bool edgeLegacy) {
    double ex[2], x = alt * (edgeLegacy ? x0 : std::min(x0, 0.5)), xN = nyquistPoint(x0);  // past the edge t counts from fs / 2
    if (extrema(s, ex) > 0 && ex[0] < 0.9999 && sectionDepth(s, ex[0]) >= 2e-6) {
        x = std::max(ex[0], 0.5) * x0; xN = nyquistPoint(edgeLegacy ? x : ex[0] * x0);
        if (!edgeLegacy) x = std::min(x, 0.499);
    }
    return matchSection(s, {{notchFirst(Q, edgeLegacy) * x, notchSecond(Q) * x, x}, xN}, x0, out, nullptr, true);
}
static bool notchSections(double f0, double Q, double fs, int n, Design& d, bool edgeLegacy) {
    const OrderLayout lay = layoutOf(n);
    const double x0 = f0 / fs, kap = std::sqrt(2.0) / Q;
    // 18 and 30 dB/oct: the half-order low-pass prototype has a real zero, which turns one section (the upper resonance, the
    // middle one) into a gentle bell with real zeros instead of a notch
    constexpr double gold = 1.6180339887498949;
    for (int k = 0; k < lay.pairs; ++k) {
        double w, q; resonance(pairDirection(n, k) * kap, w, q);
        Biquad b;
        const double ip = sq(w), pa1 = (1 / sq(q) - 2) * ip;  // resonance at 1 / w
        const AnalogSection lo = {-2, 1, pa1, ip * ip};
        const double hi = edgeLegacy ? 0.0 : std::clamp(x0 - 0.4, 0.0, 0.1), up = std::clamp(Q, 0.5, 0.9998 - 5 * sq(sq(hi))), dn = Q >= 1 ? 1 - 1 / (2 * Q + 0.57) : std::max(0.5, 0.5 + 0.93 * (Q - 0.88));
        d.level[size_t(d.n)] = 1 / ip; d.level[size_t(d.n) + 1] = ip;  // the gain far above
        if (!notchSection(lo, Q, dn, x0, b, edgeLegacy)) return false;
        push(d, b);
        const double iw = 1 / sq(w);
        if (n == 3) {
            if (!notchSection(resonancePair(1, Q, w, q), Q, up, x0, b, edgeLegacy)) return false;
            push(d, b);
            continue;
        }
        if (!notchSection({-2, 1, (1 / sq(q) - 2) * iw, iw * iw}, Q, up, x0, b, edgeLegacy)) return false;
        push(d, b);
    }
    if (n == 5) {  // DC with its slope, the centre and Nyquist, like the single notch
        Biquad b;
        const double xc = edgeLegacy ? x0 : std::min(x0, 0.49);
        const SectionPoints pt = {{1e-3 * x0, (edgeLegacy ? 0.99 : 0.999) * xc, xc}, std::clamp(1.2 * x0, 0.475, 0.5)};
        if (!matchSection(resonancePair(1, Q * gold / std::sqrt(2.0), 1, Q / std::sqrt(2.0)), pt, x0, b)) return false;
        push(d, b);
    } else if (lay.middle) push(d, notch(f0, Q, fs, edgeLegacy).sec[0]);
    return true;
}
// Band pass at 6, 18 and 30 dB/oct: the low-pass prototype has real zeros, so some sections are bells with real zeros and
// the rest are band-pass resonances. 6 dB/oct: a ladder of six real pole-zero pairs, each
// falling 7.5 dB (-45 dB in all), poles about 15 dB apart.
static bool bandPassHalfSections(double f0, double Q, double fs, int n, Design& d, bool edgeLegacy) {
    const double x0 = f0 / fs, kap = std::sqrt(2.0) / Q, eps = bpEps(Q);
    constexpr double gold = 1.6180339887498949;
    double atF0 = 1;  // |H|^2 of the analog chain at f0
    auto real = [&](double z, double wp, double qp, double e, double xN) {  // zeros at s^2 + kap z s + 1
        const AnalogSection s = resonancePair(1, 1 / (kap * z), wp, qp);
        const double at = (1 + s.za1 + s.za2) / (1 + s.pa1 + s.pa2);
        atF0 *= at; d.level[size_t(d.n)] = std::sqrt(at);
        const double x = std::min(e * x0, 0.49);
        const double x2 = e * x0 <= 0.49 ? (1 - eps) * x : std::min((1 - eps) * std::min(e * x0, 0.5), 0.48755);
        Biquad b;
        if (!matchSection(s, {{1e-3 * x, x2, x}, xN}, x0, b)) {
            const double over = std::max(eps - 0.025, 0.0), sum = -0.016 + over * (39.3 + 14 * over);  // as for the resonances
            if (!matchSection(s, {{1e-3 * x, x2, x}, xN}, x0, b, &sum)) return false;
        }
        push(d, b); return true;
    };
    auto res = [&](double w, double q) {
        const double wq = sq(w / q), at = wq / (sq(w * w - 1) + wq);
        atF0 *= at; d.level[size_t(d.n)] = std::sqrt(at);
        push(d, bpResonance(w, q, f0, eps, fs));
    };
    const auto side = [](double x) { return std::clamp(1.5 * x, 0.45, 0.495); };
    if (n == 1) {
        // a ladder of real zeros and poles, 15 dB apart (poles 2^(5k/2)), zeros half a step above their poles
        static const double P[6] = {1, 5.656854249, 32, 181.019336, 1024, 5792.618751}, Z[6] = {2.371373706, 13.41451542, 75.88395858, 429.2644936, 2428.286675, 13736.46379};
        static const double Pe[6] = {1.0, 5.6566, 31.998, 181.0, 1033.4, 5664.2}, Ze[6] = {2.3712, 13.414, 75.878, 429.55, 2511.8, 13095.0};  // up to model 14
        for (int i = 0; i < 6; ++i) if (!real(edgeLegacy ? Ze[i] : Z[i], 1, 1 / (kap * (edgeLegacy ? Pe[i] : P[i])), 1, side(x0))) return false;
    } else {
        double w, q; resonance(pairDirection(n, 0) * kap, w, q);
        res(1 / w, q);
        if (n == 3) {
            const double z = std::sqrt(2.0); double ex[2];
            if (extrema(resonancePair(1, 1 / (kap * z), w, q), ex) < 1) return false;
            if (!real(z, w, q, ex[0], side(ex[0] * x0))) return false;
        } else {
            res(w, q);
            if (!real(gold, 1, 1 / kap, 1, std::clamp(1.25 * x0, 0.425, 0.5))) return false;
        }
    }
    const double k = 1 / std::sqrt(atF0);
    d.sec[0].b0 *= k; d.sec[0].b1 *= k; d.sec[0].b2 *= k;
    return std::isfinite(k);
}
Design bandPassSteps(double f0, double Q, double fs, int n, bool edgeLegacy) {
    Design d;
    return bandPassHalfSections(f0, Q, fs, n, d, edgeLegacy) && allStable(d) ? d : bandPassHalf(f0, Q, fs, n, false);
}
Design steepBell(double f0, double g, double Q, double fs, int n, BellCache* cache, bool edgeLegacy) {
    Design d;
    if (n < 3) { if (std::abs(g) < 1e-9) { push(d, Biquad{}); return d; } return bell(f0, g, Q, fs); }
    const OrderLayout lay = layoutOf(n);
    if (std::abs(g) < 1e-9) { for (int i = 0; i < 2 * lay.pairs + (lay.middle ? 1 : 0); ++i) push(d, Biquad{}); return d; }
    if (bellSections(f0, g, Q, fs, n, d, cache, edgeLegacy) && allStable(d)) return d;
    if (f0 > 0.499 * fs) return steepBell(0.499 * fs, g, Q, fs, n, nullptr, edgeLegacy);  // above Nyquist without a solution: the last one below it
    return n == 3 || n == 5 ? bellOdd(f0, g, Q, fs, n, false, nullptr) : bellN(f0, g, Q, fs, n / 2);
}
Design steepNotch(double f0, double Q, double fs, int n, bool edgeLegacy) {
    Design d;
    if (n < 3) return notch(f0, Q, fs, edgeLegacy);
    if (notchSections(f0, Q, fs, n, d, edgeLegacy) && allStable(d)) return d;
    if (f0 > 0.499 * fs) return steepNotch(0.499 * fs, Q, fs, n, edgeLegacy);
    return n == 3 || n == 5 ? notchHalf(f0, Q, fs, n) : notchN(f0, Q, fs, n / 2);
}

int realRoots(const BandSettings& s) {
    const int n = slopeOrder(s.slope);
    if (n == 3 && s.shape == Shape::Notch) return s.q < 0.5;
    if (n == 3 && s.shape == Shape::BandPass) return s.q < 1;
    int k = 0;
    if (n == 1 && s.shape == Shape::BandPass)  // the ladder: a pair at s^2 + sqrt(2) z / Q s + 1 is real below Q = z / sqrt(2)
        for (double z : {1.0, 2.371373706, 5.656854249, 13.41451542, 32.0, 75.88395858}) k += s.q < z / std::sqrt(2.0);
    return k;
}

static Design designSections(const BandSettings& s, double fs);
Design design(const BandSettings& s, double fs) {
    Design d = designSections(s, fs);
    if (s.chainLegacy || s.steepLegacy || s.edgeLegacy) return d;
    // Every section of a steep bell or notch is 1 far above in the analog prototype, of a band pass 1 at f0; the product
    // stays. In a pair of resonances the lower one comes first. Both matter only while the coefficients move (measured)
    double rest = 1;
    for (int i = 0; i < d.n; ++i) {
        const double c = d.level[size_t(i)];
        if (c <= 0 || c == 1) continue;
        rest *= c;
        Biquad& q = d.sec[size_t(i)]; q.b0 /= c; q.b1 /= c; q.b2 /= c;
    }
    if (rest != 1) { Biquad& q = d.sec[0]; q.b0 *= rest; q.b1 *= rest; q.b2 *= rest; }
    const int n = slopeOrder(s.slope);
    if (s.shape == Shape::Bell && (n == 0 || n > 2)) for (int i = 0; i + 1 < d.n; i += 2) std::swap(d.sec[size_t(i)], d.sec[size_t(i + 1)]);
    return d;
}
static Design designSections(const BandSettings& s, double fs) {
    const int n = slopeOrder(s.slope);
    const bool gainShape = s.shape == Shape::Bell || s.shape == Shape::LowShelf || s.shape == Shape::HighShelf ||
                           s.shape == Shape::TiltShelf || s.shape == Shape::FlatTilt;
    if (gainShape && s.shape != Shape::FlatTilt && std::abs(s.gain) < 1e-12) {
        // 0 dB: identity sections, as many as the shape uses, so that the filter state keeps running through 0 dB
        if (s.shape == Shape::Bell && !s.steepLegacy) return steepBell(s.freq, 0.0, s.q, fs, n == 0 ? 16 : n);
        Design d;
        int k = s.shape == Shape::Bell ? (n == 3 || n == 5 ? n : n >= 4 && n % 2 == 0 ? n / 2 : 1) : 1;
        if (s.shape == Shape::LowShelf || s.shape == Shape::HighShelf) { int o = n == 0 ? 16 : n; k = o / 2 + o % 2; }
        for (int i = 0; i < k; ++i) push(d, Biquad{});
        return d;
    }
    switch (s.shape) {
        case Shape::Bell:
            if (!s.steepLegacy && (n == 0 || n > 2)) return steepBell(s.freq, s.gain, s.q, fs, n == 0 ? 16 : n, s.bellCache, s.edgeLegacy);
            if (!s.edgeLegacy && (n == 1 || n == 2)) return bell(s.freq, s.gain, s.q, fs, s.bellCache, false);
            return n == 3 || n == 5 ? bellOdd(s.freq, s.gain, s.q, fs, n, s.iterRoots, s.bellCache) : bellN(s.freq, s.gain, s.q, fs, n >= 4 && n % 2 == 0 ? n / 2 : 1, s.iterRoots, s.bellCache);
        case Shape::LowShelf: return shelf(false, s.freq, s.gain, s.q, fs, n == 0 ? 16 : n, s.steepLegacy, s.edgeLegacy || s.steepLegacy);
        case Shape::HighShelf: return shelf(true, s.freq, s.gain, s.q, fs, n == 0 ? 16 : n, s.steepLegacy, s.edgeLegacy || s.steepLegacy);
        case Shape::LowCut: return cut(false, s.freq, s.q, fs, n, s.bwLegacy, s.lcLegacy, s.steepLegacy, s.edgeLegacy);
        case Shape::HighCut: return cut(true, s.freq, s.q, fs, n, s.bwLegacy, s.lcLegacy, s.steepLegacy, s.edgeLegacy);
        case Shape::Notch:
            if (!s.steepLegacy && (n == 0 || n > 2)) return steepNotch(s.freq, s.q, fs, n == 0 ? 16 : n, s.edgeLegacy);
            // the earlier solution is ill-conditioned for narrow steep notches and could peak by tens of dB: a fault, not a
            // sound, so old projects get the present design there (wider notches keep theirs)
            if ((n == 8 && s.q >= 8) || (n == 12 && s.q >= 1.5) || (n == 16 && s.q >= 1)) return steepNotch(s.freq, s.q, fs, n, true);
            if (n == 3 || n == 5) return notchHalf(s.freq, s.q, fs, n);
            if (n == 1 || n == 2) return notch(s.freq, s.q, fs, s.edgeLegacy);
            return notchN(s.freq, s.q, fs, n >= 2 && n % 2 == 0 ? n / 2 : 1);
        case Shape::BandPass:
            if (!s.steepLegacy && (n == 1 || n == 3 || n == 5)) return bandPassSteps(s.freq, s.q, fs, n, s.edgeLegacy);
            if (n == 1 || n == 3 || n == 5) return bandPassHalf(s.freq, s.q, fs, n, s.bpLegacy);
            if (s.bpLegacy) return bandPassPow(s.freq, s.q, fs, n >= 2 && n % 2 == 0 ? n / 2 : 1);
            return bandPassN(s.freq, s.q, fs, n == 0 ? 8 : n / 2, s.edgeLegacy, s.chainLegacy);
        // brickwall on the tilt shelf is its 96 dB/oct design (measured: identical impulse responses)
        case Shape::TiltShelf: return tilt(s.freq, s.gain, s.q, fs, n == 0 ? 16 : n, s.steepLegacy, s.edgeLegacy);
        case Shape::FlatTilt: { Design d; d.supported = false; return d; }
    }
    return {};
}

void response(const Design& d, double f, double fs, double& re, double& im) {
    double w = 2 * kPi * f / fs;
    cd z1 = std::polar(1.0, -w), z2 = std::polar(1.0, -2 * w), H = 1;
    for (int i = 0; i < d.n; ++i) {
        const Biquad& q = d.sec[size_t(i)];
        H *= (q.b0 + q.b1 * z1 + q.b2 * z2) / (1.0 + q.a1 * z1 + q.a2 * z2);
    }
    re = H.real(); im = H.imag();
}

}  // namespace deq
