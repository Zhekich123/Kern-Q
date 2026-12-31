#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <bit>
#include <cmath>

namespace
{
using APF = juce::AudioParameterFloat;
using APC = juce::AudioParameterChoice;
using APB = juce::AudioParameterBool;

juce::NormalisableRange<float> logRange (float lo, float hi, float step = 0.0f)
{
    juce::NormalisableRange<float> r (
        lo, hi,
        [] (float a, float b, float t) { return a * std::pow (b / a, t); },
        [] (float a, float b, float v) { return std::log (v / a) / std::log (b / a); });
    r.interval = step;
    return r;
}

juce::AudioParameterFloatAttributes fmt (std::function<juce::String (float)> f)
{
    return juce::AudioParameterFloatAttributes().withStringFromValueFunction ([f] (float v, int) { return f (v); });
}

juce::String hz (float v)
{
    return v >= 1000.0f ? juce::String (v / 1000.0f, v >= 10000.0f ? 1 : 2) + " kHz" : juce::String (v, v >= 100.0f ? 0 : 1) + " Hz";
}
juce::String db (float v, int d = 1) { return juce::String (v, d) + " dB"; }
juce::String ms (float v) { return v >= 100.0f ? juce::String (v, 0) + " ms" : juce::String (v, 1) + " ms"; }

// exact comparison on purpose: any change of a parameter value must reach the engine
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wfloat-equal"
#endif
bool sameBand (const deq::BandParams& a, const deq::BandParams& b) noexcept
{
    return a.used == b.used && a.enabled == b.enabled && a.shape == b.shape && a.slope == b.slope && a.placement == b.placement
           && a.freq == b.freq && a.gain == b.gain && a.q == b.q && a.dyn.enabled == b.dyn.enabled && a.dyn.range == b.dyn.range
           && a.dyn.threshold == b.dyn.threshold && a.dyn.autoThreshold == b.dyn.autoThreshold && a.dyn.manual == b.dyn.manual && a.dyn.attackMs == b.dyn.attackMs
           && a.dyn.external == b.dyn.external && a.dyn.releaseMs == b.dyn.releaseMs && a.dyn.ratio == b.dyn.ratio && a.dyn.kneeDb == b.dyn.kneeDb && a.dyn.timingSet == b.dyn.timingSet
           && a.iterRoots == b.iterRoots && a.bwLegacy == b.bwLegacy && a.lcLegacy == b.lcLegacy && a.bpLegacy == b.bpLegacy && a.steepLegacy == b.steepLegacy && a.edgeLegacy == b.edgeLegacy && a.chainLegacy == b.chainLegacy && a.openGain == b.openGain;
}
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
} // namespace

const juce::StringArray& KernqAudioProcessor::shapeNames()
{
    static const juce::StringArray s { "Bell", "Low Shelf", "Low Cut", "High Shelf", "High Cut", "Notch", "Band Pass", "Tilt Shelf" };
    return s;
}
const juce::StringArray& KernqAudioProcessor::slopeNames()
{
    static const juce::StringArray s { "6 dB/oct", "12 dB/oct", "18 dB/oct", "24 dB/oct", "30 dB/oct",
                                       "36 dB/oct", "48 dB/oct", "72 dB/oct", "96 dB/oct", "Brickwall" };
    return s;
}
const juce::StringArray& KernqAudioProcessor::placementNames()
{
    static const juce::StringArray s { "Stereo", "Left", "Right", "Mid", "Side" };
    return s;
}
deq::Shape KernqAudioProcessor::shapeAt (int c) noexcept
{
    static constexpr deq::Shape map[] = { deq::Shape::Bell,    deq::Shape::LowShelf, deq::Shape::LowCut,   deq::Shape::HighShelf,
                                          deq::Shape::HighCut, deq::Shape::Notch,    deq::Shape::BandPass, deq::Shape::TiltShelf };
    return map[juce::jlimit (0, 7, c)];
}

int KernqAudioProcessor::choiceOf (deq::Shape s) noexcept
{
    for (int c = 0; c < 8; ++c)
        if (shapeAt (c) == s) return c;
    return 0;
}

