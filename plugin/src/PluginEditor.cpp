#include "PluginEditor.h"
#include "Tools.h"

namespace crate
{

using namespace theme;

namespace
{
constexpr int kW = 820, kH = 640, kPad = 20;

const juce::String dot1 = juce::String::fromUTF8 (" \xc2\xb7 ");
const juce::String dot2 = juce::String::fromUTF8 ("  \xc2\xb7  ");

juce::String formatTime (double seconds)
{
    const int s = (int) std::lround (seconds);
    return juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2);
}

// The half / normal / double tempos, minus the one currently shown.
juce::Array<double> otherTempos (double detected, double shown)
{
    juce::Array<double> out;
    for (double t : { detected / 2.0, detected, detected * 2.0 })
        if (std::abs (t - shown) > 0.01)
            out.add (t);
    while (out.size() > 2) out.remove (1);
    return out;
}

juce::String camelotNeighbours (int key)
{
    if (key < 0) return {};
    const auto c = Analyzer::camelot (key);
    const int n = c.dropLastCharacters (1).getIntValue();
    const auto letter = c.getLastCharacters (1);
    const auto other = letter == "A" ? "B" : "A";
    return "Mixes with " + juce::String ((n + 10) % 12 + 1) + letter + dot1 + juce::String (n % 12 + 1) + letter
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

void WaveformView::setData (std::shared_ptr<const std::vector<float>> p, bool rev, const juce::String& c, bool drag)
{
    if (p == peaks && rev == reversed && c == chip && drag == canDrag) return;
    peaks = std::move (p);
    reversed = rev;
    chip = c;
    canDrag = drag;
    repaint();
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

    auto area = r.reduced (12.0f, 10.0f);
    const float barW = 2.0f, gap = 1.0f;
    const int bars = (int) (area.getWidth() / (barW + gap));
    const auto& p = *peaks;
    const double pos = proc.getPlayPosition();
    const bool active = proc.isPreviewPlaying() || (proc.getFollowHost() && proc.isHostPlaying()) || pos > 0.0005;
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
        g.setColour (active && x > playX ? col.withAlpha (0.38f) : col);
        g.fillRoundedRectangle (x, area.getCentreY() - h * 0.5f, barW, h, 1.0f);
    }

    if (active)
    {
        g.setColour (light);
        g.fillRect (juce::Rectangle<float> (playX - 0.75f, area.getY() - 4.0f, 1.5f, area.getHeight() + 8.0f));
    }

    // The hint chip.
    const juce::String hint = hover && canDrag ? juce::String::fromUTF8 ("Drag into your DAW  \xe2\x86\x92") : chip;
    g.setFont (font (hover ? 13.0f : 11.0f, Weight::semibold));
    const float tw = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), hint) + 24.0f;
    auto chipBox = hover ? juce::Rectangle<float> (tw, 30.0f).withCentre (r.getCentre())
                         : juce::Rectangle<float> (tw, 22.0f).withPosition (r.getX() + 10.0f, r.getY() + 8.0f);
    g.setColour (ink.withAlpha (0.82f));
    g.fillRoundedRectangle (chipBox, chipBox.getHeight() * 0.5f);
    g.setColour (hover ? red.withAlpha (0.7f) : line2);
    g.drawRoundedRectangle (chipBox, chipBox.getHeight() * 0.5f, 1.0f);
    g.setColour (hover ? light : mute);
    g.drawText (hint, chipBox, juce::Justification::centred);
}

void WaveformView::mouseDown (const juce::MouseEvent&)
{
    dragging = false;
}

void WaveformView::mouseDrag (const juce::MouseEvent& e)
{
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
    if (dragging || peaks == nullptr)
        return;

    const auto area = getLocalBounds().toFloat().reduced (12.0f, 10.0f);
    proc.seek ((e.position.x - area.getX()) / area.getWidth());
    proc.setPreviewPlaying (true);
}

// ================================================================== editor

