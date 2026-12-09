#include "PluginEditor.h"
#include "Tools.h"

namespace crate
{

using namespace theme;

namespace
{
constexpr int M = 16;   // margin

juce::String formatTime (double seconds, bool tenths = false)
{
    if (seconds < 0) return "--";
    const int m = (int) (seconds / 60.0);
    if (tenths) return juce::String (m) + ":" + juce::String (seconds - m * 60.0, 2).paddedLeft ('0', 5);
    const int s = (int) std::lround (seconds);
    return juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2);
}

juce::String signedText (double v, int decimals)
{
    if (std::abs (v) < 0.005) return "0";
    return (v > 0 ? "+" : "") + (decimals == 0 ? juce::String (juce::roundToInt (v)) : juce::String (v, decimals));
}

juce::String camelotNeighbours (int key)
{
    if (key < 0) return {};
    const auto c = Analyzer::camelot (key);
    const int n = c.dropLastCharacters (1).getIntValue();
    const auto letter = c.getLastCharacters (1);
    const auto other = letter == "A" ? "B" : "A";
    return "mixes with " + juce::String ((n + 10) % 12 + 1) + letter + ", " + juce::String (n % 12 + 1) + letter + ", " + juce::String (n) + other;
}

// Lows red, mids violet, highs lavender: the colour of a slice of waveform.
juce::Colour bandColour (const WaveDetail::Bin& b)
{
    // Squared so whichever band dominates shows its colour clearly.
    const float lo = b.low * b.low, mi = (b.mid * 1.5f) * (b.mid * 1.5f), hi = (b.high * 3.0f) * (b.high * 3.0f);
    const float sum = lo + mi + hi;
    if (sum <= 1e-12f) return midBand;
    const float wl = lo / sum, wm = mi / sum, wh = hi / sum;
    auto mix = [&] (juce::uint8 a, juce::uint8 b2, juce::uint8 c) { return (juce::uint8) juce::jlimit (0.0f, 255.0f, a * wl + b2 * wm + c * wh); };
    return juce::Colour (mix (red2.getRed(), midBand.getRed(), light.getRed()),
                         mix (red2.getGreen(), midBand.getGreen(), light.getGreen()),
                         mix (red2.getBlue(), midBand.getBlue(), light.getBlue()));
}

// Draws the waveform between two axis times into r (mirrored around the middle).
void drawWave (juce::Graphics& g, const WaveDetail& w, juce::Rectangle<float> r, double axisStart, double axisLen,
               bool reversed, double length, float alpha, bool coloured)
{
    if (w.bins.empty() || axisLen <= 0) return;
    const int cols = (int) r.getWidth();
    const float mid = r.getCentreY(), half = r.getHeight() * 0.5f;
    for (int x = 0; x < cols; ++x)
    {
        double a0 = axisStart + axisLen * x / cols, a1 = axisStart + axisLen * (x + 1) / cols;
        if (a1 <= 0 || a0 >= length) continue;
        double s0 = reversed ? length - a1 : a0, s1 = reversed ? length - a0 : a1;
        const auto b = w.range (s0, s1);
        const float h = juce::jmax (0.6f, std::pow (b.peak, 0.8f) * half);
        g.setColour ((coloured ? bandColour (b) : light).withAlpha (alpha));
        g.fillRect (r.getX() + (float) x, mid - h, 1.0f, h * 2.0f);
    }
}

juce::String sliceName (double beats)
{
    if (beats <= 0.26) return "1/16";
    if (beats <= 0.51) return "1/8";
    if (beats <= 1.01) return "1 beat";
    if (beats <= 2.01) return "2 beats";
    if (beats <= 4.01) return "1 bar";
    if (beats <= 8.01) return "2 bars";
    return "4 bars";
}

// Small vector icons for the icon-only keys.
void iconUndo (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, bool redo)
{
    juce::Path p;
    const auto ctr = r.getCentre();
    p.addCentredArc (ctr.x, ctr.y + 1.0f, 6.5f, 6.0f, 0.0f, redo ? -2.3f : 2.3f, redo ? 1.2f : -1.2f, true);
    g.setColour (c);
    g.strokePath (p, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    const float ax = redo ? ctr.x + 5.0f : ctr.x - 5.0f, ay = ctr.y - 4.6f;
    juce::Path head;
    if (redo) head.addTriangle (ax + 3.4f, ay, ax - 1.6f, ay - 3.4f, ax - 1.6f, ay + 3.4f);
    else      head.addTriangle (ax - 3.4f, ay, ax + 1.6f, ay - 3.4f, ax + 1.6f, ay + 3.4f);
    g.fillPath (head);
}
} // namespace

// ================================================================== keys

void KeyButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f, 0.5f).withTrimmedBottom (1.5f);
    const bool on = getToggleState();
    const bool enabled = isEnabled();
    const float radius = 6.0f;

    juce::Colour base = plate2;
    if (style == Style::primary) base = over && enabled ? red2 : red;
    if (lit) base = red.darker (0.25f);
    if (over && enabled && style != Style::primary && ! lit) base = base.brighter (0.12f);
    drawRaised (g, r, radius, enabled ? base : base.withMultipliedSaturation (0.5f).darker (0.2f), down);

    auto content = r;
    if (down) content.translate (0.0f, 0.5f);
    juce::Colour textColour = style == Style::primary || lit ? juce::Colours::white : (on ? light : mute);
    if (over && enabled && style == Style::plain) textColour = light;
    if (! enabled) textColour = dim.withAlpha (0.6f);

    if (style == Style::led)
    {
        auto led = juce::Rectangle<float> (6.0f, 6.0f).withCentre ({ content.getX() + 13.0f, content.getCentreY() });
        if (on)
        {
            g.setColour (red2.withAlpha (0.35f));
            g.fillEllipse (led.expanded (3.5f));
            g.setColour (juce::Colour (0xffFF5A70));
        }
        else g.setColour (groove);
        g.fillEllipse (led);
        g.setColour (juce::Colours::black.withAlpha (0.4f));
        g.drawEllipse (led, 0.8f);
        content.removeFromLeft (22.0f);
    }

    if (icon)
    {
        icon (g, content, textColour);
        return;
    }
    g.setColour (textColour);
    g.setFont (font (style == Style::primary ? 14.0f : 13.0f, Weight::semibold));
    g.drawFittedText (getButtonText(), content.toNearestInt().reduced (style == Style::led ? 2 : 6, 0),
                      style == Style::led ? juce::Justification::centredLeft : juce::Justification::centred, 1, 0.85f);
}

void Segmented::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    drawRecessed (g, r.withTrimmedBottom (1.0f), 7.0f, groove);
    const float w = r.getWidth() / (float) items.size();
    const auto mouse = getMouseXYRelative();
    for (int i = 0; i < items.size(); ++i)
    {
        auto seg = juce::Rectangle<float> (r.getX() + i * w, r.getY(), w, r.getHeight() - 1.0f).reduced (3.0f);
        const bool sel = i == selected;
        const bool over = isMouseOver() && seg.contains (mouse.toFloat());
        if (sel)
        {
            drawRaised (g, seg, 5.0f, plate2.brighter (0.08f));
            g.setColour (red2);
            g.fillRoundedRectangle (seg.withTrimmedLeft (seg.getWidth() * 0.3f).withTrimmedRight (seg.getWidth() * 0.3f)
                                       .withY (seg.getBottom() - 3.0f).withHeight (2.0f), 1.0f);
        }
        g.setColour (sel ? light : (over ? light.withAlpha (0.8f) : dim));
        g.setFont (font (12.5f, Weight::semibold));
        g.drawText (items[i], seg.withTrimmedBottom (2.0f), juce::Justification::centred);
    }
}

void Segmented::mouseUp (const juce::MouseEvent& e)
{
    if (! getLocalBounds().contains (e.getPosition()) || items.isEmpty()) return;
    const int i = juce::jlimit (0, items.size() - 1, e.x * items.size() / juce::jmax (1, getWidth()));
    if (onChange) onChange (i);
}

// ================================================================== knob

void Knob::set (float n, const juce::String& t, bool enabled, bool c)
{
    n = juce::jlimit (0.0f, 1.0f, n);
    if (std::abs (n - value) < 1e-5f && t == text && enabled == live && c == changed) return;
    value = n; text = t; live = enabled; changed = c;
    repaint();
}

