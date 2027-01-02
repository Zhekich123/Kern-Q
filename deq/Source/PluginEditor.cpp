#include "PluginEditor.h"

#include "deq_solo.h"

#include <cmath>

namespace
{
// palette: neutral graphite black, vivid band colours; controls take the colour of the selected band
const juce::Colour kBg (0xff1a171a), kBgTop (0xff141015), kPanel (0xff1b1b1d), kCard (0xff222224), kGrid (0xff1d1d20),
    kGridStrong (0xff2c2c30), kText (0xffe6e6e8), kTextDim (0xff8e8e94), kCurve (0xfff6f6f7), kAccent (0xff4fb4ff), kSum (0xffbfcde2);
constexpr double kFmin = 10.0, kFmax = 30000.0;
constexpr float kSpecTopDb = 2.5f, kSpecBottomDb = -110.0f;  // analyzer level at the top and the bottom edge
constexpr float kRingInset = 8.0f;  // room around the gain knob for the range ring
constexpr int kW = 1040, kH = 652, kBarH = 38;

} // namespace

// ---------------------------------------------------------------- look
KernqLook::KernqLook()
{
    setColour (juce::ComboBox::backgroundColourId, kPanel);
    setColour (juce::ComboBox::textColourId, kText);
    setColour (juce::ComboBox::outlineColourId, kGridStrong);
    setColour (juce::ComboBox::arrowColourId, kTextDim);
    setColour (juce::PopupMenu::backgroundColourId, kPanel);
    setColour (juce::PopupMenu::textColourId, kText);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, kGridStrong);
    setColour (juce::Slider::textBoxTextColourId, kText);
    setColour (juce::Slider::textBoxOutlineColourId, kGridStrong);
    setColour (juce::Slider::textBoxBackgroundColourId, kPanel);
    setColour (juce::Slider::textBoxHighlightColourId, kAccent.withAlpha (0.35f));
    setColour (juce::TextEditor::focusedOutlineColourId, kAccent);
    setColour (juce::CaretComponent::caretColourId, kText);
    setColour (juce::Label::textColourId, kTextDim);
    setColour (juce::TextButton::buttonColourId, kPanel);
    setColour (juce::TextButton::textColourOffId, kText);
    setColour (juce::ToggleButton::textColourId, kText);
}

void KernqLook::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider& s)
{
    const float inset = (float) (double) s.getProperties().getWithDefault ("ringInset", 0.0);
    const auto r = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (3.0f + inset);
    const float rad = juce::jmin (r.getWidth(), r.getHeight()) / 2.0f, cx = r.getCentreX(), cy = r.getCentreY();
    const float ang = a0 + pos * (a1 - a0);
    const bool on = s.isEnabled();
    const bool bip = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
    const float aZero = bip ? a0 + (float) s.valueToProportionOfLength (0.0) * (a1 - a0) : a0;
    const auto acc = on ? accent : kTextDim.withAlpha (0.5f);
    // track and value arc
    const float ra = rad - 2.0f;
    juce::Path track;
    track.addCentredArc (cx, cy, ra, ra, 0.0f, a0, a1, true);
    g.setColour (juce::Colour (0xff080809));
    g.strokePath (track, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    juce::Path val;
    val.addCentredArc (cx, cy, ra, ra, 0.0f, juce::jmin (aZero, ang), juce::jmax (aZero, ang), true);
    if (on)
    {
        g.setColour (acc.withAlpha (0.25f));
        g.strokePath (val, juce::PathStrokeType (7.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    g.setColour (acc);
    g.strokePath (val, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    // body: soft shadow, lit from above, fine rim
    const float rb = rad - 8.0f;
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillEllipse (cx - rb, cy - rb + 2.0f, 2.0f * rb, 2.0f * rb);
    juce::ColourGradient body (juce::Colour (on ? 0xff414144 : 0xff2b2b2e), cx, cy - rb, juce::Colour (on ? 0xff1d1d1f : 0xff18181a), cx, cy + rb, false);
    g.setGradientFill (body);
    g.fillEllipse (cx - rb, cy - rb, 2.0f * rb, 2.0f * rb);
    g.setColour (juce::Colours::white.withAlpha (on ? 0.10f : 0.04f));
    g.drawEllipse (cx - rb + 0.5f, cy - rb + 0.5f, 2.0f * rb - 1.0f, 2.0f * rb - 1.0f, 1.0f);
    // pointer
    const float l0 = rb * 0.35f, l1 = rb - 3.0f;
    g.setColour (on ? kCurve : kTextDim);
    g.drawLine (cx + l0 * std::sin (ang), cy - l0 * std::cos (ang), cx + l1 * std::sin (ang), cy - l1 * std::cos (ang), 2.2f);
}

juce::Slider::SliderLayout KernqLook::getSliderLayout (juce::Slider& s)
{
    auto l = LookAndFeel_V4::getSliderLayout (s);
    // a knob with a ring keeps its value box where the other knobs have it
    const int inset = (int) s.getProperties().getWithDefault ("ringInset", 0);
    if (inset > 0) l.textBoxBounds = l.textBoxBounds.translated (0, -inset);
    return l;
}

void KernqLook::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& c)
{
    const auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) w, (float) h).reduced (0.5f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2a2a2d), 0.0f, 0.0f, juce::Colour (0xff212123), 0.0f, (float) h, false));
    g.fillRoundedRectangle (r, 3.5f);
    g.setColour (c.hasKeyboardFocus (false) ? accent : juce::Colour (0xff3a3a3e));
    g.drawRoundedRectangle (r, 3.5f, 1.0f);
    juce::Path p;
    const float ax = (float) w - 13.0f, ay = (float) h / 2.0f;
    p.startNewSubPath (ax - 4.0f, ay - 2.0f); p.lineTo (ax, ay + 2.0f); p.lineTo (ax + 4.0f, ay - 2.0f);
    g.setColour (c.isEnabled() ? accent : kTextDim.withAlpha (0.4f));
    g.strokePath (p, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void KernqLook::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool hl, bool)
{
    const auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const bool on = b.getToggleState(), en = b.isEnabled();
    if (on && en)
        g.setGradientFill (juce::ColourGradient (accent.withAlpha (0.38f), 0.0f, 0.0f, accent.withAlpha (0.18f), 0.0f, r.getBottom(), false));
    else
        g.setGradientFill (juce::ColourGradient (juce::Colour (hl ? 0xff333336 : 0xff2a2a2d), 0.0f, 0.0f, juce::Colour (0xff212123), 0.0f, r.getBottom(), false));
    g.fillRoundedRectangle (r, 3.5f);
    g.setColour (on && en ? accent : juce::Colour (0xff3a3a3e));
    g.drawRoundedRectangle (r, 3.5f, 1.0f);
    g.setColour (! en ? kTextDim.withAlpha (0.4f) : on ? kCurve : kTextDim);
    g.setFont (juce::FontOptions (13.0f, on ? juce::Font::bold : juce::Font::plain));
    g.drawText (b.getButtonText(), r, juce::Justification::centred);
}

// ---------------------------------------------------------------- display
juce::Colour EqDisplay::bandColour (int b)
{
    // eight vivid colours; bands 9 to 16 take them again muted, 17 to 24 vivid again
    static const juce::Colour c[] = { juce::Colour (0xff2addbf), juce::Colour (0xffdf7529), juce::Colour (0xffe028a3), juce::Colour (0xff1a99f4),
                                      juce::Colour (0xff991af4), juce::Colour (0xffffeb13), juce::Colour (0xffff133a), juce::Colour (0xff62ff13) };
    const auto v = c[b % 8];
    return (b / 8) % 2 == 1 ? v.withMultipliedSaturation (0.64f).withMultipliedBrightness (0.78f) : v;
}

// typed values: digits, one point and a leading minus; a comma is taken as the point; letters never get in
class NumberFilter final : public juce::TextEditor::InputFilter
{
public:
    juce::String filterNewText (juce::TextEditor& ed, const juce::String& in) override
    {
        juce::String out;
        const auto cur = ed.getText(), sel = cur.substring (ed.getHighlightedRegion().getStart(), ed.getHighlightedRegion().getEnd());
        bool point = cur.containsChar ('.') && ! sel.containsChar ('.');
        const int caret = ed.getHighlightedRegion().isEmpty() ? ed.getCaretPosition() : ed.getHighlightedRegion().getStart();
        for (auto c : in)
        {
            if (c == ',') c = '.';
            if (juce::CharacterFunctions::isDigit (c)) out << juce::String::charToString (c);
            else if (c == '.' && ! point) { out << "."; point = true; }
            else if (c == '-' && caret == 0 && out.isEmpty() && ! (cur.startsWithChar ('-') && ! sel.startsWithChar ('-'))) out << "-";
        }
        return out.substring (0, juce::jmax (0, 12 - (cur.length() - sel.length())));
    }
};

EqDisplay::EqDisplay (KernqAudioProcessor& p) : proc (p)
{
    buf.assign ((size_t) kN * 2, 0.0f);
    for (auto& s : spec)
        s.assign ((size_t) kN / 2, -120.0f);
    dbRange = dbTarget = dbBase = userRange = rangeStep (proc.uiDbRange.load());
    proc.analyzerOn.store (true);
}

EqDisplay::~EqDisplay()
{
    if (cardEdit != nullptr) { cardEdit->onFocusLost = nullptr; cardEdit->onReturnKey = nullptr; cardEdit->onEscapeKey = nullptr; }
    proc.analyzerOn.store (false);
    proc.soloBand.store (-1);
}

float EqDisplay::xOf (double f) const
{
    return (float) (std::log (f / kFmin) / std::log (kFmax / kFmin) * getWidth());
}
double EqDisplay::fOf (float x) const { return kFmin * std::pow (kFmax / kFmin, (double) x / getWidth()); }
float EqDisplay::yOf (double db) const { return (float) (kScaleTop + (kScaleBottom - kScaleTop) * 0.5 * (1.0 - db / dbRange)); }
double EqDisplay::dbOf (float y) const { return dbRange * (1.0 - 2.0 * (y - kScaleTop) / (kScaleBottom - kScaleTop)); }

double EqDisplay::neededRange() const
{
    double need = 0.0;
    for (int b = 0; b < KernqAudioProcessor::kBands; ++b)
    {
        const auto p = proc.readBand (b);
        if (! p.used || ! hasGain (p.shape)) continue;
        need = juce::jmax (need, std::abs (p.gain));
        if (p.dyn.enabled) need = juce::jmax (need, std::abs (juce::jlimit (-30.0, 30.0, p.gain + p.dyn.range)));
    }
    return need;
}

void EqDisplay::setDisplayRange (double db)
{
    dbTarget = rangeStep (db);
    proc.uiDbRange.store ((float) dbTarget);
}

// The scale widens when a band or its dynamic range is moved out of it, and narrows again when the same edit comes back.
// After the edit it stays. Outside an edit (a typed value, a loaded project) it only widens.
void EqDisplay::fitRange (double n)
{
    const bool now = dragging >= 0 || rangeDrag >= 0 || (editingOutside && editingOutside());
    const double need = neededRange();
    if (now && ! editing) dbBase = dbTarget;
    if (now) { if (editing || need > lastNeed + 1e-6) setDisplayRange (juce::jmax (dbBase, rangeStep (need - 0.01))); }
    else if (need > lastNeed + 1e-6 && need - 0.01 > dbTarget) setDisplayRange (need - 0.01);
    // a band removed or brought back (not by a drag): the display narrows again, down to the range the user chose
    else if (need < lastNeed - 1e-6) setDisplayRange (juce::jmax (userRange, rangeStep (need - 0.01)));
    editing = now;
    lastNeed = need;
    if (std::abs (dbRange - dbTarget) > 1e-9)
    {
        dbRange += (dbTarget - dbRange) * (1.0 - std::pow (1.0 - 0.22, n));
        if (std::abs (dbRange / dbTarget - 1.0) < 0.003) dbRange = dbTarget;
    }
}

bool EqDisplay::hasRangeMark (int b) const
{
    const auto p = proc.readBand (b);
    return p.used && p.enabled && p.dyn.enabled && hasGain (p.shape);
}

static bool isShelf (deq::Shape s) { return s == deq::Shape::LowShelf || s == deq::Shape::HighShelf; }

juce::Point<float> EqDisplay::rangeMarkPos (int b) const
{
    const auto p = proc.readBand (b);
    const auto n = nodePos (b);
    const double end = juce::jlimit (-30.0, 30.0, p.gain + p.dyn.range) * (isShelf (p.shape) ? 0.5 : 1.0);
    float y = juce::jlimit (kScaleTop - 20.0f, kScaleBottom, yOf (end));
    constexpr float clear = 22.0f;  // never under the node itself
    if (std::abs (y - n.y) < clear) y = n.y + (p.dyn.range > 0.0 ? -clear : clear);
    return { n.x, y };
}

int EqDisplay::hitRangeMark (juce::Point<float> pt) const
{
    for (int k = -1; k < KernqAudioProcessor::kBands; ++k)  // the selected band first
    {
        const int b = k < 0 ? selected : k;
        if (b >= 0 && hasRangeMark (b) && rangeMarkPos (b).getDistanceFrom (pt) < 11.0f) return b;
    }
    return -1;
}
bool EqDisplay::hasGain (deq::Shape s) const
{
    return s == deq::Shape::Bell || s == deq::Shape::LowShelf || s == deq::Shape::HighShelf || s == deq::Shape::TiltShelf;
}

juce::Point<float> EqDisplay::nodePos (int b) const
{
    const auto p = proc.readBand (b);
    // a shelf node sits on its curve at the shelf frequency, half way to the shelf gain (as on the reference)
    const double k = isShelf (p.shape) ? 0.5 : 1.0;
    return { xOf (p.freq), yOf (hasGain (p.shape) ? juce::jlimit (-dbRange, dbRange, k * p.gain) : 0.0) };
}

int EqDisplay::hitNode (juce::Point<float> pt) const
{
    int best = -1;
    float bd = 14.0f;
    for (int b = 0; b < KernqAudioProcessor::kBands; ++b)
        if (proc.readBand (b).used)
        {
            const float d = nodePos (b).getDistanceFrom (pt);
            if (d < bd) { bd = d; best = b; }
        }
    return best;
}

void EqDisplay::setParam (int b, const char* name, float v)
{
    if (auto* p = proc.apvts.getParameter (KernqAudioProcessor::pid (b, name)))
        p->setValueNotifyingHost (p->convertTo0to1 (v));
}

void EqDisplay::beginGesture (int b)
{
    for (const char* n : { "freq", "gain", "q" })
        if (auto* p = proc.apvts.getParameter (KernqAudioProcessor::pid (b, n)))
        {
            p->beginChangeGesture();
            gesture.push_back (p);
        }
}
void EqDisplay::endGesture()
{
    for (auto* p : gesture)
        p->endChangeGesture();
    gesture.clear();
}

juce::Rectangle<float> EqDisplay::cardRect (int b) const
{
    // under the node; above it when the card would reach the band panel or the node's own range mark
    const auto n = nodePos (b);
    bool below = n.y + kCardGap + kCardH <= kScaleBottom + 36.0f;
    if (below && hasRangeMark (b) && rangeMarkPos (b).y > n.y && rangeMarkPos (b).y < n.y + kCardGap + kCardH + 8.0f) below = false;
    if (! below && n.y - kCardGap - kCardH < 2.0f) below = true;
    const float x = juce::jlimit (4.0f, (float) getWidth() - kCardW - 4.0f, n.x - 0.5f * kCardW);
    return { x, below ? n.y + kCardGap : n.y - kCardGap - kCardH, kCardW, kCardH };
}

juce::Rectangle<float> EqDisplay::cardPart (int b, int part) const
{
    const auto r = cardRect (b);
    const float side = 24.0f, half = 0.5f * kCardH;
    switch (part)
    {
        case kCardPower:  return { r.getX(), r.getY(), side, half };
        case kCardShape:  return { r.getX(), r.getY() + half, side, half };
        case kCardPhones: return { r.getRight() - side - 26.0f, r.getY() + 2.0f, 24.0f, 22.0f };
        case kCardClose:  return { r.getRight() - side, r.getY(), side, half };
        case kCardMenu:   return { r.getRight() - side, r.getY() + half, side, half };
        default:          return r;
    }
}

int EqDisplay::cardHit (juce::Point<float> pt) const
{
    const int b = shownCard();
    if (b < 0 || ! proc.readBand (b).used || ! cardRect (b).contains (pt)) return -1;
    for (int part : { kCardPower, kCardShape, kCardPhones, kCardClose, kCardMenu })
        if (cardPart (b, part).contains (pt)) return part;
    return kCardBody;
}

juce::Rectangle<float> EqDisplay::cardLine (int b, int i) const
{
    const auto r = cardRect (b);
    const float x0 = r.getX() + 26.0f, x1 = cardPart (b, kCardPhones).getX() - 2.0f, xr = cardPart (b, kCardClose).getX();
    return { x0, r.getY() + 4.0f + 15.5f * (float) i, (i == 0 ? x1 : xr - 4.0f) - x0, 15.0f };
}

void EqDisplay::startCardEdit (int b, int line)
{
    endCardEdit (true);
    const auto p = proc.readBand (b);
    editBand = b; editLine = line; pinned = b;
    cardEdit = std::make_unique<juce::TextEditor>();
    auto& ed = *cardEdit;
    ed.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    ed.setJustification (juce::Justification::centredRight);
    ed.setIndents (2, 0);
    ed.setBorder (juce::BorderSize<int> (0));
    ed.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff141416));
    ed.setColour (juce::TextEditor::textColourId, kText);
    ed.setColour (juce::TextEditor::outlineColourId, bandColour (b).withAlpha (0.7f));
    ed.setColour (juce::TextEditor::focusedOutlineColourId, bandColour (b).withAlpha (0.9f));
    ed.setColour (juce::TextEditor::highlightColourId, bandColour (b).withAlpha (0.35f));
    ed.setColour (juce::CaretComponent::caretColourId, kText);
    ed.setInputFilter (new NumberFilter(), true);
    const double v = line == 0 ? p.freq : line == 1 ? p.gain : p.q;
    ed.setText (line == 0 ? juce::String (v, 2) : line == 1 ? juce::String (v, 2) : juce::String (v, 3), false);
    ed.setBounds (cardLine (b, line).expanded (1.0f, 1.0f).toNearestInt());
    addAndMakeVisible (ed);
    ed.selectAll();
    ed.grabKeyboardFocus();
    ed.onReturnKey = [this] { endCardEdit (true); };
    ed.onEscapeKey = [this] { endCardEdit (false); };
    ed.onFocusLost = [this] { endCardEdit (true); };
    repaint();
}

