// plugstress - robustness checks of a built plug-in (VST3, or AU on macOS), the way a host drives it.
//
//   plugstress --plugin P [--format vst3|au] <mode> [options]
//   modes:
//     rt        every sample rate and buffer size (also variable blocks), side chain on and off, automation of every
//               parameter; the audio callback is bracketed for rtguard (preload the library to count allocations,
//               locks and system calls on the audio thread)
//     fuzz      random and extreme values and jumps of every parameter, block-wise automation, inputs: noise, tones,
//               silence, denormals, +24 dBFS, NaN, +-inf; output must stay finite for finite input and recover after
//               non-finite input           [--seconds N] [--seed S]
//     life      sample rate and buffer changes on the fly, side chain off/on, the editor opened and closed many times
//               and rescaled while audio runs on another thread, 50 instances at once
//     state     empty, random, truncated, bit-flipped, absurd, old and future states: no crash, every parameter in
//               range, finite output
//     scan      find the plug-in in the default folders as a DAW does, open it, play, show the editor
//     soak      long run at real-time pace with automation, editor open, memory and processing time logged
//               [--hours H] [--log file]
// Exit code 0 when every check of the mode passed.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#if ! defined(_WIN32)
#include <dlfcn.h>
#endif
#include <iostream>
#include <map>
#include <random>
#include <thread>
#if defined(__APPLE__)
#include <mach/mach.h>
#include <malloc/malloc.h>
#elif defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#else
#include <malloc.h>
#endif

namespace {
using Fn = void (*)();
Fn g_enter = nullptr, g_leave = nullptr;
long (*g_report)(FILE*) = nullptr;
void (*g_filter)(const char*) = nullptr;
void (*g_reset)() = nullptr;
void (*g_scope)(const char*) = nullptr;
void loadGuard() {
#if ! defined(_WIN32)   // the guard library is preloaded: macOS and Linux only
    g_enter = (Fn) dlsym(RTLD_DEFAULT, "rtguard_enter");
    g_leave = (Fn) dlsym(RTLD_DEFAULT, "rtguard_leave");
    g_report = (long (*)(FILE*)) dlsym(RTLD_DEFAULT, "rtguard_report");
    g_filter = (void (*)(const char*)) dlsym(RTLD_DEFAULT, "rtguard_set_filter");
    g_reset = (void (*)()) dlsym(RTLD_DEFAULT, "rtguard_reset");
    g_scope = (void (*)(const char*)) dlsym(RTLD_DEFAULT, "rtguard_set_scope");
#endif
}
struct Guard {
    Guard() { if (g_enter) g_enter(); }
    ~Guard() { if (g_leave) g_leave(); }
};

juce::String arg(const juce::StringArray& a, const char* k, const juce::String& def = {}) {
    const int i = a.indexOf(k);
    return i >= 0 && i + 1 < a.size() ? a[i + 1] : def;
}

int g_fail = 0;
void check(bool ok, const juce::String& what) {
    if (!ok) { ++g_fail; std::printf("FAIL: %s\n", what.toRawUTF8()); std::fflush(stdout); }
}

double rssMb() {
#if defined(__APPLE__)
    mach_task_basic_info info; mach_msg_type_number_t n = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, (task_info_t) &info, &n) == KERN_SUCCESS) return info.resident_size / 1048576.0;
    return 0;
#elif defined(_WIN32)
    PROCESS_MEMORY_COUNTERS_EX m{};
    GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*) &m, sizeof m);
    return m.WorkingSetSize / 1048576.0;
#else
    long pages = 0, rss = 0;
    if (FILE* f = std::fopen("/proc/self/statm", "r")) { if (std::fscanf(f, "%ld %ld", &pages, &rss) != 2) rss = 0; std::fclose(f); }
    return rss * (double) sysconf(_SC_PAGESIZE) / 1048576.0;
#endif
}

// bytes the allocator holds for the program right now (not pages the system keeps for it): a leak shows here
double heapMb() {
#if defined(__APPLE__)
    malloc_statistics_t st{};
    malloc_zone_statistics(nullptr, &st);
    return st.size_in_use / 1048576.0;
#elif defined(_WIN32)
    PROCESS_MEMORY_COUNTERS_EX m{};
    GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*) &m, sizeof m);
    return m.PrivateUsage / 1048576.0;
#elif defined(__GLIBC__) && (__GLIBC__ > 2 || __GLIBC_MINOR__ >= 33)
    struct mallinfo2 mi = mallinfo2();
    return (double) mi.uordblks / 1048576.0;
#else
    struct mallinfo mi = mallinfo();  // older glibc (the release build system has 2.28): int fields, enough below 2 GB
    return (double) (unsigned) mi.uordblks / 1048576.0;
#endif
}

struct Host {
    juce::AudioPluginFormatManager fm;
    std::unique_ptr<juce::PluginDescription> desc;
    juce::String path;

    bool init(const juce::String& p, const juce::String& format) {
        path = p;
        juce::OwnedArray<juce::PluginDescription> found;
#if JUCE_PLUGINHOST_AU && JUCE_MAC
        if (format == "au") { auto* f = new juce::AudioUnitPluginFormat(); fm.addFormat(f); f->findAllTypesForFile(found, p); }
        else
#endif
        { auto* f = new juce::VST3PluginFormat(); fm.addFormat(f); f->findAllTypesForFile(found, p); }
        if (found.isEmpty()) return false;
        desc = std::make_unique<juce::PluginDescription>(*found[0]);
        return true;
    }
    std::unique_ptr<juce::AudioPluginInstance> make(double sr, int block) {
        juce::String err;
        auto p = fm.createPluginInstance(*desc, sr, block, err);
        if (!p) std::printf("load failed: %s\n", err.toRawUTF8());
        return p;
    }
};

