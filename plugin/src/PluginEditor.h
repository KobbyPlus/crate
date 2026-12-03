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

// A value you nudge with -/+, by dragging up and down, or the mouse wheel. Double-click resets.
class Stepper : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit Stepper (const juce::String& label) : caption (label) {}
    void setValue (const juce::String& text, bool changed, bool enabled = true);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMove (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

    std::function<void (int delta, bool fine)> onStep;
    std::function<void()> onReset;

private:
    juce::Rectangle<int> box() const { return getLocalBounds().withTrimmedTop (16); }
    int zone (juce::Point<int> p) const; // -1 minus, 0 value, +1 plus
    juce::String caption, value;
    bool changed = false, enabled = true;
    int dragApplied = 0;
    bool draggingValue = false;
    float wheelAccum = 0.0f;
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

    Stepper keyStep { "KEY" }, fineStep { "FINE TUNE" }, tempoStep { "TEMPO" };
    PillButton halfButton { juce::String::fromUTF8 ("\xc2\xbd") }, doubleButton { juce::String::fromUTF8 ("\xc3\x97" "2") },
               syncButton { "Sync" }, resetButton { "Reset" };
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