void EqDisplay::endCardEdit (bool apply)
{
    if (cardEdit == nullptr) return;
    const int b = editBand, line = editLine;
    const auto text = cardEdit->getText().replaceCharacter (',', '.').trim();
    // the field goes away after its own callback has returned
    juce::MessageManager::callAsync ([ed = std::shared_ptr<juce::TextEditor> (cardEdit.release())] { (void) ed; });
    editBand = editLine = -1;
    if (pinned == b) pinned = -1;
    if (apply && b >= 0 && text.containsAnyOf ("0123456789"))
    {
        const double v = text.getDoubleValue();
        const char* name = line == 0 ? "freq" : line == 1 ? "gain" : "q";
        beginGesture (b);
        setParam (b, name, (float) v);  // outside the parameter's range: its nearest end
        endGesture();
    }
    repaint();
}

void EqDisplay::showShapeMenu (int b)
{
    if (! onShapePicker) return;
    const auto r = cardRect (b);
    pinned = b;
    onShapePicker (b, r.toNearestInt(), r.getY() > nodePos (b).y);  // away from the node
    repaint();
}

void EqDisplay::showBandMenu (int b)
{
    juce::PopupMenu menu;
    const auto p = proc.readBand (b);
    const auto places = KernqAudioProcessor::placementNames();
    for (int i = 0; i < places.size(); ++i) menu.addItem (100 + i, places[i], true, i == (int) p.placement);
    menu.addSeparator();
    menu.addItem (1, "Dynamics", hasGain (p.shape), p.dyn.enabled);
    menu.addItem (2, p.enabled ? "Bypass band" : "Enable band");
    menu.addItem (3, "Remove band");
    menu.setLookAndFeel (&getLookAndFeel());
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (cardPart (b, kCardMenu).toNearestInt())),
                        [safe = juce::Component::SafePointer<EqDisplay> (this), b, dyn = p.dyn.enabled, on = p.enabled] (int r)
                        {
                            if (safe == nullptr || r <= 0) return;
                            if (r >= 100) safe->setParam (b, "place", (float) (r - 100));
                            else if (r == 1) safe->setParam (b, "dyn", dyn ? 0.0f : 1.0f);
                            else if (r == 2) safe->setParam (b, "on", on ? 0.0f : 1.0f);
                            else if (r == 3)
                            {
                                safe->proc.resetBand (b);
                                safe->setParam (b, "used", 0.0f);
                                if (safe->selected == b && safe->onSelect) safe->onSelect (-1);
                                safe->cardBand = -1;
                            }
                        });
}

void EqDisplay::stopListening()
{
    proc.soloBand.store (-1);
    if (listening >= 0) endGesture();
    listening = -1;
    repaint();
}

void EqDisplay::mouseExit (const juce::MouseEvent&)
{
    cardHot = -1;
    if ((hover >= 0 || cardBand >= 0) && listening < 0) { hover = cardBand = -1; repaint(); }
}

void EqDisplay::mouseDown (const juce::MouseEvent& e)
{
    if (rangeButton().contains (e.position))
    {
        juce::PopupMenu menu;
        for (int db : { 3, 6, 12, 30 }) menu.addItem (db, juce::String (db) + " dB", true, std::abs (dbTarget - db) < 0.5);
        menu.setLookAndFeel (&getLookAndFeel());
        const auto area = localAreaToGlobal (rangeButton().toNearestInt());
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (area).withMinimumWidth (70),
                            [safe = juce::Component::SafePointer<EqDisplay> (this)] (int r) { if (safe != nullptr && r > 0) { safe->userRange = r; safe->setDisplayRange (r); } });
        return;
    }
    if (const int part = cardHit (e.position); part >= 0 && e.mods.isLeftButtonDown() && part != kCardPhones)
    {
        const int b = shownCard();
        if (part == kCardPower) setParam (b, "on", proc.readBand (b).enabled ? 0.0f : 1.0f);
        else if (part == kCardShape) showShapeMenu (b);
        else if (part == kCardMenu) showBandMenu (b);
        else if (part == kCardClose)
        {
            proc.resetBand (b);
            setParam (b, "used", 0.0f);
            if (selected == b && onSelect) onSelect (-1);
            cardBand = cardHot = -1;
        }
        else if (b != selected && onSelect) onSelect (b);  // the values: select the band
        repaint();
        return;
    }
    if (cardHit (e.position) == kCardPhones && e.mods.isLeftButtonDown() && ! e.mods.isAltDown())
    {
        const int b = shownCard();
        if (b != selected && onSelect) onSelect (b);
        listening = b;
        listenDx = nodePos (b).x - e.position.x;  // the node does not jump to the mouse
        listenY = e.position.y;
        listenDb = proc.soloDb.load();
        listenLevel = false;
        beginGesture (b);
        proc.soloBand.store (b);
        repaint();
        return;
    }
    const int h = hitNode (e.position);
    if (const int m = h < 0 ? hitRangeMark (e.position) : -1; m >= 0)
    {
        if (onSelect) onSelect (m);
        rangeDrag = m;
        dragDb = proc.readBand (m).dyn.range;
        dragY = e.position.y;
        beginGesture (m);
        return;
    }
    if (h >= 0 && (e.mods.isAltDown() || e.mods.isMiddleButtonDown()))
    {
        proc.resetBand (h);  // a removed band forgets its settings
        setParam (h, "used", 0.0f);
        if (selected == h && onSelect) onSelect (-1);
        return;
    }
    if (h >= 0)
    {
        if (onSelect) onSelect (h);
        dragging = h;
        dragDb = proc.readBand (h).gain;
        dragY = e.position.y;
        beginGesture (h);
    }
    else if (selected >= 0 && onSelect)
        onSelect (-1);  // a click on the empty display closes the band panel
}

