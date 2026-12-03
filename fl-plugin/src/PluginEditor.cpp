#include "PluginEditor.h"
#include "Tools.h"

namespace crate
{

using namespace theme;

namespace
{
constexpr int kW = 760, kH = 520, kPad = 20;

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

void WaveformView::setData (std::shared_ptr<const std::vector<float>> p, const juce::File& f)
{
    if (p == peaks && f == file) return;
    peaks = std::move (p);
    file = f;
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
        const size_t s = (size_t) ((double) b / bars * p.size());
        const size_t e = juce::jmax (s + 1, (size_t) ((double) (b + 1) / bars * p.size()));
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
    const juce::String hint = hover ? juce::String::fromUTF8 ("Drag into your Playlist  \xe2\x86\x92") : "WAV" + dot2 + "drag me";
    g.setFont (font (hover ? 13.0f : 11.0f, Weight::semibold));
    const float tw = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), hint) + 24.0f;
    auto chip = hover ? juce::Rectangle<float> (tw, 30.0f).withCentre (r.getCentre())
                      : juce::Rectangle<float> (tw, 22.0f).withPosition (r.getX() + 10.0f, r.getY() + 8.0f);
    g.setColour (ink.withAlpha (0.82f));
    g.fillRoundedRectangle (chip, chip.getHeight() * 0.5f);
    g.setColour (hover ? red.withAlpha (0.7f) : line2);
    g.drawRoundedRectangle (chip, chip.getHeight() * 0.5f, 1.0f);
    g.setColour (hover ? light : mute);
    g.drawText (hint, chip, juce::Justification::centred);
}

void WaveformView::mouseDown (const juce::MouseEvent&)
{
    dragging = false;
}

