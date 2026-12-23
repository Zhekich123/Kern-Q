// deq — UI snapshot for checks without a host: builds the plug-in and its editor, applies parameter values given as
// id=value (plain values, as shown in the host), feeds a few seconds of test audio and writes the window to a PNG.
// usage: deq_snapshot out.png [id=value ...] [audio=noise|pink|silence] [select=N] [pixels=2 (Retina)]
#include "../Source/PluginEditor.h"
#include "../Source/PluginProcessor.h"
#include <cmath>
#include <functional>
#include <random>

int main (int argc, char** argv)
{
    if (argc < 2)
        return 1;
    juce::ScopedJuceInitialiser_GUI gui;
    KernqAudioProcessor proc;
    proc.setPlayConfigDetails (2, 2, 48000.0, 512);
    proc.prepareToPlay (48000.0, 512);
    juce::String audio = "noise";
    int select = 0, edit = -1, listen = -1;
    float uiscale = 1.0f, pixels = 1.0f;
    juce::String mouse;  // mouse=x0,y0,x1,y1: press, drag and release on the display (design coordinates), prints the state
    for (int i = 2; i < argc; ++i)
    {
        const juce::String a (argv[i]);
        const auto key = a.upToFirstOccurrenceOf ("=", false, false), val = a.fromFirstOccurrenceOf ("=", false, false);
        if (key == "audio") { audio = val; continue; }
        if (key == "select") { select = val.getIntValue(); continue; }
        if (key == "mouse") { mouse = val; continue; }
        if (key == "listen") { listen = val.getIntValue(); continue; }
        if (key == "edit") { edit = val.getIntValue(); continue; }
        if (key == "scale") { uiscale = val.getFloatValue(); continue; }
        if (key == "pixels") { pixels = val.getFloatValue(); continue; }
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (proc.apvts.getParameter (key)))
            p->setValueNotifyingHost (p->convertTo0to1 (val.getFloatValue()));
        else
            std::fprintf (stderr, "unknown parameter %s\n", key.toRawUTF8());
    }
    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    std::mt19937 rng (3);
    std::normal_distribution<float> nd (0.0f, 1.0f);
    // pink noise (a sum of first-order low passes) with a slow swell, closer to music than white noise
    double pk[2][7] = {};
    int sample = 0;
    auto pink = [&] (int c) {
        const double w = nd (rng);
        double* b = pk[c];
        b[0] = 0.99886 * b[0] + w * 0.0555179; b[1] = 0.99332 * b[1] + w * 0.0750759; b[2] = 0.96900 * b[2] + w * 0.1538520;
        b[3] = 0.86650 * b[3] + w * 0.3104856; b[4] = 0.55000 * b[4] + w * 0.5329522; b[5] = -0.7616 * b[5] - w * 0.0168980;
        const double v = b[0] + b[1] + b[2] + b[3] + b[4] + b[5] + b[6] + w * 0.5362; b[6] = w * 0.115926;
        const double swell = 0.6 + 0.4 * std::sin (2.0 * 3.141592653589793 * 0.7 * sample / 48000.0);
        return float (0.05 * swell * v);
    };
    auto next = [&] (int c) { return audio == "noise" ? 0.1f * nd (rng) : audio == "pink" ? pink (c) : 0.0f; };
    for (int blk = 0; blk < 48000 * 3 / 512; ++blk)
    {
        for (int i = 0; i < 512; ++i, ++sample)
            for (int c = 0; c < 2; ++c)
                buf.setSample (c, i, next (c));
        proc.processBlock (buf, midi);
    }
    proc.uiScale.store (uiscale);
    std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
    if (auto* k = dynamic_cast<KernqEditor*> (ed.get()))
    {
        k->selectBandForSnapshot (select);
        if (listen >= 0) k->listenForSnapshot (listen);
    }
    // analyser frames with audio running (the analyser listens only while the window is open)
    if (auto* k = dynamic_cast<KernqEditor*> (ed.get()))
        for (int i = 0; i < 40; ++i)
        {
            for (int blk = 0; blk < 2; ++blk)
            {
                for (int j = 0; j < 512; ++j, ++sample)
                    for (int c = 0; c < 2; ++c)
                        buf.setSample (c, j, next (c));
                proc.processBlock (buf, midi);
            }
            k->tickForSnapshot();
        }
    if (mouse.isNotEmpty())
    {
        EqDisplay* disp = nullptr;
        std::function<void (juce::Component*)> find = [&] (juce::Component* c) {
            if (auto* x = dynamic_cast<EqDisplay*> (c)) disp = x;
            for (auto* ch : c->getChildren()) find (ch);
        };
        find (ed.get());
        const auto v = juce::StringArray::fromTokens (mouse, ",", "");
        const juce::Point<float> a (v[0].getFloatValue(), v[1].getFloatValue()), b (v[2].getFloatValue(), v[3].getFloatValue());
        auto ev = [&] (juce::Point<float> pos) {
            return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), pos, juce::ModifierKeys::leftButtonModifier, 0.0f, 0.0f,
                                     0.0f, 0.0f, 0.0f, disp, disp, juce::Time::getCurrentTime(), a, juce::Time::getCurrentTime(), 1, pos != a);
        };
        auto say = [&] (const char* what) {
            std::printf ("%-8s listening to %d, level %.1f dB, selected %d, frequency %.1f, gain %.2f\n", what, proc.soloBand.load(), (double) proc.soloDb.load(),
                         disp->selected, proc.readBand (0).freq, proc.readBand (0).gain);
            std::printf ("         range %.2f, scale %.0f dB\n", proc.readBand (0).dyn.range, (double) proc.uiDbRange.load());
        };
        disp->mouseMove (ev (a)); say ("over");
        disp->mouseDown (ev (a)); say ("press");
        for (int i = 1; i <= 10; ++i) { disp->mouseDrag (ev (a + (b - a) * (i / 10.0f))); disp->tick(); disp->tick(); }
        say ("drag");
        disp->mouseUp (ev (b)); disp->tick(); say ("release");
        if (auto* k = dynamic_cast<KernqEditor*> (ed.get())) k->tickForSnapshot();
    }
    if (edit >= 0)
    {
        // open the value box of the edit-th slider and type a partial number, to see the box while typing
        std::vector<juce::Slider*> sliders;
        std::function<void (juce::Component*)> walk = [&] (juce::Component* c) {
            if (auto* sl = dynamic_cast<juce::Slider*> (c)) sliders.push_back (sl);
            for (auto* ch : c->getChildren()) walk (ch);
        };
        walk (ed.get());
        if (edit < (int) sliders.size())
        {
            sliders[(size_t) edit]->showTextBox();
            for (auto* ch : sliders[(size_t) edit]->getChildren())
                if (auto* lab = dynamic_cast<juce::Label*> (ch))
                    if (auto* te = lab->getCurrentTextEditor())
                        te->setText ("12.5", false);
        }
    }
    const auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, pixels);
    juce::File out (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]));
    out.deleteFile();
    juce::FileOutputStream os (out);
    juce::PNGImageFormat png;
    return png.writeImageToStream (img, os) ? 0 : 2;
}
