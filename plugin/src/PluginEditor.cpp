#include "PluginEditor.h"
#include "Tools.h"

namespace crate
{

using namespace theme;

namespace
{
constexpr int kW = 940, kH = 664, kPad = 20;

const juce::String dot1 = juce::String::fromUTF8 (" \xc2\xb7 ");
const juce::String dot2 = juce::String::fromUTF8 ("  \xc2\xb7  ");

juce::String formatTime (double seconds)
{
    const int s = (int) std::lround (seconds);
    return juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2);
}

juce::String camelotNeighbours (int key)
{
    if (key < 0) return {};
    const auto c = Analyzer::camelot (key);
    const int n = c.dropLastCharacters (1).getIntValue();
    const auto letter = c.getLastCharacters (1);
    const auto other = letter == "A" ? "B" : "A";
    return "mixes " + juce::String ((n + 10) % 12 + 1) + letter + dot1 + juce::String (n % 12 + 1) + letter
         + dot1 + juce::String (n) + other;
}
} // namespace

// ================================================================== small controls

void PillButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    const float radius = juce::jmin (r.getHeight() * 0.5f, 12.0f);

    if (getName() == "menu")
    {
        g.setColour (over ? purple.withAlpha (0.6f) : juce::Colours::transparentBlack);
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (over ? light : mute);
        for (int i = -1; i <= 1; ++i)
            g.fillEllipse (r.getCentreX() + i * 6.0f - 2.0f, r.getCentreY() - 2.0f, 4.0f, 4.0f);
        return;
    }

    if (style == Style::primary)
    {
        auto c = down ? red.darker (0.15f) : (over ? red2 : red);
        g.setColour (c);
        g.fillRoundedRectangle (r, radius);
        if (over)
        {
            g.setColour (red.withAlpha (0.25f));
            g.drawRoundedRectangle (r.expanded (1.5f), radius + 1.5f, 3.0f);
        }
        g.setColour (juce::Colours::white);
        g.setFont (font (15.0f, Weight::semibold));
    }
    else
    {
        g.setColour (down ? purple : (over ? purple.withAlpha (0.55f) : ink2));
        g.fillRoundedRectangle (r, radius);
        g.setColour (over ? red.withAlpha (0.5f) : line2);
        g.drawRoundedRectangle (r, radius, 1.0f);
        g.setColour (light);
        g.setFont (font (13.5f, Weight::semibold));
    }
    g.drawText (getButtonText(), getLocalBounds(), juce::Justification::centred);
}

void PlayButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (down ? red.darker (0.15f) : (over ? red2 : red));
    g.fillEllipse (r);

    g.setColour (juce::Colours::white);
    const auto c = r.getCentre();
    if (playing)
    {
        g.fillRoundedRectangle (juce::Rectangle<float> (11.0f, 11.0f).withCentre (c), 2.0f);
    }
    else
    {
        juce::Path tri;
        tri.addTriangle (c.x - 4.5f, c.y - 7.0f, c.x - 4.5f, c.y + 7.0f, c.x + 7.5f, c.y);
        g.fillPath (tri);
    }
}

void Switch::paintButton (juce::Graphics& g, bool over, bool)
{
    auto r = getLocalBounds().toFloat();
    auto track = r.removeFromLeft (34.0f).withSizeKeepingCentre (34.0f, 20.0f);
    const bool on = getToggleState();

    g.setColour (on ? red : ink3);
    g.fillRoundedRectangle (track, 10.0f);
    g.setColour (on ? red2 : line2);
    g.drawRoundedRectangle (track.reduced (0.5f), 10.0f, 1.0f);

    auto knob = juce::Rectangle<float> (14.0f, 14.0f).withCentre ({ on ? track.getRight() - 10.0f : track.getX() + 10.0f, track.getCentreY() });
    g.setColour (light);
    g.fillEllipse (knob);

    g.setColour (over ? light : mute);
    g.setFont (font (13.5f, Weight::semibold));
    g.drawText (getButtonText(), r.withTrimmedLeft (10.0f), juce::Justification::centredLeft);
}

// ================================================================== key / tempo boxes

namespace
{
const juce::Colour keyAccent { 0xffC79BFF };   // the key letter, like Serato's coloured key
const juce::Colour hotRed    { 0xffFF4A63 };

void drawTriangle (juce::Graphics& g, juce::Rectangle<float> r, bool up)
{
    juce::Path p;
    const auto c = r.getCentre();
    const float w = 7.0f, h = 6.0f;
    if (up) p.addTriangle (c.x - w, c.y + h * 0.5f, c.x + w, c.y + h * 0.5f, c.x, c.y - h * 0.5f);
    else    p.addTriangle (c.x - w, c.y - h * 0.5f, c.x + w, c.y - h * 0.5f, c.x, c.y + h * 0.5f);
    g.fillPath (p);
}
} // namespace

void NudgeBox::paintBox (juce::Graphics& g, bool changed)
{
    const auto b = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (ink2);
    g.fillRoundedRectangle (b, 10.0f);
    g.setColour (changed ? red.withAlpha (0.75f) : (isMouseOver() && live ? line2.brighter (0.4f) : line2));
    g.drawRoundedRectangle (b, 10.0f, changed ? 1.5f : 1.0f);
}

void NudgeBox::paintArrows (juce::Graphics& g)
{
    const auto a = arrowArea().toFloat();
    const auto mouse = getMouseXYRelative().toFloat();
    const bool over = isMouseOver() && live && a.contains (mouse);

    g.setColour (line);
    g.fillRect (a.withWidth (1.0f).withX (a.getX() - 2.0f));

    auto top = a.withHeight (a.getHeight() * 0.5f), bottom = a.withTrimmedTop (a.getHeight() * 0.5f);
    g.setColour (! live ? dim.withAlpha (0.4f) : (over && top.contains (mouse) ? light : red2));
    drawTriangle (g, top, true);
    g.setColour (! live ? dim.withAlpha (0.4f) : (over && bottom.contains (mouse) ? light : red2));
    drawTriangle (g, bottom, false);
}

void NudgeBox::mouseDown (const juce::MouseEvent& e)
{
    draggingValue = false;
    dragApplied = 0;
    if (clickHotspot (e.getPosition()) || ! live) return;

    const auto a = arrowArea();
    if (a.contains (e.getPosition()))
    {
        if (onStep) onStep (e.y < a.getCentreY() ? 1 : -1, e.mods.isShiftDown());
        return;
    }
    draggingValue = true;
}

void NudgeBox::mouseDrag (const juce::MouseEvent& e)
{
    if (! draggingValue || ! live || ! onStep) return;
    const int steps = -e.getDistanceFromDragStartY() / 8;
    if (steps != dragApplied)
    {
        onStep (steps - dragApplied, e.mods.isShiftDown());
        dragApplied = steps;
    }
}

void NudgeBox::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (live && ! arrowArea().contains (e.getPosition()) && ! clickHotspot (e.getPosition()) && onReset)
        onReset();
}

void NudgeBox::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (! live || ! onStep) return;
    wheelAccum += w.deltaY;
    if (std::abs (wheelAccum) >= 0.1f)
    {
        onStep (wheelAccum > 0 ? 1 : -1, e.mods.isShiftDown());
        wheelAccum = 0.0f;
    }
}

// ---- KEY / DETUNE

void KeyControl::set (const juce::String& k, const juce::String& sh, const juce::String& u, bool d, bool c, bool l)
{
    if (k == key && sh == shift && u == unit && d == detune && c == changed && l == linked) return;
    key = k; shift = sh; unit = u; detune = d; changed = c; linked = l;
    repaint();
}

bool KeyControl::clickHotspot (juce::Point<int> p)
{
    const auto l = labelArea();
    if (! l.contains (p)) return false;
    const bool wantDetune = p.y >= l.getCentreY();
    if (wantDetune && linked) return true; // detune isn't available while key lock is off
    if (onMode) onMode (wantDetune);
    return true;
}