void Knob::paint (juce::Graphics& g)
{
    const float d = 42.0f;
    auto k = juce::Rectangle<float> (d, d).withCentre ({ getWidth() * 0.5f, 4.0f + d * 0.5f });
    const float a0 = juce::MathConstants<float>::pi * 1.25f, a1 = juce::MathConstants<float>::pi * 2.75f;
    const float av = a0 + (a1 - a0) * value;
    const auto c = k.getCentre();
    const float rad = d * 0.5f + 1.0f;

    juce::Path track;
    track.addCentredArc (c.x, c.y, rad, rad, 0.0f, a0, a1, true);
    g.setColour (groove);
    g.strokePath (track, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    if (live)
    {
        const float from = centred ? (a0 + a1) * 0.5f : a0;
        if (std::abs (av - from) > 0.01f)
        {
            juce::Path arc;
            arc.addCentredArc (c.x, c.y, rad, rad, 0.0f, juce::jmin (from, av), juce::jmax (from, av), true);
            g.setColour (red2);
            g.strokePath (arc, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }

    // The cap.
    auto cap = k.reduced (5.0f);
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.fillEllipse (cap.translated (0.0f, 1.5f));
    g.setGradientFill (juce::ColourGradient (plate2.brighter (0.25f), cap.getX(), cap.getY(), plate2.darker (0.3f), cap.getRight(), cap.getBottom(), false));
    g.fillEllipse (cap);
    g.setColour (light.withAlpha (0.1f));
    g.drawEllipse (cap.reduced (0.5f), 1.0f);
    const float ir = cap.getWidth() * 0.5f - 4.0f;
    g.setColour (live ? light : dim);
    g.drawLine (c.x + std::sin (av) * 4.0f, c.y - std::cos (av) * 4.0f, c.x + std::sin (av) * ir, c.y - std::cos (av) * ir, 2.0f);

    g.setColour (! live ? dim : (changed ? light : mute));
    g.setFont (font (15.5f, Weight::display));
    g.drawText (live ? text : juce::String ("--"), 0, (int) (k.getBottom() + 3.0f), getWidth(), 16, juce::Justification::centred);
    g.setColour (dim);
    g.setFont (font (11.5f, Weight::semibold));
    g.drawText (caption, 0, (int) (k.getBottom() + 19.0f), getWidth(), 15, juce::Justification::centred);
}

void Knob::mouseDown (const juce::MouseEvent&)
{
    if (! live) return;
    dragStartValue = value;
    if (onGestureStart) onGestureStart();
}

void Knob::mouseDrag (const juce::MouseEvent& e)
{
    if (! live) return;
    const float speed = e.mods.isShiftDown() ? 0.0012f : 0.006f;
    const float v = juce::jlimit (0.0f, 1.0f, dragStartValue - e.getDistanceFromDragStartY() * speed);
    if (std::abs (v - value) > 1e-6f)
    {
        value = v;
        if (onChange) onChange (v);
        repaint();
    }
}

void Knob::mouseDoubleClick (const juce::MouseEvent&)
{
    if (live && onReset) onReset();
}

void Knob::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (! live) return;
    const auto now = juce::Time::getMillisecondCounter();
    if (onGestureStart && now - lastWheel > 700) onGestureStart();   // one undo step per scroll, not per notch
    lastWheel = now;
    value = juce::jlimit (0.0f, 1.0f, value + (w.deltaY > 0 ? 1.0f : -1.0f) * (e.mods.isShiftDown() ? 0.005f : 0.025f));
    if (onChange) onChange (value);
    repaint();
}

// ================================================================== key / tempo boxes

namespace
{
void drawTriangle (juce::Graphics& g, juce::Rectangle<float> r, bool up)
{
    juce::Path p;
    const auto c = r.getCentre();
    const float w = 6.0f, h = 5.5f;
    if (up) p.addTriangle (c.x - w, c.y + h * 0.5f, c.x + w, c.y + h * 0.5f, c.x, c.y - h * 0.5f);
    else    p.addTriangle (c.x - w, c.y - h * 0.5f, c.x + w, c.y - h * 0.5f, c.x, c.y + h * 0.5f);
    g.fillPath (p);
}
} // namespace

void NudgeBox::paintBox (juce::Graphics& g, bool changed)
{
    const auto b = getLocalBounds().toFloat().withTrimmedBottom (1.0f);
    drawRecessed (g, b, 8.0f);
    if (changed)
    {
        g.setColour (red2.withAlpha (0.8f));
        g.drawRoundedRectangle (b.reduced (0.75f), 8.0f, 1.5f);
    }
}

void NudgeBox::paintArrows (juce::Graphics& g)
{
    const auto a = arrowArea().toFloat();
    const auto mouse = getMouseXYRelative().toFloat();
    const bool over = isMouseOver() && live && a.contains (mouse);
    g.setColour (line);
    g.fillRect (a.withWidth (1.0f).withX (a.getX() - 3.0f));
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
    if (wantDetune && linked) return true;
    if (onMode) onMode (wantDetune);
    return true;
}

void KeyControl::paint (juce::Graphics& g)
{
    paintBox (g, changed);
    const auto l = labelArea();
    g.setFont (font (12.0f, Weight::semibold));
    g.setColour (! detune ? red2.brighter (0.3f) : dim);
    g.drawText ("Key", l.withHeight (l.getHeight() / 2), juce::Justification::centredLeft);
    g.setColour (linked ? dim.withAlpha (0.45f) : (detune ? red2.brighter (0.3f) : dim));
    g.drawText ("Detune", l.withTrimmedTop (l.getHeight() / 2), juce::Justification::centredLeft);

    auto valueArea = getLocalBounds().withTrimmedLeft (72).withTrimmedRight (36);
    g.setColour (keyText);
    g.setFont (font (34.0f, Weight::displayBold));
    g.drawText (key, valueArea.removeFromLeft (64), juce::Justification::centredLeft);

    g.setColour (changed ? light : mute);
    g.setFont (font (26.0f, Weight::display));
    g.drawText (shift, valueArea.withTrimmedBottom (13), juce::Justification::centredRight);
    g.setColour (dim);
    g.setFont (font (10.5f));
    g.drawText (unit, valueArea.withTrimmedTop (valueArea.getHeight() - 18).withTrimmedBottom (4), juce::Justification::centredRight);
    paintArrows (g);
}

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
    auto valueArea = juce::Rectangle<int> (12, 0, 90, getHeight());
    g.setColour (! live ? dim : (changed ? light : mute));
    g.setFont (font (34.0f, Weight::displayBold));
    g.drawText (bpm, valueArea.withTrimmedBottom (12), juce::Justification::centredLeft);
    g.setColour (dim);
    g.setFont (font (10.5f));
    g.drawText (sub, valueArea.withTrimmedTop (getHeight() - 19).withTrimmedBottom (4), juce::Justification::centredLeft);
    paintArrows (g);

    const auto mouse = getMouseXYRelative();
    auto button = [&] (juce::Rectangle<int> r, const juce::String& text, bool litUp, float size)
    {
        const bool over = isMouseOver() && live && r.contains (mouse);
        drawRaised (g, r.toFloat(), 5.0f, litUp ? red : (over ? plate2.brighter (0.15f) : plate2));
        g.setColour (! live ? dim : (litUp ? juce::Colours::white : (over ? light : mute)));
        g.setFont (font (size, Weight::semibold));
        g.drawText (text, r, juce::Justification::centred);
    };
    button (syncArea(), "Sync", synced, 13.0f);
    button (doubleArea(), juce::String::fromUTF8 ("\xc3\x97" "2"), false, 11.5f);
    button (halfArea(), juce::String::fromUTF8 ("\xc2\xbd"), false, 12.5f);
}

// ================================================================== deck display

void DeckDisplay::set (const Snapshot& s, const juce::Image& image, double host)
{
    thumb = image;
    title = s.info.title.isNotEmpty() ? s.info.title : s.info.audioFile.getFileNameWithoutExtension();

    juce::StringArray m;
    if (s.info.uploader.isNotEmpty()) m.add (s.info.uploader);
    if (s.analysis.hasKey()) m.add ("Originally " + Analyzer::keyShort (s.analysis.key));
    if (s.analysis.hasBpm()) m.add ("at " + Analyzer::formatBpm (s.sourceBpm()) + " BPM");
    if (s.info.durationSec > 0) m.add (formatTime (s.info.durationSec));
    meta = m.joinIntoString ("    ");

    const auto& f = s.flip;
    const double src = s.sourceBpm();
    const bool flipped = ! f.isNeutral (src);
    fileName = ! flipped ? s.info.audioFile.getFileName()
             : (s.editState == EditState::ready ? s.editFile.getFileName() : juce::String ("Rendering the flipped WAV..."));

    const auto& a = s.analysis;
    const double outBpm = f.outputBpm (src);
    const double semis = f.totalSemitones (src);
    int residual = 0;
    const int outKey = shiftedKey (a.key, semis, &residual);
    bpmChanged = f.changesTempo (src);
    keyChanged = std::abs (semis) > 0.004;

    bpmText = a.hasBpm() ? Analyzer::formatBpm (std::round (outBpm * 10.0) / 10.0) : juce::String ("--");
    bpmWarn = false;
    if (! a.hasBpm())                 bpmSub = "No steady beat";
    else if (bpmChanged)              bpmSub = "Was " + Analyzer::formatBpm (src);
    else if (a.bpmConfidence < 0.15) { bpmSub = "Check it by ear"; bpmWarn = true; }
    else if (host > 0 && std::abs (host - outBpm) < 0.05) bpmSub = "Same as your project";
    else                              bpmSub = "Click to copy";

    if (a.hasKey())
    {
        keyText = Analyzer::keyShort (outKey);
        if (keyChanged) keySub = "Was " + Analyzer::keyShort (a.key) + (residual != 0 ? " " + signedText (residual, 0) + "c" : juce::String());
        else if (a.keyConfidence < 0.3 && a.altKey >= 0) keySub = "Or " + Analyzer::keyShort (a.altKey);
        else keySub = "Relative " + Analyzer::keyShort (outKey < 12 ? 12 + (outKey + 9) % 12 : (outKey - 12 + 3) % 12);
        camText = Analyzer::camelot (outKey);
        camSub = camelotNeighbours (outKey);
    }
    else
    {
        keyText = "?"; keySub = "No clear key"; camText = "?"; camSub = {};
    }
    repaint();
}

void DeckDisplay::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    drawRecessed (g, r.withTrimmedBottom (1.0f), 10.0f);

    // Artwork.
    auto art = juce::Rectangle<float> (6.0f, 6.0f, (r.getHeight() - 13.0f) * 16.0f / 9.0f, r.getHeight() - 13.0f);
    {
        juce::Path clip;
        clip.addRoundedRectangle (art, 6.0f);
        g.saveState();
        g.reduceClipRegion (clip);
        if (thumb.isValid())
            g.drawImage (thumb, art, juce::RectanglePlacement::centred | juce::RectanglePlacement::fillDestination);
        else
        {
            g.setGradientFill (juce::ColourGradient (purple, art.getX(), art.getY(), ink3, art.getRight(), art.getBottom(), false));
            g.fillRect (art);
            g.drawImage (logo(), juce::Rectangle<float> (34.0f, 34.0f).withCentre (art.getCentre()), juce::RectanglePlacement::stretchToFit);
        }
        g.restoreState();
    }

    // Title and details.
    auto text = juce::Rectangle<int> ((int) art.getRight() + 16, 10, (int) (bpmArea().getX() - art.getRight() - 32), (int) r.getHeight() - 20);
    g.setColour (light);
    g.setFont (font (16.5f, Weight::semibold));
    g.drawFittedText (title, text.removeFromTop (24), juce::Justification::centredLeft, 1, 0.8f);
    g.setColour (mute);
    g.setFont (font (12.5f));
    g.drawFittedText (meta, text.removeFromTop (20), juce::Justification::centredLeft, 1, 0.85f);
    text.removeFromTop (8);
    auto fileRow = text.removeFromTop (22).toFloat();
    g.setFont (font (11.5f, Weight::semibold));
    const float tw = juce::jmin (fileRow.getWidth(), juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), fileName) + 30.0f);
    auto chipBox = fileRow.withWidth (tw);
    g.setColour (purple.withAlpha (0.5f));
    g.fillRoundedRectangle (chipBox, 4.0f);
    // a tiny waveform glyph: this is a file you can drag
    g.setColour (red2);
    for (int i = 0; i < 4; ++i)
    {
        const float h = (float) (i % 2 == 0 ? 8 : 12);
        g.fillRect (chipBox.getX() + 8.0f + i * 3.0f, chipBox.getCentreY() - h * 0.5f, 1.6f, h);
    }
    g.setColour (light.withAlpha (0.9f));
    g.drawFittedText (fileName, chipBox.toNearestInt().withTrimmedLeft (24).withTrimmedRight (8), juce::Justification::centredLeft, 1, 0.8f);

    // Readouts.
    auto readout = [&] (juce::Rectangle<int> area, const juce::String& caption, const juce::String& value, const juce::String& sub,
                        juce::Colour valueColour, bool warn, bool hot)
    {
        g.setColour (line);
        g.fillRect (area.getX(), area.getY() + 12, 1, area.getHeight() - 24);
        auto inner = area.reduced (16, 10);
        g.setColour (dim);
        g.setFont (font (11.5f, Weight::semibold));
        g.drawText (caption, inner.removeFromTop (15), juce::Justification::centredLeft);
        g.setColour (valueColour);
        g.setFont (font (value.length() > 5 ? 36.0f : 44.0f, Weight::displayBold));
        g.drawText (value, inner.removeFromTop (44), juce::Justification::centredLeft);
        if (hot)
        {
            g.setColour (red2);
            g.fillEllipse (juce::Rectangle<float> (5.0f, 5.0f).withPosition ((float) area.getRight() - 16.0f, (float) area.getY() + 16.0f));
        }
        g.setColour (warn ? red2.brighter (0.3f) : mute);
        g.setFont (font (11.0f));
        g.drawFittedText (sub, inner, juce::Justification::topLeft, 1, 0.8f);
    };
    const bool overBpm = isMouseOver() && bpmArea().contains (getMouseXYRelative());
    readout (bpmArea(), "BPM", bpmText, bpmSub, overBpm ? juce::Colours::white : light, bpmWarn, bpmChanged);
    readout (bpmArea().translated (128, 0), "Key", keyText, keySub, theme::keyText, false, keyChanged);
    readout (bpmArea().translated (256, 0).withWidth (128), "Camelot", camText, camSub, light, false, false);
}

void DeckDisplay::mouseMove (const juce::MouseEvent& e)
{
    setMouseCursor (bpmArea().contains (e.getPosition()) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    repaint (bpmArea());
}

void DeckDisplay::mouseUp (const juce::MouseEvent& e)
{
    if (bpmArea().contains (e.getPosition()) && onCopyBpm) onCopyBpm();
}

// ================================================================== stems

void StemsBar::set (StemsState s, int m, float p)
{
    if (s == state && m == mask && std::abs (p - progress) < 0.002f) return;
    state = s; mask = m; progress = p;
    repaint();
}

void StemsBar::paint (juce::Graphics& g)
{
    g.setColour (dim);
    g.setFont (font (12.0f, Weight::semibold));
    g.drawText ("Stems", juce::Rectangle<int> (0, 0, 56, getHeight()), juce::Justification::centredLeft);
    const auto mouse = getMouseXYRelative();

    if (state != StemsState::ready)
    {
        const auto b = splitButton().toFloat();
        const bool working = state == StemsState::working;
        const bool over = isMouseOver() && b.contains (mouse.toFloat()) && ! working;
        drawRaised (g, b.withTrimmedBottom (1.0f), 6.0f, over ? plate2.brighter (0.12f) : plate2, working);
        if (working)
        {
            auto bar = b.reduced (5.0f).withTrimmedBottom (1.0f).withY (b.getBottom() - 7.0f).withHeight (2.5f);
            g.setColour (groove);
            g.fillRoundedRectangle (bar, 1.0f);
            g.setColour (red2);
            g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.03f, 1.0f, progress)), 1.0f);
        }
        g.setColour (light);
        g.setFont (font (13.0f, Weight::semibold));
        g.drawText (working ? "Splitting  " + juce::String ((int) (progress * 100)) + "%" : juce::String ("Split stems"),
                    b.withTrimmedBottom (working ? 4.0f : 1.0f), juce::Justification::centred);
        g.setColour (dim);
        g.setFont (font (12.0f));
        g.drawText (state == StemsState::failed ? juce::String ("That didn't work. Click to try again.")
                                                : juce::String ("Drums, bass, melody, vocals, guitar and piano. Runs in the background and is saved."),
                    getLocalBounds().withTrimmedLeft (splitButton().getRight() + 14), juce::Justification::centredLeft);
        return;
    }

    for (int i = 0; i < kNumStems; ++i)
    {
        const auto b = chip (i).toFloat();
        const bool on = (mask >> i) & 1;
        const bool over = isMouseOver() && b.contains (mouse.toFloat());
        const auto c = Pad::colourFor (i * 2);
        drawRaised (g, b.withTrimmedBottom (1.0f), 6.0f, over ? plate2.brighter (0.12f) : plate2, ! on);
        auto led = juce::Rectangle<float> (b.getX() + 8.0f, b.getCentreY() - 2.0f, 12.0f, 3.0f);
        if (on)
        {
            g.setColour (c.withAlpha (0.35f));
            g.fillRoundedRectangle (led.expanded (2.5f), 3.0f);
            g.setColour (c.brighter (0.3f));
        }
        else g.setColour (groove);
        g.fillRoundedRectangle (led, 1.5f);
        g.setColour (on ? light : dim);
        g.setFont (font (12.5f, Weight::semibold));
        g.drawText (stemName (i), b.withTrimmedLeft (24.0f).withTrimmedBottom (1.0f), juce::Justification::centredLeft);
    }
    g.setColour (dim);
    g.setFont (font (11.5f));
    g.drawText ("Click to mute, right-click to solo", getLocalBounds().withTrimmedLeft (chip (kNumStems - 1).getRight() + 14),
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
        if (e.mods.isPopupMenu()) m = (m == (1 << i)) ? FlipSettings::allStems : (1 << i);
        else m ^= (1 << i);
        if (onMask) onMask (m);
        return;
    }
}

// ================================================================== waveform

void WaveformView::setData (const Snapshot& s, const juce::String& c, bool drag)
{
    const bool newBeat = s.wave != wave && (wave == nullptr || std::abs (s.lengthSeconds - length) > 1e-6);
    wave = s.wave;
    pads = s.pads;
    selected = s.selectedPad;
    activeMask = s.activeMask;
    reversed = s.flip.reverse;
    length = s.lengthSeconds;
    bpm = s.sourceBpm();
    firstBeat = s.firstBeat;
    chip = c;
    canDrag = drag;
    if (newBeat || view.length <= 0 || view.length > length)
    {
        view.start = 0.0;
        view.length = length;
    }
    repaint();
}