juce::AudioProcessorValueTreeState::ParameterLayout KernqAudioProcessor::createLayout()
{
    // IDs and ranges never change; new parameters are only added (with a default that keeps the previous sound)
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    for (int b = 0; b < kBands; ++b)
    {
        const juce::String n = "Band " + juce::String (b + 1) + " ";
        auto id = [b] (const char* s) { return juce::ParameterID { pid (b, s), 1 }; };
        l.add (std::make_unique<APB> (id ("used"), n + "Used", false));
        l.add (std::make_unique<APB> (id ("on"), n + "Enabled", true));
        l.add (std::make_unique<APC> (id ("shape"), n + "Shape", shapeNames(), 0));
        l.add (std::make_unique<APC> (id ("slope"), n + "Slope", slopeNames(), 1));
        l.add (std::make_unique<APF> (id ("freq"), n + "Frequency", logRange (10.0f, 30000.0f), 1000.0f, fmt (hz)));
        l.add (std::make_unique<APF> (id ("gain"), n + "Gain", juce::NormalisableRange<float> (-30.0f, 30.0f, 0.01f), 0.0f,
                                      fmt ([] (float v) { return db (v, 2); })));
        l.add (std::make_unique<APF> (id ("q"), n + "Q", logRange (0.025f, 40.0f), 1.0f,
                                      fmt ([] (float v) { return juce::String (v, v < 1.0f ? 3 : 2); })));
        l.add (std::make_unique<APC> (id ("place"), n + "Stereo Placement", placementNames(), 0));
        l.add (std::make_unique<APB> (id ("dyn"), n + "Dynamics", false));
        l.add (std::make_unique<APF> (id ("range"), n + "Dynamic Range", juce::NormalisableRange<float> (-30.0f, 30.0f, 0.01f), 0.0f,
                                      fmt ([] (float v) { return db (v, 2); })));
        l.add (std::make_unique<APF> (id ("thr"), n + "Threshold", juce::NormalisableRange<float> (-90.0f, 0.0f, 0.1f), -30.0f,
                                      fmt ([] (float v) { return db (v); })));
        l.add (std::make_unique<APC> (id ("dmode"), n + "Dynamics Mode", juce::StringArray { "Auto", "Manual" }, 0));
        // added in 0.2: automatic threshold (default for new instances; projects saved without it keep a fixed threshold)
        l.add (std::make_unique<APB> (id ("thrAuto"), n + "Auto Threshold", true));
        l.add (std::make_unique<APF> (id ("att"), n + "Attack", logRange (0.1f, 200.0f), 10.0f, fmt (ms)));
        l.add (std::make_unique<APF> (id ("rel"), n + "Release", logRange (5.0f, 2000.0f), 150.0f, fmt (ms)));
        l.add (std::make_unique<APF> (id ("ratio"), n + "Ratio", logRange (1.0f, 100.0f), 4.0f,
                                      fmt ([] (float v) { return v >= 99.5f ? juce::String ("inf : 1") : juce::String (v, 1) + " : 1"; })));
        l.add (std::make_unique<APF> (id ("knee"), n + "Knee", juce::NormalisableRange<float> (0.0f, 24.0f, 0.1f), 6.0f,
                                      fmt ([] (float v) { return db (v); })));
    }
    l.add (std::make_unique<APF> (juce::ParameterID { "output", 1 }, "Output", juce::NormalisableRange<float> (-36.0f, 36.0f, 0.01f), 0.0f,
                                  fmt ([] (float v) { return db (v, 2); })));
    l.add (std::make_unique<APF> (juce::ParameterID { "gainScale", 1 }, "Gain Scale", juce::NormalisableRange<float> (0.0f, 200.0f, 0.1f), 100.0f,
                                  fmt ([] (float v) { return juce::String (v, 1) + " %"; })));
    l.add (std::make_unique<APB> (juce::ParameterID { "autoGain", 1 }, "Auto Gain", false));
    // added in 0.15: the dynamics of a band hear the side-chain input (off: the previous sound)
    for (int b = 0; b < kBands; ++b)
        l.add (std::make_unique<APB> (juce::ParameterID { pid (b, "sc"), 1 }, "Band " + juce::String (b + 1) + " External Side Chain", false));
    return l;
}

KernqAudioProcessor::KernqAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                          .withInput ("Side Chain", juce::AudioChannelSet::stereo(), false)),
      apvts (*this, nullptr, "kernq", createLayout())
{
    for (int b = 0; b < kBands; ++b)
    {
        auto g = [this, b] (const char* s) { return apvts.getRawParameterValue (pid (b, s)); };
        auto& p = bp[(size_t) b];
        p.used = g ("used"); p.on = g ("on"); p.shape = g ("shape"); p.slope = g ("slope");
        p.freq = g ("freq"); p.gain = g ("gain"); p.q = g ("q"); p.place = g ("place");
        p.dyn = g ("dyn"); p.range = g ("range"); p.thr = g ("thr"); p.dmode = g ("dmode"); p.thrAuto = g ("thrAuto"); p.sc = g ("sc");
        p.att = g ("att"); p.rel = g ("rel"); p.ratio = g ("ratio"); p.knee = g ("knee");
    }
    for (auto* prm : getParameters())
        if (auto* w = dynamic_cast<juce::AudioProcessorParameterWithID*> (prm); w != nullptr && w->paramID.startsWithChar ('b'))
            apvts.addParameterListener (w->paramID, this);
    pOutput = apvts.getRawParameterValue ("output");
    pScale = apvts.getRawParameterValue ("gainScale");
    pAutoGain = apvts.getRawParameterValue ("autoGain");
}