void KeyControl::paint (juce::Graphics& g)
{
    paintBox (g, changed);

    // KEY over DETUNE; the one the arrows control is lit.
    const auto l = labelArea();
    g.setFont (font (12.5f, Weight::semibold).withExtraKerningFactor (0.06f));
    g.setColour (! detune ? hotRed : dim);
    g.drawText ("KEY", l.withHeight (l.getHeight() / 2), juce::Justification::centredLeft);
    g.setColour (linked ? dim.withAlpha (0.45f) : (detune ? hotRed : dim));
    g.drawText ("DETUNE", l.withTrimmedTop (l.getHeight() / 2), juce::Justification::centredLeft);

    // The key you'll hear.
    auto valueArea = getLocalBounds().withTrimmedLeft (86).withTrimmedRight (40);
    g.setColour (keyAccent);
    g.setFont (font (28.0f, Weight::extrabold));
    g.drawText (key, valueArea.removeFromLeft (78), juce::Justification::centredLeft);

    // How far it's shifted.
    g.setColour (changed ? light : mute);
    g.setFont (font (22.0f, Weight::semibold));
    auto shiftArea = valueArea.withTrimmedBottom (12);
    g.drawText (shift, shiftArea, juce::Justification::centredRight);
    g.setColour (dim);
    g.setFont (font (10.5f));
    g.drawText (unit, valueArea.withTrimmedTop (valueArea.getHeight() - 18).withTrimmedBottom (4), juce::Justification::centredRight);

    paintArrows (g);
}

// ---- TEMPO

void TempoControl::set (const juce::String& b, const juce::String& s, bool c, bool sy, bool enabled)
{
    if (b == bpm && s == sub && c == changed && sy == synced && enabled == live) return;
    bpm = b; sub = s; changed = c; synced = sy; live = enabled;
    repaint();
}

bool TempoControl::clickHotspot (juce::Point<int> p)
{
    if (! live) return false;
    if (syncArea().contains (p))   { if (onSync) onSync();     return true; }
    if (doubleArea().contains (p)) { if (onDouble) onDouble(); return true; }
    if (halfArea().contains (p))   { if (onHalf) onHalf();     return true; }
    return false;
}

void TempoControl::paint (juce::Graphics& g)
{
    paintBox (g, changed);

    auto valueArea = juce::Rectangle<int> (14, 0, 100, getHeight());
    g.setColour (! live ? dim : (changed ? light : mute));
    g.setFont (font (bpm.length() > 5 ? 22.0f : 28.0f, Weight::extrabold));
    g.drawText (bpm, valueArea.withTrimmedBottom (14), juce::Justification::centredLeft);
    g.setColour (dim);
    g.setFont (font (10.5f));
    g.drawText (sub, valueArea.withTrimmedTop (getHeight() - 20).withTrimmedBottom (4), juce::Justification::centredLeft);

    paintArrows (g);

    const auto mouse = getMouseXYRelative();
    auto button = [&] (juce::Rectangle<int> r, const juce::String& text, bool lit, float size)
    {
        const bool over = isMouseOver() && live && r.contains (mouse);
        const auto rf = r.toFloat().reduced (0.5f);
        g.setColour (lit ? red : (over ? ink3.brighter (0.15f) : ink3));
        g.fillRoundedRectangle (rf, 7.0f);
        g.setColour (lit ? red2 : line2);
        g.drawRoundedRectangle (rf, 7.0f, 1.0f);
        g.setColour (! live ? dim : (lit ? juce::Colours::white : (over ? light : mute)));
        g.setFont (font (size, Weight::semibold));
        g.drawText (text, r, juce::Justification::centred);
    };
    button (syncArea(), "SYNC", synced, 13.5f);
    button (doubleArea(), juce::String::fromUTF8 ("\xc3\x97" "2"), false, 11.5f);
    button (halfArea(), juce::String::fromUTF8 ("\xc2\xbd"), false, 12.5f);
}

// ================================================================== tile

void Tile::set (const juce::String& v, const juce::String& s, bool w)
{
    if (v == value && s == sub && w == warn) return;
    value = v; sub = s; warn = w;
    repaint();
}

void Tile::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    const bool hover = isMouseOver() && onClick != nullptr;

    g.setColour (hover ? ink3 : ink2);
    g.fillRoundedRectangle (r, 12.0f);
    g.setColour (hover ? red.withAlpha (0.45f) : line2);
    g.drawRoundedRectangle (r, 12.0f, 1.0f);

    auto inner = getLocalBounds().reduced (14, 10);
    g.setColour (dim);
    g.setFont (font (10.5f, Weight::semibold).withExtraKerningFactor (0.08f));
    g.drawText (caption, inner.removeFromTop (14), juce::Justification::centredLeft);

    g.setColour (light);
    g.setFont (font (value.length() > 6 ? 24.0f : 30.0f, Weight::extrabold));
    g.drawText (value, inner.removeFromTop (36), juce::Justification::centredLeft);

    g.setColour (warn ? red2 : mute);
    g.setFont (font (11.5f));
    g.drawFittedText (sub, inner, juce::Justification::topLeft, 1, 0.9f);
}

void Tile::mouseUp (const juce::MouseEvent& e)
{
    if (onClick != nullptr && getLocalBounds().contains (e.getPosition()))
        onClick (e);
}

// ================================================================== waveform

void WaveformView::setData (std::shared_ptr<const std::vector<float>> p, bool rev, const juce::String& c, bool drag,
                            const std::array<double, kNumPads>& newCues, double len, int act)
{
    if (p == peaks && rev == reversed && c == chip && drag == canDrag && newCues == cues && std::abs (len - length) < 1e-9 && act == active) return;
    peaks = std::move (p);
    reversed = rev;
    chip = c;
    canDrag = drag;
    cues = newCues;
    length = len;
    active = act;
    repaint();
}

float WaveformView::xForSeconds (double s) const
{
    const auto a = plotArea();
    if (length <= 0) return a.getX();
    const double axis = reversed ? length - s : s;
    return a.getX() + (float) (axis / length) * a.getWidth();
}

double WaveformView::secondsForX (float x) const
{
    const auto a = plotArea();
    const double axis = juce::jlimit (0.0, 1.0, (double) ((x - a.getX()) / a.getWidth())) * length;
    return reversed ? length - axis : axis;
}

int WaveformView::flagAt (juce::Point<float> p) const
{
    if (p.y > plotArea().getY() + 16.0f) return -1;
    for (int i = 0; i < kNumPads; ++i)
        if (cues[(size_t) i] >= 0.0 && std::abs (p.x - (xForSeconds (cues[(size_t) i]) + 7.0f)) < 9.0f)
            return i;
    return -1;
}