CrateEditor::CrateEditor (CrateProcessor& p) : juce::AudioProcessorEditor (p), proc (p)
{
    setLookAndFeel (&lnf);
    setSize (kW, kH);
    setWantsKeyboardFocus (true);

    link.setFont (font (15.0f));
    link.setIndents (16, 0);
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
    altTile.setTooltip ("Producers label some beats at half or double time. Click a number to use it instead.");
    altTile.onClick = [this] (const juce::MouseEvent& e)
    {
        const double base = snap.analysis.bpm;
        if (base <= 0) return;
        auto options = otherTempos (base, snap.shownBpm);
        if (options.size() < 2) return;
        proc.setShownBpm (e.position.x < altTile.getWidth() * 0.5f ? options[0] : options[1]);
    };
    for (auto* t : { &bpmTile, &keyTile, &camelotTile, &altTile })
        addChildComponent (t);

    wave.setTooltip ("Drag this into your DAW's timeline or onto a sampler. Click to preview from that spot.");
    addChildComponent (wave);

    playButton.onClick = [this] { proc.setPreviewPlaying (! proc.isPreviewPlaying()); };
    playButton.setTooltip ("Preview through this channel");
    addChildComponent (playButton);

    followSwitch.setToggleState (proc.getFollowHost(), juce::dontSendNotification);
    followSwitch.onClick = [this] { proc.setFollowHost (followSwitch.getToggleState()); };
    followSwitch.setTooltip ("While your DAW plays, Crate plays the beat from the song position, so you can write over it without dragging it in");
    addChildComponent (followSwitch);

    showFileButton.onClick = [this]
    {
        const auto f = snap.editState == EditState::ready && snap.editFile.existsAsFile() ? snap.editFile : snap.info.audioFile;
        if (f.existsAsFile()) f.revealToUser();
    };
    showFileButton.setTooltip ("Open the Crate Grabs folder with this WAV selected");
    addChildComponent (showFileButton);

    // ---- Flip controls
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
            else if (detune)
                f.cents += d * (fine ? 1 : 5);
            else
                f.semitones += d;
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
    resetButton.setTooltip ("Back to the original key and tempo");
    resetButton.onClick = [this] { detuneMode = false; changeFlip ([] (FlipSettings& f, double) { f = FlipSettings(); }); };

    for (juce::Component* c : { (juce::Component*) &keyControl, (juce::Component*) &tempoControl,
                                (juce::Component*) &resetButton, (juce::Component*) &keyLockSwitch, (juce::Component*) &reverseSwitch })
        addChildComponent (c);

    refresh();
    startTimerHz (30);
}

CrateEditor::~CrateEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

juce::Rectangle<int> CrateEditor::cardArea() const
{
    return { kPad, 154, kW - 2 * kPad, 124 };
}