bool KernqAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    if (layouts.inputBuses.size() > 1)
    {
        const auto sc = layouts.getChannelSet (true, 1);
        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo())
            return false;
    }
    return layouts.getMainInputChannelSet() == out;
}

deq::BandParams KernqAudioProcessor::readBand (int b) const noexcept
{
    const auto& p = bp[(size_t) b];
    deq::BandParams r;
    r.used = p.used->load() > 0.5f;
    r.enabled = p.on->load() > 0.5f;
    r.shape = shapeAt ((int) p.shape->load());
    r.slope = (deq::Slope) juce::jlimit (0, 9, (int) p.slope->load());
    // model 1: the slope did not act on the notch and the band pass, and the tilt shelf had 6 or 12 dB/oct only
    if (modelVersion.load (std::memory_order_relaxed) < 2
        && (r.shape == deq::Shape::Notch || r.shape == deq::Shape::BandPass || r.shape == deq::Shape::TiltShelf)
        && ! (r.shape == deq::Shape::TiltShelf && r.slope == deq::Slope::s6))
        r.slope = deq::Slope::s12;
    // models 1 and 2: the slope did not act on the bell
    if (modelVersion.load (std::memory_order_relaxed) < 3 && r.shape == deq::Shape::Bell)
        r.slope = deq::Slope::s12;
    // models up to 5: 6 dB/oct on the band pass was the 12 dB/oct one
    if (modelVersion.load (std::memory_order_relaxed) < 6 && r.shape == deq::Shape::BandPass && r.slope == deq::Slope::s6)
        r.slope = deq::Slope::s12;
    // models 2 to 4: 18 and 30 dB/oct on the notch and the band pass were the 12 dB/oct ones
    if (modelVersion.load (std::memory_order_relaxed) < 5 && (r.shape == deq::Shape::Notch || r.shape == deq::Shape::BandPass)
        && (r.slope == deq::Slope::s18 || r.slope == deq::Slope::s30))
        r.slope = deq::Slope::s12;
    // model 3: 18 and 30 dB/oct on the bell were the plain bell
    if (modelVersion.load (std::memory_order_relaxed) == 3 && r.shape == deq::Shape::Bell
        && (r.slope == deq::Slope::s18 || r.slope == deq::Slope::s30))
        r.slope = deq::Slope::s12;
    // models up to 6: steep bells from the iterative root finder
    r.iterRoots = modelVersion.load (std::memory_order_relaxed) < 7;
    // models up to 9: brickwall zero pairs in reverse order
    r.bwLegacy = modelVersion.load (std::memory_order_relaxed) < 10;
    // models up to 10: resonant low-cut sections from the approximation
    r.lcLegacy = modelVersion.load (std::memory_order_relaxed) < 11;
    // models up to 11: steep band pass from powers of the single section; its brickwall was the 12 dB/oct one
    r.bpLegacy = modelVersion.load (std::memory_order_relaxed) < 12;
    r.steepLegacy = modelVersion.load (std::memory_order_relaxed) < 13;
    r.edgeLegacy = modelVersion.load (std::memory_order_relaxed) < 15;
    r.chainLegacy = modelVersion.load (std::memory_order_relaxed) < 17;
    r.openGain = modelVersion.load (std::memory_order_relaxed) < 14;
    r.placement = (deq::Placement) juce::jlimit (0, 4, (int) p.place->load());
    r.freq = p.freq->load();
    r.gain = p.gain->load();
    r.q = p.q->load();
    r.dyn.enabled = p.dyn->load() > 0.5f;
    { const int mv = modelVersion.load (std::memory_order_relaxed);
      r.dyn.timingSet = mv < 8 ? 1 : mv < 9 ? 2 : mv < 16 ? 3 : 4; }  // model 8: detector timing 2; model 9: timing 3; model 16: timing 4
    r.dyn.range = p.range->load();
    r.dyn.threshold = p.thr->load();
    r.dyn.autoThreshold = p.thrAuto->load() > 0.5f;
    r.dyn.manual = p.dmode->load() > 0.5f;
    r.dyn.attackMs = p.att->load();
    r.dyn.releaseMs = p.rel->load();
    r.dyn.ratio = p.ratio->load();
    r.dyn.kneeDb = p.knee->load();
    r.dyn.external = p.sc->load() > 0.5f;
    return r;
}