void WaveformView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging || e.getDistanceFromDragStart() < 6 || ! file.existsAsFile())
        return;

    dragging = true;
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

    wave.setTooltip ("Drag this into FL's Playlist (or onto a channel). Click to preview from that spot.");
    addChildComponent (wave);

    playButton.onClick = [this] { proc.setPreviewPlaying (! proc.isPreviewPlaying()); };
    playButton.setTooltip ("Preview through this channel");
    addChildComponent (playButton);

    followSwitch.setToggleState (proc.getFollowHost(), juce::dontSendNotification);
    followSwitch.onClick = [this] { proc.setFollowHost (followSwitch.getToggleState()); };
    followSwitch.setTooltip ("While FL plays, Crate plays the beat from the song position, so you can write over it without dragging it in");
    addChildComponent (followSwitch);

    showFileButton.onClick = [this] { if (snap.info.audioFile.existsAsFile()) snap.info.audioFile.revealToUser(); };
    showFileButton.setTooltip ("Open the Crate Grabs folder with this WAV selected");
    addChildComponent (showFileButton);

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

    wave.setBounds (kPad, 384, w - 2 * kPad, 76);

    playButton.setBounds (kPad, 472, 36, 36);
    followSwitch.setBounds (kPad + 128, 474, 230, 32);
    showFileButton.setBounds (w - kPad - 112, 474, 112, 32);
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

        auto pill = juce::Rectangle<float> (kPad + 108.0f, 18.0f, 92.0f, 20.0f);
        g.setColour (purple.withAlpha (0.5f));
        g.fillRoundedRectangle (pill, 10.0f);
        g.setColour (line2);
        g.drawRoundedRectangle (pill, 10.0f, 1.0f);
        g.setColour (mute);
        g.setFont (font (11.0f, Weight::semibold));
        g.drawText ("for FL Studio", pill, juce::Justification::centred);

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
        g.drawFittedText ("Paste a YouTube link and hit Grab. Crate saves it as a WAV, finds the BPM and key,\nand you drag it straight into your Playlist.",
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
    if (snap.info.durationSec > 0) details.add (formatTime (snap.info.durationSec));
    if (snap.info.sampleRate > 0) details.add (juce::String (snap.info.sampleRate / 1000.0, 1).replace (".0", "") + " kHz WAV");
    if (std::abs (snap.analysis.tuningCents) >= 15.0)
        details.add ("tuned " + juce::String (juce::roundToInt (snap.analysis.tuningCents)) + " cents off A440");
    g.setColour (dim);
    g.setFont (font (12.5f));
    g.drawText (details.joinIntoString (dot2), info.removeFromTop (20), juce::Justification::centredLeft);

    // File name chip (what FL will call the clip).
    if (snap.info.audioFile != juce::File())
    {
        auto chipRow = info.removeFromBottom (24);
        g.setFont (font (11.5f, Weight::semibold));
        const auto name = snap.info.audioFile.getFileName();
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
    g.drawText (proc.isPreviewPlaying() ? "Stop" : "Preview", kPad + 46, 474, 70, 32, juce::Justification::centredLeft);
}

void CrateEditor::refresh()
{
    snap = proc.snapshot();
    lastVersion = snap.version;

    const bool loaded = snap.info.hasAudio() || snap.peaks != nullptr;
    for (juce::Component* c : { (juce::Component*) &bpmTile, (juce::Component*) &keyTile, (juce::Component*) &camelotTile,
                                (juce::Component*) &altTile, (juce::Component*) &wave, (juce::Component*) &playButton,
                                (juce::Component*) &followSwitch, (juce::Component*) &showFileButton })
        c->setVisible (loaded);

    grabButton.setButtonText (snap.status.busy() ? "Cancel" : "Grab");
    grabButton.setStyle (snap.status.busy() ? PillButton::Style::ghost : PillButton::Style::primary);

    if (snap.info.thumbFile != thumbFile)
    {
        thumbFile = snap.info.thumbFile;
        thumb = thumbFile.existsAsFile() ? juce::ImageFileFormat::loadFrom (thumbFile) : juce::Image();
    }

    // BPM.
    const auto& a = snap.analysis;
    const double shown = snap.shownBpm > 0 ? snap.shownBpm : a.bpm;
    const double host = proc.getHostBpm();
    juce::String bpmSub;
    if (! a.hasBpm())            bpmSub = "Couldn't find a steady beat";
    else if (a.bpmConfidence < 0.15) bpmSub = "Double-check this one by ear";
    else if (host > 0 && std::abs (host - shown) < 0.05) bpmSub = "FL is on the same tempo";
    else if (host > 0)           bpmSub = "FL is at " + Analyzer::formatBpm (std::round (host * 100.0) / 100.0) + dot2 + "click to copy";
    else                         bpmSub = "Click to copy";
    bpmTile.set (Analyzer::formatBpm (shown), bpmSub, a.hasBpm() && a.bpmConfidence < 0.15);

    // Key.
    if (a.hasKey())
    {
        const bool unsure = a.keyConfidence < 0.3 && a.altKey >= 0;
        keyTile.set (Analyzer::keyShort (a.key),
                     unsure ? "Could also be " + Analyzer::keyName (a.altKey)
                            : Analyzer::keyName (a.key) + dot2 + "rel. " + Analyzer::relativeKey (a.key),
                     false);
        camelotTile.set (Analyzer::camelot (a.key), camelotNeighbours (a.key));
    }
    else
    {
        keyTile.set ("?", "No clear key (drums only?)");
        camelotTile.set ("?", {});
    }

    // Half / double.
    if (a.hasBpm())
    {
        auto options = otherTempos (a.bpm, shown);
        if (options.size() >= 2)
            altTile.set (Analyzer::formatBpm (options[0]) + dot2 + Analyzer::formatBpm (options[1]),
                         std::abs (shown - a.bpm) > 0.01 ? "Detected " + Analyzer::formatBpm (a.bpm) + ", click to switch" : "Click one to switch");
    }
    else
    {
        altTile.set ("-", {});
    }

    wave.setData (snap.peaks, snap.info.audioFile);
    playButton.setPlaying (proc.isPreviewPlaying());
    followSwitch.setToggleState (proc.getFollowHost(), juce::dontSendNotification);
    repaint();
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
                             proc.showMessage ("Crate for FL Studio " JUCE_APPLICATION_VERSION_STRING
                                               ". Uses yt-dlp, FFmpeg and Deno. Only grab beats you have the right to use.");
                     });
}

} // namespace crate
