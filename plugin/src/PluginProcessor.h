#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "CrateTypes.h"
#include "Grabber.h"
#include "Flip.h"
#include "Pads.h"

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
    std::shared_ptr<const std::vector<float>> peaks;     // of what's playing (the original, or the stem mix)
    double lengthSeconds = 0.0;

    FlipSettings flip;
    EditState editState = EditState::none;
    float editProgress = 0.0f;
    juce::File editFile;

    StemsState stemsState = StemsState::none;

    std::array<double, kNumPads> cues {};
    PadMode padMode = PadMode::hold;
    int activePad = -1;
    RecordState recordState = RecordState::off;
    double recordSeconds = 0.0;
    bool quantize = true;
    bool hasTake = false;
    EditState chopState = EditState::none;
    juce::File chopFile;
    std::shared_ptr<const std::vector<float>> chopPeaks;
    double chopSeconds = 0.0;

    int version = 0;

    // The source BPM the tempo controls work from (the detected BPM, or the half/double the user picked).
    double sourceBpm() const { return shownBpm > 0.0 ? shownBpm : analysis.bpm; }
    double outputBpm() const { return flip.outputBpm (sourceBpm()); }
};

class EditRenderer;

class CrateProcessor : public juce::AudioProcessor,
                       public GrabSink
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
    void updateHelpers();
    void reinstallHelpers();
    void reopen (const RecentGrab& item);
    void showMessage (const juce::String& message);  // a quick note in the status line

    juce::Array<RecentGrab> getRecent() const;

    void setPreviewPlaying (bool shouldPlay);
    bool isPreviewPlaying() const { return previewing.load(); }
    double getPlayPosition() const;  // 0..1 along what's shown
    void seek (double proportion);

    void setFollowHost (bool shouldFollow) { followHost.store (shouldFollow); bump(); }
    bool getFollowHost() const { return followHost.load(); }
    bool isHostPlaying() const { return hostPlaying.load(); }
    double getHostBpm() const { return hostBpm.load(); }

    void setShownBpm (double bpm);

    // ---- Flip (key / tempo / reverse / stems)
    FlipSettings getFlip() const;
    void setFlip (const FlipSettings& newSettings);

    // ---- Stems
    void splitStems();

    // ---- Pads
    void padPressed (int pad, bool down);          // from the UI; safe from any thread
    void setCue (int pad, double seconds);         // seconds along the original beat, < 0 clears
    void findChops (ChopMode mode);
    void setPadMode (PadMode m) { padMode.store ((int) m); bump(); }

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
        std::shared_ptr<const std::vector<float>> chopPeaks;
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
    void handlePad (int pad, bool down, int sampleOffset);
    double axisOf (double cueSeconds) const;   // audio thread

    Grabber grabber { *this };
    std::unique_ptr<juce::PropertiesFile> props;

    mutable juce::CriticalSection stateLock;
    Status status;
    GrabInfo info;
    Analysis analysis;
    double shownBpm = 0.0;
    std::shared_ptr<const std::vector<float>> peaks;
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
    int midiNote = -1;

    // The untouched beat, kept for when every stem is on.
    std::shared_ptr<juce::AudioBuffer<float>> originalAudio;
    double originalRate = 44100.0;
    std::shared_ptr<const std::vector<float>> originalPeaks;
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
    bool restoredCues = false;

    FlipSettings editSettings;
    EditState editState = EditState::none;
    float renderProgressValue = 0.0f;
    juce::File editFile;
    bool editDragged = false;
    std::unique_ptr<EditRenderer> renderer;

    // Pads.
    std::array<std::atomic<double>, kNumPads> cues;
    std::atomic<int> padMode { (int) PadMode::hold };
    std::atomic<int> activePad { -1 };
    double padEndAxis = -1.0;                       // audio thread: one-shot stop point (seconds along the axis)
    juce::AbstractFifo padFifo { 128 };
    std::array<std::pair<int, bool>, 128> padQueue {};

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
    std::shared_ptr<const std::vector<float>> chopPeaks;
    std::shared_ptr<juce::AudioBuffer<float>> chopAudio;   // audio thread reads under audioLock
    double chopRate = 44100.0;
    double chopPos = 0.0;
    std::atomic<bool> chopPlaying { false };
    std::atomic<double> uiChopPos { 0.0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CrateProcessor)
};

} // namespace crate