void WaveformView::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    const bool hover = isMouseOver (true);

    g.setColour (ink2);
    g.fillRoundedRectangle (r, 12.0f);
    g.setColour (hover ? red.withAlpha (0.55f) : line2);
    g.drawRoundedRectangle (r, 12.0f, hover ? 1.5f : 1.0f);

    if (peaks == nullptr || peaks->empty())
        return;

    const auto area = plotArea();
    const float barW = 2.0f, gap = 1.0f;
    const int bars = (int) (area.getWidth() / (barW + gap));
    const auto& p = *peaks;
    const double pos = proc.getPlayPosition();
    const bool activePlay = proc.isPreviewPlaying() || (proc.getFollowHost() && proc.isHostPlaying()) || pos > 0.0005;
    const float playX = area.getX() + (float) pos * area.getWidth();

    juce::ColourGradient grad (red2, area.getX(), 0.0f, purple2.brighter (0.35f), area.getRight(), 0.0f, false);

    for (int b = 0; b < bars; ++b)
    {
        const int bi = reversed ? bars - 1 - b : b;
        const size_t s = (size_t) ((double) bi / bars * p.size());
        const size_t e = juce::jmax (s + 1, (size_t) ((double) (bi + 1) / bars * p.size()));
        float m = 0.0f;
        for (size_t i = s; i < e && i < p.size(); ++i) m = juce::jmax (m, p[i]);

        const float h = juce::jmax (2.0f, std::pow (m, 0.8f) * area.getHeight());
        const float x = area.getX() + b * (barW + gap);
        const auto col = grad.getColourAtPosition ((double) b / bars);
        g.setColour (activePlay && x > playX ? col.withAlpha (0.38f) : col);
        g.fillRoundedRectangle (x, area.getCentreY() - h * 0.5f, barW, h, 1.0f);
    }

    // Chop points: a coloured line and a numbered flag for each pad.
    for (int i = 0; i < kNumPads; ++i)
    {
        if (cues[(size_t) i] < 0.0) continue;
        const float x = xForSeconds (cues[(size_t) i]);
        const auto c = Pad::colourFor (i);
        g.setColour (c.withAlpha (i == active ? 1.0f : 0.55f));
        g.fillRect (juce::Rectangle<float> (x, area.getY(), i == active ? 2.0f : 1.0f, area.getHeight()));
        auto flag = juce::Rectangle<float> (x, area.getY() - 6.0f, 15.0f, 14.0f);
        g.setColour (c);
        g.fillRoundedRectangle (flag, 3.0f);
        g.setColour (juce::Colours::white);
        g.setFont (font (9.5f, Weight::semibold));
        g.drawText (juce::String (i + 1), flag, juce::Justification::centred);
    }

    if (activePlay)
    {
        g.setColour (light);
        g.fillRect (juce::Rectangle<float> (playX - 0.75f, area.getY() - 4.0f, 1.5f, area.getHeight() + 8.0f));
    }

    // The hint chip.
    const bool overFlag = flagAt (getMouseXYRelative().toFloat()) >= 0 || movingFlag >= 0;
    const bool big = hover && canDrag && ! overFlag;
    const juce::String hint = overFlag ? juce::String ("Drag to move this chop point")
                            : big ? juce::String::fromUTF8 ("Drag into your DAW  \xe2\x86\x92") : chip;
    g.setFont (font (big ? 13.0f : 11.0f, Weight::semibold));
    const float tw = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), hint) + 24.0f;
    auto chipBox = big ? juce::Rectangle<float> (tw, 30.0f).withCentre (r.getCentre())
                       : juce::Rectangle<float> (tw, 22.0f).withPosition (r.getRight() - tw - 10.0f, r.getBottom() - 30.0f);
    g.setColour (ink.withAlpha (0.82f));
    g.fillRoundedRectangle (chipBox, chipBox.getHeight() * 0.5f);
    g.setColour (big ? red.withAlpha (0.7f) : line2);
    g.drawRoundedRectangle (chipBox, chipBox.getHeight() * 0.5f, 1.0f);
    g.setColour (big ? light : mute);
    g.drawText (hint, chipBox, juce::Justification::centred);
}

void WaveformView::mouseMove (const juce::MouseEvent& e)
{
    setMouseCursor (flagAt (e.position) >= 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
    repaint();
}

void WaveformView::mouseDown (const juce::MouseEvent& e)
{
    dragging = false;
    movingFlag = flagAt (e.position);
}

void WaveformView::mouseDrag (const juce::MouseEvent& e)
{
    if (movingFlag >= 0)
    {
        proc.setCue (movingFlag, secondsForX (e.position.x));
        return;
    }
    if (dragging || e.getDistanceFromDragStart() < 6)
        return;

    dragging = true;
    const auto file = proc.getDragFile();
    if (! file.existsAsFile())
        return;

    juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this,
                                                                [safe = juce::Component::SafePointer<WaveformView> (this)]
                                                                {
                                                                    if (safe != nullptr) safe->repaint();
                                                                });
}

void WaveformView::mouseUp (const juce::MouseEvent& e)
{
    if (movingFlag >= 0)
    {
        movingFlag = -1;
        return;
    }
    if (dragging || peaks == nullptr)
        return;

    const auto area = plotArea();
    proc.seek ((e.position.x - area.getX()) / area.getWidth());
    proc.setPreviewPlaying (true);
}

// ================================================================== chop lane

void ChopLane::setData (std::shared_ptr<const std::vector<float>> p, EditState st, float prog, RecordState r,
                        double recSecs, bool take, double secs)
{
    peaks = std::move (p);
    state = st;
    progress = prog;
    rec = r;
    recSeconds = recSecs;
    hasTake = take;
    seconds = secs;
    repaint();
}

void ChopLane::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    const bool hover = isMouseOver (true);
    const bool ready = state == EditState::ready && peaks != nullptr;

    g.setColour (ink2.withAlpha (0.8f));
    g.fillRoundedRectangle (r, 12.0f);
    g.setColour (rec == RecordState::recording ? red2 : (hover && ready ? red.withAlpha (0.55f) : line2));
    g.drawRoundedRectangle (r, 12.0f, rec == RecordState::recording ? 1.5f : 1.0f);

    // Play button.
    const auto pa = playArea().toFloat();
    g.setColour (ready ? (proc.isChopPlaying() ? red2 : red) : ink3);
    g.fillEllipse (pa);
    g.setColour (ready ? juce::Colours::white : dim);
    if (proc.isChopPlaying())
        g.fillRoundedRectangle (juce::Rectangle<float> (9.0f, 9.0f).withCentre (pa.getCentre()), 2.0f);
    else
    {
        juce::Path tri;
        const auto c = pa.getCentre();
        tri.addTriangle (c.x - 4.0f, c.y - 6.0f, c.x - 4.0f, c.y + 6.0f, c.x + 6.5f, c.y);
        g.fillPath (tri);
    }

    g.setColour (dim);
    g.setFont (font (10.5f, Weight::semibold).withExtraKerningFactor (0.08f));
    g.drawText ("CHOP", juce::Rectangle<int> (48, 0, 44, getHeight()), juce::Justification::centredLeft);

    auto area = r.withTrimmedLeft (96.0f).reduced (8.0f, 8.0f);

    if (rec != RecordState::off)
    {
        g.setColour (rec == RecordState::recording ? light : mute);
        g.setFont (font (13.5f, Weight::semibold));
        const auto t = rec == RecordState::armed ? juce::String ("Armed. Recording starts on your first pad hit.")
                                                 : "Recording  " + juce::String (recSeconds, 1) + " s.  Hit Record again to stop.";
        g.drawText (t, area, juce::Justification::centredLeft);
        return;
    }

    if (! ready)
    {
        g.setColour (mute);
        g.setFont (font (13.0f));
        juce::String t = "Hit Record, play the pads, and your chop lands here as its own WAV.";
        if (hasTake && (state == EditState::waiting || state == EditState::rendering))
            t = "Rendering your chop  " + juce::String (juce::roundToInt (progress * 100.0f)) + "%";
        else if (hasTake && state == EditState::failed)
            t = "Couldn't render the chop. Change a control to try again.";
        g.drawText (t, area, juce::Justification::centredLeft);
        return;
    }

    // The chop's waveform.
    const auto& p = *peaks;
    const float barW = 2.0f, gap = 1.0f;
    const int bars = (int) (area.getWidth() / (barW + gap));
    const float playX = area.getX() + (float) proc.getChopPosition() * area.getWidth();
    for (int b = 0; b < bars; ++b)
    {
        const size_t s = (size_t) ((double) b / bars * p.size());
        const size_t e = juce::jmax (s + 1, (size_t) ((double) (b + 1) / bars * p.size()));
        float m = 0.0f;
        for (size_t i = s; i < e && i < p.size(); ++i) m = juce::jmax (m, p[i]);
        const float h = juce::jmax (2.0f, std::pow (m, 0.8f) * area.getHeight());
        const float x = area.getX() + b * (barW + gap);
        g.setColour ((proc.isChopPlaying() && x > playX ? purple2.brighter (0.6f).withAlpha (0.4f) : purple2.brighter (0.6f)));
        g.fillRoundedRectangle (x, area.getCentreY() - h * 0.5f, barW, h, 1.0f);
    }
    if (proc.isChopPlaying())
    {
        g.setColour (light);
        g.fillRect (juce::Rectangle<float> (playX - 0.75f, area.getY() - 2.0f, 1.5f, area.getHeight() + 4.0f));
    }

    const juce::String hint = hover ? juce::String::fromUTF8 ("Drag the chop into your DAW  \xe2\x86\x92")
                                    : "Chop" + juce::String::fromUTF8 ("  \xc2\xb7  ") + juce::String (seconds, 1) + " s" + juce::String::fromUTF8 ("  \xc2\xb7  ") + "drag me";
    g.setFont (font (11.5f, Weight::semibold));
    const float tw = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), hint) + 22.0f;
    auto chipBox = juce::Rectangle<float> (tw, 22.0f).withPosition (r.getRight() - tw - 10.0f, r.getCentreY() - 11.0f);
    g.setColour (ink.withAlpha (0.82f));
    g.fillRoundedRectangle (chipBox, 11.0f);
    g.setColour (hover ? red.withAlpha (0.7f) : line2);
    g.drawRoundedRectangle (chipBox, 11.0f, 1.0f);
    g.setColour (hover ? light : mute);
    g.drawText (hint, chipBox, juce::Justification::centred);
}