// stereo in/out, side chain stereo or off
bool setLayout(juce::AudioPluginInstance& p, bool sidechain) {
    auto l = p.getBusesLayout();
    l.inputBuses.getReference(0) = juce::AudioChannelSet::stereo();
    l.outputBuses.getReference(0) = juce::AudioChannelSet::stereo();
    if (l.inputBuses.size() > 1) l.inputBuses.getReference(1) = sidechain ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::disabled();
    return p.setBusesLayout(l);
}

struct Runner {
    juce::AudioPluginInstance& p;
    juce::AudioBuffer<float> buf;
    juce::MidiBuffer midi;
    int maxBlock = 0;
    Runner(juce::AudioPluginInstance& pi) : p(pi) {}
    void prepare(double sr, int block) {
        p.releaseResources();
        p.setRateAndBufferSizeDetails(sr, block);
        p.prepareToPlay(sr, block);
        maxBlock = block;
        buf.setSize(std::max(p.getTotalNumInputChannels(), p.getTotalNumOutputChannels()), block);  // outside the callback
    }
    // fills the block with `gen(channel, index)`; returns false when a finite input gave a non-finite output
    template <class G> bool process(int n, G&& gen, bool* finiteOut = nullptr) {
        buf.setSize(buf.getNumChannels(), n, false, false, true);
        bool finiteIn = true;
        for (int c = 0; c < buf.getNumChannels(); ++c)
            for (int i = 0; i < n; ++i) { const float v = gen(c, i); finiteIn &= std::isfinite(v); buf.setSample(c, i, v); }
        {
            Guard g;
            p.processBlock(buf, midi);
        }
        bool fin = true;
        for (int c = 0; c < p.getTotalNumOutputChannels(); ++c)
            for (int i = 0; i < n; ++i) fin &= std::isfinite(buf.getSample(c, i));
        if (finiteOut) *finiteOut = fin;
        return !finiteIn || fin;
    }
};

void randomise(juce::AudioPluginInstance& p, std::mt19937& rng, double extremeShare) {
    std::uniform_real_distribution<float> U(0, 1);
    for (auto* q : p.getParameters()) {
        const float r = U(rng);
        q->setValue(r < extremeShare * 0.5 ? 0.0f : r < extremeShare ? 1.0f : U(rng));
    }
}
// a usable configuration: a few bands in use, some dynamic
void usefulPreset(juce::AudioPluginInstance& p, std::mt19937& rng) {
    std::uniform_real_distribution<float> U(0, 1);
    for (auto* q : p.getParameters()) {
        const juce::String n = q->getName(64);
        if (n.endsWith(" Used")) q->setValue(U(rng) < 0.4f ? 1.0f : 0.0f);
        else if (n.endsWith(" Enabled")) q->setValue(U(rng) < 0.9f ? 1.0f : 0.0f);
        else q->setValue(U(rng));
    }
}

// ---------------------------------------------------------------- scan
// the way a DAW finds plug-ins: the format's default folders are scanned (nothing is given by path), then the plug-in
// found is opened, played and its editor shown
int modeScan(const juce::StringArray& a) {
    juce::AudioPluginFormatManager fm;
    juce::AudioPluginFormat* f = nullptr;
#if JUCE_PLUGINHOST_AU && JUCE_MAC
    if (arg(a, "--format", "vst3") == "au") { f = new juce::AudioUnitPluginFormat(); }
    else
#endif
    f = new juce::VST3PluginFormat();
    fm.addFormat(f);
    juce::KnownPluginList list;
    // --user-only: only the folders inside the home folder (what a fresh system has; shared folders hold other plug-ins)
    juce::FileSearchPath dirs;
    for (int i = 0; i < f->getDefaultLocationsToSearch().getNumPaths(); ++i) {
        const juce::File d = f->getDefaultLocationsToSearch()[i];
        const juce::File home = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
        if (d.isAChildOf(home)) {
            // a user folder; with $HOME set elsewhere (a fresh home for an install test) the same folder under that home
            const char* env = std::getenv("HOME");
            dirs.add(env && *env ? juce::File(env).getChildFile(d.getRelativePathFrom(home)) : d);
        } else if (!a.contains("--user-only")) dirs.add(d);
    }
    std::printf("scan: %s folders: %s\n", f->getName().toRawUTF8(), dirs.toString().toRawUTF8());
    juce::PluginDirectoryScanner sc(list, *f, dirs, true, juce::File(), false);
    juce::String name;
    while (sc.scanNextFile(true, name)) {}
    const juce::String want = arg(a, "--name", "Kern-Q");
    std::unique_ptr<juce::PluginDescription> hit;
    for (const auto& d : list.getTypes()) {
        std::printf("scan: found %s by %s (%s)\n", d.name.toRawUTF8(), d.manufacturerName.toRawUTF8(), d.fileOrIdentifier.toRawUTF8());
        if (d.name == want) hit = std::make_unique<juce::PluginDescription>(d);
    }
    for (const auto& failed : sc.getFailedFiles()) std::printf("scan: failed %s\n", failed.toRawUTF8());
    check(hit != nullptr, want + " found in the default folders");
    if (!hit) return 1;
    juce::String err;
    auto p = fm.createPluginInstance(*hit, 48000, 512, err);
    check(p != nullptr, "opened: " + err);
    if (!p) return 1;
    Runner r(*p);
    r.prepare(48000, 512);
    bool fin = true;
    for (int b = 0; b < 200; ++b) r.process(512, [](int, int i) { return 0.1f * std::sin(0.05f * i); }, &fin);
    std::unique_ptr<juce::AudioProcessorEditor> ed(p->createEditorIfNeeded());
    check(ed != nullptr && ed->getWidth() > 0, "editor opens");
    std::printf("scan: opened %s %s, played 2 s, editor %dx%d\n", hit->name.toRawUTF8(), hit->version.toRawUTF8(), ed ? ed->getWidth() : 0, ed ? ed->getHeight() : 0);
    check(fin, "finite output");
    ed.reset();
    p->releaseResources();
    return g_fail ? 1 : 0;
}

