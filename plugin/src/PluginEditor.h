#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "Theme.h"

namespace crate
{

// The whole interface is laid out on one fixed-size faceplate and scaled to the window,
// so it looks the same at every size.
constexpr int kBaseW = 1120, kBaseH = 760;

// A machined key: the buttons on the faceplate.
class KeyButton : public juce::Button
{
public:
    enum class Style { plain, primary, led };   // led: a toggle with a light in it
    KeyButton (const juce::String& label, Style s = Style::plain) : juce::Button (label), style (s)
    {
        if (s == Style::led) setClickingTogglesState (true);
    }
    void setStyle (Style s) { style = s; repaint(); }
    void setIcon (std::function<void (juce::Graphics&, juce::Rectangle<float>, juce::Colour)> i) { icon = std::move (i); repaint(); }
    void setLit (bool l) { if (l != lit) { lit = l; repaint(); } }    // red, for Record and Learn
    void paintButton (juce::Graphics&, bool over, bool down) override;

private:
    Style style;
    bool lit = false;
    std::function<void (juce::Graphics&, juce::Rectangle<float>, juce::Colour)> icon;
};

// Two or more choices in one recessed slot (Hold | One-shot).
class Segmented : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit Segmented (juce::StringArray options) : items (std::move (options)) {}
    void setSelected (int i) { if (i != selected) { selected = i; repaint(); } }
    std::function<void (int)> onChange;
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

private:
    juce::StringArray items;
    int selected = 0;
};

// A rotary knob with its value under it. Drag up/down (Shift = fine), scroll, double-click to reset.
class Knob : public juce::Component, public juce::SettableTooltipClient
{
public:
    Knob (const juce::String& label, bool bipolar = false) : caption (label), centred (bipolar) {}
    void set (float normalised, const juce::String& valueText, bool enabled, bool changed);
    float get() const { return value; }

    std::function<void (float normalised)> onChange;
    std::function<void()> onGestureStart, onReset;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    juce::String caption, text;
    bool centred, live = true, changed = false;
    float value = 0.0f, dragStartValue = 0.0f;
    juce::uint32 lastWheel = 0;
};

// KEY / DETUNE, Serato style: the key you'll hear and how far it's shifted, with arrows.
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

    virtual juce::Rectangle<int> arrowArea() const = 0;
    juce::Rectangle<int> upArrow() const { return arrowArea().withHeight (arrowArea().getHeight() / 2); }
    juce::Rectangle<int> downArrow() const { return arrowArea().withTrimmedTop (arrowArea().getHeight() / 2); }

protected:
    virtual bool clickHotspot (juce::Point<int>) { return false; }
    void paintBox (juce::Graphics&, bool changed);
    void paintArrows (juce::Graphics&);
    bool live = true;

private:
    int dragApplied = 0;
    bool draggingValue = false;
    float wheelAccum = 0.0f;
};

class KeyControl : public NudgeBox
{
public:
    void set (const juce::String& keyText, const juce::String& shiftText, const juce::String& unitText,
              bool detuneMode, bool changed, bool linked);
    void paint (juce::Graphics&) override;
    std::function<void (bool detune)> onMode;
    juce::Rectangle<int> arrowArea() const override { return getLocalBounds().removeFromRight (30).reduced (0, 5); }

private:
    juce::Rectangle<int> labelArea() const { return getLocalBounds().withWidth (70).reduced (0, 9).withTrimmedLeft (12); }
    bool clickHotspot (juce::Point<int>) override;
    juce::String key, shift, unit;
    bool detune = false, changed = false, linked = false;
};

class TempoControl : public NudgeBox
{
public:
    void set (const juce::String& bpmText, const juce::String& subText, bool changed, bool synced, bool enabled);
    void paint (juce::Graphics&) override;
    std::function<void()> onSync, onDouble, onHalf;

    juce::Rectangle<int> arrowArea() const override { return { 104, 5, 28, getHeight() - 10 }; }
    juce::Rectangle<int> syncArea() const { return { 140, (getHeight() - 30) / 2, 60, 30 }; }
    juce::Rectangle<int> doubleArea() const { return { 206, 6, 40, (getHeight() - 16) / 2 }; }
    juce::Rectangle<int> halfArea() const { return { 206, getHeight() / 2 + 2, 40, (getHeight() - 16) / 2 }; }

private:
    bool clickHotspot (juce::Point<int>) override;
    juce::String bpm, sub;
    bool changed = false, synced = false;
};

// The screen at the top: artwork, title, and the BPM / key / Camelot readouts.
class DeckDisplay : public juce::Component, public juce::SettableTooltipClient
{
public:
    void set (const Snapshot& s, const juce::Image& thumb, double hostBpm);
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    std::function<void()> onCopyBpm;
    juce::Rectangle<int> bpmArea() const { return { getWidth() - 384, 0, 128, getHeight() }; }

private:
    juce::Image thumb;
    juce::String title, meta, fileName, bpmText, bpmSub, keyText, keySub, camText, camSub;
    bool bpmWarn = false, bpmChanged = false, keyChanged = false;
};

