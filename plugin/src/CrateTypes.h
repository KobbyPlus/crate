#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include "Analyzer.h"
#include <memory>
#include <array>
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
    separating,   // splitting stems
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
            || stage == Stage::converting || stage == Stage::analyzing || stage == Stage::separating;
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

// ---- Stems (Demucs 6-source order)
constexpr int kNumStems = 6;
constexpr int kAllStems = (1 << kNumStems) - 1;
inline const char* stemName (int i)
{
    static const char* const names[] = { "Drums", "Bass", "Melody", "Vocals", "Guitar", "Piano" };
    return (i >= 0 && i < kNumStems) ? names[i] : "?";
}
inline const char* stemFileName (int i)
{
    static const char* const names[] = { "drums", "bass", "other", "vocals", "guitar", "piano" };
    return (i >= 0 && i < kNumStems) ? names[i] : "?";
}

struct StemSet
{
    juce::File source;   // the WAV these stems came from
    std::array<std::shared_ptr<juce::AudioBuffer<float>>, kNumStems> stems;
    double rate = 44100.0;

    bool valid() const
    {
        for (const auto& s : stems) if (s == nullptr) return false;
        return true;
    }
};

// Implemented by the processor; the background jobs report through it.
struct GrabSink
{
    virtual ~GrabSink() = default;
    virtual void setStatus (Stage stage, float progress, const juce::String& message) = 0;
    virtual void grabFinished (GrabResult result) = 0;
    virtual void stemsFinished (StemSet stems) = 0;
};

} // namespace crate
