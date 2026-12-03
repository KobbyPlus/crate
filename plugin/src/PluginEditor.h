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

// The beat's waveform. Drag it out to drop the WAV into your DAW; click to preview from that spot.
class WaveformView : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit WaveformView (CrateProcessor& p) : proc (p) {}
    void setData (std::shared_ptr<const std::vector<float>> peaks, bool reversed, const juce::String& chip, bool canDrag);
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    CrateProcessor& proc;
    std::shared_ptr<const std::vector<float>> peaks;
    bool reversed = false, canDrag = false;
    juce::String chip;
    bool dragging = false;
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

    // Used by the screenshot test.
    void refreshNow() { refresh(); }

private:
    void timerCallback() override;
    void refresh();
    void grabOrCancel();
    void showMenu();
    void copyBpm();
    juce::Rectangle<int> cardArea() const;
    juce::Rectangle<int> flipArea() const;
    void updateFlipControls();
    void changeFlip (std::function<void (FlipSettings&, double sourceBpm)> edit);

    CrateProcessor& proc;
    theme::LookAndFeel lnf;
    juce::TooltipWindow tooltips { this, 500 };

    juce::TextEditor link;
    PillButton grabButton { "Grab", PillButton::Style::primary };
    PillButton menuButton { "menu" };
    Tile bpmTile { "BPM" }, keyTile { "KEY" }, camelotTile { "CAMELOT" }, altTile { "HALF / DOUBLE" };
    WaveformView wave { proc };
    PlayButton playButton;
    Switch followSwitch { "Play along with DAW" };
    PillButton showFileButton { "Show file" };

    KeyControl keyControl;
    TempoControl tempoControl;
    bool detuneMode = false;
    PillButton resetButton { "Reset" };
    Switch keyLockSwitch { "Key lock" }, reverseSwitch { "Reverse" };

    Snapshot snap;
    int lastVersion = -1;
    double lastHostBpm = -1.0;
    bool wasPreviewing = false;
    juce::File thumbFile;
    juce::Image thumb;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CrateEditor)
};

} // namespace crate