void ChopLane::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging || e.getDistanceFromDragStart() < 6 || playArea().contains (e.getMouseDownPosition())) return;
    dragging = true;
    const auto file = proc.getChopDragFile();
    if (! file.existsAsFile()) return;
    juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this,
                                                                [safe = juce::Component::SafePointer<ChopLane> (this)]
                                                                { if (safe != nullptr) safe->repaint(); });
}

void ChopLane::mouseUp (const juce::MouseEvent& e)
{
    if (dragging) return;
    if (state == EditState::ready)
        proc.setChopPlaying (! proc.isChopPlaying() || ! playArea().contains (e.getPosition()));
}

// ================================================================== stems bar

void StemsBar::set (StemsState s, int m, float p, bool b)
{
    if (s == state && m == mask && std::abs (p - progress) < 0.002f && b == busy) return;
    state = s; mask = m; progress = p; busy = b;
    repaint();
}

void StemsBar::paint (juce::Graphics& g)
{
    g.setColour (dim);
    g.setFont (font (10.5f, Weight::semibold).withExtraKerningFactor (0.08f));
    g.drawText ("STEMS", juce::Rectangle<int> (0, 0, 70, getHeight()), juce::Justification::centredLeft);

    const auto mouse = getMouseXYRelative();

    if (state != StemsState::ready)
    {
        const auto b = splitButton().toFloat().reduced (0.5f);
        const bool working = state == StemsState::working;
        const bool over = isMouseOver() && b.contains (mouse.toFloat()) && ! working;
        g.setColour (over ? purple.withAlpha (0.7f) : ink2);
        g.fillRoundedRectangle (b, 9.0f);
        if (working)
        {
            g.setColour (red.withAlpha (0.5f));
            g.fillRoundedRectangle (b.withWidth (b.getWidth() * juce::jlimit (0.04f, 1.0f, progress)), 9.0f);
        }
        g.setColour (over ? red.withAlpha (0.6f) : line2);
        g.drawRoundedRectangle (b, 9.0f, 1.0f);
        g.setColour (light);
        g.setFont (font (13.0f, Weight::semibold));
        g.drawText (working ? "Splitting " + juce::String ((int) (progress * 100)) + "%" : juce::String ("Split stems"), b, juce::Justification::centred);

        g.setColour (dim);
        g.setFont (font (12.0f));
        g.drawText (state == StemsState::failed ? juce::String ("Didn't work that time. Click to try again.")
                                                : juce::String ("Drums, bass, melody, vocals, guitar and piano. Takes a few minutes; it runs in the background and is saved."),
                    getLocalBounds().withTrimmedLeft (splitButton().getRight() + 14), juce::Justification::centredLeft);
        return;
    }

    for (int i = 0; i < kNumStems; ++i)
    {
        const auto b = chip (i).toFloat().reduced (0.5f);
        const bool on = (mask >> i) & 1;
        const bool over = isMouseOver() && b.contains (mouse.toFloat());
        const auto c = Pad::colourFor (i * 2);
        g.setColour (on ? c.withAlpha (over ? 0.95f : 0.8f) : (over ? ink3.brighter (0.1f) : ink2));
        g.fillRoundedRectangle (b, 9.0f);
        g.setColour (on ? c.brighter (0.3f) : line2);
        g.drawRoundedRectangle (b, 9.0f, 1.0f);
        g.setColour (on ? juce::Colours::white : dim);
        g.setFont (font (13.0f, Weight::semibold));
        g.drawText (stemName (i), b, juce::Justification::centred);
    }

    g.setColour (dim);
    g.setFont (font (11.5f));
    g.drawText ("Click to mute" + dot2 + "right-click to solo", getLocalBounds().withTrimmedLeft (chip (kNumStems - 1).getRight() + 14),
                juce::Justification::centredLeft);
}

void StemsBar::mouseUp (const juce::MouseEvent& e)
{
    if (state != StemsState::ready)
    {
        if (state != StemsState::working && splitButton().contains (e.getPosition()) && onSplit) onSplit();
        return;
    }
    for (int i = 0; i < kNumStems; ++i)
    {
        if (! chip (i).contains (e.getPosition())) continue;
        int m = mask;
        if (e.mods.isPopupMenu())
            m = (m == (1 << i)) ? FlipSettings::allStems : (1 << i);  // solo, or un-solo
        else
            m ^= (1 << i);
        if (onMask) onMask (m);
        return;
    }
}

// ================================================================== pads

juce::Colour Pad::colourFor (int i)
{
    static const juce::Colour palette[] = { juce::Colour (0xffD42640), juce::Colour (0xffC2187A), juce::Colour (0xff8A2BE2),
                                            juce::Colour (0xff4B3FD9), juce::Colour (0xff1E7FD8), juce::Colour (0xff11A39A),
                                            juce::Colour (0xffE0A21A), juce::Colour (0xffE0611A) };
    return palette[(i % 8 + (i / 8) * 3) % 8];
}

void Pad::set (double cue, bool isLit)
{
    if ((cue >= 0.0) == hasCue && std::abs (cue - cueSeconds) < 1e-6 && isLit == lit) return;
    hasCue = cue >= 0.0;
    cueSeconds = cue;
    lit = isLit;
    repaint();
}

void Pad::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    const auto c = colourFor (pad);
    const bool over = isMouseOver();
    const bool on = lit || held;

    if (! hasCue)
    {
        g.setColour (ink2);
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (line2);
        g.drawRoundedRectangle (r, 8.0f, 1.0f);
    }
    else
    {
        g.setColour (on ? c.brighter (0.35f) : c.withMultipliedBrightness (over ? 0.85f : 0.62f));
        g.fillRoundedRectangle (r, 8.0f);
        if (on)
        {
            g.setColour (c.brighter (0.6f).withAlpha (0.55f));
            g.drawRoundedRectangle (r.reduced (1.0f), 7.0f, 2.0f);
        }
    }

    // Pad number, and where its chop point sits in the beat.
    g.setColour (hasCue ? juce::Colours::white.withAlpha (0.92f) : dim);
    g.setFont (font (12.5f, Weight::semibold));
    g.drawText (juce::String (pad + 1), r.reduced (9.0f, 6.0f), juce::Justification::topLeft);
    if (hasCue && cueSeconds >= 0.0)
    {
        g.setColour (juce::Colours::white.withAlpha (0.6f));
        g.setFont (font (10.5f));
        const int m = (int) (cueSeconds / 60.0);
        g.drawText (juce::String (m) + ":" + juce::String (cueSeconds - m * 60.0, 1).paddedLeft ('0', 4),
                    r.reduced (9.0f, 7.0f), juce::Justification::bottomLeft);
    }

    // Key label, like Serato's.
    auto k = juce::Rectangle<float> (18.0f, 18.0f).withPosition (r.getRight() - 24.0f, r.getBottom() - 24.0f);
    g.setColour (juce::Colours::black.withAlpha (hasCue ? 0.25f : 0.15f));
    g.fillRoundedRectangle (k, 4.0f);
    g.setColour (hasCue ? juce::Colours::white : dim);
    g.setFont (font (11.0f, Weight::semibold));
    g.drawText (key, k, juce::Justification::centred);
}

void Pad::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        juce::PopupMenu m;
        m.addItem (1, "Set chop point to the playhead");
        m.addItem (2, "Clear this pad", hasCue);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this),
                         [this, safe = juce::Component::SafePointer<Pad> (this)] (int result)
                         {
                             if (safe == nullptr) return;
                             const auto s = proc.snapshot();
                             if (result == 1)
                             {
                                 const double axis = proc.getPlayPosition() * s.lengthSeconds;
                                 proc.setCue (pad, s.flip.reverse ? s.lengthSeconds - axis : axis);
                             }
                             else if (result == 2)
                                 proc.setCue (pad, -1.0);
                         });
        return;
    }
    held = true;
    proc.padPressed (pad, true);
    repaint();
}