// STEMS: a Split button, then one switch per stem. Click mutes, right-click solos.
class StemsBar : public juce::Component, public juce::SettableTooltipClient
{
public:
    void set (StemsState state, int mask, float progress);
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    std::function<void()> onSplit;
    std::function<void (int mask)> onMask;

    juce::Rectangle<int> chip (int i) const { return { 60 + i * 84, 2, 78, getHeight() - 4 }; }
    juce::Rectangle<int> splitButton() const { return { 60, 2, 150, getHeight() - 4 }; }

private:
    StemsState state = StemsState::none;
    int mask = 0x3F;
    float progress = 0.0f;
};

// Shared view state for the zoomable waveform and its overview.
struct WaveView
{
    double start = 0.0, length = 0.0;   // along the playback axis, seconds
};

// The main waveform: zoom with the wheel, numbered flags for each pad's start, a tab for its end.
// Click to play from there, drag a flag to move it, drag the waveform itself into your DAW.
class WaveformView : public juce::Component, public juce::SettableTooltipClient
{
public:
    WaveformView (CrateProcessor& p, WaveView& v) : proc (p), view (v) {}
    void setData (const Snapshot& s, const juce::String& chip, bool canDrag);
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override { hover = {}; repaint(); }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    std::function<void()> onViewChanged;
    void followPlayhead (double axisSeconds);

private:
    struct Hit { int pad = -1; bool end = false; };
    juce::Rectangle<float> plot() const { return getLocalBounds().toFloat().reduced (2.0f, 0.0f).withTrimmedTop (20.0f).withTrimmedBottom (14.0f); }
    float xFor (double originalSeconds) const;
    double secondsAt (float x) const;          // original-beat seconds under x
    Hit hitTest (juce::Point<float>) const;
    double axisOf (double s) const { return reversed ? length - s : s; }

    CrateProcessor& proc;
    WaveView& view;
    std::shared_ptr<const WaveDetail> wave;
    PadBank pads;
    int selected = 0, activeMask = 0;
    bool reversed = false, canDrag = false;
    double length = 0.0, bpm = 0.0, firstBeat = -1.0;
    juce::String chip;
    Hit hover, moving;
    bool dragging = false;
};

// The whole beat, small, with a box showing what the main waveform is zoomed in on.
class Overview : public juce::Component
{
public:
    Overview (CrateProcessor& p, WaveView& v) : proc (p), view (v) {}
    void setData (const Snapshot& s);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent& e) override { moveTo (e.position.x); }
    void mouseDrag (const juce::MouseEvent& e) override { moveTo (e.position.x); }
    std::function<void()> onViewChanged;

private:
    void moveTo (float x);
    CrateProcessor& proc;
    WaveView& view;
    std::shared_ptr<const WaveDetail> wave;
    PadBank pads;
    bool reversed = false;
    double length = 0.0;
};

// The recorded chop, under the original. Click to play, drag it into your DAW.
class ChopLane : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit ChopLane (CrateProcessor& p) : proc (p) {}
    void setData (const Snapshot& s);
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseDown (const juce::MouseEvent&) override { dragging = false; }
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    juce::Rectangle<int> playArea() const { return { 8, (getHeight() - 28) / 2, 28, 28 }; }
    CrateProcessor& proc;
    std::shared_ptr<const WaveDetail> wave;
    EditState state = EditState::none;
    float progress = 0.0f;
    RecordState rec = RecordState::off;
    double recSeconds = 0.0, seconds = 0.0;
    bool hasTake = false, dragging = false;
};

// One of the 16 rubber pads.
class Pad : public juce::Component, public juce::SettableTooltipClient
{
public:
    Pad (CrateProcessor& p, int index) : proc (p), pad (index) {}
    void set (const PadParams& params, bool lit, bool selected, const juce::String& mapping, bool keysTarget);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    static juce::Colour colourFor (int index);

private:
    void showMenu();
    CrateProcessor& proc;
    int pad;
    PadParams params;
    juce::String mapping;
    bool lit = false, selected = false, held = false, keysTarget = false;
};

// Learn: tints everything that can be mapped and shows what it's mapped to.
class LearnOverlay : public juce::Component
{
public:
    struct Spot { juce::Component* comp; juce::Rectangle<int> area; Target target; };   // area empty = the whole component
    std::vector<Spot> spots;
    Target selected;
    const Mappings* mappings = nullptr;
    std::function<void (const Target&)> onSelect, onClear;

    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    bool hitTest (int x, int y) override;     // only the mappable spots catch clicks; the rest (like Done) work as normal
    juce::Rectangle<int> boundsOf (const Spot&) const;
};

