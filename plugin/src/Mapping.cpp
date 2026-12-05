#include "Mapping.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include "Tools.h"
#include "CrateTypes.h"

namespace crate
{

namespace
{
struct Info { Control c; const char* id; const char* label; bool continuous; };

const Info infos[] = {
    { Control::pad,          "pad",          "Pad",                 false },
    { Control::play,         "play",         "Play / stop the beat", false },
    { Control::playAlong,    "playAlong",    "Play along with DAW", false },
    { Control::record,       "record",       "Record a chop",       false },
    { Control::clearTake,    "clearTake",    "Clear the chop",      false },
    { Control::playChop,     "playChop",     "Play the chop",       false },
    { Control::quantize,     "quantize",     "Quantize",            false },
    { Control::padMode,      "padMode",      "Hold / One-shot",     false },
    { Control::voiceMode,    "voiceMode",    "Mono / Poly",         false },
    { Control::velocity,     "velocity",     "Velocity",            false },
    { Control::keysMode,     "keysMode",     "Keys mode",           false },
    { Control::octaveDown,   "octaveDown",   "Keys octave down",    false },
    { Control::octaveUp,     "octaveUp",     "Keys octave up",      false },
    { Control::findSamples,  "findSamples",  "Find samples",        false },
    { Control::slicerLeft,   "slicerLeft",   "Slicer back",         false },
    { Control::slicerRight,  "slicerRight",  "Slicer forward",      false },
    { Control::undo,         "undo",         "Undo",                false },
    { Control::redo,         "redo",         "Redo",                false },
    { Control::key,          "key",          "Key",                 true  },
    { Control::keyUp,        "keyUp",        "Key up",              false },
    { Control::keyDown,      "keyDown",      "Key down",            false },
    { Control::detune,       "detune",       "Detune",              true  },
    { Control::tempo,        "tempo",        "Tempo",               true  },
    { Control::tempoUp,      "tempoUp",      "Tempo up",            false },
    { Control::tempoDown,    "tempoDown",    "Tempo down",          false },
    { Control::sync,         "sync",         "Sync",                false },
    { Control::tempoDouble,  "tempoDouble",  "Tempo x2",            false },
    { Control::tempoHalf,    "tempoHalf",    "Tempo 1/2",           false },
    { Control::keyLock,      "keyLock",      "Key lock",            false },
    { Control::reverse,      "reverse",      "Reverse",             false },
    { Control::resetFlip,    "resetFlip",    "Reset key and tempo", false },
    { Control::stem,         "stem",         "Stem",                false },
    { Control::padLevel,     "padLevel",     "Pad level",           true  },
    { Control::padAttack,    "padAttack",    "Pad attack",          true  },
    { Control::padRelease,   "padRelease",   "Pad release",         true  },
    { Control::padFilter,    "padFilter",    "Pad filter",          true  },
    { Control::padKey,       "padKey",       "Pad key",             true  },
    { Control::padTempo,     "padTempo",     "Pad tempo",           true  },
    { Control::padReverse,   "padReverse",   "Pad reverse",         false },
    { Control::padFavourite, "padFavourite", "Pad favourite",       false },
};

const Info* infoFor (Control c)
{
    for (const auto& i : infos) if (i.c == c) return &i;
    return nullptr;
}

// Pads laid out like the computer keyboard: the bottom row of the 4x4 grid is Z X C V.
const char* const kDefaultPadKeys = "ZXCVASDFQWER1234";
} // namespace

bool Target::isContinuous() const
{
    const auto* i = infoFor (control);
    return i != nullptr && i->continuous;
}

juce::String Target::id() const
{
    const auto* i = infoFor (control);
    if (i == nullptr) return {};
    return hasIndex() ? juce::String (i->id) + juce::String (index + 1) : juce::String (i->id);
}

juce::String Target::label() const
{
    const auto* i = infoFor (control);
    if (i == nullptr) return {};
    if (control == Control::pad) return "Pad " + juce::String (index + 1);
    if (control == Control::stem) return juce::String (stemName (index));
    return i->label;
}

Target Target::fromId (const juce::String& s)
{
    for (const auto& i : infos)
    {
        const juce::String id (i.id);
        if (s == id) return { i.c, 0 };
        if ((i.c == Control::pad || i.c == Control::stem) && s.startsWith (id) && s.substring (id.length()).containsOnly ("0123456789"))
            return { i.c, s.substring (id.length()).getIntValue() - 1 };
    }
    return {};
}

juce::String Source::label() const
{
    switch (kind)
    {
        case Kind::key:
        {
            if (number == ' ') return "Space";
            const auto t = juce::KeyPress (number).getTextDescription();
            return t.length() == 1 ? t.toUpperCase() : t;
        }
        case Kind::note:
            return juce::MidiMessage::getMidiNoteName (number, true, true, 3) + (channel > 0 ? " ch" + juce::String (channel) : juce::String());
        case Kind::cc:
            return "CC" + juce::String (number) + (channel > 0 ? " ch" + juce::String (channel) : juce::String());
    }
    return {};
}

int Mappings::normaliseKey (int k)
{
    if (k >= 'a' && k <= 'z') return k - 'a' + 'A';
    return k;
}

Mappings Mappings::defaults()
{
    Mappings m;
    for (int i = 0; i < 16; ++i)
    {
        m.bindings.push_back ({ { Source::Kind::key, (int) kDefaultPadKeys[i], 0 }, { Control::pad, i } });
        m.bindings.push_back ({ { Source::Kind::note, 36 + i, 0 }, { Control::pad, i } });   // C1..D#2, like Serato and MPC pads
    }
    m.bindings.push_back ({ { Source::Kind::key, ' ', 0 }, { Control::play, 0 } });
    return m;
}

juce::File Mappings::file() { return Tools::crateDir().getChildFile ("mappings.xml"); }

Mappings Mappings::load()
{
    auto xml = juce::XmlDocument::parse (file());
    if (xml == nullptr || ! xml->hasTagName ("mappings")) return defaults();
    Mappings m;
    for (auto* b : xml->getChildIterator())
    {
        Binding x;
        const auto kind = b->getStringAttribute ("kind");
        x.source.kind = kind == "note" ? Source::Kind::note : kind == "cc" ? Source::Kind::cc : Source::Kind::key;
        x.source.number = b->getIntAttribute ("number");
        x.source.channel = b->getIntAttribute ("channel");
        x.target = Target::fromId (b->getStringAttribute ("target"));
        if (x.target.valid()) m.bindings.push_back (x);
    }
    return m;
}

void Mappings::save() const
{
    juce::XmlElement root ("mappings");
    for (const auto& b : bindings)
    {
        auto* x = root.createNewChildElement ("map");
        x->setAttribute ("kind", b.source.kind == Source::Kind::note ? "note" : b.source.kind == Source::Kind::cc ? "cc" : "key");
        x->setAttribute ("number", b.source.number);
        x->setAttribute ("channel", b.source.channel);
        x->setAttribute ("target", b.target.id());
    }
    Tools::crateDir().createDirectory();
    root.writeTo (file());
}

void Mappings::bind (const Source& s, const Target& t)
{
    auto sameKind = [&] (const Source& o)
    {
        if (s.kind == Source::Kind::key) return o.kind == Source::Kind::key;
        return o.isMidi();   // a MIDI pad or knob replaces the target's previous MIDI control
    };
    bindings.erase (std::remove_if (bindings.begin(), bindings.end(), [&] (const Binding& b)
                    {
                        return b.source == s || (b.target == t && sameKind (b.source));
                    }), bindings.end());
    bindings.push_back ({ s, t });
}

void Mappings::clear (const Target& t)
{
    bindings.erase (std::remove_if (bindings.begin(), bindings.end(), [&] (const Binding& b) { return b.target == t; }), bindings.end());
}

std::vector<Source> Mappings::sourcesFor (const Target& t) const
{
    std::vector<Source> out;
    for (const auto& b : bindings) if (b.target == t) out.push_back (b.source);
    std::sort (out.begin(), out.end(), [] (const Source& a, const Source& b) { return (int) a.kind < (int) b.kind; });
    return out;
}

juce::String Mappings::labelFor (const Target& t) const
{
    juce::StringArray parts;
    for (const auto& s : sourcesFor (t)) parts.add (s.label());
    return parts.joinIntoString ("  ");
}

Target Mappings::forKey (int keyCode) const
{
    const int k = normaliseKey (keyCode);
    for (const auto& b : bindings)
        if (b.source.kind == Source::Kind::key && b.source.number == k) return b.target;
    return {};
}

std::vector<int> Mappings::keysFor (const Target& t) const
{
    std::vector<int> out;
    for (const auto& b : bindings)
        if (b.source.kind == Source::Kind::key && b.target == t) out.push_back (b.source.number);
    return out;
}

void MidiMap::rebuild (const Mappings& m)
{
    for (auto& a : notes) a.store (0);
    for (auto& a : ccs) a.store (0);
    for (const auto& b : m.bindings)
    {
        if (! b.source.isMidi() || b.source.number < 0 || b.source.number > 127) continue;
        auto& table = b.source.kind == Source::Kind::note ? notes : ccs;
        table[(size_t) (juce::jlimit (0, 16, b.source.channel) * 128 + b.source.number)].store (b.target.pack());
    }
}

int pianoKeySemitone (int keyCode)
{
    // A W S E D F T G Y H U J K O L P ;  (C up to the E above the next C)
    static const char* const keys = "AWSEDFTGYHUJKOLP;";
    const int k = Mappings::normaliseKey (keyCode);
    for (int i = 0; keys[i] != 0; ++i)
        if (keys[i] == k) return i;
    return -1;
}

} // namespace crate