float WaveformView::xFor (double s) const
{
    const auto p = plot();
    if (view.length <= 0) return p.getX();
    return p.getX() + (float) ((axisOf (s) - view.start) / view.length) * p.getWidth();
}

double WaveformView::secondsAt (float x) const
{
    const auto p = plot();
    const double axis = juce::jlimit (0.0, length, view.start + (double) (x - p.getX()) / p.getWidth() * view.length);
    return reversed ? length - axis : axis;
}

WaveformView::Hit WaveformView::hitTest (juce::Point<float> pt) const
{
    const auto p = plot();
    // Selected pad first, so it can always be grabbed.
    for (int k = -1; k < kNumPads; ++k)
    {
        const int i = k < 0 ? selected : k;
        if (k >= 0 && i == selected) continue;
        const auto& pad = pads[(size_t) i];
        if (pad.empty()) continue;
        const float x = xFor (pad.start);
        const float flagX = reversed ? x - 17.0f : x;
        if (pt.y < p.getY() && pt.x >= flagX - 2.0f && pt.x <= flagX + 19.0f) return { i, false };
        if (pad.hasEnd() && pt.y > p.getBottom())
        {
            const float ex = xFor (pad.end);
            if (std::abs (pt.x - ex) < 9.0f) return { i, true };
        }
    }
    return {};
}

void WaveformView::paint (juce::Graphics& g)
{
    const auto p = plot();
    if (wave == nullptr || length <= 0) return;

    // Beat grid: bars brighter than beats, only when there's room to see them.
    if (bpm > 0 && firstBeat >= 0)
    {
        const double beat = 60.0 / bpm;
        const double pxPerBeat = p.getWidth() / view.length * beat;
        if (pxPerBeat > 5.0)
        {
            const double a0 = view.start, a1 = view.start + view.length;
            const double s0 = reversed ? length - a1 : a0, s1 = reversed ? length - a0 : a1;
            long k = (long) std::floor ((s0 - firstBeat) / beat);
            for (double t = firstBeat + k * beat; t <= s1; t += beat, ++k)
            {
                const bool bar = ((k % 4) + 4) % 4 == 0;
                if (! bar && pxPerBeat < 14.0) continue;
                g.setColour (light.withAlpha (bar ? 0.10f : 0.045f));
                g.fillRect (xFor (t), p.getY(), 1.0f, p.getHeight());
            }
        }
    }

    // Each pad's slice, tinted, when it has an end.
    for (int i = 0; i < kNumPads; ++i)
    {
        const auto& pad = pads[(size_t) i];
        if (pad.empty() || ! pad.hasEnd()) continue;
        const float x0 = xFor (pad.start), x1 = xFor (pad.end);
        g.setColour (Pad::colourFor (i).withAlpha (i == selected ? 0.16f : 0.08f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (juce::jmin (x0, x1), p.getY(), juce::jmax (x0, x1), p.getBottom()));
    }

    g.setColour (light.withAlpha (0.06f));
    g.fillRect (p.getX(), p.getCentreY(), p.getWidth(), 1.0f);
    drawWave (g, *wave, p.reduced (0.0f, 4.0f), view.start, view.length, reversed, length, 1.0f, true);

    // Chop points: a line and a numbered flag on top, a tab at the bottom for the end.
    for (int k = 0; k <= kNumPads; ++k)
    {
        const int i = k < kNumPads ? (k == selected ? -1 : k) : selected;   // selected drawn last, on top
        if (i < 0) continue;
        const auto& pad = pads[(size_t) i];
        if (pad.empty()) continue;
        const float x = xFor (pad.start);
        if (x < p.getX() - 20.0f || x > p.getRight() + 20.0f) continue;
        const auto c = Pad::colourFor (i);
        const bool sel = i == selected, on = (activeMask >> i) & 1;
        g.setColour (c.withAlpha (sel || on ? 1.0f : 0.6f));
        g.fillRect (juce::Rectangle<float> (x - (sel ? 0.5f : 0.0f), p.getY() - 2.0f, sel ? 2.0f : 1.0f, p.getHeight() + 2.0f));
        auto flag = juce::Rectangle<float> (reversed ? x - 17.0f : x, 2.0f, 17.0f, 16.0f);
        g.setColour (sel ? c.brighter (0.2f) : c.withMultipliedBrightness (0.85f));
        g.fillRoundedRectangle (flag, 2.5f);
        if (pad.favourite)
        {
            g.setColour (juce::Colours::white);
            g.fillEllipse (flag.getRight() - 5.0f, flag.getY() + 1.5f, 3.5f, 3.5f);
        }
        g.setColour (juce::Colours::white);
        g.setFont (font (13.0f, Weight::displayBold));
        g.drawText (juce::String (i + 1), flag, juce::Justification::centred);

        if (pad.hasEnd())
        {
            const float ex = xFor (pad.end);
            g.setColour (c.withAlpha (sel ? 0.9f : 0.5f));
            g.fillRect (ex, p.getY() + p.getHeight() * 0.55f, 1.0f, p.getHeight() * 0.45f);
            juce::Path tab;
            const float y = p.getBottom();
            if (reversed) tab.addTriangle (ex, y, ex + 9.0f, y + 6.0f, ex, y + 12.0f);
            else          tab.addTriangle (ex, y, ex - 9.0f, y + 6.0f, ex, y + 12.0f);
            g.fillPath (tab);
        }
    }

    // Playheads: the beat preview, and the pad that's playing.
    auto drawHead = [&] (double axis, juce::Colour c)
    {
        const float x = p.getX() + (float) ((axis - view.start) / view.length) * p.getWidth();
        if (x < p.getX() || x > p.getRight()) return;
        g.setColour (c.withAlpha (0.25f));
        g.fillRect (x - 2.0f, p.getY(), 5.0f, p.getHeight());
        g.setColour (c);
        g.fillRect (x - 0.5f, p.getY() - 2.0f, 1.5f, p.getHeight() + 4.0f);
    };
    const double pos = proc.getPlayPosition();
    if (proc.isPreviewPlaying() || (proc.getFollowHost() && proc.isHostPlaying()) || pos > 0.0005)
        drawHead (pos * length, light);
    if (proc.getShownPad() >= 0 && proc.getShownSeconds() >= 0)
        drawHead (axisOf (proc.getShownSeconds()), Pad::colourFor (proc.getShownPad()).brighter (0.5f));

    // Hint chip.
    const bool overFlag = hover.pad >= 0 || moving.pad >= 0;
    const bool over = isMouseOver();
    juce::String hintText = chip;
    if (overFlag) hintText = moving.end || hover.end ? "Drag to move where this pad stops" : "Drag to move this pad's start. Hold Shift to snap to the beat";
    else if (over && canDrag) hintText = "Drag into your DAW, click to play from here, scroll to zoom";
    if (view.length < length - 1e-6 && ! over) hintText = "Zoomed in. Double-click to see it all";
    g.setFont (font (11.5f, Weight::semibold));
    const float tw = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), hintText) + 20.0f;
    auto chipBox = juce::Rectangle<float> (tw, 20.0f).withPosition (p.getRight() - tw - 6.0f, p.getBottom() - 24.0f);
    g.setColour (glass.withAlpha (0.85f));
    g.fillRoundedRectangle (chipBox, 4.0f);
    g.setColour (over && canDrag && ! overFlag ? red2.withAlpha (0.8f) : line2);
    g.drawRoundedRectangle (chipBox.reduced (0.5f), 4.0f, 1.0f);
    g.setColour (over ? light : mute);
    g.drawText (hintText, chipBox, juce::Justification::centred);
}

void WaveformView::followPlayhead (double axis)
{
    if (view.length >= length - 1e-6) return;
    if (axis < view.start || axis > view.start + view.length)
    {
        view.start = juce::jlimit (0.0, length - view.length, axis - view.length * 0.1);
        if (onViewChanged) onViewChanged();
    }
}

void WaveformView::mouseMove (const juce::MouseEvent& e)
{
    hover = hitTest (e.position);
    setMouseCursor (hover.pad >= 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
    repaint();
}

void WaveformView::mouseDown (const juce::MouseEvent& e)
{
    dragging = false;
    moving = {};
    if (e.mods.isPopupMenu())
    {
        const double at = secondsAt (e.position.x);
        const int sel = selected;
        juce::PopupMenu m;
        m.addItem (1, "Start pad " + juce::String (sel + 1) + " here");
        m.addItem (2, "End pad " + juce::String (sel + 1) + " here", ! pads[(size_t) sel].empty() && at > pads[(size_t) sel].start);
        m.addItem (3, "Remove pad " + juce::String (sel + 1) + "'s end", pads[(size_t) sel].hasEnd());
        m.addSeparator();
        m.addItem (4, "Zoom to fit", view.length < length);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea ({ e.getScreenX(), e.getScreenY(), 1, 1 }),
                         [this, at, sel, safe = juce::Component::SafePointer<WaveformView> (this)] (int r)
                         {
                             if (safe == nullptr) return;
                             if (r >= 1 && r <= 3) proc.pushUndo();
                             if (r == 1) proc.setCue (sel, at);
                             else if (r == 2) proc.setCueEnd (sel, at);
                             else if (r == 3) proc.setCueEnd (sel, -1.0);
                             else if (r == 4) { view.start = 0; view.length = length; if (onViewChanged) onViewChanged(); }
                         });
        return;
    }
    moving = hitTest (e.position);
    if (moving.pad >= 0)
    {
        proc.pushUndo();
        proc.selectPad (moving.pad, false);
    }
}

void WaveformView::mouseDrag (const juce::MouseEvent& e)
{
    if (moving.pad >= 0)
    {
        double t = secondsAt (e.position.x);
        if (e.mods.isShiftDown() && bpm > 0 && firstBeat >= 0)
        {
            const double beat = 60.0 / bpm;
            t = firstBeat + std::round ((t - firstBeat) / beat) * beat;
        }
        if (moving.end) proc.setCueEnd (moving.pad, t);
        else proc.setCue (moving.pad, t);
        return;
    }
    if (dragging || e.getDistanceFromDragStart() < 6 || e.mods.isPopupMenu()) return;

    dragging = true;
    const auto file = proc.getDragFile();
    if (! file.existsAsFile()) return;
    juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this,
                                                                [safe = juce::Component::SafePointer<WaveformView> (this)]
                                                                { if (safe != nullptr) safe->repaint(); });
}

void WaveformView::mouseUp (const juce::MouseEvent& e)
{
    if (moving.pad >= 0 || e.mods.isPopupMenu()) { moving = {}; return; }
    if (dragging || wave == nullptr || length <= 0) return;
    const double axis = axisOf (secondsAt (e.position.x));
    proc.seek (axis / length);
    proc.setPreviewPlaying (true);
}

void WaveformView::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (hitTest (e.position).pad >= 0) return;
    view.start = 0.0;
    view.length = length;
    if (onViewChanged) onViewChanged();
}

void WaveformView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (length <= 0) return;
    const auto p = plot();
    if (std::abs (w.deltaX) > std::abs (w.deltaY) || e.mods.isShiftDown())
    {
        const float d = std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY;
        view.start = juce::jlimit (0.0, length - view.length, view.start - d * view.length * 0.6);
    }
    else
    {
        const double minLen = juce::jmin (length, bpm > 0 ? 60.0 / bpm * 2.0 : 1.0);
        const double anchor = view.start + (double) (e.position.x - p.getX()) / p.getWidth() * view.length;
        const double factor = std::exp (-w.deltaY * 2.2);
        const double newLen = juce::jlimit (minLen, length, view.length * factor);
        view.start = juce::jlimit (0.0, length - newLen, anchor - (anchor - view.start) * newLen / view.length);
        view.length = newLen;
    }
    if (onViewChanged) onViewChanged();
}

// ================================================================== overview

void Overview::setData (const Snapshot& s)
{
    wave = s.wave;
    pads = s.pads;
    reversed = s.flip.reverse;
    length = s.lengthSeconds;
    repaint();
}

void Overview::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    if (wave == nullptr || length <= 0) return;
    drawWave (g, *wave, r.reduced (0.0f, 2.0f), 0.0, length, reversed, length, 0.32f, false);

    for (int i = 0; i < kNumPads; ++i)
    {
        if (pads[(size_t) i].empty()) continue;
        const double axis = reversed ? length - pads[(size_t) i].start : pads[(size_t) i].start;
        g.setColour (Pad::colourFor (i));
        g.fillRect ((float) (axis / length) * r.getWidth(), 0.0f, 1.5f, r.getHeight());
    }

    if (view.length < length - 1e-6)
    {
        auto box = juce::Rectangle<float> ((float) (view.start / length) * r.getWidth(), 0.5f,
                                           juce::jmax (3.0f, (float) (view.length / length) * r.getWidth()), r.getHeight() - 1.0f);
        g.setColour (light.withAlpha (0.08f));
        g.fillRect (box);
        g.setColour (light.withAlpha (0.6f));
        g.drawRect (box, 1.0f);
    }
    const double pos = proc.getPlayPosition();
    if (proc.isPreviewPlaying() || pos > 0.0005)
    {
        g.setColour (light);
        g.fillRect ((float) pos * r.getWidth(), 0.0f, 1.0f, r.getHeight());
    }
}

void Overview::moveTo (float x)
{
    if (length <= 0 || getWidth() <= 0) return;
    const double axis = (double) x / getWidth() * length;
    if (view.length >= length - 1e-6)
    {
        // Not zoomed: clicking here jumps the beat preview, like the main waveform.
        proc.seek (axis / length);
        return;
    }
    view.start = juce::jlimit (0.0, length - view.length, axis - view.length * 0.5);
    if (onViewChanged) onViewChanged();
}

