#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include "AnalyzerReader.h"
#include "PluginProcessor.h"

// Kern-Q interface: everything is drawn as vectors (sharp at any display scale).
class KernqLook final : public juce::LookAndFeel_V4
{
public:
    KernqLook();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider&) override;
    juce::Slider::SliderLayout getSliderLayout (juce::Slider&) override;
    void drawComboBox (juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override { return juce::Font (juce::FontOptions (13.0f)); }
    juce::Font getPopupMenuFont() override { return juce::Font (juce::FontOptions (13.0f)); }
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;
    juce::Colour accent { 0xff4fb4ff };  // the selected band's colour
};

class EqDisplay final : public juce::Component
{
public:
    void tick() { updateSpectrum (0.0); for (int i = 0; i < 4; ++i) fitRange (1.0); }  // one analyser frame (snapshot tool)
    explicit EqDisplay (KernqAudioProcessor&);
    ~EqDisplay() override;
    void paint (juce::Graphics&) override;
    void resized() override {}
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMove (const juce::MouseEvent&) override;

    void mouseExit (const juce::MouseEvent&) override;
    void listenForSnapshot (int band) { listening = band; proc.soloBand.store (band); }

    std::function<void (int)> onSelect;
    std::function<void (int band, juce::Rectangle<int> card, bool below)> onShapePicker;  // the card's shape button
    int pinned = -1;  // the card stays while the shape picker of this band is open
    int selected = -1;
    std::function<bool()> editingOutside;  // a gain or range control of the panel is being dragged
    float nodeX (int band) const { return nodePos (band).x; }
    // the dB scale ends above the band panel, so that nodes and ranges within the scale are never behind it
    static constexpr float kScaleTop = 22.0f, kScaleBottom = 396.0f;  // proportions of the reference view: below -range about as much again
    static juce::Colour bandColour (int band);

    void frame (double seconds);  // called once per screen refresh with the time since the last one

private:
    float xOf (double f) const;
    double fOf (float x) const;
    float yOf (double db) const;
    double dbOf (float y) const;
    bool hasGain (deq::Shape s) const;
    juce::Point<float> nodePos (int band) const;
    int hitNode (juce::Point<float>) const;
    void setParam (int band, const char* name, float value);
    void beginGesture (int band);
    void endGesture();
    void updateSpectrum (double seconds);

    KernqAudioProcessor& proc;
    double dbRange = 12.0;          // display +-dB as drawn now; moves smoothly to dbTarget
    double dbTarget = 12.0;         // 3, 6, 12 or 30
    double dbBase = 12.0;           // the range when the edit began: an edit widens the display, going back narrows it again
    double lastNeed = 0.0;
    double userRange = 12.0;        // the range last chosen in the range menu: the display does not narrow below it
    bool editing = false;
    static double rangeStep (double db) { return db <= 3.0 ? 3.0 : db <= 6.0 ? 6.0 : db <= 12.0 ? 12.0 : 30.0; }
    double neededRange() const;     // the largest gain, or gain + dynamic range, of the bands
    void fitRange (double frames);
    void setDisplayRange (double db);
    juce::Rectangle<float> rangeButton() const { return { (float) getWidth() - 62.0f, 5.0f, 54.0f, 20.0f }; }
    // the end of the dynamic range on the display: a pair of small arrows that can be dragged
    bool hasRangeMark (int band) const;
    juce::Point<float> rangeMarkPos (int band) const;
    int hitRangeMark (juce::Point<float>) const;
    int rangeDrag = -1, hoverMark = -1;
    double dragDb = 0.0;            // gain or range of the drag, not limited to the parameter steps
    float dragY = 0.0f;
    int dragging = -1, hover = -1;
    // the band card that pops up at the hovered node: on/off and shape (left), frequency, gain and Q with the headphones
    // (held = listen to the band, sideways = frequency, up / down = listening level), delete and the band menu (right)
    enum CardPart { kCardPower, kCardShape, kCardPhones, kCardClose, kCardMenu, kCardBody };
    static constexpr float kCardW = 142.0f, kCardH = 54.0f, kCardGap = 18.0f;
    int cardBand = -1, cardHot = -1;
    int shownCard() const { return listening >= 0 ? listening : pinned >= 0 ? pinned : cardBand; }
    juce::Rectangle<float> cardRect (int band) const;
    juce::Rectangle<float> cardPart (int band, int part) const;
    int cardHit (juce::Point<float>) const;  // the part of the shown card under the point, or -1
    void paintCard (juce::Graphics&);
    // typing a value on the card: double-click frequency, gain or Q; digits, point and minus only
    juce::Rectangle<float> cardLine (int band, int line) const;
    void startCardEdit (int band, int line);
    void endCardEdit (bool apply);
    std::unique_ptr<juce::TextEditor> cardEdit;
    int editBand = -1, editLine = -1;
    void showShapeMenu (int band);
    void showBandMenu (int band);
    void stopListening();
    void paintListening (juce::Graphics&, bool overNodes);
    int listening = -1;
    float listenDx = 0.0f, listenY = 0.0f, listenDb = 0.0f;
    bool listenLevel = false;  // the vertical move has left its dead zone
    std::vector<juce::RangedAudioParameter*> gesture;

