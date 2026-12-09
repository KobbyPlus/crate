#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "CrateTypes.h"
#include "Grabber.h"
#include "Flip.h"
#include "Pads.h"
#include "Sampler.h"
#include "Mapping.h"
#include "Waveform.h"

namespace crate
{

struct RecentGrab
{
    GrabInfo info;
    Analysis analysis;
};

// A rendered (permanently changed) WAV: the flip of the whole beat, or the recorded chop.
enum class EditState { none, waiting, rendering, ready, failed };
enum class StemsState { none, working, ready, failed };
enum class RecordState { off, armed, recording };

// What the editor draws. Copied out under a lock so the UI never touches live state.
struct Snapshot
{
    Status status;
    GrabInfo info;
    Analysis analysis;
    double shownBpm = 0.0;   // analysis.bpm, or the half/double the user picked
    std::shared_ptr<const WaveDetail> wave;              // of what's playing (the original, or the stem mix)
    double lengthSeconds = 0.0;

    FlipSettings flip;
    EditState editState = EditState::none;
    float editProgress = 0.0f;
    juce::File editFile;

    StemsState stemsState = StemsState::none;

    PadBank pads;
    SamplerSettings sampler;
    int selectedPad = 0;
    int selection = 1;            // bit per selected pad (Shift-click picks more than one)
    bool keysMode = false;
    int keysOctave = 0;
    AutosetMode autosetMode = AutosetMode::findSamples;
    double sliceBeats = 4.0;
    bool canUndo = false, canRedo = false;
    int activeMask = 0;           // bit per pad that's sounding
    double firstBeat = -1.0;      // where the beat grid starts (seconds), -1 if unknown
    RecordState recordState = RecordState::off;
    double recordSeconds = 0.0;
    bool quantize = true;
    bool hasTake = false;
    EditState chopState = EditState::none;
    juce::File chopFile;
    std::shared_ptr<const WaveDetail> chopWave;
    double chopSeconds = 0.0;

    int version = 0;