juce::Rectangle<int> CrateEditor::flipArea() const
{
    return { kPad, 384, getWidth() - 2 * kPad, 104 };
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
    menuButton.setBounds (w - kPad - 36, 12, 36, 32);

    link.setBounds (kPad, 64, w - 2 * kPad - 132, 46);
    grabButton.setBounds (w - kPad - 120, 64, 120, 46);

    const int tileW = (w - 2 * kPad - 3 * 10) / 4;
    int x = kPad;
    for (auto* t : { &bpmTile, &keyTile, &camelotTile, &altTile })
    {
        t->setBounds (x, 292, tileW, 80);
        x += tileW + 10;
    }

    // Flip panel: KEY / DETUNE and TEMPO boxes on top, switches below.
    {
        auto area = flipArea().reduced (14, 10);
        auto row = area.removeFromTop (56);
        keyControl.setBounds (row.removeFromLeft (300));
        row.removeFromLeft (14);
        tempoControl.setBounds (row.removeFromLeft (298));
        resetButton.setBounds (row.removeFromRight (86).withSizeKeepingCentre (86, 34));

        area.removeFromTop (6);
        auto row2 = area.removeFromTop (24);
        keyLockSwitch.setBounds (row2.removeFromLeft (120));
        row2.removeFromLeft (12);
        reverseSwitch.setBounds (row2.removeFromLeft (110));
    }

    wave.setBounds (kPad, 500, w - 2 * kPad, 76);

    playButton.setBounds (kPad, 592, 36, 36);
    followSwitch.setBounds (kPad + 128, 594, 230, 32);
    showFileButton.setBounds (w - kPad - 112, 594, 112, 32);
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
        auto logoArea = juce::Rectangle<float> (kPad, 13.0f, 30.0f, 30.0f);
        juce::Path clip;
        clip.addRoundedRectangle (logoArea, 8.0f);
        g.saveState();
        g.reduceClipRegion (clip);
        g.drawImage (logo(), logoArea, juce::RectanglePlacement::stretchToFit);
        g.restoreState();

        g.setColour (light);
        g.setFont (font (20.0f, Weight::extrabold).withExtraKerningFactor (-0.02f));
        g.drawText ("Crate", kPad + 40, 12, 80, 32, juce::Justification::centredLeft);

        g.setColour (line);
        g.fillRect (0, 55, getWidth(), 1);
    }

    // Progress + status line.
    {
        auto track = juce::Rectangle<float> (kPad, 119.0f, (float) getWidth() - 2 * kPad, 3.0f);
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
        g.drawFittedText (snap.status.message, kPad, 127, getWidth() - 2 * kPad, 18, juce::Justification::centredLeft, 1, 0.85f);
    }

    const auto card = cardArea();

    if (! snap.info.hasAudio() && snap.peaks == nullptr)
    {
        // Empty state.
        auto area = juce::Rectangle<int> (kPad, 160, getWidth() - 2 * kPad, getHeight() - 160 - kPad);
        g.setColour (ink2.withAlpha (0.6f));
        g.fillRoundedRectangle (area.toFloat(), 14.0f);
        {
            const float dash[] = { 5.0f, 5.0f };
            juce::Path outline;
            outline.addRoundedRectangle (area.toFloat().reduced (0.5f), 14.0f);
            juce::PathStrokeType stroke (1.0f);
            juce::Path dashed;
            stroke.createDashedStroke (dashed, outline, dash, 2);
            g.setColour (line2);
            g.fillPath (dashed);
        }

        const int top = area.getCentreY() - 100;
        auto logoArea = juce::Rectangle<float> (64.0f, 64.0f).withCentre ({ (float) area.getCentreX(), (float) top + 32.0f });
        juce::Path clip;
        clip.addRoundedRectangle (logoArea, 16.0f);
        g.saveState();
        g.reduceClipRegion (clip);
        g.setOpacity (0.9f);
        g.drawImage (logo(), logoArea, juce::RectanglePlacement::stretchToFit);
        g.restoreState();

        g.setColour (light);
        g.setFont (font (19.0f, Weight::extrabold));
        g.drawText ("Dig up a beat.", area.withY (top + 78).withHeight (28), juce::Justification::centred);

        g.setColour (mute);
        g.setFont (font (13.5f));
        g.drawFittedText ("Paste a YouTube link and hit Grab. Crate saves it as a WAV, finds the BPM and key,\nlets you flip the key and tempo, and you drag it straight into your project.",
                          area.withY (top + 112).withHeight (44).reduced (40, 0), juce::Justification::centredTop, 2);

        g.setColour (dim);
        g.setFont (font (12.0f));
        g.drawText ("WAVs land in  " + Tools::grabsDir().getFullPathName(),
                    area.withY (area.getBottom() - 46).withHeight (20), juce::Justification::centred);
        return;
    }

    // Thumbnail.
    auto thumbArea = card.withWidth (220).toFloat();
    {
        juce::Path clip;
        clip.addRoundedRectangle (thumbArea, 12.0f);
        g.saveState();
        g.reduceClipRegion (clip);
        if (thumb.isValid())
        {
            g.drawImage (thumb, thumbArea, juce::RectanglePlacement::centred | juce::RectanglePlacement::fillDestination);
        }
        else
        {
            g.setGradientFill (juce::ColourGradient (purple, thumbArea.getX(), thumbArea.getY(), ink3, thumbArea.getRight(), thumbArea.getBottom(), false));
            g.fillRect (thumbArea);
            g.setOpacity (0.85f);
            g.drawImage (logo(), juce::Rectangle<float> (48.0f, 48.0f).withCentre (thumbArea.getCentre()), juce::RectanglePlacement::stretchToFit);
        }
        g.restoreState();
        g.setColour (line2);
        g.drawRoundedRectangle (thumbArea.reduced (0.5f), 12.0f, 1.0f);
    }

    // Title, channel, details.
    auto info = card.withTrimmedLeft (236);
    const auto title = snap.info.title.isNotEmpty() ? snap.info.title : snap.info.audioFile.getFileNameWithoutExtension();
    g.setColour (light);
    g.setFont (font (18.0f, Weight::semibold));
    const bool twoLines = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), title) > (float) info.getWidth();
    g.drawFittedText (title, info.removeFromTop (twoLines ? 48 : 26), juce::Justification::topLeft, 2, 0.9f);

    g.setColour (mute);
    g.setFont (font (13.5f));
    g.drawText (snap.info.uploader, info.removeFromTop (22), juce::Justification::centredLeft);

    juce::StringArray details;
    if (snap.analysis.hasKey() || snap.analysis.hasBpm())
        details.add ("Original " + (snap.analysis.hasKey() ? Analyzer::keyShort (snap.analysis.key) : juce::String())
                     + (snap.analysis.hasBpm() ? "  " + Analyzer::formatBpm (snap.sourceBpm()) + " BPM" : juce::String()));
    if (snap.info.durationSec > 0) details.add (formatTime (snap.info.durationSec));
    if (snap.info.sampleRate > 0) details.add (juce::String (snap.info.sampleRate / 1000.0, 1).replace (".0", "") + " kHz WAV");
    if (std::abs (snap.analysis.tuningCents) >= 15.0)
        details.add ("tuned " + juce::String (juce::roundToInt (snap.analysis.tuningCents)) + " cents off A440");
    g.setColour (dim);
    g.setFont (font (12.5f));
    g.drawText (details.joinIntoString (dot2), info.removeFromTop (20), juce::Justification::centredLeft);

    // File name chip: what your DAW will call the clip.
    if (snap.info.audioFile != juce::File())
    {
        auto chipRow = info.removeFromBottom (24);
        g.setFont (font (11.5f, Weight::semibold));
        const bool flipped = ! snap.flip.isNeutral (snap.sourceBpm());
        const auto name = ! flipped ? snap.info.audioFile.getFileName()
                        : (snap.editState == EditState::ready ? snap.editFile.getFileName() : juce::String ("Rendering the flipped WAV..."));
        const float tw = juce::jmin ((float) chipRow.getWidth(), juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), name) + 22.0f);
        auto chip = chipRow.toFloat().withWidth (tw);
        g.setColour (purple.withAlpha (0.45f));
        g.fillRoundedRectangle (chip, 12.0f);
        g.setColour (line2);
        g.drawRoundedRectangle (chip.reduced (0.5f), 12.0f, 1.0f);
        g.setColour (light.withAlpha (0.9f));
        g.drawFittedText (name, chip.toNearestInt().reduced (11, 0), juce::Justification::centredLeft, 1, 0.8f);
    }

    // Bottom bar label.
    g.setColour (light);
    g.setFont (font (13.5f, Weight::semibold));
    g.drawText (proc.isPreviewPlaying() ? "Stop" : "Preview", kPad + 46, 594, 70, 32, juce::Justification::centredLeft);

    // Flip panel background.
    {
        const auto fa = flipArea().toFloat();
        g.setColour (ink2.withAlpha (0.55f));
        g.fillRoundedRectangle (fa, 14.0f);
        g.setColour (line);
        g.drawRoundedRectangle (fa.reduced (0.5f), 14.0f, 1.0f);

        g.setColour (dim);
        g.setFont (font (11.5f));
        const auto hint = snap.flip.isNeutral (snap.sourceBpm()) ? juce::String ("Changes save to a new WAV automatically, ready to drag.")
                        : snap.editState == EditState::ready ? juce::String ("Flipped WAV ready. Drag the waveform.")
                        : juce::String ("Rendering the flipped WAV...");
        g.drawText (hint, fa.toNearestInt().reduced (14, 10).removeFromBottom (24).withTrimmedLeft (260),
                    juce::Justification::centredRight);
    }
}

