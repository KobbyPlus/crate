#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "CrateTypes.h"
#include "Grabber.h"
#include "Flip.h"

namespace crate
{

struct RecentGrab
{
    GrabInfo info;
    Analysis analysis;
};

// The rendered (permanently changed) WAV for the current flip settings.
enum class EditState { none, waiting, rendering, ready, failed };

// What the editor draws. Copied out under a lock so the UI never touches live state.
struct Snapshot
{
    Status status;
    GrabInfo info;
    Analysis analysis;
    double shownBpm = 0.0;   // analysis.bpm, or the half/double the user picked
    std::shared_ptr<const std::vector<float>> peaks;
    FlipSettings flip;
    EditState editState = EditState::none;
    float editProgress = 0.0f;
    juce::File editFile;
    int version = 0;

    // The source BPM the tempo controls work from (the detected BPM, or the half/double the user picked).
    double sourceBpm() const { return shownBpm > 0.0 ? shownBpm : analysis.bpm; }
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
    double getPlayPosition() const;  // 0..1
    void seek (double proportion);

    void setFollowHost (bool shouldFollow) { followHost.store (shouldFollow); bump(); }
    bool getFollowHost() const { return followHost.load(); }
    bool isHostPlaying() const { return hostPlaying.load(); }
    double getHostBpm() const { return hostBpm.load(); }

    void setShownBpm (double bpm);

    // ---- Flip (key / tempo / reverse)
    FlipSettings getFlip() const;
    void setFlip (const FlipSettings& newSettings);

    // The file a drag should hand to the DAW: the original, or the rendered flip once it's ready.
    // Returns an empty File (and says why in the status line) if the flip is still rendering.
    juce::File getDragFile();

    // Called by the renderer thread.
    void editStarted();
    void editProgress (float p);
    void editFinished (const FlipSettings& settings, const juce::File& file, const juce::String& error);

    // Renders the current flip right now on the calling thread (used by tests).
    juce::File renderEditNow();

private:
    void requestEdit();
    void dropEdit (bool deleteFileIfUnused);
    void bump() { ++version; }
    void addToRecent (const GrabInfo& info, const Analysis& analysis);
    juce::PropertiesFile& settings();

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
    std::shared_ptr<juce::AudioBuffer<float>> audio;
    double audioRate = 44100.0;
    double hostRate = 44100.0;
    double playPos = 0.0;            // in source samples
    std::atomic<double> uiPlayPos { 0.0 };
    std::atomic<double> pendingSeek { -1.0 };
    std::atomic<bool> previewing { false }, followHost { false }, hostPlaying { false };
    std::atomic<double> hostBpm { 0.0 };
    int midiNote = -1;

    // Flip state. The audio thread copies `flip` under flipLock into `audioFlip`.
    FlipSettings flip;
    juce::SpinLock flipLock;
    FlipSettings audioFlip;
    std::atomic<double> audioSourceBpm { 0.0 };
    FlipPlayer player;
    int maxBlock = 512;
    bool lastAudioReverse = false;
    bool restoringState = false;
    juce::File restoredEditFile;

    FlipSettings editSettings;
    EditState editState = EditState::none;
    float editProgressValue = 0.0f;
    juce::File editFile;
    bool editDragged = false;
    std::unique_ptr<EditRenderer> renderer;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CrateProcessor)
};

} // namespace crate
