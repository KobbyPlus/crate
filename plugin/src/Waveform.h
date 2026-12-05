#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <memory>
#include <vector>

namespace crate
{

// A waveform you can zoom into, coloured by frequency like Serato's:
// for every few milliseconds, the peak and how much low, mid and high there is.
struct WaveDetail
{
    struct Bin { float peak, low, mid, high; };
    std::vector<Bin> bins;
    double secondsPerBin = 0.0;
    double lengthSeconds = 0.0;

    static std::shared_ptr<const WaveDetail> make (const juce::AudioBuffer<float>& audio, double rate, int samplesPerBin = 64);

    // The bins covering [from, to) seconds, merged: peak is the max, the bands are averaged.
    Bin range (double fromSeconds, double toSeconds) const;
};

} // namespace crate
