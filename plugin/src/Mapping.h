#pragma once

#include <juce_core/juce_core.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <vector>

namespace crate
{

// Everything you can map a computer key, a MIDI note/pad or a MIDI knob to.
enum class Control : int
{
    none = 0,
    pad,                                          // index = pad 0..15
    play, playAlong, record, clearTake, playChop, quantize,
    padMode, voiceMode, velocity, keysMode, octaveDown, octaveUp,
    findSamples, slicerLeft, slicerRight, undo, redo,
    key, keyUp, keyDown, detune, tempo, tempoUp, tempoDown, sync, tempoDouble, tempoHalf, keyLock, reverse, resetFlip,
    stem,                                         // index = stem 0..5
    padLevel, padAttack, padRelease, padFilter, padKey, padTempo, padReverse, padFavourite,
    count
};

struct Target
{
    Control control = Control::none;
    int index = 0;

    bool valid() const { return control != Control::none; }
    bool operator== (const Target& o) const { return control == o.control && (index == o.index || ! hasIndex()); }
    bool operator!= (const Target& o) const { return ! (*this == o); }
    bool hasIndex() const { return control == Control::pad || control == Control::stem; }

    // Knobs and sliders: they want a MIDI knob (CC), not a key.
    bool isContinuous() const;
    juce::String id() const;            // stable name for the settings file
    juce::String label() const;         // what the user sees
    static Target fromId (const juce::String&);

    int pack() const { return ((int) control << 8) | (index & 0xff); }
    static Target unpack (int v) { return { (Control) (v >> 8), v & 0xff }; }
};

struct Source
{
    enum class Kind { key = 0, note = 1, cc = 2 };
    Kind kind = Kind::key;
    int number = 0;      // key code, note or CC number
    int channel = 0;     // MIDI channel 1..16, 0 = any

    bool operator== (const Source& o) const { return kind == o.kind && number == o.number && channel == o.channel; }
    bool isMidi() const { return kind != Kind::key; }
    juce::String label() const;         // "Z", "C1", "CC 21 ch 1"
};

struct Binding
{
    Source source;
    Target target;
};

// Your key and controller mappings. Saved once for every project, because they belong to your setup.
class Mappings
{
public:
    static Mappings defaults();
    static juce::File file();
    static Mappings load();             // the saved ones, or the defaults
    void save() const;

    // Learning: the new source replaces whatever it did before, and replaces the target's
    // previous source of the same type (so a pad keeps its key when you give it a MIDI pad).
    void bind (const Source&, const Target&);
    void clear (const Target&);

    std::vector<Source> sourcesFor (const Target&) const;
    juce::String labelFor (const Target&) const;   // "Z  C1" or "" if unmapped
    Target forKey (int keyCode) const;
    std::vector<int> keysFor (const Target&) const;

    std::vector<Binding> bindings;

    static int normaliseKey (int keyCode);
};

// Lock-free MIDI lookups for the audio thread.
class MidiMap
{
public:
    MidiMap() { for (auto& a : notes) a.store (0); for (auto& a : ccs) a.store (0); }
    void rebuild (const Mappings&);
    Target note (int channel, int number) const { return lookup (notes, channel, number); }
    Target cc (int channel, int number) const { return lookup (ccs, channel, number); }

private:
    using Table = std::array<std::atomic<int>, 17 * 128>;
    static Target lookup (const Table& t, int ch, int n)
    {
        if (n < 0 || n > 127) return {};
        if (ch >= 1 && ch <= 16)
            if (const int v = t[(size_t) (ch * 128 + n)].load (std::memory_order_relaxed)) return Target::unpack (v);
        if (const int v = t[(size_t) n].load (std::memory_order_relaxed)) return Target::unpack (v);
        return {};
    }
    Table notes, ccs;
};

// The computer keyboard as a piano in Keys mode (like Serato's piano layout): A is C, W is C#, and so on.
// Returns semitones from C, or -1.
int pianoKeySemitone (int keyCode);

} // namespace crate