// ---------------------------------------------------------------- rt
int modeRt(Host& h, const juce::StringArray& a) {
    std::mt19937 rng(arg(a, "--seed", "1").getIntValue());
    const double rates[] = {44100, 48000, 88200, 96000, 176400, 192000};
    const int blocks[] = {16, 32, 64, 128, 256, 512, 1024, 2048, 4096};
    auto p = h.make(48000, 512);
    if (!p) return 2;
    Runner r(*p);
    std::uniform_real_distribution<float> U(-0.3f, 0.3f);
    int configs = 0;
    for (bool sc : {false, true}) {
        p->releaseResources();
        check(setLayout(*p, sc), "bus layout, side chain " + juce::String(sc ? "on" : "off"));
        for (double sr : rates)
            for (int bl : blocks) {
                r.prepare(sr, bl);
                std::uniform_int_distribution<int> var(1, bl);
                const int total = int(sr * 0.5);
                for (int done = 0, k = 0; done < total; ++k) {
                    if (k % 4 == 0) randomise(*p, rng, 0.2);  // automation of every parameter
                    const int n = (k % 3 == 2) ? var(rng) : bl;  // variable block size, never above the prepared one
                    r.process(n, [&](int, int) { return U(rng); });
                    done += n;
                }
                ++configs;
            }
    }
    std::printf("rt: %d configurations (6 rates x 9 buffer sizes x side chain off/on), variable blocks, all parameters automated\n", configs);
    long own = 0;
    if (g_report) own = g_report(stdout);
    else std::printf("rt: rtguard not preloaded - nothing counted\n");
    check(g_report != nullptr, "rtguard loaded");
    check(own == 0, juce::String(own) + " calls from the plug-in on the audio thread");
    p->releaseResources();
    return g_fail ? 1 : 0;
}