void KernqAudioProcessor::prepareToPlay (double sampleRate, int)
{
    dsp.prepare (sampleRate);
    haveSent.fill (false);
    dirtyBands.store (0xffffffffu);
    uiRate.store (sampleRate);
    mainChannels = getMainBusNumInputChannels();
    scChannels = getBusCount (true) > 1 && getBus (true, 1)->isEnabled() ? getBus (true, 1)->getNumberOfChannels() : 0;
    setLatencySamples (0);
}

void KernqAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    // only the bands whose parameters moved are read (the listener marks them; a new state or model marks all)
    if (uint32_t m = dirtyBands.exchange (0, std::memory_order_acquire); m != 0)
    {
        for (; m != 0; m &= m - 1)
        {
            const int b = std::countr_zero (m);
            if (b >= kBands) break;
            // an unused band that the engine already has as unused: nothing to read (it is read in full when it is used again)
            if (haveSent[(size_t) b] && ! sent[(size_t) b].used && bp[(size_t) b].used->load() <= 0.5f)
                continue;
            const auto p = readBand (b);
            if (! haveSent[(size_t) b] || ! sameBand (p, sent[(size_t) b]))
            {
                dsp.setBand (b, p);
                sent[(size_t) b] = p;
                haveSent[(size_t) b] = true;
            }
        }
        anyScSent = false;
        for (int b = 0; b < kBands; ++b)
            anyScSent = anyScSent || (sent[(size_t) b].used && sent[(size_t) b].dyn.enabled && sent[(size_t) b].dyn.external);
    }
    const bool anySc = anyScSent;
    dsp.setOutputGain (pOutput->load());
    dsp.setGainScale (pScale->load());
    dsp.setAutoGain (pAutoGain->load() > 0.5f);
    dsp.setSolo (soloBand.load (std::memory_order_relaxed), soloDb.load (std::memory_order_relaxed));

    const int ns = buffer.getNumSamples();
    for (int c = getTotalNumInputChannels(); c < buffer.getNumChannels(); ++c)
        buffer.clear (c, 0, ns);
    // main channels first, then the side chain (its own bus); not connected = silence for the bands set to it
    float* l = buffer.getWritePointer (0);
    float* r = mainChannels > 1 ? buffer.getWritePointer (1) : nullptr;
    const float* scL = nullptr; const float* scR = nullptr;
    if (scChannels > 0)   // passed whenever connected: a band fading out still hears it; the engine reads it only for bands set to it
    {
        scL = buffer.getReadPointer (mainChannels);
        scR = scChannels > 1 ? buffer.getReadPointer (mainChannels + 1) : nullptr;
    }
    // a non-finite sample from upstream is silence here too: the analyzer sees the input before the engine does
    for (int c = 0; c < juce::jmin (buffer.getNumChannels(), mainChannels + scChannels); ++c)
        for (auto* x = buffer.getWritePointer (c), *e = x + ns; x != e; ++x)
            if (! std::isfinite (*x)) *x = 0.0f;
    const bool an = analyzerOn.load (std::memory_order_relaxed);
    scShown.store (anySc && scL != nullptr, std::memory_order_relaxed);
    if (an)
    {
        pushAnalyzer (l, r, ns, 0);
        if (anySc && scL != nullptr)
            pushAnalyzer (scL, scR, ns, 2);
    }
    dsp.setSidechain (scL, scR);
    dsp.process (l, r, ns);
    dsp.setSidechain (nullptr, nullptr);
    if (an)
        pushAnalyzer (l, r, ns, 1);
    for (int b = 0; b < kBands; ++b)
        if (sent[(size_t) b].used || dynDb[(size_t) b].load (std::memory_order_relaxed) != 0.0f)
            dynDb[(size_t) b].store ((float) dsp.bandDynDb (b), std::memory_order_relaxed);
}

void KernqAudioProcessor::pushAnalyzer (const float* l, const float* r, int ns, int which) noexcept
{
    auto& ring = anRing[(size_t) which];
    auto& wpos = anWrite[(size_t) which];
    uint32_t w = wpos.load (std::memory_order_relaxed);
    for (int i = 0; i < ns; ++i)
    {
        ring[w & (kAnRing - 1)] = r != nullptr ? 0.5f * (l[i] + r[i]) : l[i];
        ++w;
    }
    wpos.store (w, std::memory_order_release);
}

