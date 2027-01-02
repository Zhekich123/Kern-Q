// deq — the equalizer engine: up to 24 bands in series, parameter smoothing, stereo placement.
// Real-time safe: prepare() allocates nothing either (fixed arrays); process() never allocates, locks or does I/O.
// Behaviour described in deq/docs/model.md ("Parameter changes", "Processing").
#pragma once
#include "deq_design.h"
#include "deq_dyn_trace.h"
#include "deq_dynamics.h"
#include "deq_solo.h"

#include <algorithm>
#include <array>
#include <cstdint>

namespace deq {

enum class Placement : uint8_t { Stereo, Left, Right, Mid, Side };

struct BandParams {
    bool used = false;      // band exists
    bool enabled = true;    // band switched on
    Shape shape = Shape::Bell;
    Slope slope = Slope::s12;
    Placement placement = Placement::Stereo;
    double freq = 1000.0;   // Hz
    double gain = 0.0;      // dB (parameter value; the dead zone is applied by the design)
    double q = 1.0;
    DynParams dyn;          // per-band dynamics (off by default)
    bool iterRoots = false; // models up to 6 (see BandSettings)
    bool bwLegacy = false;  // models up to 9 (see BandSettings)
    bool bpLegacy = false;  // models up to 11 (see BandSettings)
    bool steepLegacy = false;  // models up to 12 (see BandSettings)
    bool edgeLegacy = false;   // models up to 14 (see BandSettings)
    bool chainLegacy = false;  // models up to 16 (see BandSettings)
    bool openGain = false;     // models up to 13: gain plus dynamics times gain scale without the +-30 dB limit
    bool lcLegacy = false;  // models up to 10 (see BandSettings)
};

constexpr int kMaxBands = 24;
constexpr int kTick = 32;   // parameter smoothing advances once per 32 samples, counted from the start of each host block

// Linear ramp of one parameter; restarted from the current value whenever the target changes.
struct Ramp {
    double value = 0, start = 0, target = 0;
    double length = 1;      // samples
    double elapsed = 0;     // samples since the ramp started
    bool active = false;
    void snap(double v) { value = start = target = v; active = false; elapsed = 0; }
    // u: change expressed on the common scale (dB for gain, 4 per octave for frequency, 1.5 per unit of Q)
    void retarget(double t, double u, double fs);
    void advance(double samples);
};

// Ramp duration for a change of size u on the common scale (ms).
double rampMs(double u);

class Processor {
public:
    void prepare(double sampleRate);
    void reset();                                   // clears filter states, snaps all ramps to their targets
    void setBand(int index, const BandParams& p);   // call at the start of a block (before process)
    void setOutputGain(double dB);                  // output level, ramps linearly in amplitude over 150 ms
    void setGainScale(double percent);              // scales all band gains (100 % = as set)
    void setAutoGain(bool on);                      // static level correction from the band settings
    // Band listening: the output becomes the region the band works on (index -1: off), at a listening level in dB.
    // Fades over 20 ms; the equalizer keeps running behind it. With listening off the sound path is untouched.
    void setSolo(int index, double levelDb);
    double autoGainTargetDb() const { return agTargetDb_; }
    // In-place stereo processing; right may equal nullptr for mono (then placement is ignored).
    void process(float* left, float* right, int numSamples);
    // Side-chain input for the next process() call (same length; right may be nullptr for mono; both nullptr: no side chain,
    // bands set to it hear silence). Bands without dyn.external never read it.
    void setSidechain(const float* left, const float* right) { scInL_ = left; scInR_ = right; }
    // for the display: the dynamic gain of the bands is noted along the sound from sample count `pos` on (nullptr: not noted)
    void setDynTrace(DynTrace* trace, uint32_t pos) { trace_ = trace; tracePos_ = pos; }

    const BandParams& band(int i) const { return bands_[size_t(i)].p; }
    double bandDynDb(int i) const { return bands_[size_t(i)].dynDb; }   // momentary dynamic gain (for display)

