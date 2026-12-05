#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "Theme.h"

namespace crate
{

// A rounded button: solid red for the main action, outlined for the rest.
class PillButton : public juce::Button
{
public:
    enum class Style { primary, ghost };
    PillButton (const juce::String& label, Style s = Style::ghost) : juce::Button (label), style (s) {}
    void setStyle (Style s) { style = s; repaint(); }
    void paintButton (juce::Graphics&, bool over, bool down) override;

private:
    Style style;
};

// Round play / stop button.
class PlayButton : public juce::Button
{
public:
    PlayButton() : juce::Button ("Play") {}
    void setPlaying (bool p) { if (p != playing) { playing = p; repaint(); } }
    void paintButton (juce::Graphics&, bool over, bool down) override;

private:
    bool playing = false;
};

// On/off switch (Key lock, Reverse, Play along with your DAW).
class Switch : public juce::Button
{
public:
    Switch (const juce::String& label) : juce::Button (label) { setClickingTogglesState (true); }
    void paintButton (juce::Graphics&, bool over, bool down) override;
};

// A dark box with up/down arrows on the right, like Serato Sample's key and tempo boxes.
// Click the arrows, drag up and down, or scroll to nudge (Shift = fine). Double-click resets.
class NudgeBox : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<void (int delta, bool fine)> onStep;
    std::function<void()> onReset;

    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override { draggingValue = false; }
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMove (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

protected:
    virtual juce::Rectangle<int> arrowArea() const = 0;
    virtual bool clickHotspot (juce::Point<int>) { return false; } // other buttons inside the box
    void paintBox (juce::Graphics&, bool changed);
    void paintArrows (juce::Graphics&);
    bool live = true;

private:
    int dragApplied = 0;
    bool draggingValue = false;
    float wheelAccum = 0.0f;
};

// KEY / DETUNE: shows the key you'll hear (e.g. "Gm") and how far it's shifted.
class KeyControl : public NudgeBox
{
public:
    void set (const juce::String& keyText, const juce::String& shiftText, const juce::String& unitText,
              bool detuneMode, bool changed, bool linked);
    void paint (juce::Graphics&) override;

    std::function<void (bool detune)> onMode;

private:
    juce::Rectangle<int> arrowArea() const override { return getLocalBounds().removeFromRight (34).reduced (0, 4); }
    juce::Rectangle<int> labelArea() const { return getLocalBounds().withWidth (82).reduced (0, 8).withTrimmedLeft (14); }
    bool clickHotspot (juce::Point<int>) override;

    juce::String key, shift, unit;
    bool detune = false, changed = false, linked = false;
};

// TEMPO: BPM with arrows, SYNC, x2 and 1/2.
class TempoControl : public NudgeBox
{
public:
    void set (const juce::String& bpmText, const juce::String& subText, bool changed, bool synced, bool enabled);
    void paint (juce::Graphics&) override;

    std::function<void()> onSync, onDouble, onHalf;

private:
    juce::Rectangle<int> arrowArea() const override { return { 118, 4, 30, getHeight() - 8 }; }
    juce::Rectangle<int> syncArea() const { return { 160, (getHeight() - 32) / 2, 72, 32 }; }
    juce::Rectangle<int> doubleArea() const { return { 240, 7, 44, (getHeight() - 18) / 2 }; }
    juce::Rectangle<int> halfArea() const { return { 240, getHeight() / 2 + 2, 44, (getHeight() - 18) / 2 }; }
    bool clickHotspot (juce::Point<int>) override;

    juce::String bpm, sub;
    bool changed = false, synced = false;
};

// One of the stat tiles (BPM, Key, Camelot, Half/Double).
class Tile : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit Tile (const juce::String& label) : caption (label) {}
    void set (const juce::String& value, const juce::String& sub, bool warn = false);
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseUp (const juce::MouseEvent& e) override;

    std::function<void (const juce::MouseEvent&)> onClick;

private:
    juce::String caption, value, sub;
    bool warn = false;
};