// ================================================================== chop lane

void ChopLane::setData (const Snapshot& s)
{
    wave = s.chopWave;
    state = s.chopState;
    progress = s.editProgress;
    rec = s.recordState;
    recSeconds = s.recordSeconds;
    hasTake = s.hasTake;
    seconds = s.chopSeconds;
    repaint();
}

void ChopLane::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    const bool hover = isMouseOver (true);
    const bool ready = state == EditState::ready && wave != nullptr;

    g.setColour (rec == RecordState::recording ? red.withAlpha (0.18f) : light.withAlpha (0.025f));
    g.fillRoundedRectangle (r, 6.0f);
    if (rec == RecordState::recording)
    {
        g.setColour (red2);
        g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.2f);
    }

    const auto pa = playArea().toFloat();
    drawRaised (g, pa, pa.getWidth() * 0.5f, ready ? (proc.isChopPlaying() ? red2 : red) : plate2);
    g.setColour (ready ? juce::Colours::white : dim);
    if (proc.isChopPlaying())
        g.fillRoundedRectangle (juce::Rectangle<float> (9.0f, 9.0f).withCentre (pa.getCentre()), 1.5f);
    else
    {
        juce::Path tri;
        const auto c = pa.getCentre();
        tri.addTriangle (c.x - 3.5f, c.y - 5.5f, c.x - 3.5f, c.y + 5.5f, c.x + 6.0f, c.y);
        g.fillPath (tri);
    }

    g.setColour (dim);
    g.setFont (font (12.0f, Weight::semibold));
    g.drawText ("Chop", juce::Rectangle<int> (44, 0, 44, getHeight()), juce::Justification::centredLeft);
    auto area = r.withTrimmedLeft (88.0f).reduced (6.0f, 5.0f);

    if (rec != RecordState::off)
    {
        g.setColour (rec == RecordState::recording ? light : mute);
        g.setFont (font (13.5f, Weight::semibold));
        g.drawText (rec == RecordState::armed ? juce::String ("Armed. Recording starts on your first pad hit.")
                                              : "Recording " + juce::String (recSeconds, 1) + " s. Hit Record again to stop.",
                    area, juce::Justification::centredLeft);
        return;
    }
    if (! ready)
    {
        g.setColour (mute);
        g.setFont (font (13.0f));
        juce::String t = "Hit Record, play the pads, and your chop lands here as its own WAV.";
        if (hasTake && (state == EditState::waiting || state == EditState::rendering))
            t = "Rendering your chop " + juce::String (juce::roundToInt (progress * 100.0f)) + "%";
        else if (hasTake && state == EditState::failed)
            t = "Couldn't render the chop. Change a control to try again.";
        g.drawText (t, area, juce::Justification::centredLeft);
        return;
    }

    drawWave (g, *wave, area, 0.0, seconds, false, seconds, 1.0f, true);
    if (proc.isChopPlaying())
    {
        const float x = area.getX() + (float) proc.getChopPosition() * area.getWidth();
        g.setColour (light);
        g.fillRect (x - 0.5f, area.getY(), 1.5f, area.getHeight());
    }

    const juce::String hintText = hover ? juce::String ("Drag the chop into your DAW") : juce::String (seconds, 1) + " s chop, drag me";
    g.setFont (font (11.5f, Weight::semibold));
    const float tw = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), hintText) + 20.0f;
    auto chipBox = juce::Rectangle<float> (tw, 20.0f).withPosition (r.getRight() - tw - 6.0f, r.getCentreY() - 10.0f);
    g.setColour (glass.withAlpha (0.85f));
    g.fillRoundedRectangle (chipBox, 4.0f);
    g.setColour (hover ? red2.withAlpha (0.8f) : line2);
    g.drawRoundedRectangle (chipBox.reduced (0.5f), 4.0f, 1.0f);
    g.setColour (hover ? light : mute);
    g.drawText (hintText, chipBox, juce::Justification::centred);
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

// ================================================================== pads

juce::Colour Pad::colourFor (int i)
{
    static const juce::Colour palette[] = { juce::Colour (0xffD42640), juce::Colour (0xffC2187A), juce::Colour (0xff8A2BE2),
                                            juce::Colour (0xff4B3FD9), juce::Colour (0xff1E7FD8), juce::Colour (0xff11A39A),
                                            juce::Colour (0xffE0A21A), juce::Colour (0xffE0611A) };
    return palette[(i % 8 + (i / 8) * 3) % 8];
}

void Pad::set (const PadParams& p, bool isLit, bool isSelected, const juce::String& map, bool keys)
{
    if (p == params && isLit == lit && isSelected == selected && map == mapping && keys == keysTarget) return;
    params = p; lit = isLit; selected = isSelected; mapping = map; keysTarget = keys;
    repaint();
}

void Pad::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().withTrimmedBottom (2.0f);
    const auto c = colourFor (pad);
    const bool has = ! params.empty();
    const bool on = lit || held;
    const bool over = isMouseOver();

    // Rubber pad.
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.fillRoundedRectangle (r.translated (0.0f, on ? 0.5f : 2.0f), 6.0f);
    juce::Colour base = on ? c.withMultipliedBrightness (0.95f) : plate2.interpolatedWith (c, has ? 0.10f : 0.0f);
    if (over && ! on) base = base.brighter (0.08f);
    g.setGradientFill (juce::ColourGradient (base.brighter (0.10f), 0.0f, r.getY(), base.darker (0.15f), 0.0f, r.getBottom(), false));
    g.fillRoundedRectangle (r, 6.0f);
    if (on)
    {
        g.setColour (c.brighter (0.7f).withAlpha (0.5f));
        g.drawRoundedRectangle (r.reduced (1.0f), 5.5f, 1.5f);
    }
    else
    {
        g.setColour (light.withAlpha (0.07f));
        g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.0f);
    }

    // The light strip along the bottom edge: lit when the pad holds a chop.
    if (has)
    {
        auto strip = r.reduced (8.0f, 0.0f).withY (r.getBottom() - 6.0f).withHeight (2.5f);
        g.setColour (c.withAlpha (on ? 0.0f : 0.35f));
        g.fillRoundedRectangle (strip.expanded (2.0f, 1.5f), 2.0f);
        g.setColour (on ? juce::Colours::white.withAlpha (0.8f) : c.brighter (0.25f));
        g.fillRoundedRectangle (strip, 1.25f);
    }

    if (selected)
    {
        g.setColour (light.withAlpha (0.85f));
        g.drawRoundedRectangle (r.expanded (1.5f), 7.5f, 1.4f);
    }

    auto inner = r.reduced (8.0f, 5.0f).withTrimmedBottom (5.0f);
    g.setColour (on ? juce::Colours::white : (has ? light : dim.withAlpha (0.7f)));
    g.setFont (font (19.0f, Weight::displayBold));
    g.drawText (juce::String (pad + 1), inner, juce::Justification::topLeft);

    // What changes this pad: key shift, reverse, star.
    juce::String marks;
    if (params.semitones != 0) marks << signedText (params.semitones, 0) << " ";
    if (params.reverse) marks << "rev ";
    if (std::abs (params.tempo - 1.0f) > 0.004f) marks << juce::String (juce::roundToInt (params.tempo * 100)) << "% ";
    g.setColour (on ? juce::Colours::white : mute);
    g.setFont (font (12.0f, Weight::display));
    g.drawText (marks.trim(), inner.withTrimmedLeft (22.0f), juce::Justification::topRight);
    if (params.favourite)
    {
        juce::Path star;
        const float numW = juce::GlyphArrangement::getStringWidth (font (19.0f, Weight::displayBold), juce::String (pad + 1));
        star.addStar (inner.getTopLeft().translated (numW + 9.0f, 9.0f), 5, 2.0f, 4.8f);
        g.setColour (juce::Colour (0xffFFC94D));
        g.fillPath (star);
    }

    // Mapping: the key and MIDI note that play it.
    g.setColour (on ? juce::Colours::white.withAlpha (0.85f) : dim);
    g.setFont (font (11.5f, Weight::semibold));
    g.drawFittedText (keysTarget ? juce::String ("Keys") : mapping, inner.toNearestInt(), juce::Justification::bottomRight, 1, 0.8f);
}

void Pad::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        proc.selectPad (pad, false);
        showMenu();
        return;
    }
    if (e.mods.isShiftDown() || e.mods.isCommandDown())
    {
        proc.selectPad (pad, true);   // pick more than one, to change them together
        return;
    }
    proc.selectPad (pad, false);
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

void Pad::showMenu()
{
    const bool has = ! params.empty();
    juce::PopupMenu m;
    m.addItem (1, "Start here: the playhead");
    m.addItem (2, "End here: the playhead", has);
    m.addItem (3, "Remove the end", params.hasEnd());
    m.addSeparator();
    m.addItem (4, "Star (Find samples leaves it alone)", has, params.favourite);
    m.addItem (5, "Reverse", has, params.reverse);
    m.addItem (6, "Reset its key, tempo, level and envelope", has);
    m.addSeparator();
    m.addItem (7, "Clear this pad", has);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this),
                     [this, safe = juce::Component::SafePointer<Pad> (this)] (int r)
                     {
                         if (safe == nullptr || r == 0) return;
                         const auto s = proc.snapshot();
                         const double axis = proc.getPlayPosition() * s.lengthSeconds;
                         const double at = s.flip.reverse ? s.lengthSeconds - axis : axis;
                         proc.pushUndo();
                         switch (r)
                         {
                             case 1: proc.setCue (pad, at); break;
                             case 2: proc.setCueEnd (pad, at); break;
                             case 3: proc.setCueEnd (pad, -1.0); break;
                             case 4: proc.setPadParam (PadParam::favourite, params.favourite ? 0.0f : 1.0f); break;
                             case 5: proc.setPadParam (PadParam::reverse, params.reverse ? 0.0f : 1.0f); break;
                             case 6:
                             {
                                 auto b = proc.getPads();
                                 b[(size_t) pad].resetSound();
                                 proc.setPads (b);
                                 break;
                             }
                             case 7: proc.setCue (pad, -1.0); break;
                             default: break;
                         }
                     });
}

// ================================================================== learn overlay

juce::Rectangle<int> LearnOverlay::boundsOf (const Spot& s) const
{
    if (s.comp == nullptr || ! s.comp->isVisible()) return {};
    const auto local = s.area.isEmpty() ? s.comp->getLocalBounds() : s.area;
    return getLocalArea (s.comp, local);
}

void LearnOverlay::paint (juce::Graphics& g)
{
    g.fillAll (ink.withAlpha (0.35f));
    for (const auto& s : spots)
    {
        const auto b = boundsOf (s).toFloat();
        if (b.isEmpty()) continue;
        const bool sel = s.target == selected && s.target.valid();
        g.setColour ((sel ? red2 : purple2).withAlpha (sel ? 0.35f : 0.42f));
        g.fillRoundedRectangle (b, 5.0f);
        g.setColour (sel ? red2.brighter (0.3f) : keyText.withAlpha (0.55f));
        g.drawRoundedRectangle (b.reduced (0.5f), 5.0f, sel ? 2.0f : 1.0f);

        const auto label = mappings != nullptr ? mappings->labelFor (s.target) : juce::String();
        if (label.isEmpty() && ! sel) continue;
        g.setFont (font (12.5f, Weight::displayBold));
        const juce::String text = label.isEmpty() ? juce::String ("?") : label;
        const float tw = juce::jmin (b.getWidth() - 4.0f, juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), text) + 10.0f);
        auto badge = juce::Rectangle<float> (tw, 16.0f).withPosition (b.getRight() - tw - 2.0f, b.getBottom() - 18.0f);
        if (b.getHeight() < 26.0f) badge = badge.withCentre (b.getCentre());
        g.setColour (sel ? red : glass.withAlpha (0.9f));
        g.fillRoundedRectangle (badge, 3.0f);
        g.setColour (juce::Colours::white);
        g.drawFittedText (text, badge.toNearestInt(), juce::Justification::centred, 1, 0.7f);
    }
}

bool LearnOverlay::hitTest (int x, int y)
{
    for (const auto& s : spots)
        if (boundsOf (s).contains (x, y)) return true;
    return false;
}

void LearnOverlay::mouseUp (const juce::MouseEvent& e)
{
    for (const auto& s : spots)
    {
        if (! boundsOf (s).contains (e.getPosition())) continue;
        if (e.mods.isPopupMenu()) { if (onClear) onClear (s.target); }
        else if (onSelect) onSelect (s.target);
        return;
    }
}

// ================================================================== editor