    static constexpr int kOrder = 14, kN = 1 << kOrder;  // transform size; the analysis window (about 70 ms) is zero-padded to it
    juce::dsp::FFT fft { kOrder };
    std::vector<float> buf, spec[3], cols[3];  // spec: power per bin; cols: shown level per 2-pixel column (dB)
    AnalyzerReader reader[3];
    std::array<float, KernqAudioProcessor::kBands> dynShown {};  // dynamic gain of each band as drawn now, dB
    double frames = 1.0;     // length of the current frame in units of 1/60 s
    struct Column { double tilt, x; int lo, hi, i; bool shown, wide; };
    std::vector<Column> columns;  // where each 2-pixel column lies in the transform, rebuilt when the width or rate changes
    double columnsFs = 0.0;
    void buildColumns (int n, double fs);
    // the curve of a band on the display is computed again only when the band changes
    struct Curve { bool valid = false; deq::BandSettings s; double fs = 0.0; std::vector<double> db; };
    std::array<std::array<Curve, 3>, KernqAudioProcessor::kBands> curves;  // now, static, end of the dynamic range
    std::vector<double> curveFreq, curveSum;
    const std::vector<double>& curve (int band, int which, const deq::BandSettings&, double fs);
    // per column: Gaussian weights over the bins (1/30 octave wide, at least ~1.2 bins), rebuilt when the width or rate changes
    std::vector<float> win;  // the analysis window, its length set by the sample rate
    double winFs = 0.0, winNorm = 1.0;
    void buildWindow (double fs);
};

// gain knob with the band's dynamic range as an outer ring: dragging on the ring changes the range
class GainKnob final : public juce::Slider
{
public:
    std::function<bool()> dynOn;            // is the ring active
    std::function<double()> range;          // current range in dB
    std::function<void()> rangeBegin, rangeEnd;
    std::function<void (double)> setRange;  // new range in dB
    juce::Colour ringColour { 0xff4fb4ff };
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    bool onRing (juce::Point<float>) const;
    bool ringDrag = false;
    double ringStart = 0;
    float yStart = 0;
};

// small round icon button: close (a cross), power (on / off toggle in the band's colour) or remove (a bin)
class IconButton final : public juce::Button
{
public:
    enum class Kind { close, power, trash };
    explicit IconButton (Kind k) : juce::Button ({}), kind (k) {}
    juce::Colour accent { 0xff4fb4ff };
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;

private:
    Kind kind;
};

// the floating band panel (filter, and the dynamics section when it is open)
// a small picture of a filter shape (index as in shapeNames), drawn into the given area
juce::Path shapeIcon (int shape, juce::Rectangle<float> area);

