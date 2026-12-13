#pragma once

#include <juce_core/juce_core.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "CrateTypes.h"

namespace crate
{

// Runs one job at a time on a background thread:
//   grab   - YouTube link -> WAV in "Crate Grabs" -> BPM/key
//   reopen - load a WAV grabbed earlier (when a project reopens, or from Recent)
//   import - an audio or video file from your computer -> WAV in "Crate Grabs" -> BPM/key
//   update - "yt-dlp -U"
class Grabber : private juce::Thread
{
public:
    explicit Grabber (GrabSink& sink);
    ~Grabber() override;

    bool startGrab (const juce::String& url);
    bool startReopen (const GrabInfo& info, const Analysis& analysis);
    bool startUpdate();
    bool startStems (const juce::File& audioFile);
    bool startImport (const juce::File& file);

    // Files Crate can open: what JUCE reads itself, plus anything FFmpeg can pull audio out of.
    static bool looksLikeAudio (const juce::File& f);

    // Where the stems for a given WAV are cached.
    static juce::File stemsFolderFor (const juce::File& audioFile);
    void cancel();
    // Cancel and wait; call before the sink goes away. Every job stops within moments of being asked
    // (helper programs are killed, long loops check in often), so this never keeps the DAW waiting.
    void shutdown() { signalThreadShouldExit(); stopThread (5000); }
    bool isBusy() const { return isThreadRunning(); }

    // Cleans up a pasted link. Returns an empty string if it doesn't look like a link.
    static juce::String normaliseUrl (juce::String text);

private:
    enum class Mode { grab, reopen, update, stems, import };

    void run() override;
    void runGrab();
    void runReopen();
    void runUpdate();
    void runStems (bool cacheOnly = false);
    void runImport();
    bool finishAsGrab (GrabResult& result, const juce::File& wav, const juce::File& work);

    bool loadAudio (const juce::File& file, GrabResult& result, juce::String& error);
    void fail (const juce::String& message);
    static juce::String friendlyError (const juce::String& ytdlpError);

    GrabSink& sink;
    Mode mode = Mode::grab;
    juce::String url;
    juce::File stemsSource, importSource;
    juce::CriticalSection queueLock;
    juce::File queuedStems;   // a split asked for while another job was running
    GrabInfo reopenInfo;
    Analysis reopenAnalysis;
    juce::AudioFormatManager formats;
};

} // namespace crate