// ---------------------------------------------------------------- fuzz
int modeFuzz(Host& h, const juce::StringArray& a) {
    const int seed = arg(a, "--seed", "7").getIntValue();
    const double seconds = arg(a, "--seconds", "600").getDoubleValue();
    const bool finiteOnly = a.contains("--finite-only");  // no NaN or inf inputs: checks the parameters alone
    std::mt19937 rng(seed);
    auto p = h.make(48000, 512);
    if (!p) return 2;
    Runner r(*p);
    setLayout(*p, true);
    const double sr = 48000;
    r.prepare(sr, 512);
    std::uniform_real_distribution<float> U(0, 1), N(-1, 1);
    enum In { Noise, Sine, Silence, Denormal, Hot24, NaNs, Inf, NegInf, OneNaN, Count };
    const char* inName[] = {"noise", "sine", "silence", "denormals", "+24 dBFS", "NaN", "+inf", "-inf", "single NaN"};
    long blocks = 0, badFinite = 0, noRecover = 0, recovered = 0, specials = 0;
    double phase = 0, f = 440;
    const long total = long(seconds * sr);
    long done = 0;
    double peak = 0;
    while (done < total) {
        // a segment: new parameter state (often extreme), then blocks with jumps and automation
        if (U(rng) < 0.5f) randomise(*p, rng, 0.5); else usefulPreset(*p, rng);
        In in = In(std::uniform_int_distribution<int>(0, Count - 1)(rng));
        if (finiteOnly && (in == NaNs || in == Inf || in == NegInf || in == OneNaN)) in = Hot24;
        const int segBlocks = std::uniform_int_distribution<int>(4, 60)(rng);
        f = 20 * std::pow(1000.0, U(rng));
        for (int b = 0; b < segBlocks; ++b) {
            auto& ps = p->getParameters();
            const int k = std::uniform_int_distribution<int>(0, 8)(rng);
            for (int j = 0; j < k; ++j) ps[std::uniform_int_distribution<int>(0, ps.size() - 1)(rng)]->setValue(U(rng) < 0.3f ? std::round(U(rng)) : U(rng));
            const int n = std::uniform_int_distribution<int>(1, 512)(rng);
            const float amp = in == Hot24 ? 15.85f : 0.3f;
            int nanAt = std::uniform_int_distribution<int>(0, n - 1)(rng);
            bool ok = r.process(n, [&](int c, int i) -> float {
                switch (in) {
                    case Noise: return amp * N(rng);
                    case Sine: case Hot24: return c == 0 ? amp * float(std::sin(phase + 2 * M_PI * f * i / sr)) : amp * float(std::cos(phase + 2 * M_PI * f * i / sr));
                    case Silence: return 0.0f;
                    case Denormal: return (i & 1 ? 1 : -1) * 1e-40f;
                    case NaNs: return std::numeric_limits<float>::quiet_NaN();
                    case Inf: return std::numeric_limits<float>::infinity();
                    case NegInf: return -std::numeric_limits<float>::infinity();
                    case OneNaN: return i == nanAt ? std::numeric_limits<float>::quiet_NaN() : 0.3f * N(rng);
                    default: return 0.0f;
                }
            });
            phase += 2 * M_PI * f * n / sr;
            if (!(in == NaNs || in == Inf || in == NegInf || in == OneNaN))  // bypass passes a non-finite input on as it is
                for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) peak = std::max(peak, (double) std::abs(r.buf.getSample(c, i)));
            if (!ok) { ++badFinite; if (badFinite <= 5) std::printf("  non-finite output for finite input (%s)\n", inName[in]); }
            ++blocks; done += n;
        }
        if (in == NaNs || in == Inf || in == NegInf || in == OneNaN) {
            // after a non-finite input the plug-in must come back: one second of ordinary audio, then the output is finite
            ++specials;
            for (int b = 0; b < 94; ++b) r.process(512, [&](int, int) { return 0.3f * N(rng); });
            bool fin = true;
            r.process(512, [&](int, int) { return 0.3f * N(rng); }, &fin);
            if (fin) ++recovered; else { ++noRecover; if (noRecover <= 5) std::printf("  no recovery 1 s after %s input\n", inName[in]); }
            done += 95 * 512;
        }
    }
    std::printf("fuzz: %.0f s of audio, %ld blocks (1-512 samples), seed %d; %ld non-finite input segments, recovered %ld\n", done / sr, blocks, seed, specials, recovered);
    std::printf("fuzz: largest output sample for finite input %.3g (%.1f dBFS; extreme settings stack up to 24 x 30 dB)\n", peak, 20 * std::log10(peak + 1e-30));
    check(badFinite == 0, juce::String(badFinite) + " blocks with non-finite output for finite input");
    check(noRecover == 0, juce::String(noRecover) + " times no recovery after non-finite input");
    p->releaseResources();
    return g_fail ? 1 : 0;
}

// ---------------------------------------------------------------- life
struct AudioThread {
    std::atomic<bool> run{true};
    std::atomic<long> blocks{0};
    std::thread t;
    AudioThread(Runner& r) {
        t = std::thread([this, &r] {
            std::mt19937 rng(3);
            std::uniform_real_distribution<float> N(-0.3f, 0.3f);
            while (run) { r.process(r.maxBlock, [&](int, int) { return N(rng); }); ++blocks; std::this_thread::sleep_for(std::chrono::microseconds(500)); }
        });
    }
    ~AudioThread() { run = false; t.join(); }
};

