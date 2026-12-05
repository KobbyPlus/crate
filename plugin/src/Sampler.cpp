#include "Sampler.h"
#include <cmath>

namespace crate
{

struct Sampler::Voice
{
    FlipPlayer player;
    juce::AudioBuffer<float> temp;
    juce::IIRFilter filter[2];
    bool filtered = false;

    bool active = false;
    int pad = -1, semitones = 0;
    bool reverse = false, holdMode = false, held = false;
    double pos = 0.0;          // source samples along the way it plays
    double stopAt = -1.0;      // where the release starts (same units), -1 = runs on
    double ratio = 1.0, pitch = 1.0;
    float gain = 1.0f;
    float releaseSeconds = 0.0f;

    enum class Stage { attack, sustain, release } stage = Stage::attack;
    float env = 0.0f, attackStep = 1.0f, releaseStep = 1.0f;
    juce::uint64 age = 0;
};

namespace
{
constexpr float kMinAttack = 0.0015f;   // seconds: enough to keep a hit from clicking, short enough to keep its snap
constexpr float kMinRelease = 0.004f;
constexpr float kCutRelease = 0.003f;   // mono mode cutting the last hit off

float dbToGain (float db) { return db <= -39.9f ? 0.0f : std::pow (10.0f, db / 20.0f); }

} // namespace

Sampler::Sampler() = default;
Sampler::~Sampler() = default;

void Sampler::prepare (double rate, int maxBlockSize)
{
    hostRate = rate > 0 ? rate : 44100.0;
    maxBlock = juce::jmax (64, maxBlockSize);
    voices.clear();
    for (int i = 0; i < kMaxVoices; ++i)
    {
        auto v = std::make_unique<Voice>();
        v->player.prepare (hostRate, maxBlock);
        v->temp.setSize (2, maxBlock);
        voices.push_back (std::move (v));
    }
    shownPad = -1;
    shownSeconds = -1.0;
}

Sampler::Voice* Sampler::freeVoice()
{
    Voice* oldest = nullptr;
    for (auto& v : voices)
    {
        if (! v->active) return v.get();
        if (oldest == nullptr || v->age < oldest->age) oldest = v.get();
    }
    return oldest; // all busy: take over the oldest
}

void Sampler::noteOn (const Context& ctx, int pad, int semis, float velocity)
{
    if (voices.empty() || ctx.audio == nullptr || ctx.pads == nullptr || pad < 0 || pad >= kNumPads) return;
    const auto& p = (*ctx.pads)[(size_t) pad];
    const int len = ctx.audio->getNumSamples();
    if (p.empty() || len < 2) return;

    auto release = [this] (Voice& v, float seconds)
    {
        if (v.stage == Voice::Stage::release) return;
        v.releaseStep = v.env / (float) juce::jmax (1.0, (double) juce::jmax (kCutRelease, seconds) * hostRate);
        v.stage = Voice::Stage::release;
    };

    if (ctx.settings.voices == VoiceMode::mono)
        for (auto& v : voices)
            if (v->active) release (*v, kCutRelease);

    auto* v = freeVoice();
    const double rate = ctx.rate;
    const bool rev = ctx.flip.reverse != p.reverse;
    auto axis = [&] (double seconds) { return rev ? (len - 1) - seconds * rate : seconds * rate; };

    // A reversed slice plays from its end back to its start.
    const double from = (rev && p.hasEnd()) ? p.end : p.start;
    v->pos = juce::jlimit (0.0, (double) len - 1.0, std::round (axis (from)));   // whole samples: no smearing from interpolation
    v->stopAt = -1.0;
    if (p.hasEnd())
        v->stopAt = axis (rev ? p.start : p.end);
    else if (ctx.settings.mode == PadMode::oneShot)
    {
        // One-shot without an end plays on to the next chop point the way it's going.
        for (int i = 0; i < kNumPads; ++i)
        {
            const auto& o = (*ctx.pads)[(size_t) i];
            if (o.empty() || i == pad) continue;
            const double a = axis (o.start);
            if (a > v->pos + 0.01 * rate && (v->stopAt < 0.0 || a < v->stopAt)) v->stopAt = a;
        }
    }

    const double deckRatio = ctx.flip.tempoRatio (ctx.sourceBpm);
    const double shift = std::pow (2.0, (p.semitones + semis) / 12.0);
    v->ratio = deckRatio * juce::jlimit (0.25, 4.0, (double) p.tempo);
    v->pitch = ctx.flip.keyLock ? ctx.flip.pitchFactor (ctx.sourceBpm) * shift : v->ratio * shift;
    v->reverse = rev;

    float g = dbToGain (p.level);
    if (ctx.settings.velocity) g *= std::pow (juce::jlimit (0.0f, 1.0f, velocity), 1.4f);
    v->gain = g;
    v->releaseSeconds = p.release;
    v->env = 0.0f;
    v->attackStep = 1.0f / (float) juce::jmax (1.0, (double) juce::jmax (kMinAttack, p.attack) * hostRate);
    v->stage = Voice::Stage::attack;

    v->filtered = std::abs (p.filter) > 0.01f;
    if (v->filtered)
    {
        const double nyq = hostRate * 0.45;
        const auto c = p.filter < 0 ? juce::IIRCoefficients::makeLowPass (hostRate, juce::jmin (nyq, 20000.0 * std::pow (80.0 / 20000.0, (double) -p.filter)), 0.75)
                                     : juce::IIRCoefficients::makeHighPass (hostRate, juce::jmin (nyq, 20.0 * std::pow (8000.0 / 20.0, (double) p.filter)), 0.75);
        for (auto& f : v->filter) { f.setCoefficients (c); f.reset(); }
    }

    v->pad = pad;
    v->semitones = semis;
    v->holdMode = ctx.settings.mode == PadMode::hold;
    v->held = true;
    v->active = true;
    v->age = ++counter;
    v->player.restart();

    shownPad = pad;
    shownSeconds = from;
}

void Sampler::noteOff (const Context&, int pad, int semis)
{
    for (auto& v : voices)
    {
        if (! v->active || v->pad != pad || v->semitones != semis || ! v->holdMode || ! v->held) continue;
        v->held = false;
        if (v->stage != Voice::Stage::release)
        {
            v->releaseStep = v->env / (float) juce::jmax (1.0, (double) juce::jmax (kMinRelease, v->releaseSeconds) * hostRate);
            v->stage = Voice::Stage::release;
        }
    }
}

void Sampler::allOff (bool immediately)
{
    for (auto& v : voices)
    {
        if (! v->active) continue;
        if (immediately) { v->active = false; continue; }
        if (v->stage != Voice::Stage::release)
        {
            v->releaseStep = v->env / (float) juce::jmax (1.0, (double) kMinRelease * hostRate);
            v->stage = Voice::Stage::release;
        }
    }
}

bool Sampler::isActive() const
{
    for (auto& v : voices) if (v->active) return true;
    return false;
}

int Sampler::activeMask() const
{
    int m = 0;
    for (auto& v : voices) if (v->active && v->pad >= 0) m |= 1 << v->pad;
    return m;
}

void Sampler::render (const Context& ctx, juce::AudioBuffer<float>& out, int startSample, int numSamples)
{
    const int outChans = out.getNumChannels();
    if (ctx.audio == nullptr || ctx.audio->getNumSamples() < 2 || outChans == 0)
    {
        for (auto& v : voices) v->active = false;
        shownPad = -1;
        return;
    }
    const auto& src = *ctx.audio;
    const int len = src.getNumSamples();

    for (int done = 0; done < numSamples;)
    {
        const int n = juce::jmin (maxBlock, numSamples - done);
        for (auto& vp : voices)
        {
            auto& v = *vp;
            if (! v.active) continue;

            juce::AudioBuffer<float> view (v.temp.getArrayOfWritePointers(), 2, 0, n);
            view.clear();   // the player writes nothing once it's past the end of the beat
            const double before = v.pos;
            const bool more = v.player.render (src, ctx.rate, v.ratio, v.pitch, v.reverse, view, n, v.pos);
            const double step = (v.pos - before) / n;

            if (v.filtered)
                for (int c = 0; c < 2; ++c) v.filter[c].processSamples (view.getWritePointer (c), n);

            const float* l = view.getReadPointer (0);
            const float* r = view.getReadPointer (1);
            float* oL = out.getWritePointer (0, startSample + done);
            float* oR = outChans > 1 ? out.getWritePointer (1, startSample + done) : nullptr;

            for (int i = 0; i < n; ++i)
            {
                if (v.stopAt >= 0.0 && v.stage != Voice::Stage::release && before + i * step >= v.stopAt)
                {
                    v.releaseStep = v.env / (float) juce::jmax (1.0, (double) juce::jmax (kMinRelease, v.releaseSeconds) * hostRate);
                    v.stage = Voice::Stage::release;
                }
                switch (v.stage)
                {
                    case Voice::Stage::attack:
                        v.env += v.attackStep;
                        if (v.env >= 1.0f) { v.env = 1.0f; v.stage = Voice::Stage::sustain; }
                        break;
                    case Voice::Stage::sustain: break;
                    case Voice::Stage::release:
                        v.env -= v.releaseStep;
                        break;
                }
                if (v.env <= 0.0f && v.stage == Voice::Stage::release) { v.active = false; break; }

                const float g = v.env * v.gain;
                if (oR != nullptr) { oL[i] += l[i] * g; oR[i] += r[i] * g; }
                else oL[i] += 0.5f * (l[i] + r[i]) * g;
            }
            if (! more) v.active = false; // ran off the end of the beat
        }
        done += n;
    }

    // What the playhead shows: the newest voice.
    const Voice* newest = nullptr;
    for (auto& v : voices)
        if (v->active && (newest == nullptr || v->age > newest->age)) newest = v.get();
    if (newest != nullptr)
    {
        shownPad = newest->pad;
        shownSeconds = (newest->reverse ? (len - 1) - newest->pos : newest->pos) / ctx.rate;
    }
    else
    {
        shownPad = -1;
        shownSeconds = -1.0;
    }
}

juce::AudioBuffer<float> Sampler::renderTake (const Context& deck, const ChopTake& take, bool quantize, double outBpm,
                                             std::function<bool()> shouldStop)
{
    // The pads as they were when the take was recorded, through the deck as it is now.
    Context ctx = deck;
    ctx.pads = &take.pads;
    ctx.settings = take.settings;

    const double rate = ctx.rate;
    const double grid = (quantize && outBpm > 0) ? 60.0 / outBpm / 4.0 : 0.0;   // 1/16 note
    auto snap = [grid] (double t) { return grid > 0 ? std::round (t / grid) * grid : t; };

    // Snap the hits, keeping each release after its hit.
    auto events = take.events;
    if (grid > 0)
    {
        std::vector<double> snapped (events.size());
        for (size_t i = 0; i < events.size(); ++i) snapped[i] = snap (events[i].time);
        for (size_t i = 0; i < events.size(); ++i)
        {
            if (! events[i].down) continue;
            for (size_t j = i + 1; j < events.size(); ++j)
                if (! events[j].down && events[j].pad == events[i].pad && events[j].semitones == events[i].semitones)
                {
                    if (snapped[j] <= snapped[i]) snapped[j] = snapped[i] + juce::jmax (grid * 0.5, events[j].time - events[i].time);
                    break;
                }
        }
        for (size_t i = 0; i < events.size(); ++i) events[i].time = snapped[i];
        std::stable_sort (events.begin(), events.end(), [] (const PadEvent& a, const PadEvent& b) { return a.time < b.time; });
    }

    double total = take.length;
    for (const auto& e : events) total = juce::jmax (total, e.time);
    if (grid > 0) total = std::ceil (total / grid - 1e-6) * grid;

    const int totalSamples = juce::jmax (1, (int) std::ceil (total * rate));
    juce::AudioBuffer<float> out (2, totalSamples);
    out.clear();

    Sampler s;
    s.prepare (rate, 1024);
    int pos = 0;
    size_t next = 0;
    while (pos < totalSamples)
    {
        if (shouldStop && shouldStop()) return {};
        while (next < events.size() && (int) std::llround (events[next].time * rate) <= pos)
        {
            const auto& e = events[next++];
            if (e.down) s.noteOn (ctx, e.pad, e.semitones, e.velocity);
            else s.noteOff (ctx, e.pad, e.semitones);
        }
        int until = totalSamples;
        if (next < events.size()) until = juce::jmin (until, (int) std::llround (events[next].time * rate));
        until = juce::jmax (until, pos + 1);
        until = juce::jmin (until, pos + 8192);
        s.render (ctx, out, pos, until - pos);
        pos = until;
    }

    // Anything still ringing when Record was stopped is faded out, then the silence after the last sound goes.
    const int fade = juce::jmin (totalSamples, (int) (rate * 0.005));
    for (int c = 0; c < 2; ++c)
        out.applyGainRamp (c, totalSamples - fade, fade, 1.0f, 0.0f);

    int last = 0;
    for (int c = 0; c < 2; ++c)
    {
        const float* d = out.getReadPointer (c);
        for (int i = totalSamples - 1; i > last; --i)
            if (std::abs (d[i]) > 1e-4f) { last = i; break; }
    }
    double keepSeconds = (last + 1) / rate;
    if (grid > 0) keepSeconds = std::ceil (keepSeconds / grid - 1e-6) * grid;   // end on the grid so it loops cleanly
    const int keep = juce::jlimit (1, totalSamples, (int) std::ceil (keepSeconds * rate - 1e-6));
    out.setSize (2, keep, true, true, false);

    const float peak = out.getMagnitude (0, keep);
    if (peak > 0.999f) out.applyGain (0.999f / peak);
    return out;
}

} // namespace crate