void Pad::mouseUp (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() || ! held) return;
    held = false;
    proc.padPressed (pad, false);
    repaint();
}
// ================================================================== editor

namespace
{
const char* const kPadKeys = "12345678QWERTYUI";
}

CrateEditor::CrateEditor (CrateProcessor& p) : juce::AudioProcessorEditor (p), proc (p)
{
    setLookAndFeel (&lnf);
    setWantsKeyboardFocus (true);

    link.setFont (font (14.5f));
    link.setIndents (14, 0);
    link.setJustification (juce::Justification::centredLeft);
    link.setTextToShowWhenEmpty ("Paste a YouTube link, or hit Grab to use the one you copied", dim);
    link.setSelectAllWhenFocused (true);
    link.onReturnKey = [this] { grabOrCancel(); };
    addAndMakeVisible (link);

    grabButton.onClick = [this] { grabOrCancel(); };
    grabButton.setTooltip ("Download the beat as a WAV and find its BPM and key");
    addAndMakeVisible (grabButton);

    menuButton.onClick = [this] { showMenu(); };
    menuButton.setTooltip ("Recent grabs, folders and settings");
    addAndMakeVisible (menuButton);

    bpmTile.onClick = [this] (const juce::MouseEvent&) { copyBpm(); };
    bpmTile.setTooltip ("Click to copy the BPM");
    keyTile.setTooltip ("Relative major and minor keys share the same notes, so either works for writing over it");
    camelotTile.setTooltip ("Camelot wheel: keys that sit next to each other blend cleanly");

    // ---- KEY / DETUNE and TEMPO
    keyControl.setTooltip ("KEY shifts the key in semitones without changing the tempo. Click DETUNE to fine tune in cents. "
                           "Use the arrows, drag up/down or scroll. Double-click to reset.");
    keyControl.onMode = [this] (bool detune) { detuneMode = detune; updateFlipControls(); };
    keyControl.onStep = [this] (int d, bool fine)
    {
        const bool detune = detuneMode;
        changeFlip ([d, fine, detune] (FlipSettings& f, double src)
        {
            if (! f.keyLock)
            {
                if (src > 0) f.targetBpm = f.outputBpm (src) * std::pow (2.0, d / 12.0); // record mode: key and speed move together
            }
            else if (detune) f.cents += d * (fine ? 1 : 5);
            else f.semitones += d;
        });
    };
    keyControl.onReset = [this]
    {
        const bool detune = detuneMode;
        changeFlip ([detune] (FlipSettings& f, double)
        {
            if (! f.keyLock) f.targetBpm = 0;
            else if (detune) f.cents = 0;
            else f.semitones = 0;
        });
    };

    tempoControl.setTooltip ("Change the tempo without changing the key. Arrows, drag or scroll (Shift for 0.1 BPM). "
                             "SYNC matches your project. Double-click the number to reset.");
    tempoControl.onStep = [this] (int d, bool fine)
    {
        changeFlip ([d, fine] (FlipSettings& f, double src)
        {
            if (src <= 0) return;
            const double step = fine ? 0.1 : 1.0;
            f.targetBpm = std::round ((f.outputBpm (src) + d * step) / step) * step;
        });
    };
    tempoControl.onReset = [this] { changeFlip ([] (FlipSettings& f, double) { f.targetBpm = 0; }); };
    tempoControl.onHalf = [this] { changeFlip ([] (FlipSettings& f, double src) { if (src > 0) f.targetBpm = f.outputBpm (src) / 2.0; }); };
    tempoControl.onDouble = [this] { changeFlip ([] (FlipSettings& f, double src) { if (src > 0) f.targetBpm = f.outputBpm (src) * 2.0; }); };
    tempoControl.onSync = [this]
    {
        const double host = proc.getHostBpm();
        if (host <= 0)
            return proc.showMessage ("Your DAW hasn't sent a tempo yet. Press play once, then hit SYNC.");
        changeFlip ([host] (FlipSettings& f, double) { f.targetBpm = host; });
    };

    keyLockSwitch.setTooltip ("On: key and tempo move separately. Off: it plays like a record, so faster also means higher.");
    keyLockSwitch.onClick = [this]
    {
        const bool on = keyLockSwitch.getToggleState();
        changeFlip ([on] (FlipSettings& f, double) { f.keyLock = on; f.semitones = 0; f.cents = 0; });
    };
    reverseSwitch.setTooltip ("Play the beat backwards");
    reverseSwitch.onClick = [this]
    {
        const bool on = reverseSwitch.getToggleState();
        changeFlip ([on] (FlipSettings& f, double) { f.reverse = on; });
    };
    resetButton.setTooltip ("Back to the original key, tempo and stems");
    resetButton.onClick = [this] { detuneMode = false; changeFlip ([] (FlipSettings& f, double) { f = FlipSettings(); }); };

    // ---- Stems
    stemsBar.setTooltip ("Split the beat into stems with Demucs, then mute or solo them. What you hear is what you drag.");
    stemsBar.onSplit = [this] { proc.splitStems(); };
    stemsBar.onMask = [this] (int mask) { changeFlip ([mask] (FlipSettings& f, double) { f.stemMask = mask; }); };

    wave.setTooltip ("Drag into your DAW's timeline or onto a sampler. Click to preview from that spot. Drag a numbered flag to move a chop point.");
    chopLane.setTooltip ("Your recorded chop. Click to play it, drag it into your DAW.");

    // ---- Pad toolbar
    findChopsButton.setTooltip ("Place the 16 chop points automatically");
    findChopsButton.onClick = [this] { showChopMenu(); };
    modeButton.setTooltip ("Hold: a pad plays while you hold it. One-shot: it plays on to the next chop point.");
    modeButton.onClick = [this] { proc.setPadMode (snap.padMode == PadMode::hold ? PadMode::oneShot : PadMode::hold); };
    recordButton.setTooltip ("Record a chop: hit Record, play the pads, hit Record again. It renders as its own WAV under the beat.");
    recordButton.onClick = [this] { proc.toggleRecord(); };
    quantizeSwitch.setTooltip ("Snap recorded hits to 1/16 notes at the tempo you're playing at");
    quantizeSwitch.onClick = [this] { proc.setQuantize (quantizeSwitch.getToggleState()); };
    clearButton.setTooltip ("Throw away the recorded chop");
    clearButton.onClick = [this] { proc.clearTake(); };

    playButton.onClick = [this] { proc.setPreviewPlaying (! proc.isPreviewPlaying()); };
    playButton.setTooltip ("Preview the beat");
    followSwitch.setToggleState (proc.getFollowHost(), juce::dontSendNotification);
    followSwitch.onClick = [this] { proc.setFollowHost (followSwitch.getToggleState()); };
    followSwitch.setTooltip ("While your DAW plays, Crate plays the beat from the song position, so you can write over it without dragging it in");

    for (int i = 0; i < kNumPads; ++i)
    {
        auto* pad = pads.add (new Pad (proc, i, juce::String::charToString (kPadKeys[i])));
        pad->setTooltip ("Pad " + juce::String (i + 1) + ": click or press " + juce::String::charToString (kPadKeys[i])
                         + " (MIDI note " + juce::MidiMessage::getMidiNoteName (48 + i, true, true, 3)
                         + "). Right-click to set its chop point.");
    }

    for (juce::Component* c : { (juce::Component*) &bpmTile, (juce::Component*) &keyTile, (juce::Component*) &camelotTile,
                                (juce::Component*) &keyControl, (juce::Component*) &tempoControl, (juce::Component*) &keyLockSwitch,
                                (juce::Component*) &reverseSwitch, (juce::Component*) &resetButton, (juce::Component*) &stemsBar,
                                (juce::Component*) &wave, (juce::Component*) &chopLane, (juce::Component*) &findChopsButton,
                                (juce::Component*) &modeButton, (juce::Component*) &recordButton, (juce::Component*) &quantizeSwitch,
                                (juce::Component*) &clearButton, (juce::Component*) &playButton, (juce::Component*) &followSwitch })
        addChildComponent (c);
    for (auto* pad : pads)
        addChildComponent (pad);

    setSize (kW, kH);
    refresh();
    startTimerHz (30);
}

CrateEditor::~CrateEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void CrateEditor::changeFlip (std::function<void (FlipSettings&, double)> edit)
{
    auto f = proc.getFlip();
    edit (f, proc.snapshot().sourceBpm());
    proc.setFlip (f);
}