int modeLife(Host& h, const juce::StringArray& a) {
    std::mt19937 rng(11);
    std::uniform_real_distribution<float> U(0, 1), N(-0.3f, 0.3f);
    auto p = h.make(48000, 512);
    if (!p) return 2;
    Runner r(*p);
    // 1) sample rate, buffer size and side chain changes on the fly, with variable blocks
    const double rates[] = {44100, 48000, 88200, 96000, 176400, 192000};
    const int blocks[] = {16, 32, 64, 128, 256, 512, 1024, 2048, 4096};
    // fewer cycles with --changes / --editor-cycles / --instance-seconds (sanitizer builds run many times slower)
    const int nChanges = arg(a, "--changes", "300").getIntValue(), nEditor = arg(a, "--editor-cycles", "400").getIntValue();
    const double instSeconds = arg(a, "--instance-seconds", "30").getDoubleValue();
    int changes = 0;
    bool allFinite = true;
    for (int k = 0; k < nChanges; ++k) {
        const bool sc = U(rng) < 0.5f;
        p->releaseResources();
        const bool ok = setLayout(*p, sc);
        check(ok, "layout change " + juce::String(k));
        const double sr = rates[std::uniform_int_distribution<int>(0, 5)(rng)];
        const int bl = blocks[std::uniform_int_distribution<int>(0, 8)(rng)];
        r.prepare(sr, bl);
        if (k % 5 == 0) usefulPreset(*p, rng);
        for (int b = 0; b < 40; ++b) {
            bool fin = true;
            r.process(std::uniform_int_distribution<int>(1, bl)(rng), [&](int, int) { return N(rng); }, &fin);
            allFinite &= fin;
        }
        ++changes;
        if (k % 50 == 0) std::printf("life: change %d / %d\n", k, nChanges);
    }
    std::printf("life: %d changes of sample rate (44.1-192 kHz), buffer (16-4096, variable blocks) and side chain (off/on)\n", changes);
    check(allFinite, "finite output through the changes");

    // 2) the editor opened and closed, rescaled, while audio runs on another thread
    setLayout(*p, true);
    r.prepare(48000, 256);
    int opened = 0;
    double rss0 = 0;
    {
        AudioThread audio(r);
        for (int k = 0; k < nEditor; ++k) {
            if (k % 20 == 0) std::printf("life: editor %d / %d\n", k, nEditor);
            std::unique_ptr<juce::AudioProcessorEditor> ed(p->createEditorIfNeeded());
            if (!ed) { check(false, "editor"); break; }
            const bool desktop = a.contains("--windows");
            if (desktop) { ed->setVisible(true); ed->addToDesktop(juce::ComponentPeer::windowHasTitleBar); }
            for (float s : {1.0f, 1.5f, 2.0f, 0.75f, 1.25f}) {
                ed->setScaleFactor(s);
                (void) ed->createComponentSnapshot(ed->getLocalBounds(), true, s);
                juce::MessageManager::getInstance()->runDispatchLoopUntil(2);
            }
            if (k % 20 == 0) randomise(*p, rng, 0.2);
            ed.reset();
            juce::MessageManager::getInstance()->runDispatchLoopUntil(1);
            ++opened;
            if (k == std::min(49, nEditor / 8)) rss0 = rssMb();
        }
        std::printf("life: editor opened and closed %d times, scale 0.75-2.0 each time, audio running (%ld blocks)%s\n", opened, audio.blocks.load(),
                    a.contains("--windows") ? ", as desktop windows" : " (painted off-screen)");
    }
    const double rss1 = rssMb();
    std::printf("life: memory after %d openings %.1f MB, after %d %.1f MB\n", std::min(50, nEditor / 8 + 1), rss0, opened, rss1);
    // --no-memory-check: under AddressSanitizer freed memory is held in quarantine (up to 256 MB), so the process grows
    // by design; leaks are then found by LeakSanitizer at exit
    if (!a.contains("--no-memory-check")) check(rss1 - rss0 < 20, "memory growth while opening the editor");

    // 3) 50 instances in one project
    std::vector<std::unique_ptr<juce::AudioPluginInstance>> many;
    std::vector<std::unique_ptr<Runner>> runners;
    for (int k = 0; k < 50; ++k) {
        auto q = h.make(48000, 128);
        if (!q) { check(false, "instance " + juce::String(k)); break; }
        setLayout(*q, k % 2 == 0);
        auto rr = std::make_unique<Runner>(*q);
        rr->prepare(48000, 128);
        usefulPreset(*q, rng);
        many.push_back(std::move(q));
        runners.push_back(std::move(rr));
    }
    bool fin50 = true;
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    const int nb = int(48000 * instSeconds / 128);
    for (int b = 0; b < nb; ++b)
        for (auto& rr : runners) { bool fin = true; rr->process(128, [&](int, int) { return N(rng); }, &fin); fin50 &= fin; }
    const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
    std::printf("life: %zu instances, %.0f s of audio each in %.1f s (%.2f %% of one core per instance)\n", many.size(), instSeconds, ms / 1000, ms / 1000 / instSeconds / many.size() * 100);
    check(many.size() == 50 && fin50, "50 instances");
    for (int k = 0; k < 10; ++k) { std::unique_ptr<juce::AudioProcessorEditor> ed(many[size_t(k)]->createEditorIfNeeded()); juce::MessageManager::getInstance()->runDispatchLoopUntil(2); }
    runners.clear();
    many.clear();
    p->releaseResources();
    return g_fail ? 1 : 0;
}