void KernqAudioProcessor::readAnalyzer (int which, float* dst, int n, uint32_t end) const noexcept
{
    const auto& ring = anRing[(size_t) which];
    for (int i = 0; i < n; ++i)
        dst[i] = ring[(end - (uint32_t) n + (uint32_t) i) & (kAnRing - 1)];
}

juce::AudioProcessorEditor* KernqAudioProcessor::createEditor() { return new KernqEditor (*this); }

void KernqAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("modelVersion", modelVersion.load(), nullptr);
    state.setProperty ("uiDbRange", (double) uiDbRange.load(), nullptr);
    state.setProperty ("uiScale", (double) uiScale.load(), nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void KernqAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto tree = juce::ValueTree::fromXml (*xml);
            // projects saved before the Auto threshold existed keep their fixed threshold (same sound)
            bool hasAuto = false;
            for (const auto& child : tree)
                if (child.getProperty ("id").toString() == "b1_thrAuto")
                    hasAuto = true;
            // a damaged or hand-edited state: a value that is not a number takes the default, one out of range is
            // clamped (jlimit passes NaN through, and so would the parameter)
            auto finiteOr = [] (const juce::var& v, double def) { const double d = (double) v; return std::isfinite (d) ? d : def; };
            for (auto child : tree)
                if (child.hasType ("PARAM"))
                    if (auto* prm = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (child.getProperty ("id").toString())))
                    {
                        const auto& r = prm->getNormalisableRange();
                        const double def = r.convertFrom0to1 (prm->getDefaultValue());
                        const auto& v = child.getProperty ("value");
                        const double d = v.isString() && ! v.toString().trim().containsAnyOf ("0123456789") ? def : finiteOr (v, def);
                        child.setProperty ("value", juce::jlimit ((double) r.start, (double) r.end, d), nullptr);
                    }
            const double mv = finiteOr (tree.getProperty ("modelVersion", kModelVersion), kModelVersion);
            modelVersion.store (juce::jlimit (1, kModelVersion, (int) juce::jlimit (-1.0e6, 1.0e6, mv)));
            dirtyBands.store (0xffffffffu);   // the model decides how the bands are read
            uiDbRange.store ((float) juce::jlimit (3.0, 30.0, finiteOr (tree.getProperty ("uiDbRange", 12.0), 12.0)));
            uiScale.store ((float) juce::jlimit (0.6, 2.0, finiteOr (tree.getProperty ("uiScale", 1.0), 1.0)));
            apvts.replaceState (tree);
            if (! hasAuto)
                for (int b = 0; b < kBands; ++b)
                    if (auto* prm = apvts.getParameter (pid (b, "thrAuto")))
                        prm->setValueNotifyingHost (0.0f);
        }
}

KernqAudioProcessor::~KernqAudioProcessor()
{
    for (auto* prm : getParameters())
        if (auto* w = dynamic_cast<juce::AudioProcessorParameterWithID*> (prm); w != nullptr && w->paramID.startsWithChar ('b'))
            apvts.removeParameterListener (w->paramID, this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new KernqAudioProcessor(); }

void KernqAudioProcessor::setBandValues (int band, std::initializer_list<std::pair<const char*, float>> plain, bool restDefault)
{
    static const char* keys[] = { "on", "shape", "slope", "freq", "gain", "q", "place", "dyn", "range", "thr",
                                  "dmode", "att", "rel", "ratio", "knee", "thrAuto", "sc", "used" };
    std::vector<std::pair<juce::RangedAudioParameter*, float>> todo;
    for (const char* k : keys)
        if (auto* prm = apvts.getParameter (pid (band, k)))
        {
            float v = prm->getValue();
            if (restDefault && juce::StringRef (k) != juce::StringRef ("used")) v = prm->getDefaultValue();
            for (const auto& [name, x] : plain)
                if (juce::StringRef (k) == juce::StringRef (name)) v = prm->convertTo0to1 (x);
            if (! juce::exactlyEqual (v, prm->getValue())) todo.emplace_back (prm, v);
        }
    for (auto& [prm, v] : todo) prm->beginChangeGesture();
    for (auto& [prm, v] : todo) prm->setValueNotifyingHost (v);   // "used" comes last: a new band appears with its values set
    for (auto& [prm, v] : todo) prm->endChangeGesture();
}

void KernqAudioProcessor::resetBand (int band) { setBandValues (band, {}, true); }