// the shape picker: a row of shape pictures that opens at the band card or at the panel's shape box (click one to choose,
// a click anywhere else closes it); the name of the shape under the mouse shows below the row
class ShapeStrip final : public juce::Component
{
public:
    ShapeStrip();
    ~ShapeStrip() override;
    std::function<void (int band, int shape)> onPick;
    std::function<void()> onClose;
    // anchor: the area it belongs to, in the parent's coordinates; below: open under it (else above), if there is room
    void open (int band, int current, juce::Colour colour, juce::Rectangle<int> anchor, bool below);
    void close();
    int openBand() const { return isVisible() ? band : -1; }
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;
    static constexpr int kCell = 28, kRowH = 26, kPad = 4, kNameH = 16;

private:
    // while it is open, a clear layer over the whole window takes any click elsewhere and only closes it
    struct Catcher final : juce::Component
    {
        ShapeStrip& s;
        explicit Catcher (ShapeStrip& o) : s (o) { setInterceptsMouseClicks (true, false); }
        void mouseDown (const juce::MouseEvent&) override { s.close(); }
    } catcher { *this };
    int band = -1, current = 0, hot = -1;
    juce::Colour colour;
    int cellAt (juce::Point<float>) const;
    juce::Rectangle<float> cell (int i) const;
};

// the shape box of the band panel: shows the shape's picture before its name and opens the shape picker
class ShapeBox final : public juce::ComboBox
{
public:
    std::function<void()> onOpen;
    // our picker is not the box's own popup: clear the box's "popup open" state at once, or it never opens again
    void showPopup() override { if (onOpen) { hidePopup(); onOpen(); } else juce::ComboBox::showPopup(); }
    void paintOverChildren (juce::Graphics&) override;
};

class BandPanel final : public juce::Component
{
public:
    juce::Colour accent { 0xff4fb4ff };
    void paint (juce::Graphics&) override;
};

// all of the window at its design size; the editor scales it as a whole
class RootView final : public juce::Component
{
public:
    std::function<void (juce::Graphics&)> onPaint;
    void paint (juce::Graphics& g) override { if (onPaint) onPaint (g); }
};

class KernqEditor final : public juce::AudioProcessorEditor
{
public:
    explicit KernqEditor (KernqAudioProcessor&);
    ~KernqEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void parentHierarchyChanged() override;
    void selectBandForSnapshot (int b) { selectBand (b); }
    void listenForSnapshot (int b) { display.listenForSnapshot (b); }
    void tickForSnapshot() { display.tick(); follow (1.0); }

private:
    void onFrame (double timestamp);
    void follow (double frames);
    double lastFrame = 0.0, sinceSync = 0.0;
    void selectBand (int band);
    void updateSlopeEnable();
    void layoutPanel();
    void placePanel (double glideFrames = 0.0);
    float panelX = -1.0f;   // where the panel stands now (it glides after the node)
    int panelBand = -1;
    void layoutRoot();
    void paintBar (juce::Graphics&);
    void syncThreshold();
    void updateGainLabel();
    void removeBand();
    using SA = juce::AudioProcessorValueTreeState::SliderAttachment;
    using CA = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using BA = juce::AudioProcessorValueTreeState::ButtonAttachment;

    KernqAudioProcessor& proc;
    KernqLook look;
    RootView root;
    EqDisplay display;
    BandPanel panel;
    int band = -1;

    ShapeBox shape;
    juce::ComboBox slope, place, dmode;
    ShapeStrip strip;
    void openStrip (int band, juce::Rectangle<int> anchor, bool below);
    juce::Slider freq, q, range, thr, att, rel, ratio, knee, output, scale;
    GainKnob gain;
    IconButton on { IconButton::Kind::power }, closeBtn { IconButton::Kind::close };
    juce::ToggleButton dyn { "Dynamics" }, autoGain { "Auto Gain" }, scBtn { "Side chain" };
    juce::TooltipWindow tips { this, 500 };
    void setBandParam (const char* key, float value);  // one user step on a parameter of the selected band
    float bandParam (const char* key) const;
    juce::Label rangeLabel;
    std::vector<std::unique_ptr<juce::Label>> labels;  // Frequency, Gain, Q, Threshold, Attack, Release, Ratio, Knee, Output, Gain Scale
    std::unique_ptr<CA> aShape, aSlope, aPlace, aDmode;
    std::unique_ptr<SA> aFreq, aGain, aQ, aRange, aAtt, aRel, aRatio, aKnee, aOut, aScale;
    std::unique_ptr<BA> aOn, aDyn, aAuto, aSc;
    bool thrDragging = false;
    juce::VBlankAttachment vblank;  // last: gone before anything it draws

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KernqEditor)
};
