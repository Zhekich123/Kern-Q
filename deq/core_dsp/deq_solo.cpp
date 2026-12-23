#include "deq_solo.h"

#include <algorithm>
#include <cmath>

namespace deq {

SoloDesign soloDesign(Shape shape, Slope slope, double f0, double gain, double q, double fs) {
    SoloDesign r;
    // nominal slope in dB/oct; the brickwall counts as the steepest one
    const int s = slope == Slope::Brickwall ? 96 : 6 * slopeOrder(slope);
    auto part = [&](Shape sh, Slope sl, double f, double g, double Q) {
        return design(BandSettings{sh, sl, std::clamp(f, 1.0, 0.4999 * fs), g, std::clamp(Q, 0.025, 40.0)}, fs);
    };
    switch (shape) {
        case Shape::Bell:
        case Shape::Notch: {
            // a band pass of the band's slope, narrowed to the part that is clearly heard, inside a wide steep band pass
            const int sb = std::max(s, 12);
            r.main = part(Shape::BandPass, slope, f0, 0, q * (1.0 + 24.0 / sb));
            r.edge = part(Shape::BandPass, Slope::s96, f0, 0, q * (shape == Shape::Bell ? 0.4 : 0.9));
            if (shape == Shape::Bell) r.level = std::pow(10.0, std::max(gain, 0.0) / 20.0);  // a boost is heard as boosted
            break;
        }
        case Shape::LowShelf:
        case Shape::HighShelf: {
            // the side the shelf moves, with the corner at the far end of the transition
            constexpr double kQExp = 3.4657359027997265 / 7.3777589082278725;  // ln 32 / ln 1600
            const double d = std::sqrt(2.0) * 12.0 / s / (s > 6 ? std::pow(q, kQExp) : 1.0);
            const double k = d / 2 + std::sqrt(1 + d * d / 4);
            const Slope sl = s > 48 ? slope : Slope::s48;
            r.main = shape == Shape::LowShelf ? part(Shape::HighCut, sl, f0 * k, 0, 1.0) : part(Shape::LowCut, sl, f0 / k, 0, 1.0);
            break;
        }
        case Shape::LowCut: r.main = part(Shape::HighCut, slope, f0, 0, 1.0); break;   // what the cut removes
        case Shape::HighCut: r.main = part(Shape::LowCut, slope, f0, 0, 1.0); break;
        case Shape::BandPass: r.main = part(Shape::BandPass, slope, f0, 0, q); break;
        case Shape::FlatTilt: r.main = part(Shape::BandPass, slope, f0, 0, 1.0); break;
        case Shape::TiltShelf: r.main = part(Shape::TiltShelf, slope, f0, gain, q); break;
    }
    return r;
}

void SoloFilter::set(const SoloDesign& d) {
    const int n = d.main.n + d.edge.n;
    if (n != n_) { st_ = {}; n_ = n; }
    level_ = d.level;
    for (int i = 0; i < n; ++i) {
        const Biquad& q = i < d.main.n ? d.main.sec[size_t(i)] : d.edge.sec[size_t(i - d.main.n)];
        Coef& c = c_[size_t(i)];
        const bool was = c.svf;
        c.bq = q;
        const double sp = 1 + q.a1 + q.a2, sm = 1 - q.a1 + q.a2;
        c.svf = !(std::abs(q.a2) < 1e-15 && std::abs(q.b2) < 1e-15) && sp > 0 && sm > 0;
        if (c.svf != was) for (auto& ch : st_) ch[size_t(i)] = {};
        if (!c.svf) continue;
        c.g = std::sqrt(sp / sm);
        const double D = 4.0 / sm;
        c.k = (1 - q.a2) * D / (2 * c.g);
        c.inv = 1.0 / (1 + c.k * c.g + c.g * c.g);
        c.chp = D * (q.b0 - q.b1 + q.b2) / 4;
        c.cbp = D * (q.b0 - q.b2) / (2 * c.g);
        c.clp = D * (q.b0 + q.b1 + q.b2) / (4 * c.g * c.g);
    }
}

void SoloFilter::process(double* x, int n, int channel) {
    auto fl = [](double v) { return std::abs(v) < 1e-30 ? 0.0 : v; };
    for (int s = 0; s < n_; ++s) {
        const Coef& c = c_[size_t(s)];
        State& z = st_[size_t(channel)][size_t(s)];
        double a = z.a, b = z.b;
        if (c.svf)
            for (int i = 0; i < n; ++i) {
                const double hp = (x[i] - (c.k + c.g) * a - b) * c.inv;
                const double bp = c.g * hp + a; a = c.g * hp + bp;
                const double lp = c.g * bp + b; b = c.g * bp + lp;
                x[i] = c.chp * hp + c.cbp * bp + c.clp * lp;
            }
        else
            for (int i = 0; i < n; ++i) {
                const double y = c.bq.b0 * x[i] + c.bq.b1 * a - c.bq.a1 * b;
                a = x[i]; b = y; x[i] = y;
            }
        z = {fl(a), fl(b)};
    }
    for (int i = 0; i < n; ++i) x[i] *= level_;
}

}  // namespace deq
