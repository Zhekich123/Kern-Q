// deq — smoothness of the editor in a real window: audio runs in real time, bands are added and dragged as a user would,
// and the time between painted frames, the time spent painting one and the longest stall are printed for each stage.
// usage: deq_ui_bench [bands at the start=0] [block=512] [scale=1] [host=1: save the state after every gesture, as a host with undo does]
#ifdef __APPLE__
 #include <CoreFoundation/CoreFoundation.h>
#endif
#include "../Source/PluginEditor.h"
#include "../Source/PluginProcessor.h"
#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#else
 #include <sys/resource.h>
#endif
#include <atomic>
#include <cmath>
#include <functional>
#include <random>
#include <thread>

#ifndef __APPLE__
namespace juce::detail { bool dispatchNextMessageOnSystemQueue (bool returnIfNoPendingMessages); }
#endif

namespace
{
// the window's messages for about a millisecond
void pump()
{
   #ifdef __APPLE__
    CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.001, true);
   #else
    const double end = juce::Time::getMillisecondCounterHiRes() + 1.0;
    while (juce::detail::dispatchNextMessageOnSystemQueue (true))
        if (juce::Time::getMillisecondCounterHiRes() > end) return;
    juce::Thread::sleep (1);
   #endif
}

#ifdef _WIN32
double cpuMs()
{
    FILETIME c, e, k, u;
    GetProcessTimes (GetCurrentProcess(), &c, &e, &k, &u);
    auto ms = [] (FILETIME t) { return 1.0e-4 * (double) (((juce::uint64) t.dwHighDateTime << 32) | t.dwLowDateTime); };
    return ms (k) + ms (u);
}
#else
double cpuMs() { rusage r; getrusage (RUSAGE_SELF, &r); return 1000.0 * (double) (r.ru_utime.tv_sec + r.ru_stime.tv_sec) + 0.001 * (double) (r.ru_utime.tv_usec + r.ru_stime.tv_usec); }
#endif
double nowMs() { return juce::Time::getMillisecondCounterHiRes(); }

struct Mark final : juce::Component
{
    std::function<void()> f;
    Mark() { setInterceptsMouseClicks (false, false); }
    void paint (juce::Graphics&) override { if (f) f(); }
};

struct Undo final : juce::AudioProcessorListener
{
    int gestures = 0, changes = 0;
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override { ++changes; }
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
    void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor* p, int) override
    {
        ++gestures;
        juce::MemoryBlock m;
        p->getStateInformation (m);
    }
};

EqDisplay* findDisplay (juce::Component* c)
{
    if (auto* d = dynamic_cast<EqDisplay*> (c)) return d;
    for (auto* ch : c->getChildren())
        if (auto* d = findDisplay (ch)) return d;
    return nullptr;
}
// an empty window of the same size that only fills itself: what this machine can do at best
struct Plain final : juce::Component
{
    std::vector<double>& at;
    juce::VBlankAttachment v;
    explicit Plain (std::vector<double>& a) : at (a), v (this, [this] { repaint(); }) { setOpaque (true); }
    void paint (juce::Graphics& g) override { at.push_back (nowMs()); g.fillAll (juce::Colour ((juce::uint32) 0xff202020u + (juce::uint32) (at.size() % 32))); }
};
}