class CrateEditor : public juce::AudioProcessorEditor,
                    public juce::DragAndDropContainer,
                    public juce::FileDragAndDropTarget,
                    private juce::Timer
{
public:
    explicit CrateEditor (CrateProcessor&);
    ~CrateEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool isKeyDown) override;
    void mouseDown (const juce::MouseEvent&) override;          // clicks anywhere hand the keys back to the pads
    void focusLost (FocusChangeType) override { releaseHeldKeys(); }

    // Drop an audio or video file anywhere on Crate to load it instead of a link.
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { fileHover = true; root.repaint(); }
    void fileDragExit (const juce::StringArray&) override { fileHover = false; root.repaint(); }
    void filesDropped (const juce::StringArray& files, int, int) override;

    // Used by the screenshot test.
    void refreshNow() { refresh(); }
    void setLearnForTest (bool on, Target t) { setLearn (on); learn.selected = t; refresh(); }
    void setDropHoverForTest (bool on) { fileHover = on; root.repaint(); }

private:
    struct Root : juce::Component
    {
        std::function<void (juce::Graphics&)> painter, overPainter;
        void paint (juce::Graphics& g) override { if (painter) painter (g); }
        void paintOverChildren (juce::Graphics& g) override { if (overPainter) overPainter (g); }
    };

    void timerCallback() override;
    void refresh();
    void layout();
    void paintPlate (juce::Graphics&);
    void grabOrCancel();
    void openFile();
    void paintDropTarget (juce::Graphics&);
    void showMenu();
    void showAutosetMenu();
    void showSliceMenu();
    void copyBpm();
    void updateFlipControls();
    void updatePadPanel();
    void changeFlip (std::function<void (FlipSettings&, double sourceBpm)> edit);
    void setLearn (bool on);
    void learnFrom (const Source&);
    void registerSpots();
    void setScale (double s);
    void releaseHeldKeys();

    CrateProcessor& proc;
    theme::LookAndFeel lnf;
    Root root;
    juce::TooltipWindow tooltips { &root, 600 };

    // Top bar.
    juce::TextEditor link;
    KeyButton grabButton { "Grab", KeyButton::Style::primary };
    KeyButton openButton { "Open" };
    std::unique_ptr<juce::FileChooser> chooser;
    bool fileHover = false;
    KeyButton undoButton { "Undo" }, redoButton { "Redo" }, learnButton { "Learn" }, menuButton { "Menu" };

    // Deck.
    DeckDisplay deck;
    KeyControl keyControl;
    TempoControl tempoControl;
    bool detuneMode = false;
    KeyButton keyLockButton { "Key lock", KeyButton::Style::led }, reverseButton { "Reverse", KeyButton::Style::led };
    KeyButton resetButton { "Reset" };
    StemsBar stemsBar;

    // Screen.
    WaveView waveView;
    Overview overview { proc, waveView };
    WaveformView wave { proc, waveView };
    ChopLane chopLane { proc };

    // Pad panel.
    Knob levelKnob { "Level" }, attackKnob { "Attack" }, releaseKnob { "Release" }, filterKnob { "Filter", true },
         padKeyKnob { "Key", true }, padTempoKnob { "Tempo", true };
    KeyButton padReverseButton { "Reverse", KeyButton::Style::led }, starButton { "Star", KeyButton::Style::led },
              deleteButton { "Delete" }, selectAllButton { "Select all" }, padHalfButton { "1/2" }, padDoubleButton { "x2" };

    // Pad toolbar.
    KeyButton findButton { "Find samples", KeyButton::Style::primary }, findModeButton { "Mode" };
    KeyButton slicerLeft { "<" }, slicerRight { ">" }, sliceLengthButton { "1 bar" };
    Segmented playMode { { "Hold", "One-shot" } }, voiceMode { { "Mono", "Poly" } };
    KeyButton velocityButton { "Velocity", KeyButton::Style::led }, keysButton { "Keys", KeyButton::Style::led };
    KeyButton octaveDown { "-" }, octaveUp { "+" };
    KeyButton recordButton { "Record" }, quantizeButton { "Quantize", KeyButton::Style::led }, clearButton { "Clear" };
    KeyButton playButton { "Play" }, followButton { "Play along with DAW", KeyButton::Style::led };

    juce::OwnedArray<Pad> pads;
    LearnOverlay learn;
    bool learning = false;
    int midiSeq = 0;
    Source lastLearned;
    juce::uint32 lastLearnedAt = 0;
    juce::String hint;               // the status bar's right side
    juce::uint32 hintUntil = 0;

    std::map<int, std::pair<int, int>> keysHeld;   // key code -> (pad or -1 for Keys mode, semitones)

    Snapshot snap;
    int lastVersion = -1;
    double lastHostBpm = -1.0;
    bool wasPreviewing = false, wasChopPlaying = false;
    juce::File thumbFile;
    juce::Image thumb;
    double scale = 1.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CrateEditor)
};

} // namespace crate
