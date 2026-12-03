#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include "Analyzer.h"
#include <memory>
#include <vector>

namespace crate
{

enum class Stage
{
    idle,
    setup,        // first-run download of yt-dlp / FFmpeg / Deno
    fetching,     // asking YouTube about the link
    downloading,
    converting,   // FFmpeg turning it into a WAV
    analyzing,    // BPM + key
    ready,
    error
};

struct Status
{
    Stage stage = Stage::idle;
    float progress = 0.0f;   // 0..1, or < 0 when we can't tell
    juce::String message;

    bool busy() const
    {
        return stage == Stage::setup || stage == Stage::fetching || stage == Stage::downloading
            || stage == Stage::converting || stage == Stage::analyzing;
    }
};

// Everything we know about the beat that's loaded.
struct GrabInfo
{
    juce::String url, videoId, title, uploader;
    double durationSec = 0.0;
    double sampleRate = 0.0;
    juce::File audioFile, thumbFile;

    bool hasAudio() const { return audioFile.existsAsFile(); }
};

struct GrabResult
{
    GrabInfo info;
    Analysis analysis;
    std::shared_ptr<juce::AudioBuffer<float>> audio;
    std::shared_ptr<const std::vector<float>> peaks;
    bool isNewGrab = true;  // false when reopening something grabbed earlier
};

// Implemented by the processor; the background jobs report through it.
struct GrabSink
{
    virtual ~GrabSink() = default;
    virtual void setStatus (Stage stage, float progress, const juce::String& message) = 0;
    virtual void grabFinished (GrabResult result) = 0;
};

} // namespace crate