void EqDisplay::mouseDrag (const juce::MouseEvent& e)
{
    if (listening >= 0)
    {
        setParam (listening, "freq", (float) juce::jlimit (kFmin, kFmax, fOf (e.position.x + listenDx)));
        // the level moves only after a clear vertical move, so that a sideways sweep leaves it alone
        constexpr float dead = 10.0f, perPixel = 0.12f;
        const float dy = listenY - e.position.y;
        listenLevel = listenLevel || std::abs (dy) > dead;
        if (listenLevel)
            proc.soloDb.store (juce::jlimit (-20.0f, 20.0f, listenDb + (dy > 0 ? juce::jmax (0.0f, dy - dead) : juce::jmin (0.0f, dy + dead)) * perPixel));
        repaint();
        return;
    }
    // dB by the mouse movement, not its position: the scale may change under the mouse
    const double step = (dragY - e.position.y) * 2.0 * dbRange / (kScaleBottom - kScaleTop);
    dragY = e.position.y;
    if (rangeDrag >= 0)
    {
        const double gain = proc.readBand (rangeDrag).gain;
        dragDb = juce::jlimit (juce::jmax (-30.0, -30.0 - gain), juce::jmin (30.0, 30.0 - gain), dragDb + step);
        setParam (rangeDrag, "range", (float) dragDb);
        return;
    }
    if (dragging < 0)
        return;
    const auto p = proc.readBand (dragging);
    setParam (dragging, "freq", (float) juce::jlimit (kFmin, kFmax, fOf (e.position.x)));
    if (hasGain (p.shape))
    {
        dragDb = juce::jlimit (-30.0, 30.0, dragDb + (isShelf (p.shape) ? 2.0 : 1.0) * step);  // a shelf node shows half its gain
        setParam (dragging, "gain", (float) dragDb);
    }
}

void EqDisplay::mouseUp (const juce::MouseEvent&)
{
    if (listening >= 0) { stopListening(); return; }
    if (dragging >= 0 || rangeDrag >= 0)
        endGesture();
    dragging = rangeDrag = -1;
}

void EqDisplay::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (listening >= 0 || cardHit (e.position) == kCardPhones) { proc.soloDb.store (0.0f); listenDb = 0.0f; return; }  // listening level back to 0 dB
    if (cardHit (e.position) == kCardBody)
    {
        const int b = shownCard();
        for (int i = 0; i < 3; ++i)
            if (cardLine (b, i).expanded (0.0f, 1.0f).contains (e.position) && (i != 1 || hasGain (proc.readBand (b).shape))) { startCardEdit (b, i); return; }
        return;
    }
    if (rangeButton().contains (e.position) || cardHit (e.position) >= 0) return;
    if (const int h = hitNode (e.position); h >= 0)
    {
        // double-click on a band: its gain back to 0 dB
        if (hasGain (proc.readBand (h).shape))
        {
            beginGesture (h);
            setParam (h, "gain", 0.0f);
            endGesture();
        }
        return;
    }
    for (int b = 0; b < KernqAudioProcessor::kBands; ++b)
        if (! proc.readBand (b).used)
        {
            const double f = juce::jlimit (kFmin, kFmax, fOf (e.position.x));
            // like a dedicated EQ: lowest region gives a low cut, highest a high cut, otherwise a bell
            const int shape = f < 30.0 ? 2 : f > 16000.0 ? 4 : 0;
            // a new band starts from the defaults, whatever an earlier band left there; one step for the host
            proc.setBandValues (b, { { "shape", (float) shape }, { "slope", 1.0f }, { "freq", (float) f },
                                     { "gain", shape == 0 ? (float) juce::jlimit (-dbTarget, dbTarget, dbOf (e.position.y)) : 0.0f },
                                     { "q", 1.0f }, { "on", 1.0f }, { "used", 1.0f } }, true);
            if (onSelect) onSelect (b);
            return;
        }
}

void EqDisplay::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const int h = hitNode (e.position) >= 0 ? hitNode (e.position) : selected;
    if (h < 0)
        return;
    const auto p = proc.readBand (h);
    if (e.mods.isAltDown() && hasRangeMark (h))  // Alt + wheel: the dynamic range
    {
        const double d = std::abs (w.deltaY) > std::abs (w.deltaX) ? w.deltaY : w.deltaX;
        setParam (h, "range", (float) juce::jlimit (juce::jmax (-30.0, -30.0 - p.gain), juce::jmin (30.0, 30.0 - p.gain), p.dyn.range + d * 12.0));
        return;
    }
    setParam (h, "q", (float) juce::jlimit (0.025, 40.0, p.q * std::pow (2.0, w.deltaY * 1.5)));
}