void CrateEditor::resized()
{
    const int w = getWidth();

    // Header: logo, link, Grab, menu.
    menuButton.setBounds (w - kPad - 36, 14, 36, 32);
    grabButton.setBounds (menuButton.getX() - 10 - 110, 10, 110, 40);
    link.setBounds (150, 10, grabButton.getX() - 10 - 150, 40);

    // Track row: thumbnail + text on the left, three tiles on the right.
    const int tilesX = 560, tileW = (w - kPad - tilesX - 2 * 10) / 3;
    bpmTile.setBounds (tilesX, 96, tileW, 90);
    keyTile.setBounds (tilesX + tileW + 10, 96, tileW, 90);
    camelotTile.setBounds (tilesX + 2 * (tileW + 10), 96, tileW, 90);

    // Flip row.
    keyControl.setBounds (kPad, 198, 300, 56);
    tempoControl.setBounds (kPad + 312, 198, 298, 56);
    keyLockSwitch.setBounds (kPad + 628, 199, 130, 26);
    reverseSwitch.setBounds (kPad + 628, 228, 130, 26);
    resetButton.setBounds (w - kPad - 90, 209, 90, 34);

    stemsBar.setBounds (kPad, 266, w - 2 * kPad, 36);
    wave.setBounds (kPad, 310, w - 2 * kPad, 96);
    chopLane.setBounds (kPad, 414, w - 2 * kPad, 58);

    // Pad toolbar.
    int x = kPad;
    auto place = [&] (juce::Component& c, int width) { c.setBounds (x, 482, width, 32); x += width + 8; };
    place (findChopsButton, 116);
    place (modeButton, 104);
    place (recordButton, 96);
    place (quantizeSwitch, 112);
    place (clearButton, 70);
    followSwitch.setBounds (w - kPad - 196, 482, 196, 32);
    playButton.setBounds (followSwitch.getX() - 46, 480, 36, 36);

    // 2 x 8 pads.
    const int padW = (w - 2 * kPad - 7 * 8) / 8, padH = 58;
    for (int i = 0; i < pads.size(); ++i)
        pads[i]->setBounds (kPad + (i % 8) * (padW + 8), 526 + (i / 8) * (padH + 8), padW, padH);
}

void CrateEditor::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.fillAll (ink);
    {
        juce::ColourGradient glow (purple.withAlpha (0.55f), bounds.getRight(), 0.0f,
                                   purple.withAlpha (0.0f), bounds.getRight() - bounds.getWidth() * 0.75f, bounds.getHeight() * 0.45f, true);
        g.setGradientFill (glow);
        g.fillRect (bounds);
        juce::ColourGradient warm (red.withAlpha (0.12f), 0.0f, 0.0f, red.withAlpha (0.0f), bounds.getWidth() * 0.45f, 0.0f, true);
        g.setGradientFill (warm);
        g.fillRect (bounds);
    }

    // Header.
    {
        auto logoArea = juce::Rectangle<float> (kPad, 15.0f, 30.0f, 30.0f);
        juce::Path clip;
        clip.addRoundedRectangle (logoArea, 8.0f);
        g.saveState();
        g.reduceClipRegion (clip);
        g.drawImage (logo(), logoArea, juce::RectanglePlacement::stretchToFit);
        g.restoreState();

        g.setColour (light);
        g.setFont (font (20.0f, Weight::extrabold).withExtraKerningFactor (-0.02f));
        g.drawText ("Crate", kPad + 40, 14, 80, 32, juce::Justification::centredLeft);
    }

    // Progress + status line.
    {
        auto track = juce::Rectangle<float> (kPad, 62.0f, (float) getWidth() - 2 * kPad, 3.0f);
        if (snap.status.busy())
        {
            g.setColour (ink3);
            g.fillRoundedRectangle (track, 1.5f);
            juce::Rectangle<float> fill;
            if (snap.status.progress >= 0.0f)
                fill = track.withWidth (track.getWidth() * juce::jlimit (0.02f, 1.0f, snap.status.progress));
            else
            {
                const float t = (float) std::fmod (juce::Time::getMillisecondCounterHiRes() / 1100.0, 1.0);
                const float segW = track.getWidth() * 0.22f;
                fill = track.withX (track.getX() - segW + t * (track.getWidth() + segW)).withWidth (segW).getIntersection (track);
            }
            g.setGradientFill (juce::ColourGradient (red2, track.getX(), 0.0f, purple2.brighter (0.4f), track.getRight(), 0.0f, false));
            g.fillRoundedRectangle (fill, 1.5f);
        }

        g.setFont (font (12.5f, snap.status.stage == Stage::error ? Weight::semibold : Weight::regular));
        g.setColour (snap.status.stage == Stage::error ? red2 : (snap.status.busy() ? light : mute));
        g.drawFittedText (snap.status.message, kPad, 69, getWidth() - 2 * kPad, 18, juce::Justification::centredLeft, 1, 0.85f);
    }

    if (! snap.info.hasAudio() && snap.peaks == nullptr)
    {
        // Empty state.
        auto area = juce::Rectangle<int> (kPad, 100, getWidth() - 2 * kPad, getHeight() - 100 - kPad);
        g.setColour (ink2.withAlpha (0.6f));
        g.fillRoundedRectangle (area.toFloat(), 14.0f);
        {
            const float dash[] = { 5.0f, 5.0f };
            juce::Path outline, dashed;
            outline.addRoundedRectangle (area.toFloat().reduced (0.5f), 14.0f);
            juce::PathStrokeType (1.0f).createDashedStroke (dashed, outline, dash, 2);
            g.setColour (line2);
            g.fillPath (dashed);
        }
        const int top = area.getCentreY() - 110;
        auto logoArea = juce::Rectangle<float> (72.0f, 72.0f).withCentre ({ (float) area.getCentreX(), (float) top + 36.0f });
        juce::Path clip;
        clip.addRoundedRectangle (logoArea, 18.0f);
        g.saveState();
        g.reduceClipRegion (clip);
        g.drawImage (logo(), logoArea, juce::RectanglePlacement::stretchToFit);
        g.restoreState();

        g.setColour (light);
        g.setFont (font (21.0f, Weight::extrabold));
        g.drawText ("Dig up a beat.", area.withY (top + 86).withHeight (30), juce::Justification::centred);
        g.setColour (mute);
        g.setFont (font (14.0f));
        g.drawFittedText ("Paste a YouTube link and hit Grab. Crate saves it as a WAV and finds the BPM and key.\n"
                          "Then flip the key and tempo, split stems, chop it on the pads, and drag what you made into your project.",
                          area.withY (top + 124).withHeight (46).reduced (40, 0), juce::Justification::centredTop, 2);
        g.setColour (dim);
        g.setFont (font (12.0f));
        g.drawText ("WAVs land in  " + Tools::grabsDir().getFullPathName(), area.withY (area.getBottom() - 46).withHeight (20),
                    juce::Justification::centred);
        return;
    }

    // Thumbnail.
    auto thumbArea = juce::Rectangle<float> (kPad, 96.0f, 160.0f, 90.0f);
    {
        juce::Path clip;
        clip.addRoundedRectangle (thumbArea, 10.0f);
        g.saveState();
        g.reduceClipRegion (clip);
        if (thumb.isValid())
            g.drawImage (thumb, thumbArea, juce::RectanglePlacement::centred | juce::RectanglePlacement::fillDestination);
        else
        {
            g.setGradientFill (juce::ColourGradient (purple, thumbArea.getX(), thumbArea.getY(), ink3, thumbArea.getRight(), thumbArea.getBottom(), false));
            g.fillRect (thumbArea);
            g.drawImage (logo(), juce::Rectangle<float> (40.0f, 40.0f).withCentre (thumbArea.getCentre()), juce::RectanglePlacement::stretchToFit);
        }
        g.restoreState();
        g.setColour (line2);
        g.drawRoundedRectangle (thumbArea.reduced (0.5f), 10.0f, 1.0f);
    }

    // Title, channel, details, file name.
    auto info = juce::Rectangle<int> (kPad + 174, 94, 560 - 12 - (kPad + 174), 94);
    const auto title = snap.info.title.isNotEmpty() ? snap.info.title : snap.info.audioFile.getFileNameWithoutExtension();
    g.setColour (light);
    g.setFont (font (16.0f, Weight::semibold));
    const bool twoLines = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), title) > (float) info.getWidth();
    g.drawFittedText (title, info.removeFromTop (twoLines ? 42 : 22), juce::Justification::topLeft, 2, 0.9f);

    juce::StringArray meta;
    if (snap.info.uploader.isNotEmpty()) meta.add (snap.info.uploader);
    if (snap.analysis.hasKey()) meta.add ("orig. " + Analyzer::keyShort (snap.analysis.key));
    if (snap.analysis.hasBpm()) meta.add (Analyzer::formatBpm (snap.sourceBpm()) + " BPM");
    if (snap.info.durationSec > 0) meta.add (formatTime (snap.info.durationSec));
    g.setColour (mute);
    g.setFont (font (12.5f));
    g.drawFittedText (meta.joinIntoString (dot2), info.removeFromTop (20), juce::Justification::centredLeft, 1, 0.85f);

    if (snap.info.audioFile != juce::File())
    {
        auto chipRow = info.removeFromBottom (22);
        g.setFont (font (11.0f, Weight::semibold));
        const bool flipped = ! snap.flip.isNeutral (snap.sourceBpm());
        const auto name = ! flipped ? snap.info.audioFile.getFileName()
                        : (snap.editState == EditState::ready ? snap.editFile.getFileName() : juce::String ("Rendering the flipped WAV..."));
        const float tw = juce::jmin ((float) chipRow.getWidth(), juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), name) + 22.0f);
        auto chip = chipRow.toFloat().withWidth (tw);
        g.setColour (purple.withAlpha (0.45f));
        g.fillRoundedRectangle (chip, 11.0f);
        g.setColour (line2);
        g.drawRoundedRectangle (chip.reduced (0.5f), 11.0f, 1.0f);
        g.setColour (light.withAlpha (0.9f));
        g.drawFittedText (name, chip.toNearestInt().reduced (10, 0), juce::Justification::centredLeft, 1, 0.8f);
    }

    g.setColour (line);
    g.fillRect (kPad, 474 + 2, getWidth() - 2 * kPad, 1);
}

