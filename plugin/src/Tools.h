#pragma once

#include <juce_core/juce_core.h>
#include <functional>

namespace crate
{

// The three free command-line tools Crate drives:
//   yt-dlp  pulls the audio from YouTube
//   FFmpeg  turns it into a WAV
//   Deno    lets yt-dlp answer YouTube's JavaScript challenges (needed since late 2025)
struct ToolSet
{
    juce::File ytdlp, ffmpeg, ffprobe, deno;

    bool ready() const { return ytdlp.existsAsFile() && ffmpeg.existsAsFile(); }
    bool ytdlpIsOurs() const;  // true when it lives in Crate's own tools folder (so we can update it)
};

class Tools
{
public:
    using Progress = std::function<void (const juce::String& message, float progress)>;
    using ShouldStop = std::function<bool()>;

    static juce::File crateDir();    // per-user Crate folder (settings, tools, log)
    static juce::File toolsDir();
    static juce::File grabsDir();    // Documents/Crate Grabs — where the WAVs land
    static juce::File thumbsDir();

    static ToolSet locate();

    // Downloads whatever is missing into toolsDir(). Returns an empty string on success.
    static juce::String installMissing (Progress progress, ShouldStop shouldStop);
    static bool canAutoInstall();

    // ---- Stems (Demucs v4, 6 sources)
    static juce::File stemsModelFile();            // downloaded on first use, ~55 MB
    static juce::File findStemsTool();             // crate-stems(.exe) shipped inside the plugin
    static juce::String installStemsModel (Progress progress, ShouldStop shouldStop);
    static juce::File stemsCacheDir();

    // Runs "yt-dlp -U" on our own copy. Returns a short message for the UI.
    static juce::String updateYtDlp (const ToolSet& tools);

    // Shared helper: run a command, stream its output line by line. Returns the exit code (-1 if it never started).
    static int run (const juce::StringArray& args,
                    std::function<void (const juce::String& line)> onLine,
                    ShouldStop shouldStop);

    static juce::String download (const juce::String& url, const juce::File& dest, const juce::String& label,
                                  float progressFrom, float progressTo, Progress progress, ShouldStop shouldStop);
private:
    static juce::String extract (const juce::File& zip, const juce::StringArray& wantedNames, const juce::File& destDir);
};

} // namespace crate