// ---------------------------------------------------------------- state
int g_stateBlocks = 200;  // audio blocks played after each loaded state (--blocks-per-state; fewer under sanitizers)
int modeState(Host& h, const juce::StringArray& a) {
    g_stateBlocks = std::max(1, arg(a, "--blocks-per-state", "200").getIntValue());
    std::mt19937 rng(5);
    auto p = h.make(48000, 256);
    if (!p) return 2;
    Runner r(*p);
    setLayout(*p, true);
    r.prepare(48000, 256);
    usefulPreset(*p, rng);
    juce::MemoryBlock good;
    p->getStateInformation(good);
    if (const char* d = std::getenv("PLUGSTRESS_DUMP")) { juce::File(d).replaceWithData(good.getData(), good.getSize()); }
    std::uniform_real_distribution<float> N(-0.3f, 0.3f);
    int cases = 0;
    auto verify = [&](const juce::MemoryBlock& m, const juce::String& what) {
        p->setStateInformation(m.getData(), int(m.getSize()));
        bool inRange = true;
        for (auto* q : p->getParameters()) { const float v = q->getValue(); inRange &= std::isfinite(v) && v >= 0 && v <= 1; }
        bool fin = true;
        for (int b = 0; b < g_stateBlocks; ++b) { bool f = true; r.process(256, [&](int, int) { return N(rng); }, &f); fin &= f; }
        check(inRange, what + ": parameters out of range");
        check(fin, what + ": non-finite output");
        ++cases;
    };
    verify({}, "empty state");
    for (int k = 0; k < 200; ++k) {
        juce::MemoryBlock m(size_t(std::uniform_int_distribution<int>(1, 70000)(rng)));
        for (size_t i = 0; i < m.getSize(); ++i) m[i] = char(rng());
        verify(m, "random bytes");
    }
    for (int k = 0; k < 200; ++k) {
        juce::MemoryBlock m(good.getData(), size_t(std::uniform_int_distribution<int>(0, int(good.getSize()))(rng)));
        verify(m, "truncated state");
    }
    for (int k = 0; k < 300; ++k) {
        juce::MemoryBlock m(good);
        for (int j = 0; j < 1 + k % 20; ++j) m[size_t(std::uniform_int_distribution<int>(0, int(m.getSize()) - 1)(rng))] ^= char(1 << (rng() % 8));
        verify(m, "bit-flipped state");
    }
    // the plug-in's own XML inside the host's state: absurd values, old and future model versions, missing parts.
    // Both layers are JUCE binary XML: "VC2!", a 4-byte little-endian size, the XML text and a zero byte.
    auto unwrap = [](const juce::MemoryBlock& m) -> std::unique_ptr<juce::XmlElement> {
        const char* d = (const char*) m.getData();
        const size_t n = m.getSize();
        for (size_t i = 0; i + 5 <= n; ++i)
            if (std::memcmp(d + i, "<?xml", 5) == 0) {
                size_t e = i; while (e < n && d[e]) ++e;
                return juce::parseXML(juce::String::fromUTF8(d + i, int(e - i)));
            }
        return nullptr;
    };
    auto wrap = [](const juce::XmlElement& e) {
        const juce::String t = e.toString(juce::XmlElement::TextFormat().singleLine());
        juce::MemoryBlock m;
        juce::MemoryOutputStream o(m, false);
        o.writeInt(0x21324356);  // "VC2!"
        o.writeInt(int(t.getNumBytesAsUTF8() + 1));
        o.write(t.toRawUTF8(), t.getNumBytesAsUTF8());
        o.writeByte(0);
        o.flush();
        return m;
    };
    int xmlCases = 0;
    auto outer = unwrap(good);
    juce::MemoryBlock innerBin;
    juce::XmlElement* comp = outer ? outer->getChildByName("IComponent") : nullptr;
    std::printf("state: host XML %s, component part %s\n", outer ? "read" : "not read", comp ? "found" : "not found");
    if (comp && innerBin.fromBase64Encoding(comp->getAllSubText().trim())) {
        auto inner = unwrap(innerBin);
        std::printf("state: plug-in XML found in the component state: %s\n", inner ? inner->getTagName().toRawUTF8() : "no");
        if (inner) {
            auto mutate = [&](std::function<void(juce::XmlElement&)> f, const juce::String& what) {
                juce::XmlElement px(*inner);
                f(px);
                juce::XmlElement o2(*outer);
                auto* c = o2.getChildByName("IComponent");
                c->deleteAllTextElements();
                c->addTextElement(wrap(px).toBase64Encoding());
                verify(wrap(o2), what);
                ++xmlCases;
            };
            // the plug-in's parameter values are attributes of PARAM children ("id", "value") somewhere in the tree
            std::function<void(juce::XmlElement&, std::function<void(juce::XmlElement&)>)> each = [&](juce::XmlElement& e, std::function<void(juce::XmlElement&)> g) {
                if (e.hasAttribute("value")) g(e);
                for (auto* c : e.getChildIterator()) each(*c, g);
            };
            const char* absurd[] = {"nan", "inf", "-inf", "1e300", "-1e300", "99", "-5", "", "abc"};
            for (const char* v : absurd)
                mutate([&](juce::XmlElement& e) { each(e, [&](juce::XmlElement& c) { c.setAttribute("value", v); }); }, juce::String("every value = '") + v + "'");
            for (int mv : {0, 1, 2, 5, 9, 12, 14, 16, 17, 18, 999, -3})
                mutate([&](juce::XmlElement& e) { e.setAttribute("modelVersion", mv); }, "model version " + juce::String(mv));
            mutate([&](juce::XmlElement& e) { e.deleteAllChildElements(); }, "no parameters");
            mutate([&](juce::XmlElement& e) { e.setTagName("other"); }, "other root");
            mutate([&](juce::XmlElement& e) { for (auto n : {"modelVersion", "uiScale", "uiDbRange"}) e.removeAttribute(n); }, "no attributes");
            mutate([&](juce::XmlElement& e) { e.setAttribute("uiScale", "1e9"); e.setAttribute("uiDbRange", "nan"); e.setAttribute("modelVersion", "nan"); }, "absurd attributes");
            for (int k = 0; k < 50; ++k)
                mutate([&](juce::XmlElement& e) { each(e, [&](juce::XmlElement& c) { if (rng() % 3 == 0) c.setAttribute("value", std::uniform_real_distribution<double>(-1e6, 1e6)(rng)); }); }, "random values");
            int attrs = 0; for (int i = 0; i < inner->getNumAttributes(); ++i) ++attrs;
            std::printf("state: plug-in XML root <%s> with %d attributes, %d children\n", inner->getTagName().toRawUTF8(), attrs, inner->getNumChildElements());
        }
    }
    std::printf("state: %d states checked (%d with an edited plug-in XML)\n", cases, xmlCases);
    check(xmlCases > 0, "edited plug-in XML cases ran");
    // a good state after all that: every value comes back within float rounding of the normalised value, and a
    // second round trip changes nothing
    auto params = [&](const juce::MemoryBlock& m) {
        std::map<juce::String, double> v;
        auto o = unwrap(m); juce::MemoryBlock ib;
        if (o && o->getChildByName("IComponent") && ib.fromBase64Encoding(o->getChildByName("IComponent")->getAllSubText().trim()))
            if (auto x = unwrap(ib)) for (auto* c : x->getChildIterator()) v[c->getStringAttribute("id")] = c->getDoubleAttribute("value");
        return v;
    };
    p->setStateInformation(good.getData(), int(good.getSize()));
    juce::MemoryBlock back, back2;
    p->getStateInformation(back);
    p->setStateInformation(back.getData(), int(back.getSize()));
    p->getStateInformation(back2);
    const auto pa = params(good), pb = params(back);
    double worst = 0; juce::String worstId;
    for (auto& [id, v] : pa) {
        const auto it = pb.find(id);
        const double d = it == pb.end() ? 1.0 : std::abs(it->second - v) / std::max(1.0, std::abs(v));
        if (d > worst) { worst = d; worstId = id; }
    }
    std::printf("state: good state reloaded: %zu values, largest relative change %.2g (%s); second round trip identical: %s\n",
                pa.size(), worst, worstId.toRawUTF8(), back == back2 ? "yes" : "no");
    check(pa.size() > 0 && pa.size() == pb.size(), "same parameters after reload");
    check(worst < 1e-5, "values come back within rounding");
    check(back == back2, "second round trip identical");
    p->releaseResources();
    return g_fail ? 1 : 0;
}

