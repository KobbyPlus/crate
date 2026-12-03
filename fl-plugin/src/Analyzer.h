#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <functional>
#include <vector>

namespace crate
{

// What Crate figures out about a beat.
struct Analysis
{
    double bpm = 0.0;            // best guess, already rounded to a whole number when the track is on the grid
    double rawBpm = 0.0;         // unrounded estimate
    double bpmConfidence = 0.0;  // 0..1
    int key = -1;                // 0..11 = C..B major, 12..23 = C..B minor, -1 = unknown
    int altKey = -1;             // runner-up (usually the relative major/minor)
    double keyConfidence = 0.0;  // 0..1
    double tuningCents = 0.0;    // how far the track sits from A440
    double durationSec = 0.0;

    bool hasBpm() const { return bpm > 0.0; }
    bool hasKey() const { return key >= 0; }
};

class Analyzer
{
public:
    using Progress = std::function<void (float)>;
    using ShouldStop = std::function<bool()>;

    // Works on any sample rate and channel count. Safe to call from a background thread.
    static Analysis analyze (const juce::AudioBuffer<float>& audio, double sampleRate,
                             Progress progress = {}, ShouldStop shouldStop = {});

    // Pieces, exposed for testing.
    static double estimateTempo (const std::vector<float>& mono22k, double& confidence, double& rawBpm);
    static int estimateKey (const std::vector<float>& mono11k, double& confidence, double& tuningCents, int& altKey);

    // Display helpers.
    static juce::String keyName (int key);        // "F# minor"
    static juce::String keyShort (int key);       // "F#m"
    static juce::String camelot (int key);        // "11A"
    static juce::String relativeKey (int key);    // "A major" for F# minor
    static juce::String formatBpm (double bpm);   // "140" or "92.5"
};

// Max-abs peaks for drawing a waveform, numBuckets values in 0..1.
std::vector<float> computePeaks (const juce::AudioBuffer<float>& audio, int numBuckets);

} // namespace crate