// The beat's waveform, with the 16 chop points on it. Drag it out to drop the WAV into your DAW,
// click to preview from that spot, drag a chop flag to move it.
class WaveformView : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit WaveformView (CrateProcessor& p) : proc (p) {}
    void setData (std::shared_ptr<const std::vector<float>> peaks, bool reversed, const juce::String& chip, bool canDrag,
                  const std::array<double, kNumPads>& cues, double lengthSeconds, int activePad);
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    juce::Rectangle<float> plotArea() const { return getLocalBounds().toFloat().reduced (12.0f, 10.0f).withTrimmedTop (8.0f); }
    float xForSeconds (double s) const;
    double secondsForX (float x) const;
    int flagAt (juce::Point<float> p) const;

    CrateProcessor& proc;
    std::shared_ptr<const std::vector<float>> peaks;
    bool reversed = false, canDrag = false;
    juce::String chip;
    std::array<double, kNumPads> cues {};
    double length = 0.0;
    int active = -1;
    bool dragging = false;
    int movingFlag = -1;
};

// The recorded chop, under the original. Drag it out like the main waveform.
class ChopLane : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit ChopLane (CrateProcessor& p) : proc (p) {}
    void setData (std::shared_ptr<const std::vector<float>> peaks, EditState state, float progress, RecordState rec,
                  double recSeconds, bool hasTake, double seconds);
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseDown (const juce::MouseEvent&) override { dragging = false; }
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    juce::Rectangle<int> playArea() const { return { 10, (getHeight() - 30) / 2, 30, 30 }; }
    CrateProcessor& proc;
    std::shared_ptr<const std::vector<float>> peaks;
    EditState state = EditState::none;
    float progress = 0.0f;
    RecordState rec = RecordState::off;
    double recSeconds = 0.0, seconds = 0.0;
    bool hasTake = false, dragging = false;
};

// STEMS: a Split button, then one toggle per stem. Click mutes, right-click solos.
class StemsBar : public juce::Component, public juce::SettableTooltipClient
{
public:
    void set (StemsState state, int mask, float progress, bool busy);
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

    std::function<void()> onSplit;
    std::function<void (int mask)> onMask;

private:
    juce::Rectangle<int> chip (int i) const { return { 76 + i * 96, 3, 88, getHeight() - 6 }; }
    juce::Rectangle<int> splitButton() const { return { 76, 3, 150, getHeight() - 6 }; }
    StemsState state = StemsState::none;
    int mask = 0x3F;
    float progress = 0.0f;
    bool busy = false;
};

// One of the 16 pads.
class Pad : public juce::Component, public juce::SettableTooltipClient
{
public:
    Pad (CrateProcessor& p, int index, const juce::String& keyLabel) : proc (p), pad (index), key (keyLabel) {}
    void set (double cueSeconds, bool lit);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

    static juce::Colour colourFor (int index);

private:
    CrateProcessor& proc;
    int pad;
    juce::String key;
    bool hasCue = false, lit = false, held = false;
    double cueSeconds = -1.0;
};

class CrateEditor : public juce::AudioProcessorEditor,
                    public juce::DragAndDropContainer,
                    private juce::Timer
{
public:
    explicit CrateEditor (CrateProcessor&);
    ~CrateEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool isKeyDown) override;

    // Used by the screenshot test.
    void refreshNow() { refresh(); }

private:
    void timerCallback() override;
    void refresh();
    void grabOrCancel();
    void showMenu();
    void showChopMenu();
    void copyBpm();
    void updateFlipControls();
    void changeFlip (std::function<void (FlipSettings&, double sourceBpm)> edit);

    CrateProcessor& proc;
    theme::LookAndFeel lnf;
    juce::TooltipWindow tooltips { this, 500 };

    juce::TextEditor link;
    PillButton grabButton { "Grab", PillButton::Style::primary };
    PillButton menuButton { "menu" };
    Tile bpmTile { "BPM" }, keyTile { "KEY" }, camelotTile { "CAMELOT" };

    KeyControl keyControl;
    TempoControl tempoControl;
    bool detuneMode = false;
    Switch keyLockSwitch { "Key lock" }, reverseSwitch { "Reverse" };
    PillButton resetButton { "Reset" };

    StemsBar stemsBar;
    WaveformView wave { proc };
    ChopLane chopLane { proc };

    PillButton findChopsButton { "Find chops" }, modeButton { "Hold" }, recordButton { "Record" }, clearButton { "Clear" };
    Switch quantizeSwitch { "Quantize" };
    PlayButton playButton;
    Switch followSwitch { "Play along with DAW" };
    juce::OwnedArray<Pad> pads;

    std::array<bool, kNumPads> keyDown {};

    Snapshot snap;
    int lastVersion = -1;
    double lastHostBpm = -1.0;
    bool wasPreviewing = false, wasChopPlaying = false;
    juce::File thumbFile;
    juce::Image thumb;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CrateEditor)
};

} // namespace crate