// ---------------------------------------------------------------- soak
int modeSoak(Host& h, const juce::StringArray& a) {
    const double hours = arg(a, "--hours", "12").getDoubleValue();
    const bool fast = a.contains("--fast");          // as fast as possible instead of real-time pace (hours of audio in minutes)
    const bool noEditor = a.contains("--no-editor");
    const juce::File logf(arg(a, "--log", "soak.log"));
    std::mt19937 rng(21);
    std::uniform_real_distribution<float> U(0, 1), N(-0.3f, 0.3f);
    auto p = h.make(48000, 128);
    if (!p) return 2;
    Runner r(*p);
    setLayout(*p, true);
    r.prepare(48000, 128);
    std::unique_ptr<juce::AudioProcessorEditor> ed(noEditor ? nullptr : p->createEditorIfNeeded());
    const double blockMs = 128 * 1000.0 / 48000;
    const long nBlocks = long(hours * 3600 * 1000 / blockMs);
    double t0 = juce::Time::getMillisecondCounterHiRes(), next = t0;
    double sumMs = 0, maxMs = 0; long cnt = 0, nonFinite = 0;
    std::vector<double> hourly; double sum0 = 0; long cnt0 = 0;  // mean processing time per hour (same 12 settings each hour)
    double firstRss = 0, firstAvg = 0; double lastRss = 0, lastAvg = 0;
    juce::FileOutputStream log(logf);
    log.setPosition(0); log.truncate();
    auto stamp = [] { return juce::Time::getCurrentTime().formatted("%Y-%m-%d %H:%M:%S"); };
    log << "# soak start " << stamp() << ", " << juce::String(hours, 2) << " h planned, 48 kHz, 128-sample blocks, side chain on, editor open\n";
    log << "time\taudio_min\trss_mb\theap_mb\tavg_us_per_block\tmax_us_per_block\tcpu_percent_of_realtime\tnon_finite_blocks_total\tblocks_total\n";
    log.flush();
    auto& ps = p->getParameters();
    double ph = 0;
    const long perReport = long(5 * 60000 / blockMs);  // every 5 minutes
    long totalBlocks = 0;
    for (long b = 0; b < nBlocks; ++b) {
        // automation: slow sweeps of a few parameters every block, a jump every ~2 s, a new preset every ~5 min
        const double t = b * blockMs / 1000;
        for (int j = 0; j < 4; ++j) { auto* q = ps[(int) ((b / 3000 + j * 37) % ps.size())]; q->setValue(float(0.5 + 0.5 * std::sin(t * (0.3 + 0.1 * j)))); }
        if (b % 750 == 0) ps[std::uniform_int_distribution<int>(0, ps.size() - 1)(rng)]->setValue(U(rng));
        // a new set of bands every 5 minutes; the 12 sets repeat every hour, so hour 1 and the last hour have the same
        // settings and their processing time can be compared
        if (b % 112500 == 0) { std::mt19937 pr(1000 + unsigned((b / 112500) % 12)); usefulPreset(*p, pr); }
        if (b % 1350000 == 0) { auto& hs = hourly; if (cnt0 > 0) hs.push_back(sum0 / cnt0 * 1000); sum0 = 0; cnt0 = 0; }
        const double s0 = juce::Time::getMillisecondCounterHiRes();
        bool fin = true;
        r.process(128, [&](int c, int i) { return 0.2f * N(rng) + 0.2f * float(std::sin(ph + (c + 1) * 0.05 * i)); }, &fin);
        const double d = juce::Time::getMillisecondCounterHiRes() - s0;
        ph += 0.05 * 128;
        sumMs += d; maxMs = std::max(maxMs, d); ++cnt; nonFinite += !fin; ++totalBlocks; sum0 += d; ++cnt0;
        // the message loop runs as in a DAW (every ~50 ms of audio), with or without the editor
        if (b % 20 == 0) { if (ed) ed->repaint(); juce::MessageManager::getInstance()->runDispatchLoopUntil(1); }
        next += blockMs;
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (!fast && next > now) std::this_thread::sleep_for(std::chrono::microseconds(long((next - now) * 1000)));
        if (cnt >= perReport || b == nBlocks - 1) {
            const double avg = sumMs / cnt * 1000, rss = rssMb();
            const double minute = totalBlocks * blockMs / 60000;  // minutes of audio (= wall time at real-time pace)
            log << stamp() << "\t" << juce::String(minute, 1) << "\t" << juce::String(rss, 1) << "\t" << juce::String(heapMb(), 2) << "\t" << juce::String(avg, 2) << "\t"
                << juce::String(maxMs * 1000, 1) << "\t" << juce::String(avg / (blockMs * 1000) * 100, 3) << "\t" << (int) nonFinite << "\t" << (juce::int64) totalBlocks << "\n";
            log.flush();
            if (firstRss == 0 && minute >= 9.5) { firstRss = rss; firstAvg = avg; }
            lastRss = rss; lastAvg = avg;
            sumMs = maxMs = 0; cnt = 0;
        }
    }
    log << "# soak end " << stamp() << "\n";
    log.flush();
    std::printf("soak: %.2f h at real-time pace, memory %.1f MB at 10 min -> %.1f MB at the end, processing %.2f -> %.2f us per 128-sample block\n",
                hours, firstRss, lastRss, firstAvg, lastAvg);
    check(nonFinite == 0, "finite output for the whole run");
    check(firstRss <= 0 || lastRss - firstRss < 10, "memory growth over the run");
    if (cnt0 > 0 && totalBlocks % 1350000 == 0) hourly.push_back(sum0 / cnt0 * 1000);
    juce::String hs; for (double h : hourly) hs << juce::String(h, 2) << " ";
    std::printf("soak: mean processing time per hour (same settings every hour), us per block: %s\n", hs.toRawUTF8());
    log << "# hourly_us " << hs << "\n"; log.flush();
    // the first hour against the last: the same settings, so more time means the plug-in got slower
    check(hourly.size() < 2 || hourly.back() < hourly.front() * 1.2, "processing time growth from the first hour to the last");
    ed.reset();
    p->releaseResources();
    return g_fail ? 1 : 0;
}
}  // namespace