void CrateEditor::refresh()
{
    snap = proc.snapshot();
    lastVersion = snap.version;

    const bool loaded = snap.info.hasAudio() || snap.peaks != nullptr;
    for (auto* c : getChildren())
        if (c != &link && c != &grabButton && c != &menuButton && c != &tooltips)
            c->setVisible (loaded);

    grabButton.setButtonText (snap.status.busy() ? "Cancel" : "Grab");
    grabButton.setStyle (snap.status.busy() ? PillButton::Style::ghost : PillButton::Style::primary);

    if (snap.info.thumbFile != thumbFile)
    {
        thumbFile = snap.info.thumbFile;
        thumb = thumbFile.existsAsFile() ? juce::ImageFileFormat::loadFrom (thumbFile) : juce::Image();
    }

    const auto& a = snap.analysis;
    const auto& f = snap.flip;
    const double src = snap.sourceBpm();
    const double outBpm = f.outputBpm (src);
    const double semis = f.totalSemitones (src);
    int residual = 0;
    const int outKey = shiftedKey (a.key, semis, &residual);
    const bool tempoChanged = f.changesTempo (src);
    const bool keyChanged = std::abs (semis) > 0.004;

    // Tiles show what you'll get after the flip.
    const double host = proc.getHostBpm();
    juce::String bpmSub;
    if (! a.hasBpm())                 bpmSub = "no steady beat";
    else if (tempoChanged)            bpmSub = "was " + Analyzer::formatBpm (src);
    else if (a.bpmConfidence < 0.15)  bpmSub = "check by ear";
    else if (host > 0 && std::abs (host - outBpm) < 0.05) bpmSub = "same as project";
    else                              bpmSub = "click to copy";
    bpmTile.set (Analyzer::formatBpm (std::round (outBpm * 10.0) / 10.0), bpmSub, a.hasBpm() && ! tempoChanged && a.bpmConfidence < 0.15);

    if (a.hasKey())
    {
        juce::String sub;
        if (keyChanged) sub = "was " + Analyzer::keyShort (a.key) + (residual != 0 ? " " + juce::String (residual > 0 ? "+" : "") + juce::String (residual) + "c" : juce::String());
        else if (a.keyConfidence < 0.3 && a.altKey >= 0) sub = "or " + Analyzer::keyShort (a.altKey);
        else sub = "rel. " + Analyzer::keyShort (outKey < 12 ? 12 + (outKey + 9) % 12 : (outKey - 12 + 3) % 12);
        keyTile.set (Analyzer::keyShort (outKey), sub, false);
        camelotTile.set (Analyzer::camelot (outKey), camelotNeighbours (outKey));
    }
    else
    {
        keyTile.set ("?", "no clear key");
        camelotTile.set ("?", {});
    }

    updateFlipControls();

    // Stems.
    const bool splitting = snap.stemsState == StemsState::working;
    stemsBar.set (snap.stemsState, f.stemMask, splitting && snap.status.stage == Stage::separating ? snap.status.progress : 0.0f, snap.status.busy());

    // Main waveform chip.
    juce::String chip = "WAV" + dot2 + "drag me";
    bool canDrag = snap.info.hasAudio();
    if (! f.isNeutral (src))
    {
        switch (snap.editState)
        {
            case EditState::ready:     chip = "Flipped WAV" + dot2 + "drag me"; break;
            case EditState::rendering: chip = "Rendering  " + juce::String (juce::roundToInt (snap.editProgress * 100.0f)) + "%"; canDrag = false; break;
            case EditState::failed:    chip = "Render failed. Change a control to retry"; canDrag = false; break;
            case EditState::waiting:
            case EditState::none:      chip = "Rendering..."; canDrag = false; break;
        }
    }
    wave.setData (snap.peaks, f.reverse, chip, canDrag, snap.cues, snap.lengthSeconds, snap.activePad);
    chopLane.setData (snap.chopPeaks, snap.chopState, snap.editProgress, snap.recordState, snap.recordSeconds, snap.hasTake, snap.chopSeconds);

    // Pads + toolbar.
    for (int i = 0; i < kNumPads; ++i)
        pads[i]->set (snap.cues[(size_t) i], snap.activePad == i);
    modeButton.setButtonText (snap.padMode == PadMode::hold ? "Mode: Hold" : "Mode: One-shot");
    recordButton.setButtonText (snap.recordState == RecordState::off ? juce::String::fromUTF8 ("\xe2\x97\x8f Record")
                                : snap.recordState == RecordState::armed ? juce::String ("Armed") : juce::String ("Stop"));
    recordButton.setStyle (snap.recordState == RecordState::off ? PillButton::Style::ghost : PillButton::Style::primary);
    quantizeSwitch.setToggleState (snap.quantize, juce::dontSendNotification);
    clearButton.setEnabled (snap.hasTake);

    playButton.setPlaying (proc.isPreviewPlaying());
    followSwitch.setToggleState (proc.getFollowHost(), juce::dontSendNotification);
    repaint();
}

void CrateEditor::updateFlipControls()
{
    const auto& f = snap.flip;
    const auto& a = snap.analysis;
    const double src = snap.sourceBpm();
    const bool haveTempo = src > 0;
    if (! f.keyLock) detuneMode = false;

    auto signedText = [] (double v, int decimals)
    {
        if (std::abs (v) < 0.005) return juce::String ("0");
        return (v > 0 ? "+" : "") + (decimals == 0 ? juce::String (juce::roundToInt (v)) : juce::String (v, decimals));
    };

    const double semis = f.totalSemitones (src);
    const auto keyText = a.hasKey() ? Analyzer::keyShort (shiftedKey (a.key, semis)) : juce::String ("--");
    if (! f.keyLock)
        keyControl.set (keyText, signedText (semis, 1), "linked to tempo", false, f.changesPitch (src), true);
    else if (detuneMode)
        keyControl.set (keyText, signedText (f.cents, 0), "cents", true, f.cents != 0 || f.semitones != 0, false);
    else
        keyControl.set (keyText, signedText (f.semitones, 0), std::abs (f.semitones) == 1 ? "semitone" : "semitones",
                        false, f.semitones != 0 || f.cents != 0, false);

    if (haveTempo)
    {
        const double out = std::round (f.outputBpm (src) * 10.0) / 10.0;
        const double host = proc.getHostBpm();
        const bool synced = host > 0 && std::abs (f.outputBpm (src) - host) < 0.05;
        const auto sub = f.changesTempo (src) ? signedText ((f.tempoRatio (src) - 1.0) * 100.0, 1) + "%  from " + Analyzer::formatBpm (src)
                                              : juce::String ("original tempo");
        tempoControl.set (Analyzer::formatBpm (out), sub, f.changesTempo (src), synced, true);
    }
    else
        tempoControl.set ("--", "no BPM found", false, false, false);

    resetButton.setEnabled (! f.isNeutral (src) || f.cents != 0 || f.semitones != 0 || ! f.keyLock);
    keyLockSwitch.setToggleState (f.keyLock, juce::dontSendNotification);
    reverseSwitch.setToggleState (f.reverse, juce::dontSendNotification);
}