CrateEditor::CrateEditor (CrateProcessor& p) : juce::AudioProcessorEditor (p), proc (p)
{
    setLookAndFeel (&lnf);
    setWantsKeyboardFocus (true);
    addAndMakeVisible (root);
    root.setBounds (0, 0, kBaseW, kBaseH);
    root.painter = [this] (juce::Graphics& g) { paintPlate (g); };
    root.overPainter = [this] (juce::Graphics& g) { if (fileHover) paintDropTarget (g); };

    // ---- Top bar
    link.setFont (font (14.0f));
    link.setIndents (12, 0);
    link.setJustification (juce::Justification::centredLeft);
    link.setTextToShowWhenEmpty ("Paste a YouTube link, or drop an audio file anywhere on Crate", dim);
    link.setSelectAllWhenFocused (true);
    link.onReturnKey = [this] { grabOrCancel(); };
    root.addAndMakeVisible (link);

    grabButton.onClick = [this] { grabOrCancel(); };
    grabButton.setTooltip ("Download the beat as a WAV and find its BPM and key");
    root.addAndMakeVisible (grabButton);

    openButton.setIcon ([] (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c)
    {
        // a folder
        auto f = juce::Rectangle<float> (18.0f, 13.0f).withCentre (r.getCentre().translated (0.0f, 1.0f));
        juce::Path p;
        p.startNewSubPath (f.getX(), f.getBottom());
        p.lineTo (f.getX(), f.getY());
        p.lineTo (f.getX() + 6.5f, f.getY());
        p.lineTo (f.getX() + 8.5f, f.getY() + 2.5f);
        p.lineTo (f.getRight(), f.getY() + 2.5f);
        p.lineTo (f.getRight(), f.getBottom());
        p.closeSubPath();
        g.setColour (c);
        g.strokePath (p, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    });
    openButton.setTooltip ("Open an audio or video file from your computer (or drag one onto Crate)");
    openButton.onClick = [this] { openFile(); };
    root.addAndMakeVisible (openButton);

    undoButton.setIcon ([] (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { iconUndo (g, r, c, false); });
    redoButton.setIcon ([] (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { iconUndo (g, r, c, true); });
    undoButton.setTooltip ("Undo a pad change (Ctrl+Z)");
    redoButton.setTooltip ("Redo (Ctrl+Shift+Z)");
    undoButton.onClick = [this] { proc.undo(); };
    redoButton.onClick = [this] { proc.redo(); };
    learnButton.setTooltip ("Map pads and controls to your computer keys or your MIDI controller");
    learnButton.onClick = [this] { setLearn (! learning); };
    menuButton.setIcon ([] (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c)
    {
        g.setColour (c);
        for (int i = -1; i <= 1; ++i)
            g.fillRoundedRectangle (juce::Rectangle<float> (14.0f, 1.8f).withCentre (r.getCentre().translated (0.0f, i * 5.0f)), 0.9f);
    });
    menuButton.setTooltip ("Recent grabs, folders, size and settings");
    menuButton.onClick = [this] { showMenu(); };
    for (auto* b : { &undoButton, &redoButton, &learnButton, &menuButton })
        root.addAndMakeVisible (b);

    // ---- Deck
    deck.onCopyBpm = [this] { copyBpm(); };
    deck.setTooltip ("Click the BPM to copy it. Relative major and minor keys share the same notes.");

    keyControl.setTooltip ("Key shifts the key in semitones without changing the tempo. Click Detune to fine tune in cents. "
                           "Use the arrows, drag up and down, or scroll. Double-click to reset.");
    keyControl.onMode = [this] (bool d) { detuneMode = d; updateFlipControls(); };
    keyControl.onStep = [this] (int d, bool fine)
    {
        const bool detune = detuneMode;
        changeFlip ([d, fine, detune] (FlipSettings& f, double src)
        {
            if (! f.keyLock) { if (src > 0) f.targetBpm = f.outputBpm (src) * std::pow (2.0, d / 12.0); }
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
                             "Sync matches your project. Double-click the number to reset.");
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
    tempoControl.onHalf = [this] { proc.perform ({ Control::tempoHalf, 0 }, 1.0f); };
    tempoControl.onDouble = [this] { proc.perform ({ Control::tempoDouble, 0 }, 1.0f); };
    tempoControl.onSync = [this] { proc.perform ({ Control::sync, 0 }, 1.0f); };

    keyLockButton.setTooltip ("On: key and tempo move separately. Off: it plays like a record, so faster also means higher.");
    keyLockButton.onClick = [this] { proc.perform ({ Control::keyLock, 0 }, 1.0f); };
    reverseButton.setTooltip ("Play the whole beat backwards");
    reverseButton.onClick = [this] { proc.perform ({ Control::reverse, 0 }, 1.0f); };
    resetButton.setTooltip ("Back to the original key and tempo");
    resetButton.onClick = [this] { detuneMode = false; proc.perform ({ Control::resetFlip, 0 }, 1.0f); };

    stemsBar.setTooltip ("Split the beat into stems, then mute or solo them. What you hear is what the pads play and what you drag.");
    stemsBar.onSplit = [this] { proc.splitStems(); };
    stemsBar.onMask = [this] (int mask) { changeFlip ([mask] (FlipSettings& f, double) { f.stemMask = mask; }); };

    // ---- Screen
    wave.onViewChanged = [this] { wave.repaint(); overview.repaint(); };
    overview.onViewChanged = [this] { wave.repaint(); overview.repaint(); };
    chopLane.setTooltip ("Your recorded chop. Click to play it, drag it into your DAW.");

    // ---- Pad panel
    auto knobSetup = [this] (Knob& k, PadParam param, std::function<float (float)> fromNorm, float def, const juce::String& tip)
    {
        k.setTooltip (tip);
        k.onGestureStart = [this] { proc.pushUndo(); };
        k.onChange = [this, param, fromNorm] (float n) { proc.setPadParam (param, fromNorm (n)); };
        k.onReset = [this, param, def] { proc.pushUndo(); proc.setPadParam (param, def); };
    };
    knobSetup (levelKnob, PadParam::level, [] (float n) { return -40.0f + n * 46.0f; }, 0.0f, "How loud this pad plays");
    knobSetup (attackKnob, PadParam::attack, [] (float n) { return 10.0f * n * n * n; }, 0.0f, "How long it takes to fade in");
    knobSetup (releaseKnob, PadParam::release, [] (float n) { return 10.0f * n * n * n; }, 0.0f, "How long it takes to fade out when it stops");
    knobSetup (filterKnob, PadParam::filter, [] (float n) { return n * 2.0f - 1.0f; }, 0.0f, "Left cuts the highs (low-pass), right cuts the lows (high-pass)");
    knobSetup (padKeyKnob, PadParam::semitones, [] (float n) { return (float) juce::roundToInt (n * 48.0f - 24.0f); }, 0.0f,
               "This pad's key, in semitones, on top of the beat's key. Its tempo stays the same.");
    knobSetup (padTempoKnob, PadParam::tempo, [] (float n) { return 0.5f * std::pow (4.0f, n); }, 1.0f,
               "This pad's speed, on top of the beat's tempo. Its key stays the same.");
    padHalfButton.onClick = [this] { proc.pushUndo(); proc.setPadParam (PadParam::tempo, snap.pads[(size_t) snap.selectedPad].tempo * 0.5f); };
    padDoubleButton.onClick = [this] { proc.pushUndo(); proc.setPadParam (PadParam::tempo, snap.pads[(size_t) snap.selectedPad].tempo * 2.0f); };
    padHalfButton.setButtonText (juce::String::fromUTF8 ("\xc2\xbd"));
    padDoubleButton.setButtonText (juce::String::fromUTF8 ("\xc3\x97" "2"));
    padReverseButton.setTooltip ("Play this pad backwards (from its end back to its start, if it has one)");
    padReverseButton.onClick = [this] { proc.perform ({ Control::padReverse, 0 }, 1.0f); };
    starButton.setTooltip ("Starred pads stay put when you press Find samples again");
    starButton.onClick = [this] { proc.perform ({ Control::padFavourite, 0 }, 1.0f); };
    deleteButton.setTooltip ("Clear the selected pads (Delete)");
    deleteButton.onClick = [this] { proc.deleteSelectedPads(); };
    selectAllButton.setTooltip ("Select every pad, to change them all at once. Shift-click pads to pick a few.");
    selectAllButton.onClick = [this] { proc.selectAll(); };

    // ---- Pad toolbar
    findButton.setTooltip ("Fill the pads. Press again for a different set. Starred pads stay put.");
    findButton.onClick = [this] { proc.autoset(); };
    findModeButton.setIcon ([] (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { g.setColour (c); drawTriangle (g, r, false); });
    findModeButton.setTooltip ("How to fill the pads: Find samples, Slicer, Random or Key shift pad");
    findModeButton.onClick = [this] { showAutosetMenu(); };
    slicerLeft.onClick = [this] { proc.shiftSlicer (-1); };
    slicerRight.onClick = [this] { proc.shiftSlicer (1); };
    slicerLeft.setTooltip ("Move the slices back by one");
    slicerRight.setTooltip ("Move the slices forward by one");
    sliceLengthButton.onClick = [this] { showSliceMenu(); };
    sliceLengthButton.setTooltip ("How long each slice is");

    playMode.setTooltip ("Hold: a pad plays while you hold it. One-shot: it plays on to its end or the next pad's start.");
    playMode.onChange = [this] (int i) { proc.setPadMode (i == 0 ? PadMode::hold : PadMode::oneShot); };
    voiceMode.setTooltip ("Mono: a new hit cuts the last one off. Poly: hits ring over each other.");
    voiceMode.onChange = [this] (int i) { proc.setVoiceMode (i == 0 ? VoiceMode::mono : VoiceMode::poly); };
    velocityButton.setTooltip ("Play softer when you hit your MIDI pads or keys softer");
    velocityButton.onClick = [this] { proc.setVelocity (velocityButton.getToggleState()); };
    keysButton.setTooltip ("Play the selected pad up and down the keyboard, like an instrument. On your computer keyboard A is the "
                           "original pitch and W E T Y U are the black keys; Z and X change octave. On a MIDI keyboard, middle C is the original pitch.");
    keysButton.onClick = [this] { proc.setKeysMode (keysButton.getToggleState()); };
    octaveDown.onClick = [this] { proc.setKeysOctave (snap.keysOctave - 1); };
    octaveUp.onClick = [this] { proc.setKeysOctave (snap.keysOctave + 1); };

    recordButton.setIcon ([this] (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c)
    {
        const auto text = snap.recordState == RecordState::off ? juce::String ("Record")
                        : snap.recordState == RecordState::armed ? juce::String ("Armed") : juce::String ("Stop");
        g.setFont (font (13.0f, Weight::semibold));
        const float tw = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), text);
        const float x = r.getCentreX() - (tw + 16.0f) * 0.5f;
        g.setColour (snap.recordState == RecordState::off ? red2 : juce::Colours::white);
        g.fillEllipse (x, r.getCentreY() - 4.5f, 9.0f, 9.0f);
        g.setColour (c);
        g.drawText (text, juce::Rectangle<float> (x + 16.0f, r.getY(), tw + 2.0f, r.getHeight()), juce::Justification::centredLeft);
    });
    recordButton.setTooltip ("Record a chop: hit Record, play the pads, hit Record again. It renders as its own WAV under the beat.");
    recordButton.onClick = [this] { proc.toggleRecord(); };
    quantizeButton.setTooltip ("Snap recorded hits to 1/16 notes at the tempo you're playing at");
    quantizeButton.onClick = [this] { proc.setQuantize (quantizeButton.getToggleState()); };
    clearButton.setTooltip ("Throw away the recorded chop");
    clearButton.onClick = [this] { proc.clearTake(); };
    playButton.setIcon ([this] (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c)
    {
        g.setColour (c);
        const auto ctr = r.getCentre();
        if (proc.isPreviewPlaying()) g.fillRect (juce::Rectangle<float> (10.0f, 10.0f).withCentre (ctr));
        else
        {
            juce::Path tri;
            tri.addTriangle (ctr.x - 4.0f, ctr.y - 6.0f, ctr.x - 4.0f, ctr.y + 6.0f, ctr.x + 6.5f, ctr.y);
            g.fillPath (tri);
        }
    });
    playButton.setTooltip ("Play the whole beat from the playhead (Space)");
    playButton.onClick = [this] { proc.setPreviewPlaying (! proc.isPreviewPlaying()); };
    followButton.setTooltip ("While your DAW plays, Crate plays the beat from the song position, so you can write over it without dragging it in");
    followButton.onClick = [this] { proc.setFollowHost (followButton.getToggleState()); };

    for (juce::Component* c : std::initializer_list<juce::Component*> {
             &deck, &keyControl, &tempoControl, &keyLockButton, &reverseButton, &resetButton, &stemsBar,
             &overview, &wave, &chopLane,
             &levelKnob, &attackKnob, &releaseKnob, &filterKnob, &padKeyKnob, &padTempoKnob, &padHalfButton, &padDoubleButton,
             &padReverseButton, &starButton, &deleteButton, &selectAllButton,
             &findButton, &findModeButton, &slicerLeft, &slicerRight, &sliceLengthButton, &playMode, &voiceMode,
             &velocityButton, &keysButton, &octaveDown, &octaveUp, &recordButton, &quantizeButton, &clearButton,
             &playButton, &followButton })
        root.addChildComponent (c);
    for (int i = 0; i < kNumPads; ++i)
        root.addChildComponent (pads.add (new Pad (proc, i)));

    // ---- Learn
    learn.mappings = &proc.getMappings();
    learn.onSelect = [this] (const Target& t)
    {
        learn.selected = t;
        hint = t.isContinuous() ? t.label() + ": turn a knob or slider on your controller."
                                : t.label() + ": press a key, hit a pad or press a button. Right-click clears it.";
        hintUntil = 0;
        learn.repaint();
        root.repaint();
        grabKeyboardFocus();   // so Esc and the keys you press come here
    };
    learn.onClear = [this] (const Target& t)
    {
        proc.clearMapping (t);
        hint = t.label() + " isn't mapped to anything now.";
        learn.repaint();
        root.repaint();
    };
    root.addChildComponent (learn);

    Source ignored;
    proc.lastMidi (midiSeq, ignored);   // only learn from what arrives from now on
    root.addMouseListener (this, true);

    layout();

    // Size: what you picked last time, or what fits the screen.
    double s = proc.getUiScale();
    double fits = 2.0;
    if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        fits = juce::jmax (0.6, juce::jmin ((d->userArea.getHeight() - 90.0) / kBaseH, (d->userArea.getWidth() - 40.0) / kBaseW));
    if (s <= 0.0) s = juce::jmin (1.0, fits);
    else s = juce::jmin (s, fits);   // a size picked on a bigger screen still fits this one
    setResizable (true, true);
    if (auto* c = getConstrainer())
    {
        c->setFixedAspectRatio ((double) kBaseW / kBaseH);
        c->setSizeLimits (kBaseW * 6 / 10, kBaseH * 6 / 10, kBaseW * 2, kBaseH * 2);
    }
    scale = juce::jlimit (0.6, 2.0, s);
    setSize (juce::roundToInt (kBaseW * scale), juce::roundToInt (kBaseH * scale));

    refresh();
    startTimerHz (30);
}

CrateEditor::~CrateEditor()
{
    stopTimer();
    proc.setUiScale (scale);
    setLookAndFeel (nullptr);
}

void CrateEditor::setScale (double s)
{
    s = juce::jlimit (0.6, 2.0, s);
    setSize (juce::roundToInt (kBaseW * s), juce::roundToInt (kBaseH * s));
}

void CrateEditor::resized()
{
    scale = (double) getWidth() / kBaseW;
    root.setTransform (juce::AffineTransform::scale ((float) scale));
}

void CrateEditor::paint (juce::Graphics& g)
{
    g.fillAll (plate);
}

void CrateEditor::changeFlip (std::function<void (FlipSettings&, double)> edit)
{
    auto f = proc.getFlip();
    edit (f, proc.snapshot().sourceBpm());
    proc.setFlip (f);
}

// ------------------------------------------------------------------ layout

void CrateEditor::layout()
{
    const int W = kBaseW;

    // Top bar.
    menuButton.setBounds (W - M - 36, 10, 36, 34);
    learnButton.setBounds (menuButton.getX() - 8 - 72, 10, 72, 34);
    redoButton.setBounds (learnButton.getX() - 14 - 36, 10, 36, 34);
    undoButton.setBounds (redoButton.getX() - 4 - 36, 10, 36, 34);
    grabButton.setBounds (undoButton.getX() - 14 - 100, 10, 100, 34);
    openButton.setBounds (grabButton.getX() - 6 - 40, 10, 40, 34);
    link.setBounds (140, 10, openButton.getX() - 8 - 140, 34);

    // Deck.
    deck.setBounds (M, 64, W - 2 * M, 96);
    keyControl.setBounds (M, 170, 232, 54);
    tempoControl.setBounds (M + 242, 170, 254, 54);
    keyLockButton.setBounds (M + 508, 182, 102, 30);
    reverseButton.setBounds (M + 616, 182, 96, 30);
    resetButton.setBounds (M + 718, 182, 66, 30);
    stemsBar.setBounds (M, 232, W - 2 * M, 32);

    // Screen.
    overview.setBounds (M + 6, 278, W - 2 * M - 12, 22);
    wave.setBounds (M + 6, 304, W - 2 * M - 12, 126);
    chopLane.setBounds (M + 6, 434, W - 2 * M - 12, 44);

    // Pads: a 4x4 grid like an MPC, pad 1 bottom left, laid out like the Z X C V / A S D F / Q W E R / 1 2 3 4 keys.
    const int padW = 72, padH = 50, gap = 8;
    const int gx = W - M - (4 * padW + 3 * gap), gy = 496;
    for (int i = 0; i < kNumPads; ++i)
    {
        const int col = i % 4, row = 3 - i / 4;
        pads[i]->setBounds (gx + col * (padW + gap), gy + row * (padH + gap), padW, padH);
    }

    // Pad panel.
    const int px = M, pr = gx - 20;
    selectAllButton.setBounds (pr - 84, 496, 84, 28);
    deleteButton.setBounds (selectAllButton.getX() - 6 - 66, 496, 66, 28);
    starButton.setBounds (deleteButton.getX() - 6 - 70, 496, 70, 28);
    padReverseButton.setBounds (starButton.getX() - 6 - 90, 496, 90, 28);

    int kx = px;
    for (auto* k : { &levelKnob, &attackKnob, &releaseKnob, &filterKnob, &padKeyKnob, &padTempoKnob })
    {
        k->setBounds (kx, 532, 78, 84);
        kx += 86;
    }
    padDoubleButton.setBounds (kx - 6, 536, 38, 26);
    padHalfButton.setBounds (kx - 6, 568, 38, 26);

    // Toolbar 1: filling the pads on the left (Slicer's arrows appear next to it), how they play on the right.
    findButton.setBounds (px, 632, 128, 32);
    findModeButton.setBounds (px + 130, 632, 26, 32);
    slicerLeft.setBounds (px + 166, 632, 28, 32);
    sliceLengthButton.setBounds (px + 196, 632, 64, 32);
    slicerRight.setBounds (px + 262, 632, 28, 32);
    velocityButton.setBounds (pr - 100, 632, 100, 32);
    voiceMode.setBounds (velocityButton.getX() - 8 - 112, 632, 112, 32);
    playMode.setBounds (voiceMode.getX() - 8 - 154, 632, 154, 32);

    // Toolbar 2: recording and the beat on the left, Keys on the right.
    recordButton.setBounds (px, 674, 98, 32);
    quantizeButton.setBounds (px + 104, 674, 100, 32);
    clearButton.setBounds (px + 210, 674, 58, 32);
    playButton.setBounds (px + 282, 674, 40, 32);
    followButton.setBounds (px + 328, 674, 172, 32);
    octaveUp.setBounds (pr - 28, 674, 28, 32);
    octaveDown.setBounds (octaveUp.getX() - 56 - 28, 674, 28, 32);
    keysButton.setBounds (octaveDown.getX() - 6 - 78, 674, 78, 32);

    learn.setBounds (0, 0, W, kBaseH);
    registerSpots();
}

void CrateEditor::registerSpots()
{
    auto& s = learn.spots;
    s.clear();
    for (int i = 0; i < kNumPads; ++i) s.push_back ({ pads[i], {}, { Control::pad, i } });
    s.push_back ({ &keyControl, keyControl.upArrow(), { Control::keyUp, 0 } });
    s.push_back ({ &keyControl, keyControl.downArrow(), { Control::keyDown, 0 } });
    s.push_back ({ &keyControl, { 0, 27, 70, 27 }, { Control::detune, 0 } });
    s.push_back ({ &keyControl, { 70, 0, 124, 54 }, { Control::key, 0 } });
    s.push_back ({ &tempoControl, tempoControl.upArrow(), { Control::tempoUp, 0 } });
    s.push_back ({ &tempoControl, tempoControl.downArrow(), { Control::tempoDown, 0 } });
    s.push_back ({ &tempoControl, tempoControl.syncArea(), { Control::sync, 0 } });
    s.push_back ({ &tempoControl, tempoControl.doubleArea(), { Control::tempoDouble, 0 } });
    s.push_back ({ &tempoControl, tempoControl.halfArea(), { Control::tempoHalf, 0 } });
    s.push_back ({ &tempoControl, { 0, 0, 100, 54 }, { Control::tempo, 0 } });
    s.push_back ({ &keyLockButton, {}, { Control::keyLock, 0 } });
    s.push_back ({ &reverseButton, {}, { Control::reverse, 0 } });
    s.push_back ({ &resetButton, {}, { Control::resetFlip, 0 } });
    for (int i = 0; i < kNumStems; ++i) s.push_back ({ &stemsBar, stemsBar.chip (i), { Control::stem, i } });
    s.push_back ({ &levelKnob, {}, { Control::padLevel, 0 } });
    s.push_back ({ &attackKnob, {}, { Control::padAttack, 0 } });
    s.push_back ({ &releaseKnob, {}, { Control::padRelease, 0 } });
    s.push_back ({ &filterKnob, {}, { Control::padFilter, 0 } });
    s.push_back ({ &padKeyKnob, {}, { Control::padKey, 0 } });
    s.push_back ({ &padTempoKnob, {}, { Control::padTempo, 0 } });
    s.push_back ({ &padReverseButton, {}, { Control::padReverse, 0 } });
    s.push_back ({ &starButton, {}, { Control::padFavourite, 0 } });
    s.push_back ({ &findButton, {}, { Control::findSamples, 0 } });
    s.push_back ({ &slicerLeft, {}, { Control::slicerLeft, 0 } });
    s.push_back ({ &slicerRight, {}, { Control::slicerRight, 0 } });
    s.push_back ({ &playMode, {}, { Control::padMode, 0 } });
    s.push_back ({ &voiceMode, {}, { Control::voiceMode, 0 } });
    s.push_back ({ &velocityButton, {}, { Control::velocity, 0 } });
    s.push_back ({ &keysButton, {}, { Control::keysMode, 0 } });
    s.push_back ({ &octaveDown, {}, { Control::octaveDown, 0 } });
    s.push_back ({ &octaveUp, {}, { Control::octaveUp, 0 } });
    s.push_back ({ &recordButton, {}, { Control::record, 0 } });
    s.push_back ({ &quantizeButton, {}, { Control::quantize, 0 } });
    s.push_back ({ &clearButton, {}, { Control::clearTake, 0 } });
    s.push_back ({ &playButton, {}, { Control::play, 0 } });
    s.push_back ({ &followButton, {}, { Control::playAlong, 0 } });
    s.push_back ({ &chopLane, { 0, 0, 40, 44 }, { Control::playChop, 0 } });
    s.push_back ({ &undoButton, {}, { Control::undo, 0 } });
    s.push_back ({ &redoButton, {}, { Control::redo, 0 } });
}

// ------------------------------------------------------------------ painting

void CrateEditor::paintPlate (juce::Graphics& g)
{
    const auto b = juce::Rectangle<float> (0, 0, (float) kBaseW, (float) kBaseH);
    g.setGradientFill (juce::ColourGradient (plate.brighter (0.06f), 0.0f, 0.0f, plate.darker (0.25f), 0.0f, b.getBottom(), false));
    g.fillRect (b);
    // A faint wash of the brand red top-left and purple bottom-right, like light on the metal.
    g.setGradientFill (juce::ColourGradient (red.withAlpha (0.08f), 0.0f, 0.0f, red.withAlpha (0.0f), b.getWidth() * 0.4f, 0.0f, true));
    g.fillRect (b);
    g.setGradientFill (juce::ColourGradient (purple2.withAlpha (0.30f), b.getRight(), b.getBottom(), purple2.withAlpha (0.0f), b.getRight() - 700.0f, b.getBottom(), true));
    g.fillRect (b);

    auto seam = [&] (float y, float width = (float) kBaseW)
    {
        g.setColour (groove);
        g.fillRect (0.0f, y, width, 1.0f);
        g.setColour (light.withAlpha (0.05f));
        g.fillRect (0.0f, y + 1.0f, width, 1.0f);
    };

    // Top bar.
    {
        auto logoArea = juce::Rectangle<float> ((float) M, 13.0f, 28.0f, 28.0f);
        juce::Path clip;
        clip.addRoundedRectangle (logoArea, 7.0f);
        g.saveState();
        g.reduceClipRegion (clip);
        g.drawImage (logo(), logoArea, juce::RectanglePlacement::stretchToFit);
        g.restoreState();
        g.setColour (light);
        g.setFont (font (26.0f, Weight::displayBold).withExtraKerningFactor (0.02f));
        g.drawText ("CRATE", M + 36, 12, 90, 30, juce::Justification::centredLeft);
    }
    seam (54.0f);

    // Status bar.
    seam ((float) kBaseH - 32.0f);
    {
        auto bar = juce::Rectangle<int> (M, kBaseH - 30, kBaseW - 2 * M, 30);
        if (snap.status.busy())
        {
            auto track = bar.toFloat().withY ((float) kBaseH - 31.0f).withHeight (2.0f);
            juce::Rectangle<float> fill;
            if (snap.status.progress >= 0.0f)
                fill = track.withWidth (track.getWidth() * juce::jlimit (0.02f, 1.0f, snap.status.progress));
            else
            {
                const float t = (float) std::fmod (juce::Time::getMillisecondCounterHiRes() / 1100.0, 1.0);
                const float segW = track.getWidth() * 0.22f;
                fill = track.withX (track.getX() - segW + t * (track.getWidth() + segW)).withWidth (segW).getIntersection (track);
            }
            g.setColour (red2);
            g.fillRect (fill);
        }
        const bool err = snap.status.stage == Stage::error;
        auto right = bar.removeFromRight (520);
        g.setFont (font (12.5f, err ? Weight::semibold : Weight::regular));
        g.setColour (err ? red2.brighter (0.3f) : (snap.status.busy() ? light : mute));
        g.drawFittedText (snap.status.message, bar, juce::Justification::centredLeft, 1, 0.85f);

        juce::String rightText = hint;
        if (learning && hint.isEmpty())
            rightText = "Learn: click a pad or control, then press a key, hit a pad or turn a knob. Click Done when you're finished.";
        g.setColour (learning ? keyText : dim);
        g.setFont (font (12.0f, learning ? Weight::semibold : Weight::regular));
        g.drawFittedText (rightText, right, juce::Justification::centredRight, 1, 0.8f);
    }

    const bool loaded = snap.info.hasAudio() || snap.wave != nullptr;
    if (! loaded)
    {
        auto area = juce::Rectangle<float> ((float) M, 64.0f, (float) kBaseW - 2 * M, (float) kBaseH - 64.0f - 44.0f);
        drawRecessed (g, area, 12.0f);
        const float cy = area.getCentreY() - 70.0f;
        auto logoArea = juce::Rectangle<float> (64.0f, 64.0f).withCentre ({ area.getCentreX(), cy });
        juce::Path clip;
        clip.addRoundedRectangle (logoArea, 16.0f);
        g.saveState();
        g.reduceClipRegion (clip);
        g.drawImage (logo(), logoArea, juce::RectanglePlacement::stretchToFit);
        g.restoreState();
        g.setColour (light);
        g.setFont (font (40.0f, Weight::displayBold));
        g.drawText ("Dig up a beat", area.withY (cy + 44.0f).withHeight (48.0f), juce::Justification::centred);
        g.setColour (mute);
        g.setFont (font (14.0f));
        g.drawFittedText ("Paste a YouTube link and hit Grab, or drop an audio file here. Crate saves a WAV and finds the BPM and key.\n"
                          "Then flip the key and tempo, split the stems, chop it on the pads and drag what you made into your project.",
                          area.withY (cy + 96.0f).withHeight (44.0f).reduced (80.0f, 0.0f).toNearestInt(), juce::Justification::centredTop, 2);
        g.setColour (dim);
        g.setFont (font (12.0f));
        g.drawText ("WAVs land in " + Tools::grabsDir().getFullPathName(), area.withY (area.getBottom() - 40.0f).withHeight (20.0f),
                    juce::Justification::centred);
        return;
    }

    seam (164.0f + 2.0f);

    // The screen around the waveform.
    drawRecessed (g, juce::Rectangle<float> ((float) M, 272.0f, (float) kBaseW - 2 * M, 212.0f), 10.0f);
    g.setColour (light.withAlpha (0.05f));
    g.fillRect ((float) M + 6.0f, 431.5f, (float) kBaseW - 2 * M - 12.0f, 1.0f);

    seam (488.0f);

    // Pad panel header: which pad you're editing.
    {
        const auto& p = snap.pads[(size_t) juce::jlimit (0, kNumPads - 1, snap.selectedPad)];
        int count = 0;
        juce::StringArray names;
        for (int i = 0; i < kNumPads; ++i)
            if ((snap.selection >> i) & 1) { ++count; names.add (juce::String (i + 1)); }
        const auto c = Pad::colourFor (snap.selectedPad);
        g.setColour (c);
        g.fillRoundedRectangle ((float) M, 500.0f, 4.0f, 22.0f, 2.0f);
        g.setColour (light);
        g.setFont (font (25.0f, Weight::displayBold));
        const juce::String title = count > 1 ? "Pads " + names.joinIntoString (", ") : "Pad " + juce::String (snap.selectedPad + 1);
        g.drawFittedText (title, M + 12, 496, 150, 30, juce::Justification::centredLeft, 1, 0.7f);
        g.setFont (font (12.5f));
        g.setColour (mute);
        juce::String range;
        if (count > 1) range = "Knobs change them all";
        else if (p.empty()) range = "Empty. Right-click it, or drag a flag onto the waveform";
        else range = formatTime (p.start, true) + (p.hasEnd() ? " to " + formatTime (p.end, true) : juce::String (", no end"));
        g.drawFittedText (range, M + 164, 496, padReverseButton.getX() - (M + 164) - 8, 30, juce::Justification::centredLeft, 1, 0.8f);
    }

    // The Keys octave readout between its buttons.
    {
        auto r = juce::Rectangle<int> (octaveDown.getRight(), 674, octaveUp.getX() - octaveDown.getRight(), 32);
        g.setColour (snap.keysMode ? light : dim);
        g.setFont (font (14.0f, Weight::display));
        g.drawText ("Oct " + signedText (snap.keysOctave, 0), r, juce::Justification::centred);
    }

    seam (622.0f, (float) pads[0]->getX() - 11.0f);
    g.setColour (groove);
    g.fillRect ((float) pads[0]->getX() - 11.0f, 492.0f, 1.0f, 230.0f);
    g.setColour (light.withAlpha (0.05f));
    g.fillRect ((float) pads[0]->getX() - 10.0f, 492.0f, 1.0f, 230.0f);
}

// ------------------------------------------------------------------ refresh

void CrateEditor::refresh()
{
    snap = proc.snapshot();
    lastVersion = snap.version;

    const bool loaded = snap.info.hasAudio() || snap.wave != nullptr;
    for (auto* c : root.getChildren())
        if (c != &link && c != &grabButton && c != &openButton && c != &undoButton && c != &redoButton && c != &learnButton && c != &menuButton && c != &learn
            && c != &tooltips)
            c->setVisible (loaded);

    grabButton.setButtonText (snap.status.busy() ? "Cancel" : "Grab");
    grabButton.setStyle (snap.status.busy() ? KeyButton::Style::plain : KeyButton::Style::primary);
    undoButton.setEnabled (snap.canUndo);
    redoButton.setEnabled (snap.canRedo);
    learnButton.setLit (learning);
    learnButton.setButtonText (learning ? "Done" : "Learn");

    if (snap.info.thumbFile != thumbFile)
    {
        thumbFile = snap.info.thumbFile;
        thumb = thumbFile.existsAsFile() ? juce::ImageFileFormat::loadFrom (thumbFile) : juce::Image();
    }
    deck.set (snap, thumb, proc.getHostBpm());
    updateFlipControls();

    const bool splitting = snap.stemsState == StemsState::working;
    stemsBar.set (snap.stemsState, snap.flip.stemMask, splitting && snap.status.stage == Stage::separating ? snap.status.progress : 0.0f);

    const auto& f = snap.flip;
    const double src = snap.sourceBpm();
    juce::String chip = "Original WAV, drag me";
    bool canDrag = snap.info.hasAudio();
    if (! f.isNeutral (src))
    {
        switch (snap.editState)
        {
            case EditState::ready:     chip = "Flipped WAV, drag me"; break;
            case EditState::rendering: chip = "Rendering the flip " + juce::String (juce::roundToInt (snap.editProgress * 100.0f)) + "%"; canDrag = false; break;
            case EditState::failed:    chip = "Render failed. Change a control to retry"; canDrag = false; break;
            case EditState::waiting:
            case EditState::none:      chip = "Rendering the flip..."; canDrag = false; break;
        }
    }
    wave.setData (snap, chip, canDrag);
    overview.setData (snap);
    chopLane.setData (snap);

    const auto& maps = proc.getMappings();
    for (int i = 0; i < kNumPads; ++i)
    {
        juce::StringArray parts;
        for (const auto& s : maps.sourcesFor ({ Control::pad, i })) parts.add (s.label());
        pads[i]->set (snap.pads[(size_t) i], (snap.activeMask >> i) & 1, (snap.selection >> i) & 1,
                      learning ? juce::String() : parts.joinIntoString (" "), snap.keysMode && i == snap.selectedPad);
        pads[i]->setTooltip ("Pad " + juce::String (i + 1) + (parts.isEmpty() ? juce::String() : ": " + parts.joinIntoString (" or "))
                             + ". Click to play, Shift-click to pick more than one, right-click for more. Use Learn to map it.");
    }
    updatePadPanel();

    // Toolbars.
    const juce::String findNames[] = { "Find samples", "Slice", "Random", "Key shift pad" };
    findButton.setButtonText (findNames[(int) snap.autosetMode]);
    const bool slicer = snap.autosetMode == AutosetMode::slicer;
    for (auto* c : { (juce::Component*) &slicerLeft, (juce::Component*) &slicerRight, (juce::Component*) &sliceLengthButton })
        c->setVisible (loaded && slicer);
    sliceLengthButton.setButtonText (sliceName (snap.sliceBeats));
    playMode.setSelected (snap.sampler.mode == PadMode::hold ? 0 : 1);
    voiceMode.setSelected (snap.sampler.voices == VoiceMode::mono ? 0 : 1);
    velocityButton.setToggleState (snap.sampler.velocity, juce::dontSendNotification);
    keysButton.setToggleState (snap.keysMode, juce::dontSendNotification);
    octaveDown.setEnabled (snap.keysMode && snap.keysOctave > -3);
    octaveUp.setEnabled (snap.keysMode && snap.keysOctave < 3);
    recordButton.setLit (snap.recordState != RecordState::off);
    recordButton.repaint();
    quantizeButton.setToggleState (snap.quantize, juce::dontSendNotification);
    clearButton.setEnabled (snap.hasTake);
    playButton.repaint();
    followButton.setToggleState (proc.getFollowHost(), juce::dontSendNotification);

    if (learning)
    {
        learn.toFront (false);
        learnButton.toFront (false);   // stays clickable above the overlay
        learn.repaint();
    }
    root.repaint();
}

void CrateEditor::updateFlipControls()
{
    const auto& f = snap.flip;
    const auto& a = snap.analysis;
    const double src = snap.sourceBpm();
    if (! f.keyLock) detuneMode = false;

    const double semis = f.totalSemitones (src);
    const auto keyStr = a.hasKey() ? Analyzer::keyShort (shiftedKey (a.key, semis)) : juce::String ("--");
    if (! f.keyLock)
        keyControl.set (keyStr, signedText (semis, 1), "linked to tempo", false, f.changesPitch (src), true);
    else if (detuneMode)
        keyControl.set (keyStr, signedText (f.cents, 0), "cents", true, f.cents != 0 || f.semitones != 0, false);
    else
        keyControl.set (keyStr, signedText (f.semitones, 0), std::abs (f.semitones) == 1 ? "semitone" : "semitones",
                        false, f.semitones != 0 || f.cents != 0, false);

    if (src > 0)
    {
        const double out = std::round (f.outputBpm (src) * 10.0) / 10.0;
        const double host = proc.getHostBpm();
        const bool synced = host > 0 && std::abs (f.outputBpm (src) - host) < 0.05;
        const auto sub = f.changesTempo (src) ? signedText ((f.tempoRatio (src) - 1.0) * 100.0, 1) + "% from " + Analyzer::formatBpm (src)
                                              : juce::String ("original tempo");
        tempoControl.set (Analyzer::formatBpm (out), sub, f.changesTempo (src), synced, true);
    }
    else
        tempoControl.set ("--", "no BPM found", false, false, false);

    resetButton.setEnabled (f.changesTempo (src) || f.changesPitch (src) || f.cents != 0 || f.semitones != 0 || ! f.keyLock || f.reverse);
    keyLockButton.setToggleState (f.keyLock, juce::dontSendNotification);
    reverseButton.setToggleState (f.reverse, juce::dontSendNotification);
}

void CrateEditor::updatePadPanel()
{
    const auto& p = snap.pads[(size_t) juce::jlimit (0, kNumPads - 1, snap.selectedPad)];
    const bool live = ! p.empty();

    auto seconds = [] (float s)
    {
        if (s < 0.0005f) return juce::String ("0 ms");
        if (s < 1.0f) return juce::String (juce::roundToInt (s * 1000.0f)) + " ms";
        return juce::String (s, 2) + " s";
    };
    auto hz = [] (double f) { return f >= 1000.0 ? juce::String (f / 1000.0, 1) + "k" : juce::String (juce::roundToInt (f)); };

    levelKnob.set ((p.level + 40.0f) / 46.0f, p.level <= -39.9f ? juce::String ("Off") : signedText (p.level, 1) + " dB", live, std::abs (p.level) > 0.05f);
    attackKnob.set (std::cbrt (p.attack / 10.0f), seconds (p.attack), live, p.attack > 0.0005f);
    releaseKnob.set (std::cbrt (p.release / 10.0f), seconds (p.release), live, p.release > 0.0005f);
    juce::String filt = "Off";
    if (p.filter < -0.01f) filt = "LP " + hz (20000.0 * std::pow (80.0 / 20000.0, (double) -p.filter));
    else if (p.filter > 0.01f) filt = "HP " + hz (20.0 * std::pow (8000.0 / 20.0, (double) p.filter));
    filterKnob.set ((p.filter + 1.0f) * 0.5f, filt, live, std::abs (p.filter) > 0.01f);
    padKeyKnob.set ((p.semitones + 24) / 48.0f, p.semitones == 0 ? juce::String ("0 st") : signedText (p.semitones, 0) + " st", live, p.semitones != 0);
    const double outBpm = snap.outputBpm() * p.tempo;
    padTempoKnob.set ((float) (std::log (p.tempo / 0.5) / std::log (4.0)),
                      std::abs (p.tempo - 1.0f) < 0.004f ? juce::String ("100%")
                          : juce::String (juce::roundToInt (p.tempo * 100.0f)) + "%" + (outBpm > 0 ? "  " + Analyzer::formatBpm (std::round (outBpm)) : juce::String()),
                      live, std::abs (p.tempo - 1.0f) > 0.004f);
    padHalfButton.setEnabled (live && p.tempo > 0.51f);
    padDoubleButton.setEnabled (live && p.tempo < 1.99f);
    padReverseButton.setEnabled (live);
    padReverseButton.setToggleState (p.reverse, juce::dontSendNotification);
    starButton.setEnabled (live);
    starButton.setToggleState (p.favourite, juce::dontSendNotification);
    deleteButton.setEnabled (live);
}

// ------------------------------------------------------------------ timer

void CrateEditor::timerCallback()
{
    // MIDI coming in: learn it, or say what to do with it.
    Source src;
    if (proc.lastMidi (midiSeq, src))
    {
        if (learning) learnFrom (src);
        else if (src.kind == Source::Kind::note && ! snap.keysMode)
        {
            bool mapped = false;
            for (const auto& b : proc.getMappings().bindings)
                if (b.source.kind == src.kind && b.source.number == src.number && (b.source.channel == 0 || b.source.channel == src.channel))
                    mapped = true;
            if (! mapped)
            {
                hint = "MIDI note " + juce::MidiMessage::getMidiNoteName (src.number, true, true, 3)
                     + " isn't mapped. Use Learn to map it, or turn on Keys to play the selected pad.";
                hintUntil = juce::Time::getMillisecondCounter() + 5000;
                root.repaint();
            }
        }
    }
    if (hintUntil != 0 && juce::Time::getMillisecondCounter() > hintUntil)
    {
        hint = {};
        hintUntil = 0;
        root.repaint();
    }

    const double host = proc.getHostBpm();
    const bool previewing = proc.isPreviewPlaying();
    const bool chopPlaying = proc.isChopPlaying();
    if (proc.getVersion() != lastVersion || std::abs (host - lastHostBpm) > 0.001 || previewing != wasPreviewing || chopPlaying != wasChopPlaying)
    {
        lastHostBpm = host;
        wasPreviewing = previewing;
        wasChopPlaying = chopPlaying;
        refresh();
    }

    if (snap.status.busy()) root.repaint (0, kBaseH - 34, kBaseW, 34);
    const bool following = proc.getFollowHost() && proc.isHostPlaying();
    if (previewing || following || proc.getShownPad() >= 0)
    {
        if (previewing || following) wave.followPlayhead (proc.getPlayPosition() * snap.lengthSeconds);
        else if (proc.getShownSeconds() >= 0)
            wave.followPlayhead (snap.flip.reverse ? snap.lengthSeconds - proc.getShownSeconds() : proc.getShownSeconds());
        wave.repaint();
        overview.repaint();
    }
    if (chopPlaying || snap.recordState == RecordState::recording)
    {
        if (snap.recordState == RecordState::recording) refresh();
        else chopLane.repaint();
    }
}

// ------------------------------------------------------------------ learn

void CrateEditor::setLearn (bool on)
{
    learning = on;
    learn.setVisible (on);
    learn.setInterceptsMouseClicks (on, false);
    if (on)
    {
        learn.toFront (false);
        learn.selected = {};
        hint = {};
        Source ignored;
        proc.lastMidi (midiSeq, ignored);
        grabKeyboardFocus();
    }
    else
    {
        hint = "Mappings saved. They work in every project.";
        hintUntil = juce::Time::getMillisecondCounter() + 3000;
    }
    refresh();
}

void CrateEditor::learnFrom (const Source& s)
{
    const auto t = learn.selected;
    if (! t.valid())
    {
        hint = "Click the pad or control you want to map first.";
        root.repaint();
        return;
    }
    const auto now = juce::Time::getMillisecondCounter();
    if (s == lastLearned && now - lastLearnedAt < 1500)
    {
        lastLearnedAt = now;   // still turning the same knob, or letting go of the same pad
        return;
    }
    for (const auto& existing : proc.getMappings().sourcesFor (t))
        if (existing == s) return;
    if (t.isContinuous() && s.kind != Source::Kind::cc)
    {
        hint = t.label() + " is a knob, so it needs a knob or slider on your controller. Use the arrows for keys and pads.";
        root.repaint();
        return;
    }
    proc.bind (s, t);
    lastLearned = s;
    lastLearnedAt = now;
    hint = s.label() + (t.control == Control::pad ? " now plays " : t.isContinuous() ? " now turns " : " now presses ") + t.label() + ".";

    // Mapping pads one after another: hit your controller's pads in order and they map in order.
    if (t.control == Control::pad && t.index + 1 < kNumPads)
    {
        learn.selected = { Control::pad, t.index + 1 };
        hint << " Now pad " << (t.index + 2) << ".";
    }
    learn.repaint();
    refresh();
}

// ------------------------------------------------------------------ keys

void CrateEditor::mouseDown (const juce::MouseEvent& e)
{
    // After typing a link, a click anywhere else gives the keyboard back to the pads.
    if (e.eventComponent != &link && ! link.isParentOf (e.eventComponent))
        grabKeyboardFocus();
}

void CrateEditor::releaseHeldKeys()
{
    for (const auto& [code, held] : keysHeld)
    {
        juce::ignoreUnused (code);
        if (held.first >= 0) proc.padPressed (held.first, false);
        else if (held.first == -1) proc.keysNote (held.second, false);
    }
    keysHeld.clear();
}

bool CrateEditor::keyPressed (const juce::KeyPress& key)
{
    if (link.hasKeyboardFocus (true)) return false;
    const int code = Mappings::normaliseKey (key.getKeyCode());
    const auto mods = key.getModifiers();

    if (learning)
    {
        if (key == juce::KeyPress::escapeKey) { setLearn (false); return true; }
        if (key == juce::KeyPress::backspaceKey || key == juce::KeyPress::deleteKey)
        {
            if (learn.selected.valid()) learn.onClear (learn.selected);
            return true;
        }
        if (mods.isCommandDown() || mods.isCtrlDown() || mods.isAltDown()) return false;
        learnFrom ({ Source::Kind::key, code, 0 });
        return true;
    }

    if (mods.isCommandDown() || mods.isCtrlDown())
    {
        if (code == 'Z') { if (mods.isShiftDown()) proc.redo(); else proc.undo(); return true; }
        if (code == 'Y') { proc.redo(); return true; }
        return false;
    }
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey) { proc.deleteSelectedPads(); return true; }
    if (keysHeld.count (code) > 0) return true;   // key repeat

    if (snap.keysMode)
    {
        if (code == 'Z') { proc.setKeysOctave (snap.keysOctave - 1); return true; }
        if (code == 'X') { proc.setKeysOctave (snap.keysOctave + 1); return true; }
        const int semi = pianoKeySemitone (code);
        if (semi >= 0)
        {
            const int semis = semi + 12 * snap.keysOctave;
            keysHeld[code] = { -1, semis };
            proc.keysNote (semis, true);
            return true;
        }
    }

    const auto t = proc.getMappings().forKey (code);
    if (t.control == Control::pad)
    {
        keysHeld[code] = { t.index, 0 };
        proc.selectPad (t.index, false);
        proc.padPressed (t.index, true);
        return true;
    }
    if (t.valid() && ! t.isContinuous())
    {
        keysHeld[code] = { -2, 0 };
        proc.perform (t, 1.0f);
        return true;
    }
    return false;
}

bool CrateEditor::keyStateChanged (bool isKeyDown)
{
    if (isKeyDown) return false;
    bool used = false;
    for (auto it = keysHeld.begin(); it != keysHeld.end();)
    {
        const int code = it->first;
        if (juce::KeyPress::isKeyCurrentlyDown (code) || juce::KeyPress::isKeyCurrentlyDown (juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) code)))
        {
            ++it;
            continue;
        }
        const auto [pad, semis] = it->second;
        if (pad >= 0) proc.padPressed (pad, false);
        else if (pad == -1) proc.keysNote (semis, false);
        it = keysHeld.erase (it);
        used = true;
    }
    return used;
}

// ------------------------------------------------------------------ actions and menus

void CrateEditor::openFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Open an audio or video file", juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                   "*.wav;*.wave;*.aif;*.aiff;*.flac;*.mp3;*.ogg;*.opus;*.m4a;*.aac;*.wma;*.caf;*.mp4;*.mov;*.mkv;*.webm;*.avi");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto f = fc.getResult();
                              if (f.existsAsFile()) proc.importFile (f);
                          });
}