int main (int argc, char** argv)
{
    int bands = 0, block = 512, host = 1;
    float scale = 1.0f;
    for (int i = 1; i < argc; ++i)
    {
        const juce::String a (argv[i]);
        const auto k = a.upToFirstOccurrenceOf ("=", false, false), v = a.fromFirstOccurrenceOf ("=", false, false);
        if (k == "bands") bands = v.getIntValue();
        if (k == "block") block = v.getIntValue();
        if (k == "scale") scale = v.getFloatValue();
        if (k == "host") host = v.getIntValue();
    }
    juce::ScopedJuceInitialiser_GUI gui;
    const auto made = std::make_unique<KernqAudioProcessor>();  // not on the stack: 1 MB on Windows
    auto& proc = *made;
    Undo undo;
    if (host != 0) proc.addListener (&undo);
    proc.setPlayConfigDetails (2, 2, 48000.0, block);
    proc.prepareToPlay (48000.0, block);
    auto set = [&] (int b, const char* n, float v) { auto* p = proc.apvts.getParameter (KernqAudioProcessor::pid (b, n)); p->setValueNotifyingHost (p->convertTo0to1 (v)); };
    for (int b = 0; b < bands; ++b)
    {
        set (b, "freq", 60.0f * std::pow (1.4f, (float) b)); set (b, "gain", b % 2 ? 4.0f : -4.0f); set (b, "used", 1.0f);
        if (b % 3 == 0) { set (b, "range", -6.0f); set (b, "dyn", 1.0f); }
    }
    proc.uiScale.store (scale);
    std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
    double paint0 = 0;
    std::vector<double> at, cost;
    Mark top, bottom;
    bottom.f = [&] { paint0 = nowMs(); };
    top.f = [&] { at.push_back (nowMs()); cost.push_back (at.back() - paint0); };
    juce::DocumentWindow win ("ui bench", juce::Colours::black, 0);
    win.setUsingNativeTitleBar (true);
    win.setContentNonOwned (ed.get(), true);
    for (auto* m : { &bottom, &top }) { m->setBounds (ed->getLocalBounds()); ed->addAndMakeVisible (m); }
    bottom.toBack();
    win.setTopLeftPosition (60, 60);
    win.setVisible (true);

    std::atomic<bool> stop { false };
    std::thread audio ([&] {
        juce::AudioBuffer<float> buf (2, block);
        juce::MidiBuffer midi;
        std::mt19937 rng (3);
        std::normal_distribution<float> nd (0.0f, 1.0f);
        float lp = 0;
        juce::int64 n = 0;
        const double t0 = nowMs();
        while (! stop.load())
        {
            for (int i = 0; i < block; ++i, ++n)
            {
                lp += 0.05f * (nd (rng) - lp);
                const float x = (0.4f * lp + 0.02f * nd (rng)) * (0.6f + 0.4f * (float) std::sin (5.0 * (double) n / 48000.0));
                buf.setSample (0, i, x); buf.setSample (1, i, x);
            }
            proc.processBlock (buf, midi);
            while (! stop.load() && nowMs() - t0 < 1000.0 * (double) n / 48000.0) juce::Thread::sleep (1);
        }
    });

    auto* disp = findDisplay (ed.get());
    auto ev = [&] (juce::Point<float> pos, juce::Point<float> from) {
        return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), pos, juce::ModifierKeys::leftButtonModifier, 0.0f, 0.0f, 0.0f, 0.0f,
                                 0.0f, disp, disp, juce::Time::getCurrentTime(), from, juce::Time::getCurrentTime(), 1, pos != from);
    };
    auto stage = [&] (const char* name, double ms, std::function<void (double)> step) {
        at.clear(); cost.clear();
        const double t0 = nowMs(), cpu0 = cpuMs();
        double nextStep = t0, handler = 0;
        while (nowMs() - t0 < ms)
        {
            if (step && nowMs() >= nextStep) { const double a = nowMs(); step ((a - t0) / ms); handler = std::max (handler, nowMs() - a); nextStep += 8.0; }
            pump();
        }
        const double cpu = 100.0 * (cpuMs() - cpu0) / (nowMs() - t0);
        std::vector<double> gap;
        for (size_t i = 1; i < at.size(); ++i) gap.push_back (at[i] - at[i - 1]);
        std::sort (gap.begin(), gap.end());
        auto c = cost; std::sort (c.begin(), c.end());
        if (gap.empty()) { std::printf ("%-22s no frames\n", name); return; }
        int late = 0;
        for (double g : gap) late += g > 25.0;
        std::printf ("%-22s %5.1f frames/s   gap median %5.1f  p95 %5.1f  max %6.1f ms, late %3d   paint median %5.2f  max %5.2f ms   mouse event max %5.1f ms   CPU %4.0f %%\n",
                     name, 1000.0 * (double) gap.size() / (at.back() - at.front()), gap[gap.size() / 2], gap[gap.size() * 95 / 100], gap.back(), late,
                     c.empty() ? 0.0 : c[c.size() / 2], c.empty() ? 0.0 : c.back(), handler, cpu);
        std::fflush (stdout);
    };
    {
        juce::DocumentWindow w2 ("empty", juce::Colours::black, 0);
        w2.setUsingNativeTitleBar (true);
        Plain plain (at);
        plain.setSize (ed->getWidth(), ed->getHeight());
        win.setVisible (false);
        w2.setContentNonOwned (&plain, true);
        w2.setTopLeftPosition (60, 60);
        w2.setVisible (true);
        stage ("an empty window", 4000, {});
        w2.setVisible (false);
        w2.clearContentComponent();
        win.setVisible (true);
    }
    stage ("opening", 1500, {});
    stage ("still", 3000, {});
    juce::Point<float> p { 420.0f, 150.0f };
    bool added = false;
    stage ("adding a band", 1000, [&] (double x) { if (x > 0.3 && ! added) { added = true; undo = Undo(); disp->mouseDoubleClick (ev (p, p)); std::printf ("  (gestures %d, changes %d)\n", undo.gestures, undo.changes); } });
    stage ("after adding", 2000, {});
    disp->mouseMove (ev (p, p));
    stage ("card shown", 2000, {});
    disp->mouseDown (ev (p, p));
    juce::Point<float> q = p;
    stage ("dragging it", 4000, [&] (double x) { q = { p.x + 250.0f * (float) std::sin (12.0 * x), p.y + 80.0f * (float) std::sin (17.0 * x) }; disp->mouseDrag (ev (q, p)); });
    disp->mouseUp (ev (q, p));
    stage ("after dragging", 2000, {});
    for (float px : { 1.0f, 2.0f })
    {
        double best = 1.0e9;
        for (int i = 0; i < 8; ++i) { const double a = nowMs(); ed->createComponentSnapshot (ed->getLocalBounds(), true, px); best = std::min (best, nowMs() - a); }
        std::printf ("the whole picture drawn into memory at %.0f pixels per point: %.1f ms\n", px, best);
    }
    stop = true;
    audio.join();
    win.setVisible (false);
    win.clearContentComponent();
    ed.reset();
    proc.removeListener (&undo);
    return 0;
}