    // filter states (public so that helpers can convert between the two realisations)
    struct Df1 { double x1 = 0, x2 = 0, y1 = 0, y2 = 0; };
    struct SvfState { double s1 = 0, s2 = 0; };
    struct SvfCoef { double g, k, chp, cbp, clp; bool ok; };

private:
    static constexpr int kNodes = 16, kNoNode = 1 << 30;
    struct BandState {
        BandParams p;                   // latest target
        BellCache bellCache;            // gain-independent parts of the bell design (dynamic bands redesign often)
        bool haveParams = false;
        Ramp gain, logf, q;
        Design d;
        int lastSections = 0;
        std::array<std::array<Df1, kMaxSections>, 2> st{};
        int rootKind = 0;      // see realRoots()
        int refill = 0;        // channels (bit 0: left or mid, bit 1: right or side) whose filter memory starts again from the first sample of the next piece
        std::array<double, 2> fade{}, fadeTo{};  // how far the band is in on each channel: 20 ms straight lines (measured); models up to 16 switch at once
        bool fading() const { return fade != fadeTo; }
        bool live() const { return haveParams && ((p.used && p.enabled) || (!p.chainLegacy && (fade[0] > 0 || fade[1] > 0))); }
        bool dirty = true;
        DynDetector det;
        double dynDb = 0;               // dynamic gain used by the current design
        // where the dynamic gain last turned back toward the static gain (measured: past the +-30 dB limit the nodes of the way back count from there)
        double turnPrev = 0, turnPeak = 0; int turnDir = 0, turnId = 0;
        Design d0;                      // previous design: coefficients glide from d0 to d across a tick (dynamics)
        bool glide = false;
        std::array<std::array<SvfState, kMaxSections>, 2> sv{};  // state-variable realisation (dynamic bands)
        bool svValid = false;           // sv holds the current state (else it is derived from the DF1 history)
        // model 16: the filter of a dynamic band is designed only at gains 1 dB apart; between these nodes the state-variable
        // coefficients move on straight lines (docs/model.md)
        struct Node { int key = kNoNode, n = 0; std::array<SvfCoef, kMaxSections> c; };
        std::array<Node, kNodes> nodes;
        bool nodeMode = false;          // the running piece takes its coefficients from n0c .. n1c
        bool nodeStale = false;         // d is older than the coefficients in n1c
        std::array<SvfCoef, kMaxSections> n0c, n1c;
        double mix0 = 1;                // dead-zone mix at the end of the previous piece
    };
    BandSettings settingsAt(BandState& b, double g) const;
    void updateRootKinds(int blockLength);
    void clearRestingMemory();
    void updateFades(BandState& b);
    bool atRest();
    std::array<int, kMaxBands> live_{};  // bands at work in the current block
    int numLive_ = 0;
    uint32_t maybeLive_ = 0;  // bands to look at: set from outside since they last rested
    const BandState::Node& node(BandState& b, int key, double g);
    bool runNodes(BandState& b, const double* gains, int n, bool stereo);
    void redesign(BandState& b);
    static void runDf1Stereo(const BandState& b, int s, double* l, double* r, Df1& zl, Df1& zr, int n);
    static void runDf1(const BandState& b, int s, double* x, Df1& z, int n);
    void runBand(BandState& b, double* l, double* r, int n, bool stereo);

    // per-sample linear ramp of a linear gain
    struct AmpRamp {
        double value = 1, start = 1, target = 1, length = 1, pos = 0;
        void snap(double v) { value = start = target = v; pos = length; }
        void retarget(double t, double samples) { start = value; target = t; length = std::max(1.0, samples); pos = 0; }
        double next() {
            if (pos >= length) return value = target;
            pos += 1;
            value = start + (target - start) * std::min(pos / length, 1.0);
            return value;
        }
    };
    double fs_ = 48000;
    double outDb_ = 0, scalePct_ = 100;
    bool autoGain_ = false, agDirty_ = true, fresh_ = true;
    double agTargetDb_ = 0;
    Ramp scale_;
    AmpRamp outAmp_, agAmp_;
    // listening
    void soloBegin();
    void soloTick(double* l, double* r, int n, bool stereo);  // input of the tick in, listened signal out
    int soloReq_ = -1, soloBand_ = -1;      // asked for / sounding (or fading out)
    double soloDb_ = 0;
    bool soloDirty_ = false;
    Ramp soloGain_, soloLogf_, soloQ_;
    BandParams soloP_;
    SoloFilter soloFilter_;
    AmpRamp soloMix_, soloAmp_;
    std::array<BandState, kMaxBands> bands_{};
    std::array<double, kTick> bufL_{}, bufR_{}, inL_{}, inR_{}, inM_{}, inS_{}, scL_{}, scR_{};
    const float* scInL_ = nullptr; const float* scInR_ = nullptr;
    DynTrace* trace_ = nullptr; uint32_t tracePos_ = 0;
};

}  // namespace deq