bool CrateEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    if (files.size() != 1) return false;
    const juce::File f (files[0]);
    // Not the WAVs Crate itself is handing out (a drag out of the waveform that lands back on Crate).
    if (f == snap.info.audioFile || f == snap.editFile || f == snap.chopFile) return false;
    return Grabber::looksLikeAudio (f);
}

void CrateEditor::filesDropped (const juce::StringArray& files, int, int)
{
    fileHover = false;
    root.repaint();
    if (files.size() == 1) proc.importFile (juce::File (files[0]));
}

void CrateEditor::paintDropTarget (juce::Graphics& g)
{
    g.fillAll (plate.withAlpha (0.9f));
    auto area = juce::Rectangle<float> (0, 0, (float) kBaseW, (float) kBaseH).reduced (10.0f);
    g.setColour (glass);
    g.fillRoundedRectangle (area, 14.0f);
    g.setColour (red2);
    g.drawRoundedRectangle (area.reduced (1.0f), 14.0f, 2.0f);
    g.setColour (light);
    g.setFont (font (44.0f, Weight::displayBold));
    g.drawText ("Drop it to load it", area.withTrimmedBottom (40.0f), juce::Justification::centred);
    g.setColour (mute);
    g.setFont (font (14.0f));
    g.drawText ("Crate makes a WAV of it in Crate Grabs and finds the BPM and key.", area.withTrimmedTop (60.0f), juce::Justification::centred);
}