void CrateEditor::refresh()
{
    snap = proc.snapshot();
    lastVersion = snap.version;

    const bool loaded = snap.info.hasAudio() || snap.peaks != nullptr;
    for (juce::Component* c : { (juce::Component*) &bpmTile, (juce::Component*) &keyTile, (juce::Component*) &camelotTile,
                                (juce::Component*) &altTile, (juce::Component*) &wave, (juce::Component*) &playButton,
                                (juce::Component*) &followSwitch, (juce::Component*) &showFileButton,
                                (juce::Component*) &keyControl, (juce::Component*) &tempoControl,
                                (juce::Component*) &resetButton, (juce::Component*) &keyLockSwitch, (juce::Component*) &reverseSwitch })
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

    // BPM (what you'll get after the flip).
    const double host = proc.getHostBpm();
    const double shownOut = std::round (outBpm * 10.0) / 10.0;
    juce::String bpmSub;
    if (! a.hasBpm())                 bpmSub = "Couldn't find a steady beat";
    else if (tempoChanged)            bpmSub = "Was " + Analyzer::formatBpm (src) + dot2 + "click to copy";
    else if (a.bpmConfidence < 0.15)  bpmSub = "Double-check this one by ear";
    else if (host > 0 && std::abs (host - outBpm) < 0.05) bpmSub = "Same as your project";
    else if (host > 0)                bpmSub = "Project is at " + Analyzer::formatBpm (std::round (host * 100.0) / 100.0) + dot2 + "click to copy";
    else                              bpmSub = "Click to copy";
    bpmTile.set (Analyzer::formatBpm (shownOut), bpmSub, a.hasBpm() && ! tempoChanged && a.bpmConfidence < 0.15);

    // Key.
    if (a.hasKey())
    {
        juce::String sub;
        if (keyChanged)
            sub = "Was " + Analyzer::keyShort (a.key) + (residual != 0 ? dot2 + (residual > 0 ? "+" : "") + juce::String (residual) + " cents" : juce::String());
        else if (a.keyConfidence < 0.3 && a.altKey >= 0)
            sub = "Could also be " + Analyzer::keyName (a.altKey);
        else
            sub = Analyzer::keyName (a.key) + dot2 + "rel. " + Analyzer::relativeKey (a.key);
        keyTile.set (Analyzer::keyShort (outKey), sub, false);
        camelotTile.set (Analyzer::camelot (outKey), camelotNeighbours (outKey));
    }
    else
    {
        keyTile.set ("?", "No clear key (drums only?)");
        camelotTile.set ("?", {});
    }

    // Half / double relabels the original tempo.
    if (a.hasBpm())
    {
        auto options = otherTempos (a.bpm, src);
        if (options.size() >= 2)
            altTile.set (Analyzer::formatBpm (options[0]) + dot2 + Analyzer::formatBpm (options[1]),
                         std::abs (src - a.bpm) > 0.01 ? "Detected " + Analyzer::formatBpm (a.bpm) + ", click to switch" : "Original at half / double time");
    }
    else
    {
        altTile.set ("-", {});
    }

    updateFlipControls();

    // Waveform chip.
    juce::String chip = "WAV" + dot2 + "drag me";
    bool canDrag = snap.info.hasAudio();
    if (! f.isNeutral (src))
    {
        switch (snap.editState)
        {
            case EditState::ready:     chip = "Flipped WAV" + dot2 + "drag me"; break;
            case EditState::rendering: chip = "Rendering flip  " + juce::String (juce::roundToInt (snap.editProgress * 100.0f)) + "%"; canDrag = false; break;
            case EditState::failed:    chip = "Render failed. Change a control to retry"; canDrag = false; break;
            case EditState::waiting:
            case EditState::none:      chip = "Rendering flip..."; canDrag = false; break;
        }
    }
    wave.setData (snap.peaks, f.reverse, chip, canDrag);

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

    // KEY / DETUNE: the key you'll hear, and how far it moved.
    const double semis = f.totalSemitones (src);
    const auto keyText = a.hasKey() ? Analyzer::keyShort (shiftedKey (a.key, semis)) : juce::String ("--");
    if (! f.keyLock)
        keyControl.set (keyText, signedText (semis, 1), "linked to tempo", false, f.changesPitch (src), true);
    else if (detuneMode)
        keyControl.set (keyText, signedText (f.cents, 0), "cents", true, f.cents != 0 || f.semitones != 0, false);
    else
        keyControl.set (keyText, signedText (f.semitones, 0), std::abs (f.semitones) == 1 ? "semitone" : "semitones",
                        false, f.semitones != 0 || f.cents != 0, false);

    // TEMPO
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
    {
        tempoControl.set ("--", "no BPM found", false, false, false);
    }

    resetButton.setEnabled (! f.isNeutral (src) || f.cents != 0 || f.semitones != 0 || ! f.keyLock);
    keyLockSwitch.setToggleState (f.keyLock, juce::dontSendNotification);
    reverseSwitch.setToggleState (f.reverse, juce::dontSendNotification);
}

