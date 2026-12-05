#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <vector>

namespace crate
{

constexpr int kNumPads = 16;

// How a pad plays: Hold plays while the pad is held (like Serato's trigger mode),
// One-shot plays on to the next chop point.
enum class PadMode { hold = 0, oneShot = 1 };

// Where to drop the 16 chop points.
enum class ChopMode { transients = 0, bars = 1, halfBars = 2, beats = 3 };

// One pad press or release while recording. Positions are along the playback axis
// (the beat as you hear it: reversed if Reverse is on), in seconds of the unflipped beat.
struct PadEvent
{
    double time = 0.0;        // seconds since the take started
    int pad = 0;
    bool down = true;
    double axisStart = 0.0;   // where the pad started playing
    double axisEnd = -1.0;    // one-shot: where it stops (-1 = end of the beat)
};

struct ChopTake
{
    std::vector<PadEvent> events;
    double length = 0.0;      // seconds, when Record was stopped
    int id = 0;               // bumps on every new take

    bool empty() const
    {
        for (const auto& e : events) if (e.down) return false;
        return true;
    }
};

// Builds the chopped performance from the whole flipped beat.
//   processed     the beat after key/tempo/stems/reverse, at `rate`
//   tempoRatio    how much faster `processed` plays than the original (axis seconds / ratio = processed seconds)
//   quantize      snap hits to 1/16 notes at outBpm
juce::AudioBuffer<float> assembleChop (const juce::AudioBuffer<float>& processed, double rate, double tempoRatio,
                                       const ChopTake& take, bool quantize, double outBpm);

// Suggests 16 chop points (seconds along the original beat).
std::array<double, kNumPads> findChopPoints (const juce::AudioBuffer<float>& audio, double rate, double bpm, ChopMode mode);

} // namespace crate