void CrateEditor::grabOrCancel()
{
    if (snap.status.busy()) { proc.cancel(); return; }
    auto pasted = link.getText().trim();

    // A file path pasted into the box (Windows' "Copy as path" puts quotes around it).
    const auto path = pasted.unquoted().trim();
    if (juce::File::isAbsolutePath (path) && juce::File (path).existsAsFile())
    {
        proc.importFile (juce::File (path));
        return;
    }
    if (pasted.isEmpty())
    {
        pasted = juce::SystemClipboard::getTextFromClipboard().trim();
        if (pasted.isNotEmpty()) link.setText (pasted, false);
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

void CrateEditor::showAutosetMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader ("Fill the pads with");
    m.addItem (1, "Find samples: the best spots to sample, on the beat", true, snap.autosetMode == AutosetMode::findSamples);
    m.addItem (2, "Slicer: even slices from the playhead", true, snap.autosetMode == AutosetMode::slicer);
    m.addItem (3, "Random: anywhere on the beat", true, snap.autosetMode == AutosetMode::random);
    m.addItem (4, "Key shift pad: the selected pad a semitone apart", true, snap.autosetMode == AutosetMode::keyShift);
    m.addSeparator();
    m.addItem (5, "Clear every pad that isn't starred");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&findModeButton),
                     [this] (int r)
                     {
                         if (r >= 1 && r <= 4)
                         {
                             proc.setAutosetMode ((AutosetMode) (r - 1));
                             proc.autoset();
                         }
                         else if (r == 5)
                         {
                             proc.pushUndo();
                             auto b = proc.getPads();
                             for (auto& p : b) if (! p.favourite) p = PadParams();
                             proc.setPads (b);
                         }
                     });
}

