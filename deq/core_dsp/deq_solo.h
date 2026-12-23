// deq — band listening: while a band is listened to, the output is the plug-in input through a filter that passes the
// region the band works on (not the band's own effect). Rules: deq/docs/model.md ("Band listening").
// Real-time safe: fixed arrays, no allocation, no locks.
#pragma once
#include "deq_design.h"

#include <array>

namespace deq {

// The listening filter of a band: one or two cascades in series and a level (linear).
struct SoloDesign {
    Design main, edge;      // edge is used by the bell and the notch only (edge.n = 0 otherwise)
    double level = 1.0;
};
SoloDesign soloDesign(Shape shape, Slope slope, double freq, double gain, double q, double fs);

// The two cascades with their states (state-variable form: safe while the frequency is being dragged).
class SoloFilter {
public:
    void reset() { st_ = {}; }
    void set(const SoloDesign& d);
    void process(double* x, int n, int channel);

private:
    struct Coef { double g, k, inv, chp, cbp, clp; Biquad bq; bool svf; };
    struct State { double a = 0, b = 0; };  // SVF: the two integrators; first-order section: x1, y1
    std::array<Coef, 2 * kMaxSections> c_{};
    std::array<std::array<State, 2 * kMaxSections>, 2> st_{};
    int n_ = 0;
    double level_ = 1.0;
};

}  // namespace deq