void CrateEditor::timerCallback()
{
    const double host = proc.getHostBpm();
    const bool previewing = proc.isPreviewPlaying();

    if (proc.getVersion() != lastVersion || std::abs (host - lastHostBpm) > 0.001 || previewing != wasPreviewing)
    {
        lastHostBpm = host;
        wasPreviewing = previewing;
        refresh();
        return;
    }

    if (snap.status.busy())
        repaint (0, 112, getWidth(), 40);

    if (previewing || (proc.getFollowHost() && proc.isHostPlaying()))
        wave.repaint();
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
    const double shown = snap.shownBpm > 0 ? snap.shownBpm : snap.analysis.bpm;
    if (shown <= 0) return;
    juce::SystemClipboard::copyTextToClipboard (Analyzer::formatBpm (shown));
    proc.showMessage ("Copied " + Analyzer::formatBpm (shown) + " BPM.");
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
    m.addItem (2, "Copy the link");
    m.addSeparator();
    m.addItem (3, "Update yt-dlp");
    m.addItem (4, "Reinstall helpers");
    m.addItem (5, "Open the last grab's log");
    m.addSeparator();
    m.addItem (6, "About Crate");

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&menuButton).withMinimumWidth (230),
                     [this, recent] (int result)
                     {
                         if (result >= 100 && result - 100 < recent.size())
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