void EqDisplay::mouseMove (const juce::MouseEvent& e)
{
    const int part = cardHit (e.position);  // the card stays while the mouse is on it
    const int h = part >= 0 ? -1 : hitNode (e.position);
    const int m = part >= 0 || h >= 0 ? -1 : hitRangeMark (e.position);
    if (m != hoverMark)
    {
        hoverMark = m;
        setMouseCursor (m >= 0 ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor);
    }
    if (part != cardHot)
    {
        cardHot = part;
        if (m < 0) setMouseCursor (part >= 0 && part != kCardBody ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
    // between the node and its card (the gap) the card stays too
    const bool bridge = part < 0 && h < 0 && cardBand >= 0 && proc.readBand (cardBand).used
                        && cardRect (cardBand).getUnion (juce::Rectangle<float> (14.0f, 14.0f).withCentre (nodePos (cardBand))).contains (e.position);
    if (part < 0 && ! bridge && h != cardBand) { cardBand = h; repaint(); }
    const int hv = part >= 0 || bridge ? shownCard() : h;  // the node of the card stays lit
    if (hv != hover) { hover = hv; repaint(); }
}

static double perFrame (double share, double frames) { return 1.0 - std::pow (1.0 - share, frames); }  // share: at 60 frames a second

void EqDisplay::buildColumns (int n, double fs)
{
    columnsFs = fs;
    columns.resize ((size_t) n);
    const double binHz = fs / kN;
    for (int k = 0; k < n; ++k)
    {
        auto& c = columns[(size_t) k];
        const double f = fOf ((float) (2 * k));
        const double lo = fOf ((float) (2 * k - 1)) / binHz, hi = fOf ((float) (2 * k + 1)) / binHz, x = f / binHz;
        c.shown = f >= 5.0 && hi < kN / 2 - 3;
        c.wide = hi - lo >= 2.0;
        c.i = c.wide ? juce::roundToInt (x) : juce::jmax (1, (int) x);
        c.x = x - c.i;
        c.lo = (int) std::ceil (lo); c.hi = (int) hi;
        c.tilt = 4.5 * std::log2 (f / 1000.0);
    }
}

void EqDisplay::updateSpectrum (double seconds)
{
    const int nc = getWidth() / 2 + 1;
    const double fs = proc.sampleRateForUi();
    if (std::abs (winFs - fs) > 0.5) buildWindow (fs);
    if ((int) columns.size() != nc || std::abs (columnsFs - fs) > 0.5) buildColumns (nc, fs);
    const int L = (int) win.size();
    frames = seconds > 0.0 ? 60.0 * seconds : 1.0;
    const float up = (float) perFrame (0.45, frames), down = (float) perFrame (0.07, frames);
    for (int which = 0; which < 3; ++which)
    {
        auto& c = cols[(size_t) which];
        if (which == 2 && ! proc.scShown.load (std::memory_order_relaxed)) { c.clear(); reader[2] = {}; continue; }
        if ((int) c.size() != nc) c.assign ((size_t) nc, -140.0f);
        auto& s = spec[(size_t) which];  // level per bin, dB
        if (reader[which].advance (proc.analyzerWritten (which), fs, seconds))
        {
            // the latest ~70 ms, 4-term window, zero-padded: a steady tone shows its peak level as a round peak of the
            // same width in Hz at every frequency
            proc.readAnalyzer (which, buf.data(), L, reader[which].end);
            for (int i = 0; i < L; ++i) buf[(size_t) i] *= win[(size_t) i];
            std::fill (buf.begin() + L, buf.end(), 0.0f);
            fft.performFrequencyOnlyForwardTransform (buf.data());
            for (int i = 0; i < kN / 2; ++i)
                s[(size_t) i] = 20.0f * std::log10 (buf[(size_t) i] * (float) winNorm + 1e-7f);
        }
        // each column: below about two bins apart, a smooth curve through the bins at its frequency; wider, the
        // highest bin it covers (a narrow peak is never lost); 4.5 dB/oct tilt; then ballistics - quick rise, slow fall
        for (int k = 0; k < nc; ++k)
        {
            const auto& w = columns[(size_t) k];
            double db = -140.0;
            if (w.shown)
            {
                const size_t i = (size_t) w.i;
                if (! w.wide)
                {
                    const double t = w.x, p0 = s[i - 1], p1 = s[i], p2 = s[i + 1], p3 = s[i + 2];
                    db = p1 + 0.5 * t * (p2 - p0 + t * (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3 + t * (3.0 * (p1 - p2) + p3 - p0)));
                }
                else
                {
                    db = s[i];
                    for (int j = w.lo; j <= w.hi; ++j)
                        db = std::max (db, (double) s[(size_t) j]);
                }
            }
            const float d = (float) (db + w.tilt);
            float& v = c[(size_t) k];
            v += (d - v) * (d > v ? up : down);
        }
    }
}

const std::vector<double>& EqDisplay::curve (int band, int which, const deq::BandSettings& s, double fs)
{
    auto& c = curves[(size_t) band][(size_t) which];
    const auto& o = c.s;
    if (c.valid && c.db.size() == curveFreq.size() && juce::exactlyEqual (c.fs, fs) && o.shape == s.shape && o.slope == s.slope
        && juce::exactlyEqual (o.freq, s.freq) && juce::exactlyEqual (o.gain, s.gain) && juce::exactlyEqual (o.q, s.q)
        && o.bpLegacy == s.bpLegacy && o.steepLegacy == s.steepLegacy && o.edgeLegacy == s.edgeLegacy && o.lcLegacy == s.lcLegacy)
        return c.db;
    const auto d = deq::design (s, fs);
    c.db.resize (curveFreq.size());
    for (size_t k = 0; k < curveFreq.size(); ++k)
    {
        double re = 1, im = 0;
        if (d.supported) deq::response (d, curveFreq[k], fs, re, im);
        c.db[k] = 20.0 * std::log10 (std::max (std::hypot (re, im), 1e-6));
    }
    c.s = s; c.fs = fs; c.valid = true;
    return c.db;
}

void EqDisplay::buildWindow (double fs)
{
    // 4-term (Blackman-Harris) window about 70 ms long: matches the reference's peak width, ~37 Hz at -3 dB
    winFs = fs;
    const int L = juce::jlimit (256, kN, juce::roundToInt (0.07 * fs));
    win.assign ((size_t) L, 0.0f);
    double sum = 0;
    for (int i = 0; i < L; ++i)
    {
        const double ph = juce::MathConstants<double>::twoPi * i / L;
        win[(size_t) i] = (float) (0.35875 - 0.48829 * std::cos (ph) + 0.14128 * std::cos (2 * ph) - 0.01168 * std::cos (3 * ph));
        sum += win[(size_t) i];
    }
    winNorm = 2.0 / sum;  // a sine of peak amplitude A reads A in its top bin
}

void EqDisplay::frame (double seconds)
{
    fitRange (60.0 * seconds);
    updateSpectrum (seconds);
    // the dynamic gain over the same stretch of sound as the output's spectrum: the curves move evenly and together with it
    for (int b = 0; b < KernqAudioProcessor::kBands; ++b)
        dynShown[(size_t) b] = proc.dynGainDb (b, reader[1].end, (int) win.size());
    repaint();
}

// While a band is listened to: the part of the spectrum that is not heard goes dark, the heard one glows in the band's
// colour. Over the nodes: the headphones, and while they are held the frequency and the listening level.
void EqDisplay::paintListening (juce::Graphics& g, bool overNodes)
{
    const float W = (float) getWidth(), H = (float) getHeight();
    if (! overNodes)
    {
        if (listening < 0) return;
        const double fs = proc.sampleRateForUi();
        const auto p = proc.readBand (listening);
        const auto d = deq::soloDesign (p.shape, p.slope, p.freq, 0.0, p.q, fs);
        const auto col = bandColour (listening);
        for (int x = 0; x < (int) W; x += 2)
        {
            const double f = fOf ((float) x + 1.0f);
            double a = 0.0;
            if (f < 0.5 * fs)
            {
                double re = 1, im = 0, r2 = 1, i2 = 0;
                deq::response (d.main, f, fs, re, im);
                if (d.edge.n > 0) deq::response (d.edge, f, fs, r2, i2);
                a = std::min (1.0, std::hypot (re, im) * std::hypot (r2, i2));
            }
            const auto r = juce::Rectangle<float> ((float) x, 0.0f, 2.0f, H);
            g.setColour (kBg.withAlpha ((float) (0.78 * (1.0 - a))));
            g.fillRect (r);
            g.setColour (col.withAlpha ((float) (0.13 * a)));
            g.fillRect (r);
        }
        return;
    }
    paintCard (g);
}

juce::Path shapeIcon (int s, juce::Rectangle<float> a)
{
    juce::Path sh;
    const float x0 = a.getX(), x1 = a.getRight(), y0 = a.getY(), y1 = a.getBottom(), xm = a.getCentreX(), ym = a.getCentreY();
    const float w = a.getWidth();
    switch (s)
    {
        case 0:  // bell
            sh.startNewSubPath (x0, y1);
            sh.cubicTo (xm - 0.22f * w, y1, xm - 0.14f * w, y0, xm, y0);
            sh.cubicTo (xm + 0.14f * w, y0, xm + 0.22f * w, y1, x1, y1);
            break;
        case 1:  // low shelf
            sh.startNewSubPath (x0, y0); sh.lineTo (xm - 0.22f * w, y0);
            sh.cubicTo (xm, y0, xm, y1, xm + 0.22f * w, y1); sh.lineTo (x1, y1);
            break;
        case 2:  // low cut
            sh.startNewSubPath (x0 + 0.12f * w, y1);
            sh.cubicTo (xm - 0.12f * w, y0 + 0.1f * a.getHeight(), xm - 0.05f * w, y0, xm + 0.15f * w, y0); sh.lineTo (x1, y0);
            break;
        case 3:  // high shelf
            sh.startNewSubPath (x0, y1); sh.lineTo (xm - 0.22f * w, y1);
            sh.cubicTo (xm, y1, xm, y0, xm + 0.22f * w, y0); sh.lineTo (x1, y0);
            break;
        case 4:  // high cut
            sh.startNewSubPath (x0, y0); sh.lineTo (xm - 0.15f * w, y0);
            sh.cubicTo (xm + 0.05f * w, y0, xm + 0.12f * w, y0 + 0.1f * a.getHeight(), x1 - 0.12f * w, y1);
            break;
        case 5:  // notch
            sh.startNewSubPath (x0, y0); sh.lineTo (xm - 0.2f * w, y0);
            sh.cubicTo (xm - 0.06f * w, y0, xm - 0.04f * w, y1, xm, y1);
            sh.cubicTo (xm + 0.04f * w, y1, xm + 0.06f * w, y0, xm + 0.2f * w, y0); sh.lineTo (x1, y0);
            break;
        case 6:  // band pass
            sh.startNewSubPath (x0 + 0.08f * w, y1);
            sh.cubicTo (xm - 0.18f * w, y0, xm + 0.18f * w, y0, x1 - 0.08f * w, y1);
            break;
        default: // tilt shelf: low down, high up, turning around the middle
            sh.startNewSubPath (x0, y1 - 0.15f * a.getHeight());
            sh.lineTo (xm - 0.25f * w, y1 - 0.15f * a.getHeight());
            sh.cubicTo (xm, y1 - 0.15f * a.getHeight(), xm, y0 + 0.15f * a.getHeight(), xm + 0.25f * w, y0 + 0.15f * a.getHeight());
            sh.lineTo (x1, y0 + 0.15f * a.getHeight());
            break;
    }
    juce::ignoreUnused (ym);
    return sh;
}

ShapeStrip::ShapeStrip()
{
    setWantsKeyboardFocus (true);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}
ShapeStrip::~ShapeStrip() = default;

juce::Rectangle<float> ShapeStrip::cell (int i) const
{
    return { (float) (kPad + i * kCell), (float) kPad, (float) kCell, (float) kRowH };
}
int ShapeStrip::cellAt (juce::Point<float> pt) const
{
    for (int i = 0; i < KernqAudioProcessor::shapeNames().size(); ++i)
        if (cell (i).contains (pt)) return i;
    return -1;
}

void ShapeStrip::open (int b, int cur, juce::Colour col, juce::Rectangle<int> anchor, bool below)
{
    band = b; current = cur; colour = col; hot = -1;
    const int n = KernqAudioProcessor::shapeNames().size();
    const int w = 2 * kPad + n * kCell, h = 2 * kPad + kRowH + kNameH, gap = 4;
    auto* parent = getParentComponent();
    const int pw = parent != nullptr ? parent->getWidth() : w, ph = parent != nullptr ? parent->getHeight() : h;
    int y = below ? anchor.getBottom() + gap : anchor.getY() - gap - h;
    if (y < 2 || y + h > ph - 2) y = below ? anchor.getY() - gap - h : anchor.getBottom() + gap;  // no room: the other side
    setBounds (juce::jlimit (4, juce::jmax (4, pw - w - 4), anchor.getX()), juce::jlimit (2, juce::jmax (2, ph - h - 2), y), w, h);
    if (parent != nullptr)
    {
        if (catcher.getParentComponent() != parent) parent->addChildComponent (catcher);
        catcher.setBounds (parent->getLocalBounds());
        catcher.setVisible (true);
        catcher.toFront (false);
    }
    setVisible (true);
    toFront (false);
    repaint();
}

void ShapeStrip::close()
{
    catcher.setVisible (false);
    if (! isVisible()) return;
    setVisible (false);
    band = -1;
    if (onClose) onClose();
}

void ShapeStrip::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillRoundedRectangle (r.reduced (0.5f).translated (0.0f, 1.5f), 6.0f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xf62c2c30), 0.0f, 0.0f, juce::Colour (0xf61f1f22), 0.0f, r.getBottom(), false));
    g.fillRoundedRectangle (r.reduced (0.5f), 6.0f);
    g.setColour (juce::Colours::white.withAlpha (0.12f));
    g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.0f);
    const auto names = KernqAudioProcessor::shapeNames();
    for (int i = 0; i < names.size(); ++i)
    {
        const auto c = cell (i).reduced (2.0f);
        const bool cur = i == current, ht = i == hot;
        if (cur)
        {
            g.setColour (colour.withAlpha (ht ? 0.95f : 0.8f));
            g.fillRoundedRectangle (c, 4.0f);
        }
        else if (ht)
        {
            g.setColour (juce::Colours::white.withAlpha (0.09f));
            g.fillRoundedRectangle (c, 4.0f);
        }
        g.setColour (cur ? juce::Colour (0xff111113) : ht ? colour : kText.withAlpha (0.75f));
        g.strokePath (shapeIcon (i, c.reduced (5.0f, 6.0f)), juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    g.setColour (juce::Colours::white.withAlpha (0.07f));
    g.drawHorizontalLine (kPad + kRowH + 1, (float) kPad + 2.0f, r.getRight() - (float) kPad - 2.0f);
    g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
    g.setColour (hot >= 0 ? kText : kTextDim);
    g.drawText (names[hot >= 0 ? hot : current], juce::Rectangle<float> (0.0f, (float) (kPad + kRowH + 1), r.getWidth(), (float) kNameH),
                juce::Justification::centred);
}

void ShapeStrip::mouseMove (const juce::MouseEvent& e)
{
    const int h = cellAt (e.position);
    if (h != hot) { hot = h; repaint(); }
}
void ShapeStrip::mouseExit (const juce::MouseEvent&) { if (hot >= 0) { hot = -1; repaint(); } }
void ShapeStrip::mouseDown (const juce::MouseEvent& e)
{
    const int i = cellAt (e.position);
    if (i < 0) return;
    const int b = band;
    if (onPick) onPick (b, i);
    close();
}
bool ShapeStrip::keyPressed (const juce::KeyPress& k)
{
    const int n = KernqAudioProcessor::shapeNames().size();
    if (k == juce::KeyPress::escapeKey) { close(); return true; }
    if (k == juce::KeyPress::leftKey || k == juce::KeyPress::rightKey)
    {
        hot = juce::jlimit (0, n - 1, (hot >= 0 ? hot : current) + (k == juce::KeyPress::leftKey ? -1 : 1));
        repaint();
        return true;
    }
    if (k == juce::KeyPress::returnKey && hot >= 0)
    {
        const int b = band, i = hot;
        if (onPick) onPick (b, i);
        close();
        return true;
    }
    return false;
}

void ShapeBox::paintOverChildren (juce::Graphics& g)
{
    const int s = getSelectedId() - 1;
    if (s < 0) return;
    const auto a = juce::Rectangle<float> (7.0f, 0.0f, 18.0f, (float) getHeight()).reduced (0.0f, 7.0f);
    g.setColour (isEnabled() ? kText.withAlpha (0.85f) : kTextDim);
    g.strokePath (shapeIcon (s, a), juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void KernqLook::positionComboBoxText (juce::ComboBox& c, juce::Label& l)
{
    const int left = dynamic_cast<ShapeBox*> (&c) != nullptr ? 28 : 6;  // room for the shape's picture
    l.setBounds (left, 1, c.getWidth() - left - 24, c.getHeight() - 2);
    l.setFont (getComboBoxFont (c));
}

void EqDisplay::paintCard (juce::Graphics& g)
{
    const int b = shownCard();
    if (b < 0 || dragging >= 0 || ! proc.readBand (b).used) return;
    const auto p = proc.readBand (b);
    const auto col = bandColour (b);
    const auto r = cardRect (b);
    const bool held = listening == b;
    // body
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillRoundedRectangle (r.translated (0.0f, 2.0f).expanded (1.0f), 4.5f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xf02a2a2e), r.getX(), r.getY(), juce::Colour (0xf01e1e21), r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle (r, 3.5f);
    g.setColour (juce::Colours::white.withAlpha (0.10f));
    g.drawRoundedRectangle (r.reduced (0.5f), 3.5f, 1.0f);
    // the right column is set apart by a thin line
    const float xr = cardPart (b, kCardClose).getX();
    g.setColour (juce::Colours::white.withAlpha (0.08f));
    g.drawVerticalLine ((int) xr, r.getY() + 5.0f, r.getBottom() - 5.0f);
    auto hot = [this] (int part) { return cardHot == part; };
    auto glow = [&] (int part)
    {
        if (! hot (part)) return;
        g.setColour (juce::Colours::white.withAlpha (0.07f));
        g.fillRoundedRectangle (cardPart (b, part).reduced (2.0f), 2.5f);
    };
    // on / off
    {
        glow (kCardPower);
        const auto c = cardPart (b, kCardPower).getCentre();
        const auto ink = p.enabled ? col : kTextDim;
        const float rr = hot (kCardPower) ? 4.4f : 4.0f;
        if (p.enabled)
        {
            g.setColour (ink.withAlpha (0.22f));
            g.fillEllipse (c.x - rr - 2.0f, c.y - rr - 2.0f, 2.0f * rr + 4.0f, 2.0f * rr + 4.0f);
            g.setColour (ink);
            g.fillEllipse (c.x - rr, c.y - rr, 2.0f * rr, 2.0f * rr);
        }
        else
        {
            g.setColour (ink.withAlpha (hot (kCardPower) ? 1.0f : 0.8f));
            g.drawEllipse (c.x - rr, c.y - rr, 2.0f * rr, 2.0f * rr, 1.4f);
        }
    }
    // shape: a small picture of the band's curve
    {
        glow (kCardShape);
        const auto sh = shapeIcon (KernqAudioProcessor::choiceOf (p.shape), cardPart (b, kCardShape).reduced (5.0f, 7.0f));
        g.setColour (kText.withAlpha (hot (kCardShape) ? 1.0f : 0.7f));
        g.strokePath (sh, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    // values
    {
        auto fmtF = [] (double f) { return f >= 1000.0 ? juce::String (f / 1000.0, f >= 10000.0 ? 2 : 3) + " kHz" : juce::String (f, 2) + " Hz"; };
        const double gdb = p.gain + (p.dyn.enabled ? (double) dynShown[(size_t) b] : 0.0);
        juce::String lines[3] = { fmtF (p.freq), hasGain (p.shape) ? (gdb > 0.0049 ? "+" : "") + juce::String (gdb, 2) + " dB" : juce::String ("-"),
                                  "Q: " + juce::String (p.q, p.q >= 10.0 ? 2 : 3) };
        if (held)
        {
            const float lv = proc.soloDb.load();
            lines[1] = "Listen " + juce::String (lv > 0.04f ? "+" : "") + juce::String (lv, 1) + " dB";
        }
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        for (int i = 0; i < 3; ++i)
        {
            if (cardEdit != nullptr && editBand == b && editLine == i) continue;  // the text field is on this line
            g.setColour (i == 1 && held ? col : kText.withAlpha (i == 0 ? 0.95f : 0.85f));
            g.drawText (lines[i], cardLine (b, i), juce::Justification::centredRight);
        }
    }
    // headphones
    {
        const auto a = cardPart (b, kCardPhones);
        const auto c = a.getCentre();
        if (held)
        {
            g.setColour (col);
            g.fillRoundedRectangle (a.reduced (1.0f), 3.0f);
        }
        else glow (kCardPhones);
        const auto ink = held ? juce::Colour (0xff0c0c0d) : hot (kCardPhones) ? col : kText.withAlpha (0.8f);
        juce::Path spk;
        spk.startNewSubPath (c.x - 6.0f, c.y - 2.2f);
        spk.lineTo (c.x - 3.4f, c.y - 2.2f); spk.lineTo (c.x + 0.6f, c.y - 5.6f);
        spk.lineTo (c.x + 0.6f, c.y + 5.6f); spk.lineTo (c.x - 3.4f, c.y + 2.2f);
        spk.lineTo (c.x - 6.0f, c.y + 2.2f); spk.closeSubPath();
        g.setColour (ink);
        g.fillPath (spk);
        juce::Path wave;
        wave.addCentredArc (c.x + 1.2f, c.y, 4.6f, 4.6f, 0.0f, juce::degreesToRadians (50.0f), juce::degreesToRadians (130.0f), true);
        g.strokePath (wave, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    // delete and the band menu
    {
        glow (kCardClose);
        const auto c = cardPart (b, kCardClose).getCentre();
        g.setColour (hot (kCardClose) ? kText : kTextDim);
        g.drawLine (c.x - 4.0f, c.y - 4.0f, c.x + 4.0f, c.y + 4.0f, 1.5f);
        g.drawLine (c.x - 4.0f, c.y + 4.0f, c.x + 4.0f, c.y - 4.0f, 1.5f);
        glow (kCardMenu);
        const auto m = cardPart (b, kCardMenu).getCentre();
        juce::Path tri;
        tri.addTriangle (m.x - 4.0f, m.y - 2.0f, m.x + 4.0f, m.y - 2.0f, m.x, m.y + 3.0f);
        g.setColour (hot (kCardMenu) ? kText : kTextDim);
        g.fillPath (tri);
    }
}

void EqDisplay::paint (juce::Graphics& g)
{
    const float W = (float) getWidth(), H = (float) getHeight();
    g.setGradientFill (juce::ColourGradient (kBgTop, 0.0f, 0.0f, kBg, 0.0f, H, false));
    g.fillAll();
    // grid
    g.setFont (juce::FontOptions (11.0f));
    for (double dec = 10.0; dec < kFmax; dec *= 10.0)
        for (int m = 1; m < 10; ++m)
        {
            const double f = dec * m;
            if (f < kFmin || f > kFmax) continue;
            const float x = xOf (f);
            g.setColour (m == 1 ? kGridStrong : kGrid);
            g.drawVerticalLine ((int) std::round (x), 0.0f, H);
            if (m == 1 || m == 2 || m == 5)
            {
                g.setColour (kTextDim);
                g.drawText (f >= 1000.0 ? juce::String ((int) (f / 1000.0)) + "k" : juce::String ((int) f), (int) x + 3, (int) H - 16, 40, 14,
                            juce::Justification::left);
            }
        }
    const int dbStep = dbTarget <= 3.0 ? 1 : dbTarget <= 6.0 ? 2 : dbTarget <= 12.0 ? 3 : 10;
    for (int d = -30; d <= 30; ++d)
    {
        if (d % dbStep != 0 || std::abs (d) > dbTarget + 1e-9) continue;
        const float y = yOf (d);
        if (y < 0.0f || y > H) continue;
        g.setColour (d == 0 ? kGridStrong.brighter (0.2f) : kGrid);
        g.drawHorizontalLine ((int) std::round (y), 0.0f, W);
        if (y < rangeButton().getBottom() + 7.0f) continue;  // the button names the top of the scale
        g.setColour (kTextDim);
        g.drawText ((d > 0 ? "+" : "") + juce::String (d), (int) W - 38, (int) y - 7, 30, 14, juce::Justification::right);
    }

    const double fs = proc.sampleRateForUi();
    // analyzer: input as a faint line, output as a filled glow, side chain (when a band hears it) as an amber line,
    // the level scale is set below (yOf)
    for (int which = 0; which < 3; ++which)
    {
        const auto& c = cols[(size_t) which];
        if (c.empty()) continue;
        // kSpecTopDb .. kSpecBottomDb over the height (the reference proportions); the column points are joined by quadratic arcs through their midpoints
        juce::Path sp;
        auto yOf = [H] (float db) { return juce::jlimit (0.0f, H + 1.0f, juce::jmap (db, kSpecBottomDb, kSpecTopDb, H, 0.0f)); };
        sp.startNewSubPath (0.0f, H);
        sp.lineTo (0.0f, yOf (c[0]));
        // straight between column points: the low end is already smooth (computed per column), and a curve through
        // the points would overshoot on narrow peaks
        for (size_t k = 1; k < c.size(); ++k)
            sp.lineTo ((float) (2 * k), yOf (c[k]));
        sp.lineTo (W, H);
        sp.closeSubPath();
        if (which == 2)
        {
            g.setColour (juce::Colour (0xffe8a64a).withAlpha (0.55f));
            g.strokePath (sp, juce::PathStrokeType (1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        else if (which == 1)
        {
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff9a9ca4).withAlpha (0.42f), 0.0f, H * 0.25f,
                                                     juce::Colour (0xff3a3b40).withAlpha (0.10f), 0.0f, H, false));
            g.fillPath (sp);
            g.setColour (juce::Colour (0xffc8cad0).withAlpha (0.40f));
            g.strokePath (sp, juce::PathStrokeType (1.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        else
        {
            g.setColour (juce::Colour (0xff9aa8b8).withAlpha (0.22f));
            g.strokePath (sp, juce::PathStrokeType (1.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }

    // curves: each band (thin, coloured) and the sum (bright); they run on to the bottom edge of the graph (a notch goes to
    // -inf, so it meets the edge instead of ending in the air); the band panel, when open, lies over them
    g.saveState();
    const int npts = (int) W / 2 + 1;
    if ((int) curveFreq.size() != npts)
    {
        curveFreq.resize ((size_t) npts);
        for (int k = 0; k < npts; ++k) curveFreq[(size_t) k] = fOf ((float) (2 * k));
    }
    auto& sum = curveSum;
    sum.assign ((size_t) npts, 0.0);
    for (int b = 0; b < KernqAudioProcessor::kBands; ++b)
    {
        const auto p = proc.readBand (b);
        if (! p.used) continue;
        deq::BandSettings s { p.shape, p.slope, juce::jlimit (1.0, p.edgeLegacy ? 0.4999 * fs : 30000.0, p.freq),
                              juce::jlimit (-30.0, 30.0, p.gain + (p.dyn.enabled ? (double) dynShown[(size_t) b] : 0.0)), p.q };
        s.bpLegacy = p.bpLegacy; s.steepLegacy = p.steepLegacy; s.edgeLegacy = p.edgeLegacy; s.lcLegacy = p.lcLegacy;
        // the curves show the band's analog shape, as the reference does: the same design at eight times the rate, whose
        // Nyquist lies far past the right edge (measured on its screen, high cut 12 dB/oct at 10 kHz: within 0.1 dB up to
        // 29.5 kHz, where the filter at the real rate levels off near Nyquist)
        const double fsD = 8.0 * fs;
        const auto& dbNow = curve (b, 0, s, fsD);
        juce::Path bpth;
        for (int k = 0; k < npts; ++k)
        {
            const double db = dbNow[(size_t) k];
            if (p.enabled) sum[(size_t) k] += db;
            const float y = juce::jlimit (-2.0f, H + 2.0f, yOf (db));
            if (k == 0) bpth.startNewSubPath (0.0f, y); else bpth.lineTo ((float) (2 * k), y);
        }
        const bool sel = b == selected;
        if (p.dyn.enabled && hasGain (p.shape) && p.enabled)
        {
            // dynamics: the region the band can move through (static gain .. static + range), filled, and the
            // static curve dashed; the solid curve above is where the band is right now
            auto curveAt = [&] (double gainDb, juce::Path& path, bool reverse)
            {
                deq::BandSettings s2 = s;
                s2.gain = gainDb;
                const auto& db2 = curve (b, reverse ? 2 : 1, s2, fsD);
                for (int kk = 0; kk < npts; ++kk)
                {
                    const int k = reverse ? npts - 1 - kk : kk;
                    const double db = db2[(size_t) k];
                    const float y = juce::jlimit (-2.0f, H + 2.0f, yOf (db));
                    if (kk == 0 && ! reverse) path.startNewSubPath ((float) (2 * k), y); else path.lineTo ((float) (2 * k), y);
                }
            };
            juce::Path region, stat;
            curveAt (p.gain, region, false);
            curveAt (juce::jlimit (-30.0, 30.0, p.gain + p.dyn.range), region, true);
            region.closeSubPath();
            g.setColour (bandColour (b).withAlpha (sel ? 0.34f : 0.26f));
            g.fillPath (region);
            g.setColour (bandColour (b).withAlpha (0.45f));
            g.strokePath (region, juce::PathStrokeType (1.0f, juce::PathStrokeType::curved));
        }
        if ((sel || b == hover) && p.enabled && ! p.dyn.enabled)
        {
            // the selected or hovered band: the area between its curve and 0 dB in its colour, faintly
            juce::Path area (bpth);
            area.lineTo (W, yOf (0.0)); area.lineTo (0.0f, yOf (0.0)); area.closeSubPath();
            g.setColour (bandColour (b).withAlpha (sel ? 0.10f : 0.06f));
            g.fillPath (area);
        }
        g.setColour (bandColour (b).withAlpha (p.enabled ? (sel || b == hover ? 0.9f : 0.5f) : 0.2f));
        g.strokePath (bpth, juce::PathStrokeType (sel ? 1.4f : 1.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        if (! hasGain (p.shape) && p.enabled)
        {
            // cuts, notch and band pass: the node sits on 0 dB; a thin line joins it to the curve at its frequency
            const auto c = nodePos (b);
            const auto d = deq::design (s, fsD);
            double re = 1, im = 0;
            if (d.supported) deq::response (d, p.freq, fsD, re, im);
            const float yc = juce::jlimit (-2.0f, H + 2.0f, yOf (20.0 * std::log10 (std::max (std::hypot (re, im), 1e-6))));
            g.setColour (bandColour (b).withAlpha (0.7f));
            g.drawLine (c.x, c.y, c.x, yc, 1.0f);
        }
    }
    {
        juce::Path tot, fill;
        for (int k = 0; k < npts; ++k)
        {
            const float y = juce::jlimit (-2.0f, H + 2.0f, yOf (sum[(size_t) k]));
            if (k == 0) { tot.startNewSubPath (0.0f, y); fill.startNewSubPath (0.0f, yOf (0)); fill.lineTo (0.0f, y); }
            else { tot.lineTo ((float) (2 * k), y); fill.lineTo ((float) (2 * k), y); }
        }
        fill.lineTo (W, yOf (0));
        fill.closeSubPath();
        g.setColour (kSum.withAlpha (0.17f));
        g.fillPath (fill);
        g.setColour (kSum);
        g.strokePath (tot, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    g.restoreState();
    paintListening (g, false);
    // the end of each dynamic range: two small arrows, can be dragged up and down
    for (int b = 0; b < KernqAudioProcessor::kBands; ++b)
    {
        if (! hasRangeMark (b)) continue;
        const auto c = rangeMarkPos (b);
        const bool hot = b == hoverMark || b == rangeDrag;
        juce::Path arrows;
        arrows.addTriangle (c.x - 5.0f, c.y - 3.0f, c.x + 5.0f, c.y - 3.0f, c.x, c.y - 9.0f);
        arrows.addTriangle (c.x - 5.0f, c.y + 3.0f, c.x + 5.0f, c.y + 3.0f, c.x, c.y + 9.0f);
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.strokePath (arrows, juce::PathStrokeType (2.5f, juce::PathStrokeType::curved));
        g.setColour (hot ? kCurve : bandColour (b).brighter (0.35f).withAlpha (b == selected ? 0.95f : 0.6f));
        g.fillPath (arrows);
        if (b == rangeDrag)
        {
            const auto t = juce::String (proc.readBand (b).dyn.range, 1) + " dB";
            const bool right = c.x < W - 120.0f;
            g.setFont (juce::FontOptions (12.5f, juce::Font::bold));
            g.setColour (kCurve);
            g.drawText (t, juce::Rectangle<float> (right ? c.x + 14.0f : c.x - 84.0f, c.y - 8.0f, 70.0f, 16.0f), right ? juce::Justification::centredLeft : juce::Justification::centredRight);
        }
    }
    // nodes
    for (int b = 0; b < KernqAudioProcessor::kBands; ++b)
    {
        const auto p = proc.readBand (b);
        if (! p.used) continue;
        const auto c = nodePos (b);
        const auto col = bandColour (b);
        // a small round node: the colour in the middle, lighter towards the rim, a thin dark ring
        const float r = (b == selected || b == hover) ? 7.5f : 6.5f;
        const auto fillC = p.enabled ? col : col.withSaturation (0.0f).withAlpha (0.6f);
        if (b == selected || b == hover)
        {
            g.setColour (fillC.withAlpha (0.25f));
            g.fillEllipse (c.x - r - 4.0f, c.y - r - 4.0f, 2 * r + 8.0f, 2 * r + 8.0f);
        }
        g.setColour (juce::Colour (0xff1a191a));
        g.fillEllipse (c.x - r - 1.2f, c.y - r - 1.2f, 2 * r + 2.4f, 2 * r + 2.4f);
        g.setGradientFill (juce::ColourGradient (fillC, c.x, c.y, fillC.interpolatedWith (juce::Colours::white, 0.45f), c.x + r, c.y, true));
        g.fillEllipse (c.x - r, c.y - r, 2 * r, 2 * r);
        if (b == selected)
        {
            g.setColour (kCurve.withAlpha (0.9f));
            g.drawEllipse (c.x - r - 2.5f, c.y - r - 2.5f, 2 * r + 5.0f, 2 * r + 5.0f, 1.4f);
        }
    }
    paintListening (g, true);
    {
        const auto r = rangeButton();  // the dB scale: click to choose
        g.setColour (juce::Colour (0xff262629));
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (juce::Colour (0xff3a3a3e));
        g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);
        g.setColour (kCurve.withAlpha (0.85f));
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText (juce::String ((int) dbTarget) + " dB", r, juce::Justification::centred);
    }
    // name, top left, in the selected band's colour
    {
        const auto acc = selected >= 0 ? bandColour (selected) : kAccent;
        juce::AttributedString t;
        const juce::Font f (juce::FontOptions (17.0f, juce::Font::bold));
        t.append ("KERN", f, kText.withAlpha (0.9f));
        t.append ("-Q", f, acc);
        t.draw (g, juce::Rectangle<float> (16.0f, 10.0f, 200.0f, 22.0f));
    }
}

// slider value box whose editor keeps the same font and centring while typing (no jump to the corner)
namespace
{
class ValueLabel final : public juce::Label
{
public:
    juce::TextEditor* createEditorComponent() override
    {
        auto* ed = juce::Label::createEditorComponent();
        ed->setJustification (juce::Justification::centred);
        ed->setIndents (0, 0);
        ed->setBorder (juce::BorderSize<int> (0));
        ed->setFont (getFont());
        ed->applyFontToAllText (getFont());
        ed->setInputFilter (new NumberFilter(), true);  // digits only; a comma is read as a point
        return ed;
    }
    void resized() override
    {
        juce::Label::resized();
        if (auto* ed = getCurrentTextEditor())
        {
            // vertical centring: the editor's own text sits at its top, so pad it down to the label's middle
            const int top = juce::jmax (0, (getHeight() - (int) std::ceil (getFont().getHeight())) / 2);
            ed->setIndents (0, top);
        }
    }
};
}  // namespace

juce::Label* KernqLook::createSliderTextBox (juce::Slider& s)
{
    auto* base = LookAndFeel_V4::createSliderTextBox (s);
    auto* l = new ValueLabel();
    l->setFont (base->getFont());
    l->setJustificationType (juce::Justification::centred);
    l->setKeyboardType (juce::TextInputTarget::decimalKeyboard);
    base->copyAllExplicitColoursTo (*l);
    l->setBorderSize (base->getBorderSize());
    delete base;
    return l;
}

// ---------------------------------------------------------------- gain knob with the range ring
bool GainKnob::onRing (juce::Point<float> p) const
{
    if (! dynOn || ! dynOn()) return false;
    const auto b = getLookAndFeel().getSliderLayout (const_cast<GainKnob&> (*this)).sliderBounds.toFloat().reduced (3.0f + kRingInset);
    const float rad = juce::jmin (b.getWidth(), b.getHeight()) / 2.0f;
    const float d = p.getDistanceFrom (b.getCentre());
    return d > rad - 9.0f && d < rad + kRingInset + 2.0f;
}

void GainKnob::paint (juce::Graphics& g)
{
    juce::Slider::paint (g);
    if (! dynOn || ! dynOn() || ! range) return;
    // the dynamic range: an arc just outside the value arc, from the gain to gain + range
    const auto b = getLookAndFeel().getSliderLayout (*this).sliderBounds.toFloat().reduced (3.0f + kRingInset);
    const float rad = juce::jmin (b.getWidth(), b.getHeight()) / 2.0f, cx = b.getCentreX(), cy = b.getCentreY();
    const auto rp = getRotaryParameters();
    auto angOf = [&] (double v) { return rp.startAngleRadians + (float) valueToProportionOfLength (juce::jlimit (getMinimum(), getMaximum(), v)) * (rp.endAngleRadians - rp.startAngleRadians); };
    const float a0 = angOf (getValue()), a1 = angOf (getValue() + range());
    const float rr = rad + 4.5f;
    const auto col = ringColour;
    juce::Path track;  // where the ring can go
    track.addCentredArc (cx, cy, rr, rr, 0.0f, rp.startAngleRadians, rp.endAngleRadians, true);
    g.setColour (col.withAlpha (0.16f));
    g.strokePath (track, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    juce::Path p;
    p.addCentredArc (cx, cy, rr, rr, 0.0f, juce::jmin (a0, a1), juce::jmax (a0, a1), true);
    g.setColour (col.withAlpha (0.30f));
    g.strokePath (p, juce::PathStrokeType (7.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (col);
    g.strokePath (p, juce::PathStrokeType (3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    const float hx = cx + rr * std::sin (a1), hy = cy - rr * std::cos (a1);
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.fillEllipse (hx - 5.5f, hy - 5.5f, 11.0f, 11.0f);
    g.setColour (juce::Colour (0xfff6f6f7));
    g.fillEllipse (hx - 4.0f, hy - 4.0f, 8.0f, 8.0f);
    g.setColour (col);
    g.fillEllipse (hx - 2.2f, hy - 2.2f, 4.4f, 4.4f);
}

void GainKnob::mouseDown (const juce::MouseEvent& e)
{
    ringDrag = onRing (e.position);
    if (! ringDrag) { juce::Slider::mouseDown (e); return; }
    ringStart = range ? range() : 0.0;
    yStart = e.position.y;
    if (rangeBegin) rangeBegin();
}
void GainKnob::mouseDrag (const juce::MouseEvent& e)
{
    if (! ringDrag) { juce::Slider::mouseDrag (e); return; }
    const double fine = e.mods.isShiftDown() ? 0.02 : 0.15;
    if (setRange) setRange (juce::jlimit (-30.0, 30.0, ringStart - (e.position.y - yStart) * fine));
    repaint();
}
void GainKnob::mouseUp (const juce::MouseEvent& e)
{
    if (! ringDrag) { juce::Slider::mouseUp (e); return; }
    ringDrag = false;
    if (rangeEnd) rangeEnd();
}
void GainKnob::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (onRing (e.position)) { if (rangeBegin) rangeBegin(); if (setRange) setRange (0.0); if (rangeEnd) rangeEnd(); return; }
    juce::Slider::mouseDoubleClick (e);
}

void IconButton::paintButton (juce::Graphics& g, bool hl, bool down)
{
    const auto r = getLocalBounds().toFloat().reduced (1.0f);
    const bool lit = kind == Kind::power ? getToggleState() : hl;
    if (hl || down)
    {
        g.setColour (juce::Colours::white.withAlpha (down ? 0.14f : 0.08f));
        g.fillEllipse (r);
    }
    const float cx = r.getCentreX(), cy = r.getCentreY(), s = r.getWidth() * 0.28f;
    juce::Path p;
    if (kind == Kind::close)
    {
        p.startNewSubPath (cx - s, cy - s); p.lineTo (cx + s, cy + s);
        p.startNewSubPath (cx + s, cy - s); p.lineTo (cx - s, cy + s);
        g.setColour (lit ? kCurve : kTextDim);
        g.strokePath (p, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        return;
    }
    if (kind == Kind::trash)
    {
        const float w = s * 1.5f, h = s * 1.8f, top = cy - h * 0.5f + 1.5f;
        p.addRoundedRectangle (cx - w * 0.5f, top, w, h, 1.5f);
        p.startNewSubPath (cx - w * 0.75f, top - 2.0f); p.lineTo (cx + w * 0.75f, top - 2.0f);
        p.startNewSubPath (cx - w * 0.25f, top - 4.0f); p.lineTo (cx + w * 0.25f, top - 4.0f);
        g.setColour (hl ? juce::Colour (0xffff6b6b) : kTextDim);
        g.strokePath (p, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        return;
    }
    // power: an open ring with a stroke through the gap
    const float rr = s * 1.15f;
    p.addCentredArc (cx, cy + 0.5f, rr, rr, 0.0f, juce::degreesToRadians (40.0f), juce::degreesToRadians (320.0f), true);
    p.startNewSubPath (cx, cy - rr - 1.5f); p.lineTo (cx, cy - 0.5f);
    if (lit)
    {
        g.setColour (accent.withAlpha (0.3f));
        g.strokePath (p, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    g.setColour (lit ? accent : kTextDim.withAlpha (hl ? 0.9f : 0.6f));
    g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void BandPanel::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillRoundedRectangle (r.translated (0.0f, 3.0f), 6.0f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xd6252527), 0.0f, 0.0f, juce::Colour (0xd618181a), 0.0f, r.getBottom(), false));
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (accent.withAlpha (0.45f));
    g.drawRoundedRectangle (r, 6.0f, 1.2f);
    g.setColour (accent);
    g.fillRoundedRectangle (r.getX() + 14.0f, r.getY(), 40.0f, 2.5f, 1.2f);
    if (getWidth() > 560)
    {
        g.setColour (juce::Colours::white.withAlpha (0.07f));
        g.drawVerticalLine (504, 12.0f, (float) getHeight() - 12.0f);
    }
}

// ---------------------------------------------------------------- editor
KernqEditor::KernqEditor (KernqAudioProcessor& p) : AudioProcessorEditor (&p), proc (p), display (p)
{
    setLookAndFeel (&look);
    addAndMakeVisible (root);
    root.onPaint = [this] (juce::Graphics& g) { paintBar (g); };
    root.addAndMakeVisible (display);
    root.addChildComponent (panel);
    display.onSelect = [this] (int b) { selectBand (b); };
    root.addChildComponent (strip);
    display.onShapePicker = [this] (int b, juce::Rectangle<int> card, bool below) { openStrip (b, card, below); };
    strip.onPick = [this] (int b, int s) {
        if (auto* pr = proc.apvts.getParameter (KernqAudioProcessor::pid (b, "shape")))
        {
            pr->beginChangeGesture();
            pr->setValueNotifyingHost (pr->convertTo0to1 ((float) s));
            pr->endChangeGesture();
        }
    };
    strip.onClose = [this] { display.pinned = -1; display.repaint(); };
    shape.onOpen = [this] {
        if (band < 0) return;
        if (strip.openBand() == band) { strip.close(); return; }
        // above the panel, at the shape box
        const auto box = root.getLocalArea (&panel, shape.getBounds());
        openStrip (band, box.withTop (panel.getY()), false);
    };
    display.editingOutside = [this] { return gain.isMouseButtonDown (true); };
    shape.onChange = [this] { updateSlopeEnable(); };

    shape.addItemList (KernqAudioProcessor::shapeNames(), 1);
    slope.addItemList (KernqAudioProcessor::slopeNames(), 1);
    place.addItemList (KernqAudioProcessor::placementNames(), 1);
    dmode.addItemList ({ "Auto", "Manual" }, 1);
    for (juce::ComboBox* c : { static_cast<juce::ComboBox*> (&shape), &slope, &place, &dmode })
        panel.addAndMakeVisible (*c);
    for (juce::Slider* s : { &freq, static_cast<juce::Slider*> (&gain), &q, &thr, &att, &rel, &ratio, &knee, &output, &scale })
    {
        s->setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 72, 16);
        s->setRotaryParameters (juce::degreesToRadians (225.0f), juce::degreesToRadians (495.0f), true);
    }
    for (juce::Slider* s : { &freq, static_cast<juce::Slider*> (&gain), &q, &thr, &att, &rel, &ratio, &knee })
        panel.addAndMakeVisible (*s);
    for (auto* s : { &output, &scale })
    {
        s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 18);
        root.addAndMakeVisible (*s);
    }
    // range has no knob of its own (it is the ring of the gain knob); a hidden slider keeps its attachment
    range.setRange (-30.0, 30.0, 0.01);
    gain.dynOn = [this] { return band >= 0 && dyn.getToggleState(); };
    gain.range = [this] { return (double) bandParam ("range"); };
    gain.rangeBegin = [this] { if (auto* pr = proc.apvts.getParameter (KernqAudioProcessor::pid (band, "range"))) pr->beginChangeGesture(); };
    gain.rangeEnd = [this] { if (auto* pr = proc.apvts.getParameter (KernqAudioProcessor::pid (band, "range"))) pr->endChangeGesture(); };
    gain.setRange = [this] (double v) {
        if (auto* pr = dynamic_cast<juce::RangedAudioParameter*> (proc.apvts.getParameter (KernqAudioProcessor::pid (band, "range"))))
            pr->setValueNotifyingHost (pr->convertTo0to1 ((float) v));
    };
    gain.getProperties().set ("ringInset", (double) kRingInset);
    gain.setTooltip ("Gain. With dynamics on, drag the outer ring for the dynamic range (double-click it: no range)");
    // threshold: -90 .. 0 dB, and fully right "Auto" (the threshold follows the signal)
    thr.setRange (-90.0, 1.0, 0.1);
    thr.setDoubleClickReturnValue (true, 1.0);
    thr.textFromValueFunction = [] (double v) { return v > 0.05 ? juce::String ("Auto") : juce::String (v, 1) + " dB"; };
    thr.valueFromTextFunction = [] (const juce::String& t) { return t.trim().startsWithIgnoreCase ("a") || t.getDoubleValue() > 0.0 ? 1.0 : juce::jlimit (-90.0, 0.0, t.getDoubleValue()); };  // a positive number: Auto
    thr.onDragStart = [this] { thrDragging = true; for (auto* k : { "thr", "thrAuto" }) if (auto* pr = proc.apvts.getParameter (KernqAudioProcessor::pid (band, k))) pr->beginChangeGesture(); };
    thr.onDragEnd = [this] { thrDragging = false; for (auto* k : { "thr", "thrAuto" }) if (auto* pr = proc.apvts.getParameter (KernqAudioProcessor::pid (band, k))) pr->endChangeGesture(); };
    thr.onValueChange = [this] {
        if (band < 0) return;
        const double v = thr.getValue();
        auto set = [this] (const char* k, float x) {
            if (auto* pr = dynamic_cast<juce::RangedAudioParameter*> (proc.apvts.getParameter (KernqAudioProcessor::pid (band, k))))
                if (std::abs (pr->convertFrom0to1 (pr->getValue()) - x) > 1e-4f) pr->setValueNotifyingHost (pr->convertTo0to1 (x));
        };
        if (v > 0.05) set ("thrAuto", 1.0f);
        else { set ("thrAuto", 0.0f); set ("thr", (float) v); }
    };
    thr.setTooltip ("Threshold. Fully right: Auto (follows the signal)");
    on.setClickingTogglesState (true);
    on.setTooltip ("Band on / off");
    for (juce::Component* b : { static_cast<juce::Component*> (&on), static_cast<juce::Component*> (&dyn), static_cast<juce::Component*> (&scBtn), static_cast<juce::Component*> (&closeBtn) })
        panel.addAndMakeVisible (*b);
    closeBtn.setTooltip ("Remove the band (Delete)");
    rangeLabel.setJustificationType (juce::Justification::centred);
    rangeLabel.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    rangeLabel.setInterceptsMouseClicks (false, false);
    panel.addChildComponent (rangeLabel);
    closeBtn.onClick = [this] { removeBand(); };
    root.addAndMakeVisible (autoGain);
    // the dynamics button opens the dynamics section of the band (and switches its dynamics on)
    dyn.onClick = [this] {
        if (band >= 0 && dyn.getToggleState())
            if (std::abs (bandParam ("range")) < 0.01f)
                setBandParam ("range", -6.0f);
        layoutPanel();
    };
    dmode.onChange = [this] { layoutPanel(); };
    scBtn.setTooltip ("Side chain: the dynamics of this band follow the plug-in's side-chain input (any frequency, the louder channel), "
                   "the automatic threshold as well. Route a track to the side-chain input in the host.");
    slope.setTooltip ("Slope: on the bell 6 and 12 dB/oct are the same; steeper slopes flatten the top and sharpen the sides");
    dmode.setTooltip ("Auto: program-dependent timing, only the threshold. Manual: attack, release, ratio and knee as well");
    const char* names[] = { "Frequency", "Gain", "Q", "Threshold", "Attack", "Release", "Ratio", "Knee", "Output", "Gain Scale" };
    for (int i = 0; i < 10; ++i)
    {
        auto l = std::make_unique<juce::Label> (juce::String(), names[i]);
        l->setJustificationType (i >= 8 ? juce::Justification::centredRight : juce::Justification::centred);
        l->setFont (juce::FontOptions (12.0f));
        if (i >= 8) root.addAndMakeVisible (*l); else panel.addAndMakeVisible (*l);
        labels.push_back (std::move (l));
    }
    aOut = std::make_unique<SA> (proc.apvts, "output", output);
    aScale = std::make_unique<SA> (proc.apvts, "gainScale", scale);
    aAuto = std::make_unique<BA> (proc.apvts, "autoGain", autoGain);
    sendLookAndFeelChange();  // the sliders were made before they joined the window: give them our value boxes
    // freely resizable, same proportions: everything is laid out once at the design size and scaled as a whole
    float sc = juce::jlimit (0.6f, 2.0f, proc.uiScale.load());  // read first: setting the limits resizes the window
   #if JUCE_WINDOWS
    // a small screen or a large display scale: open no larger than fits together with the title and tool bars of the host
    if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        sc = juce::jlimit (0.6f, sc, juce::jmin ((float) (d->userArea.getHeight() - 110) / kH, (float) (d->userArea.getWidth() - 40) / kW));
   #endif
    root.setSize (kW, kH);
    layoutRoot();
    setSize (juce::roundToInt (kW * sc), juce::roundToInt (kH * sc));
    setResizable (true, true);
    setResizeLimits (kW * 6 / 10, kH * 6 / 10, kW * 2, kH * 2);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio ((double) kW / kH);
    setSize (juce::roundToInt (kW * sc), juce::roundToInt (kH * sc));
    int first = -1;
    for (int b = 0; b < KernqAudioProcessor::kBands && first < 0; ++b)
        if (proc.readBand (b).used) first = b;
    selectBand (first);
    vblank = juce::VBlankAttachment (this, [this] (double t) { onFrame (t); });  // everything moves in step with the screen
}

KernqEditor::~KernqEditor() { setLookAndFeel (nullptr); }

float KernqEditor::bandParam (const char* key) const
{
    if (band < 0) return 0.0f;
    if (auto* a = proc.apvts.getRawParameterValue (KernqAudioProcessor::pid (band, key))) return a->load();
    return 0.0f;
}

void KernqEditor::setBandParam (const char* key, float value)
{
    if (band < 0) return;
    if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (proc.apvts.getParameter (KernqAudioProcessor::pid (band, key))))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (value));
        p->endChangeGesture();
    }
}

void KernqEditor::syncThreshold()
{
    if (band < 0 || thrDragging || thr.hasKeyboardFocus (true)) return;
    const double v = bandParam ("thrAuto") > 0.5f ? 1.0 : (double) bandParam ("thr");
    if (std::abs (thr.getValue() - v) > 1e-6) thr.setValue (v, juce::dontSendNotification);
}

void KernqEditor::onFrame (double t)
{
    double dt = t - lastFrame;
    if (lastFrame > 0.0 && dt < 0.0005) return;                       // the same refresh reported twice
    if (lastFrame <= 0.0 || dt > 0.25) dt = 1.0 / 60.0;               // the first one, or the window was away
    lastFrame = t;
    display.frame (dt);
    follow (60.0 * dt);
}

void KernqEditor::follow (double frames)
{
    placePanel (frames);
    if ((sinceSync += frames) < 2.9) return;                          // the rest about 20 times a second
    sinceSync = 0.0;
    // follow automation and the host: threshold knob, range ring, panel width
    syncThreshold();
    gain.repaint();
    updateGainLabel();
    if (band >= 0 && (dyn.getToggleState() ? 1 : 0) != (panel.getWidth() > 560 ? 1 : 0)) layoutPanel();
    if (band >= 0 && ! proc.readBand (band).used) selectBand (-1);
}

void KernqEditor::removeBand()
{
    if (band < 0) return;
    const int b = band;
    selectBand (-1);
    proc.resetBand (b);  // a removed band forgets its settings
    if (auto* prm = proc.apvts.getParameter (KernqAudioProcessor::pid (b, "used")))
        prm->setValueNotifyingHost (0.0f);
}

void KernqEditor::updateGainLabel()
{
    // with dynamics on, the range shows under the gain knob in the band's colour
    const bool dy = band >= 0 && dyn.getToggleState();
    rangeLabel.setVisible (dy);
    const auto t = "Range " + juce::String (bandParam ("range"), 1) + " dB";
    if (dy && rangeLabel.getText() != t) rangeLabel.setText (t, juce::dontSendNotification);
    rangeLabel.setColour (juce::Label::textColourId, look.accent);
}

void KernqEditor::updateSlopeEnable()
{
    const int id = shape.getSelectedId();
    // slope acts on every shape; a project saved before model 3 keeps a bell without slope
    slope.setEnabled (band >= 0 && id >= 1 && id <= 8 && (id != 1 || proc.getModelVersion() >= 3));
    // cuts, notch and band pass have no gain: the knob is greyed, as the card shows "-"
    gain.setEnabled (band >= 0 && (id == 1 || id == 2 || id == 4 || id == 8));
}

// the panel hangs under the selected node, below the dB scale; it stays put while one of its own controls is held
void KernqEditor::placePanel (double glideFrames)
{
    if (band < 0 || panel.isMouseButtonDown (true)) return;
    const float target = juce::jlimit (8.0f, (float) juce::jmax (8, kW - panel.getWidth() - 8), display.nodeX (band) - 0.5f * (float) panel.getWidth());
    // follows the node smoothly (half the way each frame at 60 frames a second); a new band or a new width takes its place at once
    if (glideFrames <= 0.0 || panelBand != band || panelX < 0.0f) panelX = target;
    else panelX += (float) perFrame (0.5, glideFrames) * (target - panelX);
    if (std::abs (target - panelX) < 0.3f) panelX = target;
    panelBand = band;
    panel.setTopLeftPosition (juce::roundToInt (panelX), display.getBottom() - panel.getHeight() - 14);
}

void KernqEditor::openStrip (int b, juce::Rectangle<int> anchor, bool below)
{
    strip.open (b, KernqAudioProcessor::choiceOf (proc.readBand (b).shape), EqDisplay::bandColour (b), anchor, below);
    if (strip.isShowing()) strip.grabKeyboardFocus();  // Esc, arrows and Return
}

void KernqEditor::layoutPanel()
{
    const bool has = band >= 0, dy = has && dyn.getToggleState(), manual = dy && dmode.getSelectedId() == 2;
    panel.setVisible (has);
    if (! has) return;
    const int pw = (! dy ? 508 : manual ? 902 : 602) + 30, ph = 150;
    panel.setSize (pw, ph);
    placePanel();
    on.setBounds (10, 10, 26, 26);
    shape.setBounds (14, 44, 124, 24);
    slope.setBounds (14, 74, 124, 24);
    place.setBounds (14, 104, 124, 24);
    closeBtn.setBounds (pw - 34, 8, 26, 26);
    auto knob = [this] (juce::Slider& s, int li, int x) {
        s.setBounds (x, 26, 74, 90);
        labels[(size_t) li]->setBounds (x - 6, 5, 86, 14);
    };
    knob (freq, 0, 152);
    knob (gain, 1, 232);
    gain.setBounds (232 - (int) kRingInset, 26 - (int) kRingInset, 74 + 2 * (int) kRingInset, 90 + 2 * (int) kRingInset);
    rangeLabel.setBounds (232 - 10, 119, 94, 14);
    updateGainLabel();
    knob (q, 2, 312);
    dyn.setBounds (398, 14, 96, 24);
    dmode.setBounds (398, 44, 96, 24);
    dmode.setVisible (dy);
    scBtn.setBounds (398, 74, 96, 24);
    scBtn.setVisible (dy);
    thr.setVisible (dy); labels[3]->setVisible (dy);
    if (dy) knob (thr, 3, 514);  // clear of the 96 px button column and the divider at 504 (drawn by the panel)
    juce::Slider* mk[] = { &att, &rel, &ratio, &knee };
    for (int i = 0; i < 4; ++i)
    {
        mk[i]->setVisible (manual); labels[(size_t) (4 + i)]->setVisible (manual);
        if (manual) knob (*mk[i], 4 + i, 594 + 76 * i);
    }
    panel.repaint();
}

void KernqEditor::selectBand (int b)
{
    aShape.reset(); aSlope.reset(); aPlace.reset(); aDmode.reset();
    aFreq.reset(); aGain.reset(); aQ.reset(); aRange.reset(); aAtt.reset(); aRel.reset(); aRatio.reset(); aKnee.reset();
    aOn.reset(); aDyn.reset(); aSc.reset();
    band = b;
    display.selected = b;
    const bool has = b >= 0;
    if (has)
    {
        auto id = [b] (const char* n) { return KernqAudioProcessor::pid (b, n); };
        aShape = std::make_unique<CA> (proc.apvts, id ("shape"), shape);
        aSlope = std::make_unique<CA> (proc.apvts, id ("slope"), slope);
        updateSlopeEnable();
        aPlace = std::make_unique<CA> (proc.apvts, id ("place"), place);
        aDmode = std::make_unique<CA> (proc.apvts, id ("dmode"), dmode);
        aFreq = std::make_unique<SA> (proc.apvts, id ("freq"), freq);
        aGain = std::make_unique<SA> (proc.apvts, id ("gain"), gain);
        aQ = std::make_unique<SA> (proc.apvts, id ("q"), q);
        aRange = std::make_unique<SA> (proc.apvts, id ("range"), range);
        aAtt = std::make_unique<SA> (proc.apvts, id ("att"), att);
        aRel = std::make_unique<SA> (proc.apvts, id ("rel"), rel);
        aRatio = std::make_unique<SA> (proc.apvts, id ("ratio"), ratio);
        aKnee = std::make_unique<SA> (proc.apvts, id ("knee"), knee);
        aOn = std::make_unique<BA> (proc.apvts, id ("on"), on);
        aDyn = std::make_unique<BA> (proc.apvts, id ("dyn"), dyn);
        aSc = std::make_unique<BA> (proc.apvts, id ("sc"), scBtn);
        syncThreshold();
    }
    look.accent = has ? EqDisplay::bandColour (b) : kAccent;
    panel.accent = on.accent = gain.ringColour = look.accent;
    layoutPanel();
    repaint();
}

void KernqEditor::paint (juce::Graphics& g) { g.fillAll (kBg); }

void KernqEditor::paintBar (juce::Graphics& g)
{
    // bottom bar under the display
    const auto bar = juce::Rectangle<float> (0.0f, (float) (kH - kBarH), (float) kW, (float) kBarH);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff1c1c1e), 0.0f, bar.getY(), juce::Colour (0xff111112), 0.0f, bar.getBottom(), false));
    g.fillRect (bar);
    g.setColour (juce::Colours::white.withAlpha (0.06f));
    g.drawHorizontalLine ((int) bar.getY(), 0.0f, (float) kW);
    // Kernlab mark: a diamond with a lit core (the "kernel"), teal to blue as the first band colours, then a spaced wordmark
    float hintX = 100.0f;
    {
        const float cx = 22.0f, cy = bar.getCentreY(), R = 7.5f, r = 2.6f;
        const juce::Colour c0 (0xff2addbf), c1 (0xff1a99f4);
        auto diamond = [] (float x, float y, float h) {
            juce::Path d;
            d.startNewSubPath (x, y - h); d.lineTo (x + h, y); d.lineTo (x, y + h); d.lineTo (x - h, y); d.closeSubPath();
            return d;
        };
        const juce::ColourGradient grad (c0, cx - R, cy - R, c1, cx + R, cy + R, false);
        // faint inner fill, the outline, then the core with a soft glow
        g.setGradientFill (grad);
        g.setOpacity (0.10f);
        g.fillPath (diamond (cx, cy, R));
        g.setOpacity (1.0f);
        g.setGradientFill (grad);
        g.strokePath (diamond (cx, cy, R), juce::PathStrokeType (1.1f, juce::PathStrokeType::mitered, juce::PathStrokeType::square));
        g.setColour (c0.interpolatedWith (c1, 0.5f).withAlpha (0.22f));
        g.fillPath (diamond (cx, cy, r + 2.2f));
        g.setGradientFill (grad);
        g.fillPath (diamond (cx, cy, r));
        // wordmark: KERN bright, LAB quiet, wide letter spacing
        const auto f = juce::Font (juce::FontOptions (10.5f, juce::Font::bold)).withExtraKerningFactor (0.24f);
        const float x0 = cx + R + 8.0f, wK = juce::GlyphArrangement::getStringWidth (f, "KERN");
        g.setFont (f);
        g.setColour (kText.withAlpha (0.92f));
        g.drawText ("KERN", juce::Rectangle<float> (x0, bar.getY(), wK + 4.0f, bar.getHeight()), juce::Justification::centredLeft);
        const auto fl = f.withStyle (juce::Font::plain);
        const float wL = juce::GlyphArrangement::getStringWidth (fl, "LAB");
        g.setFont (fl);
        g.setColour (kText.withAlpha (0.48f));
        g.drawText ("LAB", juce::Rectangle<float> (x0 + wK + 1.0f, bar.getY(), wL + 4.0f, bar.getHeight()), juce::Justification::centredLeft);
        // a hairline sets the mark apart from the hint text
        const float xd = x0 + wK + wL + 14.0f;
        g.setColour (juce::Colours::white.withAlpha (0.08f));
        g.drawVerticalLine ((int) xd, bar.getY() + 9.0f, bar.getBottom() - 9.0f);
        hintX = xd + 12.0f;
    }
    g.setColour (kTextDim.withAlpha (0.8f));
    g.setFont (juce::FontOptions (11.5f));
    g.drawText (band >= 0 ? "Band " + juce::String (band + 1) + "  -  hold the speaker on the card to listen, drag to sweep"
                          : "Double-click the display to add a band",
                bar.withTrimmedLeft (hintX).withWidth (560.0f - hintX), juce::Justification::centredLeft);
}

void KernqEditor::parentHierarchyChanged()
{
   #if JUCE_WINDOWS
    // CLAP: the wrapper scales the editor by its transform, and the native window follows the display scale on its own, so
    // the picture would be scaled twice and cut off. The window stays 1:1 (VST3 sets its wrapper type, CLAP leaves none).
    if (processor.wrapperType == juce::AudioProcessor::wrapperType_Undefined)
        if (auto* top = getTopLevelComponent(); top != this)
            if (auto* peer = top->getPeer())
            {
                peer->setCustomPlatformScaleFactor (1.0);
                peer->setBounds (top->getBounds(), false);
            }
   #endif
}

void KernqEditor::resized()
{
    const float sc = (float) getWidth() / (float) kW;
    root.setTransform (juce::AffineTransform::scale (sc));
    proc.uiScale.store (sc);
}

void KernqEditor::layoutRoot()
{
    display.setBounds (0, 0, kW, kH - kBarH);
    const int y = kH - kBarH + 5;
    labels[8]->setBounds (kW - 470, y + 6, 54, 18);
    output.setBounds (kW - 412, y, 104, 28);
    labels[9]->setBounds (kW - 300, y + 6, 70, 18);
    scale.setBounds (kW - 226, y, 104, 28);
    autoGain.setBounds (kW - 108, y + 2, 96, 24);
    layoutPanel();
}
