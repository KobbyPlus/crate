#pragma once

#include "Flip.h"
#include "Pads.h"

namespace crate
{

// The 16-pad sampler. Every hit is its own voice with its own stretcher, so each pad can have
// its own key, tempo, envelope, filter and direction on top of the deck's key and tempo.
// The same engine renders recorded chops offline, so the WAV is exactly what you heard.
class Sampler
{
public:
    static constexpr int kMaxVoices = 8;

    struct Context
    {
        const juce::AudioBuffer<float>* audio = nullptr;   // what's playing: the beat or the stem mix
        double rate = 44100.0;
        FlipSettings flip;
        double sourceBpm = 0.0;
        const PadBank* pads = nullptr;
        SamplerSettings settings;
    };

    Sampler();
    ~Sampler();

    void prepare (double hostRate, int maxBlockSize);

    // semitones: Keys mode, how far above or below the pad's own pitch to play it.
    void noteOn (const Context&, int pad, int semitones = 0, float velocity = 1.0f);
    void noteOff (const Context&, int pad, int semitones = 0);
    void allOff (bool immediately);

    // Adds numSamples of output into out, starting at startSample.
    void render (const Context&, juce::AudioBuffer<float>& out, int startSample, int numSamples);

    bool isActive() const;
    int activeMask() const;   // bit per pad that's sounding

    // For the playhead: the newest voice's pad and where it is in the original beat, in seconds (-1 if none).
    int displayPad() const { return shownPad; }
    double displaySeconds() const { return shownSeconds; }

    // Offline: plays a recorded take (with the pads it was recorded with) through the sampler. quantize snaps hits to 1/16 notes at outBpm.
    static juce::AudioBuffer<float> renderTake (const Context&, const ChopTake&, bool quantize, double outBpm,
                                                std::function<bool()> shouldStop = {});

private:
    struct Voice;
    std::vector<std::unique_ptr<Voice>> voices;
    double hostRate = 44100.0;
    int maxBlock = 512;
    juce::uint64 counter = 0;
    int shownPad = -1;
    double shownSeconds = -1.0;

    Voice* freeVoice();
};

} // namespace crate