#if defined(_WIN32)
// a crash report: the code, the module and the offset of every caller (no debugger on a build machine)
LONG WINAPI crashReport(EXCEPTION_POINTERS* e) {
    static LONG once = 0;
    if (InterlockedExchange(&once, 1)) return EXCEPTION_EXECUTE_HANDLER;
    std::printf("CRASH: code %08lx, thread %lu\n", e->ExceptionRecord->ExceptionCode, GetCurrentThreadId());
    auto where = [](DWORD64 pc) {
        HMODULE m = nullptr; char name[MAX_PATH] = "?";
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR) pc, &m)) GetModuleFileNameA(m, name, MAX_PATH);
        const char* n = std::strrchr(name, '\\');
        std::printf("  %s+%llx\n", n ? n + 1 : name, (unsigned long long) (pc - (DWORD64) m));
    };
    CONTEXT c = *e->ContextRecord;
    for (int i = 0; i < 40 && c.Rip; ++i) {
        where(c.Rip);
        DWORD64 base = 0, frame = 0; void* data = nullptr;
        if (auto* f = RtlLookupFunctionEntry(c.Rip, &base, nullptr)) RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, f, &c, &data, &frame, nullptr);
        else { c.Rip = *(DWORD64*) c.Rsp; c.Rsp += 8; }
    }
    std::fflush(stdout);
    return EXCEPTION_EXECUTE_HANDLER;
}
#endif

int main(int argc, char** argv) {
#if defined(_WIN32)
    std::setvbuf(stdout, nullptr, _IONBF, 0);  // Windows has no line buffering
    SetUnhandledExceptionFilter(crashReport);
#else
    std::setvbuf(stdout, nullptr, _IOLBF, 0);  // a line at a time, also into a pipe (CI logs show progress)
#endif
    juce::ScopedJuceInitialiser_GUI init;
    loadGuard();
    juce::StringArray a;
    for (int i = 1; i < argc; ++i) a.add(argv[i]);
    if (a.contains("scan")) { const int rc = modeScan(a); std::printf("scan: %s (%d failed checks)\n", rc == 0 ? "PASSED" : "FAILED", g_fail); return rc; }
    Host h;
    const juce::String plug = arg(a, "--plugin");
    if (!h.init(plug, arg(a, "--format", "vst3"))) { std::printf("no plug-in found in %s\n", plug.toRawUTF8()); return 2; }
    if (g_filter) g_filter(juce::File(plug).getFileNameWithoutExtension().toRawUTF8());
    // --scope SYMBOL: count only calls whose stack passes through that symbol (e.g. the plug-in's processBlock);
    // without it every call made by the plug-in's binary counts, its framework wrapper included
    if (g_scope && arg(a, "--scope").isNotEmpty()) g_scope(arg(a, "--scope").toRawUTF8());
    const juce::String mode = a.size() ? a[a.size() - 1] : "";
    int rc = 2;
    if (a.contains("rt")) rc = modeRt(h, a);
    else if (a.contains("fuzz")) rc = modeFuzz(h, a);
    else if (a.contains("life")) rc = modeLife(h, a);
    else if (a.contains("state")) rc = modeState(h, a);
    else if (a.contains("soak")) rc = modeSoak(h, a);
    else std::printf("mode? rt | fuzz | life | state | soak\n");
    std::printf("%s: %s (%d failed checks)\n", mode.toRawUTF8(), rc == 0 ? "PASSED" : "FAILED", g_fail);
    return rc;
}
