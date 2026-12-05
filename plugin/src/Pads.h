#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <vector>

namespace crate
{

constexpr int kNumPads = 16;

// How a pad plays. Hold: while you hold it. One-shot: on to its end (or the next chop point).
enum class PadMode { hold = 0, oneShot = 1 };

// Mono: a new hit cuts the last one off (like Serato's default). Poly: hits ring over each other.
enum class VoiceMode { mono = 0, poly = 1 };

// Ways to fill the pads, like Serato Sample's Autoset.
enum class AutosetMode { findSamples = 0, slicer = 1, random = 2, keyShift = 3 };

// One chop: where it starts in the beat and how it plays. Times are seconds along the original,
// untouched beat, so they stay put whatever the key, tempo or stems are set to.
struct PadParams
{
    double start = -1.0;   // < 0 = empty pad
    double end = -1.0;     // < 0 = no end set
    float level = 0.0f;    // dB, -40 (silent) .. +6
    float attack = 0.0f;   // seconds, 0 .. 10
    float release = 0.0f;  // seconds, 0 .. 10
    int semitones = 0;     // -24 .. +24, on top of the deck's key
    float tempo = 1.0f;    // 0.5 .. 2, on top of the deck's tempo
    float filter = 0.0f;   // -1 low-pass .. 0 off .. +1 high-pass
    bool reverse = false;
    bool favourite = false; // kept when the pads are refilled

    bool empty() const { return start < 0.0; }
    bool hasEnd() const { return end > start + 1e-4; }
    bool operator== (const PadParams& o) const
    {
        return start == o.start && end == o.end && level == o.level && attack == o.attack && release == o.release
            && semitones == o.semitones && tempo == o.tempo && filter == o.filter && reverse == o.reverse && favourite == o.favourite;
    }
    bool operator!= (const PadParams& o) const { return ! (*this == o); }

    // Everything but the cue point and the favourite star goes back to how a fresh pad plays.
    void resetSound() { const auto s = start, e = end; const bool f = favourite; *this = PadParams(); start = s; end = e; favourite = f; }
};

using PadBank = std::array<PadParams, kNumPads>;

// How the pads play, apart from the pads themselves.
struct SamplerSettings
{
    PadMode mode = PadMode::hold;
    VoiceMode voices = VoiceMode::mono;
    bool velocity = false;      // follow how hard MIDI notes are hit

    bool operator== (const SamplerSettings& o) const { return mode == o.mode && voices == o.voices && velocity == o.velocity; }
};

// One pad hit or release while recording.
struct PadEvent
{
    double time = 0.0;      // seconds since the take started
    int pad = 0;
    bool down = true;
    int semitones = 0;      // Keys mode: the note played, relative to the pad's own pitch
    float velocity = 1.0f;
};

struct ChopTake
{
    std::vector<PadEvent> events;
    double length = 0.0;    // seconds, when Record was stopped
    int id = 0;             // bumps on every new take
    PadBank pads;           // the pads as they were when it was recorded, so later tweaks don't change it
    SamplerSettings settings;

    bool empty() const
    {
        for (const auto& e : events) if (e.down) return false;
        return true;
    }
};

// What Autoset works from. Built once per beat (or stem mix), reused on every press.
struct ChopAnalysis
{
    double frameRate = 86.0;
    std::vector<float> onset;      // spectral flux
    std::vector<float> energy;     // RMS per frame
    double length = 0.0;           // seconds
    double bpm = 0.0, firstBeat = 0.0;

    bool valid() const { return ! onset.empty(); }
    static ChopAnalysis analyse (const juce::AudioBuffer<float>& audio, double rate, double bpm);
};

struct AutosetRequest
{
    AutosetMode mode = AutosetMode::findSamples;
    int press = 0;             // 0 = the best set; every later press gives another set
    double playhead = 0.0;     // seconds along the original beat (Slicer starts here)
    double sliceBeats = 4.0;   // Slicer: slice length in beats
    int selectedPad = 0;       // Key Shift Pad spreads this one
};

// Fills the pads (favourites stay where they are). Returns the new bank.
PadBank autoset (const ChopAnalysis& a, const PadBank& current, const AutosetRequest& r);

// The beat nearest to t (or t itself if there's no tempo).
double snapToBeat (const ChopAnalysis& a, double t);

} // namespace crate