void CrateEditor::timerCallback()
{
    const double host = proc.getHostBpm();
    const bool previewing = proc.isPreviewPlaying();
    const bool chopPlaying = proc.isChopPlaying();

    if (proc.getVersion() != lastVersion || std::abs (host - lastHostBpm) > 0.001 || previewing != wasPreviewing
        || chopPlaying != wasChopPlaying || proc.snapshot().activePad != snap.activePad)
    {
        lastHostBpm = host;
        wasPreviewing = previewing;
        wasChopPlaying = chopPlaying;
        refresh();
        return;
    }

    if (snap.status.busy())
        repaint (0, 58, getWidth(), 32);
    if (previewing || (proc.getFollowHost() && proc.isHostPlaying()))
        wave.repaint();
    if (chopPlaying || snap.recordState == RecordState::recording)
    {
        if (snap.recordState == RecordState::recording) refresh();
        else chopLane.repaint();
    }
}

bool CrateEditor::keyPressed (const juce::KeyPress& key)
{
    if (link.hasKeyboardFocus (true))
        return false;
    const auto c = juce::CharacterFunctions::toUpperCase ((juce::juce_wchar) key.getKeyCode());
    for (int i = 0; i < kNumPads; ++i)
        if ((juce::juce_wchar) kPadKeys[i] == c)
        {
            if (! keyDown[(size_t) i])
            {
                keyDown[(size_t) i] = true;
                proc.padPressed (i, true);
            }
            return true;
        }
    if (key == juce::KeyPress::spaceKey)
    {
        proc.setPreviewPlaying (! proc.isPreviewPlaying());
        return true;
    }
    return false;
}

bool CrateEditor::keyStateChanged (bool isKeyDown)
{
    if (isKeyDown) return false;
    bool used = false;
    for (int i = 0; i < kNumPads; ++i)
    {
        if (! keyDown[(size_t) i]) continue;
        const int code = (int) kPadKeys[i];
        if (! juce::KeyPress::isKeyCurrentlyDown (code) && ! juce::KeyPress::isKeyCurrentlyDown (juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) code)))
        {
            keyDown[(size_t) i] = false;
            proc.padPressed (i, false);
            used = true;
        }
    }
    return used;
}

void CrateEditor::grabOrCancel()
{
    if (snap.status.busy())
    {
        proc.cancel();
        return;
    }

    auto pasted = link.getText().trim();
    if (pasted.isEmpty())
    {
        pasted = juce::SystemClipboard::getTextFromClipboard().trim();
        if (pasted.isNotEmpty())
            link.setText (pasted, false);
    }
    proc.grab (pasted);
}

void CrateEditor::copyBpm()
{
    const double out = snap.outputBpm();
    if (out <= 0) return;
    const auto text = Analyzer::formatBpm (std::round (out * 10.0) / 10.0);
    juce::SystemClipboard::copyTextToClipboard (text);
    proc.showMessage ("Copied " + text + " BPM.");
}

void CrateEditor::showChopMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader ("Place the 16 chop points");
    m.addItem (1, "On the hits (transients)");
    const bool bpm = snap.sourceBpm() > 0;
    m.addItem (2, "Every bar", bpm);
    m.addItem (3, "Every 2 beats", bpm);
    m.addItem (4, "Every beat", bpm);
    m.addSeparator();
    m.addItem (5, "Clear all pads");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&findChopsButton),
                     [this] (int r)
                     {
                         if (r == 1) proc.findChops (ChopMode::transients);
                         else if (r == 2) proc.findChops (ChopMode::bars);
                         else if (r == 3) proc.findChops (ChopMode::halfBars);
                         else if (r == 4) proc.findChops (ChopMode::beats);
                         else if (r == 5) for (int i = 0; i < kNumPads; ++i) proc.setCue (i, -1.0);
                     });
}

void CrateEditor::showMenu()
{
    juce::PopupMenu recentMenu;
    const auto recent = proc.getRecent();
    for (int i = 0; i < recent.size(); ++i)
    {
        const auto& r = recent.getReference (i);
        juce::String label = r.info.title.isNotEmpty() ? r.info.title : r.info.audioFile.getFileNameWithoutExtension();
        if (label.length() > 52) label = label.substring (0, 50) + "...";
        juce::StringArray tags;
        if (r.analysis.hasBpm()) tags.add (Analyzer::formatBpm (r.analysis.bpm));
        if (r.analysis.hasKey()) tags.add (Analyzer::keyShort (r.analysis.key));
        recentMenu.addItem (100 + i, label + (tags.isEmpty() ? juce::String() : "   " + tags.joinIntoString (dot1)),
                            r.info.audioFile.existsAsFile());
    }
    if (recent.isEmpty())
        recentMenu.addItem (99, "Nothing yet", false);

    juce::PopupMenu m;
    m.addSubMenu ("Recent grabs", recentMenu);
    m.addSeparator();
    m.addItem (1, "Open Crate Grabs folder");
    m.addItem (7, "Show this WAV in its folder", snap.info.audioFile.existsAsFile());
    m.addItem (2, "Copy the link");
    m.addSeparator();
    if (snap.analysis.hasBpm())
    {
        juce::PopupMenu tempoMenu;
        for (double t : { snap.analysis.bpm / 2.0, snap.analysis.bpm, snap.analysis.bpm * 2.0 })
            tempoMenu.addItem (200 + (int) std::lround (t * 10.0), Analyzer::formatBpm (t) + " BPM", true, std::abs (t - snap.sourceBpm()) < 0.01);
        m.addSubMenu ("The original is really at...", tempoMenu);
        m.addSeparator();
    }
    m.addItem (3, "Update yt-dlp");
    m.addItem (4, "Reinstall helpers");
    m.addItem (5, "Open the last grab's log");
    m.addSeparator();
    m.addItem (6, "About Crate");

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&menuButton).withMinimumWidth (230),
                     [this, recent] (int result)
                     {
                         if (result >= 200)
                             proc.setShownBpm (result / 10.0 - 20.0);
                         else if (result == 7)
                         {
                             const auto f = snap.editState == EditState::ready && snap.editFile.existsAsFile() ? snap.editFile : snap.info.audioFile;
                             if (f.existsAsFile()) f.revealToUser();
                         }
                         else if (result >= 100 && result - 100 < recent.size())
                             proc.reopen (recent[result - 100]);
                         else if (result == 1)
                         {
                             Tools::grabsDir().createDirectory();
                             Tools::grabsDir().startAsProcess();
                         }
                         else if (result == 2 && snap.info.url.isNotEmpty())
                         {
                             juce::SystemClipboard::copyTextToClipboard (snap.info.url);
                             proc.showMessage ("Copied the link.");
                         }
                         else if (result == 3) proc.updateHelpers();
                         else if (result == 4) proc.reinstallHelpers();
                         else if (result == 5)
                         {
                             auto log = Tools::crateDir().getChildFile ("last-grab.log");
                             if (log.existsAsFile()) log.startAsProcess();
                             else proc.showMessage ("No grabs logged yet.");
                         }
                         else if (result == 6)
                             proc.showMessage ("Crate " JUCE_APPLICATION_VERSION_STRING
                                               ". Uses yt-dlp, FFmpeg and Deno. Only grab beats you have the right to use.");
                     });
}

} // namespace crate