    // The source BPM the tempo controls work from (the detected BPM, or the half/double the user picked).
    double sourceBpm() const { return shownBpm > 0.0 ? shownBpm : analysis.bpm; }
    double outputBpm() const { return flip.outputBpm (sourceBpm()); }
};

class EditRenderer;

enum class PadParam { level, attack, release, filter, semitones, tempo, reverse, favourite };

class CrateProcessor : public juce::AudioProcessor,
                       public GrabSink,
                       private juce::Timer
{
public:
    CrateProcessor();
    ~CrateProcessor() override;

    // ---- AudioProcessor
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Crate"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // ---- GrabSink (called from the grabber thread)
    void setStatus (Stage stage, float progress, const juce::String& message) override;
    void grabFinished (GrabResult result) override;
    void stemsFinished (StemSet stems) override;

    // ---- For the editor
    Snapshot snapshot() const;
    int getVersion() const { return version.load(); }

    void grab (const juce::String& url);
    void cancel();
    void importFile (const juce::File& file);   // an audio or video file from your computer, instead of a link
    void updateHelpers();
    void reinstallHelpers();
    void reopen (const RecentGrab& item);
    void showMessage (const juce::String& message);  // a quick note in the status line

    juce::Array<RecentGrab> getRecent() const;
    double getUiScale();                 // the editor's size, remembered for every project
    void setUiScale (double scale);

    void setPreviewPlaying (bool shouldPlay);
    bool isPreviewPlaying() const { return previewing.load(); }
    double getPlayPosition() const;  // 0..1 along what's shown
    void seek (double proportion);

    void setFollowHost (bool shouldFollow) { followHost.store (shouldFollow); bump(); }
    bool getFollowHost() const { return followHost.load(); }
    bool isHostPlaying() const { return hostPlaying.load(); }
    double getHostBpm() const { return hostBpm.load(); }

    void setShownBpm (double bpm);

    // Where the newest pad voice is: its pad and seconds along the original beat (-1 when no pad plays).
    int getShownPad() const { return shownPad.load(); }
    double getShownSeconds() const { return shownSeconds.load(); }

    // ---- Flip (key / tempo / reverse / stems)
    FlipSettings getFlip() const;
    void setFlip (const FlipSettings& newSettings);

    // ---- Stems
    void splitStems();

    // ---- Pads
    // From the UI; safe from any thread. semitones/velocity are for Keys mode and MIDI.
    void padPressed (int pad, bool down, int semitones = 0, float velocity = 1.0f);
    void keysNote (int semitonesFromC, bool down);  // the computer keyboard as a piano, Keys mode

    PadBank getPads() const;
    void setPads (const PadBank&);                  // replaces them (call pushUndo() first if it should be undoable)
    void setCue (int pad, double seconds);          // seconds along the original beat, < 0 clears the pad
    void setCueEnd (int pad, double seconds);       // < 0 removes the end
    void setPadParam (PadParam, float value);       // applies to every selected pad
    void deleteSelectedPads();
    void selectPad (int pad, bool addToSelection);
    void selectAll();

    void autoset();                                 // Find Samples / Slicer / Random / Key Shift Pad, like Serato's Autoset
    void setAutosetMode (AutosetMode m);
    void setSliceBeats (double beats);
    void shiftSlicer (int direction);

    void setPadMode (PadMode m);
    void setVoiceMode (VoiceMode m);
    void setVelocity (bool on);
    void setKeysMode (bool on);
    void setKeysOctave (int octave);

    void pushUndo();                                // before a change the user can undo
    void undo();
    void redo();

    // ---- Mapping (message thread)
    const Mappings& getMappings() const { return mappings; }
    void bind (const Source& s, const Target& t);
    void clearMapping (const Target& t);
    void resetMappings();
    void perform (const Target& t, float value);    // what a mapped key or knob does (value 0..1 for knobs)
    // The last MIDI note or knob that came in, for learning. Returns false if nothing new since `seq`.
    bool lastMidi (int& seq, Source& source) const;
    void dispatchMidiActions();                     // runs knob/button moves queued by the audio thread

    // ---- Recording a chop
    void toggleRecord();
    void setQuantize (bool q);
    void clearTake();
    void setChopPlaying (bool shouldPlay);
    bool isChopPlaying() const { return chopPlaying.load(); }
    double getChopPosition() const { return uiChopPos.load(); }

    // Files a drag should hand to the DAW. Return an empty File (and say why) if still rendering.
    juce::File getDragFile();
    juce::File getChopDragFile();

    // ---- Called by the renderer thread.
    struct RenderResult
    {
        FlipSettings settings;
        int takeId = 0;
        bool quantize = true;
        bool hadEdit = false, hadChop = false;
        juce::File editFile, chopFile;
        std::shared_ptr<juce::AudioBuffer<float>> chopAudio;
        std::shared_ptr<const WaveDetail> chopWave;
        double rate = 44100.0;
        juce::String error;
    };
    void renderStarted();
    void renderProgress (float p);
    void renderFinished (RenderResult r);

    // Renders right now on the calling thread (tests).
    void renderNow();
    juce::File renderEditNow() { renderNow(); return snapshot().editFile; }

private:
    void requestRender();
    void dropEdit (bool deleteFileIfUnused);
    void dropChop (bool deleteFileIfUnused);
    void applyStemMix();
    void bump() { ++version; }
    void addToRecent (const GrabInfo& info, const Analysis& analysis);
    juce::PropertiesFile& settings();
    void timerCallback() override { dispatchMidiActions(); }
    void handlePad (int pad, bool down, int semitones, float velocity, int sampleOffset);   // audio thread
    void handleMidi (const juce::MidiMessage&, int sampleOffset);                           // audio thread
    void queueAction (const Target& t, float value);                                       // audio thread
    void changePads (std::function<void (PadBank&)> edit);
    std::shared_ptr<const ChopAnalysis> chopAnalysis();
    void changeFlipFor (std::function<void (FlipSettings&, double sourceBpm)> edit);

    Grabber grabber { *this };
    std::unique_ptr<juce::PropertiesFile> props;

    mutable juce::CriticalSection stateLock;
    Status status;
    GrabInfo info;
    Analysis analysis;
    double shownBpm = 0.0;
    std::shared_ptr<const WaveDetail> wave;
    std::atomic<int> version { 0 };

    // Playback (audio thread reads under audioLock).
    juce::SpinLock audioLock;
    std::shared_ptr<juce::AudioBuffer<float>> audio;          // what plays: the original or the stem mix
    double audioRate = 44100.0;
    double hostRate = 44100.0;
    double playPos = 0.0;            // in samples of `audio`, along the playback axis
    std::atomic<bool> restartPlayer { false };
    std::atomic<double> uiPlayPos { 0.0 };
    std::atomic<double> pendingSeek { -1.0 };
    std::atomic<bool> previewing { false }, followHost { false }, hostPlaying { false };
    std::atomic<double> hostBpm { 0.0 };

    // The untouched beat, kept for when every stem is on.
    std::shared_ptr<juce::AudioBuffer<float>> originalAudio;
    double originalRate = 44100.0;
    std::shared_ptr<const WaveDetail> originalWave;
    StemSet stemSet;
    StemsState stemsState = StemsState::none;

    // Flip state. The audio thread copies `flip` under flipLock into `audioFlip`.
    FlipSettings flip;
    juce::SpinLock flipLock;
    FlipSettings audioFlip;
    std::atomic<double> audioSourceBpm { 0.0 };
    FlipPlayer player;
    int maxBlock = 512;
    bool lastAudioReverse = false;
    bool restoringState = false;
    juce::File restoredEditFile, restoredChopFile;
    bool restoredPads = false;

    FlipSettings editSettings;
    EditState editState = EditState::none;
    float renderProgressValue = 0.0f;
    juce::File editFile;
    bool editDragged = false;
    std::unique_ptr<EditRenderer> renderer;

    // Pads. The UI side edits `pads` under padLock; the audio thread copies it into `audioPads`.
    PadBank pads;
    mutable juce::SpinLock padLock;
    PadBank audioPads;
    std::atomic<int> padMode { (int) PadMode::hold }, voiceMode { (int) VoiceMode::mono };
    std::atomic<bool> velocityOn { false }, keysMode { false };
    std::atomic<int> keysOctave { 0 }, selectedPad { 0 }, selection { 1 }, activeMask { 0 };
    Sampler sampler;
    std::atomic<int> shownPad { -1 };
    std::atomic<double> shownSeconds { -1.0 };

    struct PadMsg { int pad; bool down; int semitones; float velocity; };
    juce::AbstractFifo padFifo { 256 };
    std::array<PadMsg, 256> padQueue {};

    AutosetMode autosetMode = AutosetMode::findSamples;
    int autosetPress = 0;
    double sliceBeats = 4.0, slicerStart = 0.0;
    std::shared_ptr<const ChopAnalysis> analysisCache;
    const void* analysisFor = nullptr;
    double analysisBpm = 0.0;

    std::vector<PadBank> undoStack, redoStack;

    // Mapping.
    Mappings mappings;
    MidiMap midiMap;
    struct ActionMsg { int target; float value; };
    juce::AbstractFifo actionFifo { 256 };
    std::array<ActionMsg, 256> actionQueue {};
    std::array<int, 128> lastCcValue {};
    std::array<bool, kNumPads> ccPadDown {};
    std::atomic<int> midiSeq { 0 }, midiData { 0 };
    std::array<int, 128> keysNoteDown {};          // which pad a Keys-mode MIDI note is playing (-1 = none)

    // Recording (audio thread appends under recLock).
    std::atomic<int> recordState { (int) RecordState::off };
    juce::SpinLock recLock;
    std::vector<PadEvent> recEvents;
    juce::int64 recClock = 0;                       // host samples since the take started
    std::atomic<double> recSeconds { 0.0 };

    // The take and its render.
    ChopTake take;
    int nextTakeId = 1;
    bool quantize = true;
    EditState chopState = EditState::none;
    juce::File chopFile;
    bool chopDragged = false;
    FlipSettings chopSettings;
    int chopTakeId = 0;
    bool chopQuantize = true;
    std::shared_ptr<const WaveDetail> chopWave;
    std::shared_ptr<juce::AudioBuffer<float>> chopAudio;   // audio thread reads under audioLock
    double chopRate = 44100.0;
    double chopPos = 0.0;
    std::atomic<bool> chopPlaying { false };
    std::atomic<double> uiChopPos { 0.0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CrateProcessor)
};

} // namespace crate
