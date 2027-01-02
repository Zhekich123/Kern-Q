#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "deq_processor.h"

#include <array>
#include <atomic>

// Kern-Q: 24-band equalizer with per-band dynamics. Parameter IDs are fixed forever (see createLayout).
class KernqAudioProcessor final : public juce::AudioProcessor, private juce::AudioProcessorValueTreeState::Listener
{
public:
    static constexpr int kBands = deq::kMaxBands;
    static constexpr int kModelVersion = 17;  // 17: level and order of the sections of steep bells, notches and band passes, filter memory at real roots (parameter ramps, 17.12); 16: dynamics timing 4 - instantaneous detector per shape, closed knee, filter nodes 1 dB apart, new automatic threshold (17.12); 15: resonant shelves and low cuts near Nyquist, 6 dB/oct band pass far below f0 (17.12); 14: gain + dynamics x gain scale limited to +-30 dB (17.12); 13: steep bells and notches, 6 / 18 / 30 dB/oct resonance by resonance (17.12); 12: steep band pass section by section, brickwall band pass (17.12); 11: resonant low-cut sections from the measured table (13.12); 10: brickwall zero pairs nearest to their poles (ramps, 13.12); 9: dynamics detector timing 3 (13.12); 8: dynamics detector timing 2 (13.12); 2: slope on notch, band pass, tilt shelf; 3: on the bell; 4: bell 18 / 30; 5: notch, band pass 18 / 30; 6: band pass 6; 7: steep bells in closed form (13.12)
    static const juce::StringArray& shapeNames();
    static const juce::StringArray& slopeNames();
    static const juce::StringArray& placementNames();
    static deq::Shape shapeAt (int choice) noexcept;
    // the reverse: the place of a shape in shapeNames() (the engine numbers the shapes in another order)
    static int choiceOf (deq::Shape s) noexcept;
    static juce::String pid (int band, const char* name) { return "b" + juce::String (band + 1) + "_" + name; }

    KernqAudioProcessor();
    ~KernqAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Kern-Q"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;

    // band settings as the processor sees them (UI thread)
    deq::BandParams readBand (int band) const noexcept;
    double sampleRateForUi() const noexcept { return uiRate.load(); }
    // every setting of a band back to its default (used when a band is removed or created), as host gestures
    void resetBand (int band);
    // several values of one band as one user step: one gesture for the host, and only the values that change
    void setBandValues (int band, std::initializer_list<std::pair<const char*, float>> plain, bool restDefault);
    // the dynamic gain of a band for the display: averaged over the `length` samples before position `end` of the output's ring
    float dynGainDb (int band, uint32_t end, int length) const noexcept { return dynTrace.shown (band, end, length); }

    // analyzer: mono rings of input (0), output (1) and side chain (2); one writer (audio), one reader (UI)
    static constexpr int kAnRing = 1 << 16;
    uint32_t analyzerWritten (int which) const noexcept { return anWrite[(size_t) which].load (std::memory_order_acquire); }
    void readAnalyzer (int which, float* dst, int n, uint32_t end) const noexcept;  // the n samples before position end
    std::atomic<bool> analyzerOn { false };
    std::atomic<bool> scShown { false };  // a band hears a connected side chain: its spectrum is drawn
    // band listening, driven by the window while the mouse button is held (never saved): band index or -1, level in dB
    std::atomic<int> soloBand { -1 };
    std::atomic<float> soloDb { 0.0f };
    std::atomic<float> uiDbRange { 12.0f };  // dB scale of the display: 3, 6, 12 or 30 (saved with the project)
    std::atomic<float> uiScale { 1.0f };  // window size relative to the design size (saved with the project)

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void pushAnalyzer (const float* l, const float* r, int n, int which) noexcept;
    int mainChannels = 2, scChannels = 0;  // set in prepareToPlay (the layout does not change while playing)

    struct BandPtrs
    {
        std::atomic<float>* used {}; std::atomic<float>* on {}; std::atomic<float>* shape {}; std::atomic<float>* slope {};
        std::atomic<float>* freq {}; std::atomic<float>* gain {}; std::atomic<float>* q {}; std::atomic<float>* place {};
        std::atomic<float>* dyn {}; std::atomic<float>* range {}; std::atomic<float>* thr {}; std::atomic<float>* dmode {};
        std::atomic<float>* att {}; std::atomic<float>* rel {}; std::atomic<float>* ratio {}; std::atomic<float>* knee {};
        std::atomic<float>* thrAuto {}; std::atomic<float>* sc {};
    };
    std::array<BandPtrs, kBands> bp {};
    std::atomic<float>* pOutput {}; std::atomic<float>* pScale {}; std::atomic<float>* pAutoGain {};

    deq::Processor dsp;
    std::array<deq::BandParams, kBands> sent {};
    std::array<bool, kBands> haveSent {};
    // bands whose parameters moved since the last block (bit per band): only these are read again on the audio thread
    std::atomic<uint32_t> dirtyBands { 0xffffffffu };
    bool anyScSent = false;
    // called after the value the processor reads is stored (any thread, also the audio one: no allocation here);
    // band parameter IDs are "b<number>_<name>"
    void parameterChanged (const juce::String& id, float) override
    {
        int b = 0;
        for (int i = 1; i < 4; ++i)
        {
            const auto c = id[i];
            if (c == '_') break;
            b = b * 10 + (int) (c - '0');
        }
        if (b >= 1 && b <= kBands)
            dirtyBands.fetch_or (1u << (b - 1), std::memory_order_release);
    }
    deq::DynTrace dynTrace { kBands };
    std::atomic<double> uiRate { 48000.0 };
    std::atomic<int> modelVersion { kModelVersion };
 public:
    int getModelVersion() const noexcept { return modelVersion.load (std::memory_order_relaxed); }
 private:

    std::array<std::array<float, kAnRing>, 3> anRing {};
    std::array<std::atomic<uint32_t>, 3> anWrite {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KernqAudioProcessor)
};