void CrateEditor::showSliceMenu()
{
    juce::PopupMenu m;
    const double lengths[] = { 0.25, 0.5, 1.0, 2.0, 4.0, 8.0, 16.0 };
    for (int i = 0; i < 7; ++i)
        m.addItem (i + 1, sliceName (lengths[i]), true, std::abs (snap.sliceBeats - lengths[i]) < 1e-6);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&sliceLengthButton),
                     [this, lengths] (int r) { if (r >= 1 && r <= 7) proc.setSliceBeats (lengths[r - 1]); });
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
        recentMenu.addItem (100 + i, label + (tags.isEmpty() ? juce::String() : "   " + tags.joinIntoString (" ")), r.info.audioFile.existsAsFile());
    }
    if (recent.isEmpty()) recentMenu.addItem (99, "Nothing yet", false);

    juce::PopupMenu sizeMenu;
    for (int pct : { 70, 80, 90, 100, 115, 130, 150 })
        sizeMenu.addItem (300 + pct, juce::String (pct) + "%", true, std::abs (scale * 100.0 - pct) < 1.5);

    juce::PopupMenu m;
    m.addItem (10, "Open an audio file...");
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
            tempoMenu.addItem (10000 + (int) std::lround (t * 10.0), Analyzer::formatBpm (t) + " BPM", true, std::abs (t - snap.sourceBpm()) < 0.01);
        m.addSubMenu ("The original is really at", tempoMenu);
    }
    m.addSubMenu ("Size", sizeMenu);
    m.addItem (8, "Learn mappings", true, learning);
    m.addItem (9, "Reset mappings to the defaults");
    m.addSeparator();
    m.addItem (3, "Update yt-dlp");
    m.addItem (4, "Reinstall helpers");
    m.addItem (5, "Open the last grab's log");
    m.addItem (6, "About Crate");

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&menuButton).withMinimumWidth (240),
                     [this, recent] (int result)
                     {
                         if (result >= 10000) proc.setShownBpm ((result - 10000) / 10.0);
                         else if (result >= 300 && result < 500) setScale ((result - 300) / 100.0);
                         else if (result >= 100 && result < 200 && result - 100 < recent.size()) proc.reopen (recent[result - 100]);
                         else if (result == 7)
                         {
                             const auto f = snap.editState == EditState::ready && snap.editFile.existsAsFile() ? snap.editFile : snap.info.audioFile;
                             if (f.existsAsFile()) f.revealToUser();
                         }
                         else if (result == 1) { Tools::grabsDir().createDirectory(); Tools::grabsDir().startAsProcess(); }
                         else if (result == 2 && snap.info.url.isNotEmpty())
                         {
                             juce::SystemClipboard::copyTextToClipboard (snap.info.url);
                             proc.showMessage ("Copied the link.");
                         }
                         else if (result == 8) setLearn (! learning);
                         else if (result == 10) openFile();
                         else if (result == 9) { proc.resetMappings(); proc.showMessage ("Mappings are back to the defaults: Z X C V, A S D F, Q W E R, 1 2 3 4 and MIDI C1 to D#2."); }
                         else if (result == 3) proc.updateHelpers();
                         else if (result == 4) proc.reinstallHelpers();
                         else if (result == 5)
                         {
                             auto log = Tools::crateDir().getChildFile ("last-grab.log");
                             if (log.existsAsFile()) log.startAsProcess();
                             else proc.showMessage ("No grabs logged yet.");
                         }
                         else if (result == 6)
                             proc.showMessage ("Crate " JUCE_APPLICATION_VERSION_STRING ". Uses yt-dlp, FFmpeg, Deno, Demucs and Signalsmith Stretch. Only grab beats you have the right to use.");
                     });
}

} // namespace crate
