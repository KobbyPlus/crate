#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <functional>
#include <memory>

namespace signalsmith { namespace stretch { template <typename, class> struct SignalsmithStretch; } }

namespace crate
{

// How the beat is flipped: key, fine tune, tempo, key lock, reverse.
// Like Serato Sample, key and tempo move independently while key lock is on.
// With key lock off it behaves like a record: faster is higher, slower is lower.
struct FlipSettings
{
    int semitones = 0;        // -12..+12
    int cents = 0;            // -50..+50
    double targetBpm = 0.0;   // 0 = leave the tempo alone
    bool keyLock = true;
    bool reverse = false;
    int stemMask = allStems;  // which stems play (bit per stem); all = the original WAV

    static constexpr int allStems = 0x3F;

    static constexpr double minRatio = 0.25, maxRatio = 4.0;

    // Playback speed relative to the original.
    double tempoRatio (double sourceBpm) const
    {
        if (targetBpm <= 0.0 || sourceBpm <= 0.0) return 1.0;
        return juce::jlimit (minRatio, maxRatio, targetBpm / sourceBpm);
    }

    // How much higher (or lower) everything sounds.
    double pitchFactor (double sourceBpm) const
    {
        if (! keyLock) return tempoRatio (sourceBpm);
        return std::pow (2.0, (semitones + cents / 100.0) / 12.0);
    }

    double totalSemitones (double sourceBpm) const { return 12.0 * std::log2 (pitchFactor (sourceBpm)); }

    double outputBpm (double sourceBpm) const { return sourceBpm * tempoRatio (sourceBpm); }

    bool changesTempo (double sourceBpm) const { return std::abs (tempoRatio (sourceBpm) - 1.0) > 1e-6; }
    bool changesPitch (double sourceBpm) const { return std::abs (pitchFactor (sourceBpm) - 1.0) > 1e-6; }
    bool isNeutral (double sourceBpm) const { return ! reverse && stemMask == allStems && ! changesTempo (sourceBpm) && ! changesPitch (sourceBpm); }

    // True when plain resampling gives the right answer (no phase vocoder needed).
    bool isPureResample (double sourceBpm) const { return std::abs (pitchFactor (sourceBpm) - tempoRatio (sourceBpm)) < 1e-6; }

    bool sameAs (const FlipSettings& o) const
    {
        return semitones == o.semitones && cents == o.cents && std::abs (targetBpm - o.targetBpm) < 1e-6
            && keyLock == o.keyLock && reverse == o.reverse && stemMask == o.stemMask;
    }
};

// Shifted key index (0..23, same mode), and the leftover detune in cents.
int shiftedKey (int key, double semitones, int* residualCents = nullptr);

// Offline: renders the whole flipped beat at the source sample rate. Returns false if stopped.
bool renderFlip (const juce::AudioBuffer<float>& source, double sampleRate,
                 const FlipSettings& settings, double sourceBpm,
                 juce::AudioBuffer<float>& out,
                 std::function<bool()> shouldStop = {},
                 std::function<void (float)> progress = {});

// Real-time: streams the flipped beat for preview, on the audio thread.
class FlipPlayer
{
public:
    FlipPlayer();
    ~FlipPlayer();

    void prepare (double hostRate, int maxBlockSize);

    // Renders numSamples into out (adds nothing, overwrites). position is in source samples,
    // measured along the (possibly reversed) beat, and is advanced.
    // Returns false when the end of the beat is reached.
    bool render (const juce::AudioBuffer<float>& source, double sourceRate,
                 const FlipSettings& settings, double sourceBpm,
                 juce::AudioBuffer<float>& out, int numSamples, double& position)
    {
        return render (source, sourceRate, settings.tempoRatio (sourceBpm), settings.pitchFactor (sourceBpm),
                       settings.reverse, out, numSamples, position);
    }

    // The same, with the speed (source seconds per output second) and pitch factor given directly.
    bool render (const juce::AudioBuffer<float>& source, double sourceRate,
                 double tempoRatio, double pitchFactor, bool reverse,
                 juce::AudioBuffer<float>& out, int numSamples, double& position);

    // Call when the position jumps or the settings change in a way that needs a fresh start.
    void restart() { needsSeek = true; }

private:
    using Stretch = signalsmith::stretch::SignalsmithStretch<float, void>;
    std::unique_ptr<Stretch> stretch;
    double hostRate = 44100.0;
    std::vector<float> scratchL, scratchR, outL, outR;
    bool needsSeek = true;
    double feedPos = 0.0, feedFrac = 0.0;
    bool lastReverse = false;

    void fill (const juce::AudioBuffer<float>& src, bool reverse, juce::int64 start, int count);
};

} // namespace crate
