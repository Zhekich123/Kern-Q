// deq — per-band dynamics (first version, measured; see model.md "Band dynamics").
// The detector listens to the plugin input through a band-pass at the band frequency, forms a ripple-free envelope with a
// quadrature allpass pair, takes the louder channel, converts it to dB, smooths the level (attack and release depend on the
// band frequency and on the detector's own response time) and maps it through a soft knee onto the dynamic gain.
// Real-time safe: no allocation, no locks.
#pragma once
#include <vector>
#include <array>

namespace deq {
// attack of the fast path of a bell, ms (measured table; coarse: only the columns a tilt reads)
double bellAttackMs(double f, double q, bool coarse = false);

struct DynParams {
    bool enabled = false;
    double range = 0.0;        // dB, -30 .. +30: gain added at full action
    double threshold = -30.0;  // dB
    bool autoThreshold = false;  // Auto: the threshold follows the signal (peak tracker - |range|), see model.md
    // Manual mode (an addition of this plug-in): own timing and curve. Auto = the measured reference behaviour.
    bool manual = false;
    double attackMs = 10.0;    // level attack
    double releaseMs = 150.0;  // level release
    double ratio = 4.0;        // 1 .. 100 (100 = limiting)
    double kneeDb = 6.0;       // 0 .. 24
    bool external = false;     // the detector hears the side-chain input (louder channel), for any placement; Auto follows it too
    int timingSet = 4;         // detector timing: 1 = models up to 7, 2 = model 8, 3 = models 9 - 15, 4 = model 16 (current)
};

struct DynTiming;
class DynDetector {
public:
    void prepare(double fs);
    void reset();
    // band settings that shape the detector (call when they change; cheap)
    // kind (timing 4 only): what the detector hears - 0 = band-pass (bell), 3 = band-pass (tilt: other times), 1 = low-pass (low shelf), 2 = high-pass
    // (high shelf)
    void setBand(double freq, double q, int kind = 0);
    // detector timing set (see DynParams::timingSet and model.md)
    void setTimingSet(int set) { if (set != set_) { set_ = set; if (bandSet_) { bandSet_ = false; setBand(freq_, q_, kind_); } } }
    // Runs the detector over n samples of the two signals it listens to (b may be nullptr) and returns the dynamic gain
    // in dB reached at the end (0 when below threshold, up to range).
    // trace (may be nullptr, timing 4 only): receives the signed gain in dB after each of the n samples
    double process(const double* a, const double* b, int n, const DynParams& p, double* trace = nullptr);
    bool perSample(const DynParams& p) const { return p.timingSet >= 4 && !p.manual; }
    double gainDb() const { return gr_; }

private:
    double fs_ = 48000;
    double b0_ = 0, a1_ = 0, a2_ = 0;          // band-pass (b1 = 0, b2 = -b0)
    double lb0_ = 0, lb1_ = 0;                 // low- / high-pass numerator (b2 = b0), kinds 1 and 2
    int kind_ = 0;
    std::array<double, 4> za_{}, zb_{};        // x1, x2, y1, y2 per channel
    // quadrature pair: two chains of 4 second-order allpasses in z^-2 (transposed form: w[n-1], w[n-2] each)
    // + one-sample delay on the first chain
    // both channels side by side (lane 0 = first channel, lane 1 = second)
    double wi1_[4][2]{}, wi2_[4][2]{}, wq1_[4][2]{}, wq2_[4][2]{};  // w[n-1], w[n-2] per stage and lane
    double pd_[2]{};                                                 // one-sample delay of the first chain
    double offsetDb_ = 0;                       // level offset at the band frequency (measured table over Q and frequency)
    double kneeExtra_ = 0;                      // extra knee width (measured table over Q and frequency)
    double freq_ = 1000, qd_ = 1, q_ = 1;
    bool bandSet_ = false;                      // setBand has run for freq_ / q_
    int set_ = 4;                               // timing set, see DynParams::timingSet
    bool peak_ = false;                         // level = band-pass peak over one period (timing 3)
    std::vector<double> pkVal_;                 // sliding maximum (monotonic queue, ring of pkCap_)
    std::vector<long long> pkIdx_;
    int pkCap_ = 0, pkHead_ = 0, pkCount_ = 0, pkWin_ = 1;
    long long pkN_ = 0;
    double pkLastMx_ = -1, pkLastDb_ = 0;       // last peak and its level (offset included)
    const DynTiming& timing() const;
    double pow_ = 0;                            // smoothed envelope power
    double lev_ = -300;                         // smoothed level, dB
    double track_ = -40;                        // Auto threshold: peak tracker, dB
    double trackP_ = 1e-4;                      // the same tracker as power (no logarithm per sample)
    double trackA_ = 0.01, trackRel_ = 0;       // timing 4: the threshold rides on an amplitude follower
    double trackFall_ = 0, trackDecay_ = 1;     // its fall per sample: dB and power factor
    double gr_ = 0;                             // dynamic gain, dB magnitude (>= 0)
    double grf_ = 0, grs_ = 0;                  // fast and slow paths
    double grt_ = 0, cgt_ = 1;                  // timing 4: held target and its release coefficient
    double csa_ = 0, csr_ = 0, cga_ = 1;
    double cp_ = 1, ca_ = 0, cr_ = 0, cgr_ = 0;          // smoothing coefficients (Auto; attack/release follow the band)
    void updateTiming();
    double mAttack_ = -1, mRelease_ = -1, mca_ = 0, mcr_ = 0;  // Manual: cached coefficients
};

// Auto-mode timing (measured). Exposed so that measurement tools can refit it; the plug-in never changes it.
struct DynTiming {
    double attA, attB, attK, relR0, relR1, gainReleaseMs;
    double powP0 = 0, powP1 = 0;  // power smoothing after the envelope: P0 ms + P1 periods (0 = none)
    // program-dependent release: a slow path charges from the fast one (attack slowAttackMs, release slowReleaseMs);
    // the gain is the larger of the two. slowAttackMs = 0 disables it. gainAttackMs: lag of the fast path (0 = instant)
    double slowAttackMs = 0, slowReleaseMs = 0, gainAttackMs = 0;
    bool slowSeries = false;  // true: the slow path follows the knee output and the fast path releases toward it
    // fast-path attack lag law (used when lagC0 != 0): ln(ms) = c0 + c1*log2(f/1k) + c2*s + c3*s*log2(f/1k),
    // s = log2(Q) clipped to [-1, 1]
    double lagC0 = 0, lagC1 = 0, lagC2 = 0, lagC3 = 0;
    // timing 3 (model 9): the level is the band-pass peak over one period of the band frequency (no quadrature pair, no
    // level smoothing); the fast path attacks with ln(ms) = c0 + c1 L + c2 L^2 + c3 S + c4 S L + c5 S^2, L = log2(f/1k), S = log2(Q)
    bool peakEnv = false;
    double tauC[6] = {0, 0, 0, 0, 0, 0};
    double pkPeriods = 1.0, pkMinMs = 0.0;  // peak window: max(pkPeriods periods, pkMinMs)
    // timing 4 (model 16): the level is the instantaneous band-pass power; the curve output is held - it rises at once and
    // falls exponentially (targetReleaseMs) toward the present value; the slow path charges from the held value and the fast
    // path moves toward the larger of the two. timeTables: attack, hold and fast release follow frequency and Q (measured).
    // targetReleaseMs = 0: not used
    double targetReleaseMs = 0;
    bool timeTables = false;
};
DynTiming& dynTiming();

// Static curve: magnitude of the dynamic gain (dB, 0 .. |range|) for a detector level x dB above the threshold.
double dynKnee(double x, double range, double extraWidth = 0.0);
// Manual mode static curve: magnitude of the dynamic gain for a level x dB above the threshold.
double manualCurve(double x, double ratio, double kneeDb, double range);

}  // namespace deq
