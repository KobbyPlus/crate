#include "Pads.h"
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <cmath>

namespace crate
{

// ------------------------------------------------------------------ chop render

juce::AudioBuffer<float> assembleChop (const juce::AudioBuffer<float>& processed, double rate, double tempoRatio,
                                       const ChopTake& take, bool quantize, double outBpm)
{
    const int chans = juce::jmax (1, processed.getNumChannels());
    const int pLen = processed.getNumSamples();
    const double grid = (quantize && outBpm > 0) ? 60.0 / outBpm / 4.0 : 0.0; // 1/16 note
    auto snap = [grid] (double t) { return grid > 0 ? std::round (t / grid) * grid : t; };
    tempoRatio = tempoRatio > 0 ? tempoRatio : 1.0;

    // Turn presses and releases into segments.
    struct Seg { double start, end, axisStart, axisEnd; };
    std::vector<Seg> segs;
    const auto& ev = take.events;
    for (size_t i = 0; i < ev.size(); ++i)
    {
        if (! ev[i].down) continue;
        Seg s { snap (ev[i].time), take.length, ev[i].axisStart, ev[i].axisEnd };

        for (size_t j = i + 1; j < ev.size(); ++j)
        {
            if (ev[j].down) { s.end = std::min (s.end, snap (ev[j].time)); break; }             // the next hit cuts it (mono, like Serato)
            if (ev[j].pad == ev[i].pad) { s.end = std::min (s.end, snap (ev[j].time)); break; } // released (hold mode)
        }
        if (s.axisEnd >= 0.0)
            s.end = std::min (s.end, s.start + (s.axisEnd - s.axisStart) / tempoRatio);         // one-shot reached its end
        if (s.end > s.start + 1e-4)
            segs.push_back (s);
    }

    double total = 0.0;
    for (const auto& s : segs) total = std::max (total, s.end);
    if (grid > 0 && total > 0) total = std::ceil (total / grid - 1e-6) * grid; // end on the grid so it loops cleanly

    juce::AudioBuffer<float> out (chans, juce::jmax (1, (int) std::ceil (total * rate)));
    out.clear();

    const int fade = juce::jmax (1, (int) (rate * 0.003)); // 3 ms in and out, so cuts don't click
    for (const auto& s : segs)
    {
        const int o0 = (int) std::llround (s.start * rate);
        const int n = juce::jmin ((int) std::llround ((s.end - s.start) * rate), out.getNumSamples() - o0);
        const int p0 = (int) std::llround (s.axisStart / tempoRatio * rate);
        for (int c = 0; c < chans; ++c)
        {
            const float* src = processed.getReadPointer (juce::jmin (c, processed.getNumChannels() - 1));
            float* dst = out.getWritePointer (c);
            for (int k = 0; k < n; ++k)
            {
                const int pi = p0 + k;
                if (pi < 0 || pi >= pLen) break;
                float g = 1.0f;
                if (k < fade) g = (float) k / fade;
                if (n - k < fade) g = juce::jmin (g, (float) (n - k) / fade);
                dst[o0 + k] += src[pi] * g;
            }
        }
    }
    return out;
}

// ------------------------------------------------------------------ chop points

namespace
{
// Spectral-flux onset curve at ~86 frames per second, plus its frame rate.
std::vector<float> onsetCurve (const juce::AudioBuffer<float>& audio, double rate, double& frameRate)
{
    constexpr int order = 10, N = 1 << order;
    const int hop = juce::jmax (1, (int) std::lround (rate / 86.0));
    frameRate = rate / hop;

    const int n = audio.getNumSamples();
    const int frames = juce::jmax (0, (n - N) / hop + 1);
    std::vector<float> env ((size_t) frames, 0.0f);
    if (frames == 0) return env;

    juce::dsp::FFT fft (order);
    std::vector<float> win ((size_t) N), buf ((size_t) N * 2), prev ((size_t) N / 2 + 1, 0.0f);
    for (int i = 0; i < N; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * i / (N - 1));
    const int maxBin = juce::jmin (N / 2, (int) (8000.0 / (rate / N)));

    for (int f = 0; f < frames; ++f)
    {
        std::fill (buf.begin(), buf.end(), 0.0f);
        for (int i = 0; i < N; ++i)
        {
            float v = 0.0f;
            for (int c = 0; c < audio.getNumChannels(); ++c) v += audio.getSample (c, f * hop + i);
            buf[(size_t) i] = v * win[(size_t) i];
        }
        fft.performFrequencyOnlyForwardTransform (buf.data(), true);
        float flux = 0.0f;
        for (int k = 1; k <= maxBin; ++k)
        {
            const float lm = std::log1p (100.0f * buf[(size_t) k]);
            flux += juce::jmax (0.0f, lm - prev[(size_t) k]);
            prev[(size_t) k] = lm;
        }
        env[(size_t) f] = f == 0 ? 0.0f : flux;
    }
    return env;
}

// Where the first downbeat-ish beat sits: the phase that lines the beat grid up with the most onsets.
double firstBeat (const std::vector<float>& env, double frameRate, double bpm)
{
    const double period = 60.0 * frameRate / bpm;
    double bestPhase = 0.0, best = -1.0;
    for (double ph = 0.0; ph < period; ph += 0.5)
    {
        double s = 0.0;
        for (double t = ph; t < (double) env.size() - 1; t += period)
            s += env[(size_t) t];
        if (s > best) { best = s; bestPhase = ph; }
    }
    return bestPhase / frameRate;
}
} // namespace

std::array<double, kNumPads> findChopPoints (const juce::AudioBuffer<float>& audio, double rate, double bpm, ChopMode mode)
{
    std::array<double, kNumPads> cues;
    cues.fill (-1.0);
    if (audio.getNumSamples() < 4096 || rate <= 0) return cues;

    const double length = audio.getNumSamples() / rate;
    double fr = 86.0;
    const auto env = onsetCurve (audio, rate, fr);

    if (mode != ChopMode::transients && bpm > 0)
    {
        const double beat = 60.0 / bpm;
        const double step = mode == ChopMode::bars ? beat * 4.0 : mode == ChopMode::halfBars ? beat * 2.0 : beat;
        const double start = firstBeat (env, fr, bpm);
        for (int i = 0; i < kNumPads; ++i)
        {
            const double t = start + i * step;
            cues[(size_t) i] = t < length - 0.05 ? t : -1.0;
        }
        return cues;
    }

    // Transients: the strongest onsets, kept apart so the pads don't bunch up, then in time order.
    std::vector<std::pair<float, double>> peaks;
    for (size_t i = 2; i + 2 < env.size(); ++i)
    {
        if (env[i] <= env[i - 1] || env[i] < env[i + 1]) continue;
        // Must stand out from its neighbourhood.
        float local = 0.0f;
        int cnt = 0;
        for (size_t j = (i > 20 ? i - 20 : 0); j < std::min (env.size(), i + 21); ++j) { local += env[j]; ++cnt; }
        local /= (float) juce::jmax (1, cnt);
        if (env[i] > local * 1.4f)
            peaks.push_back ({ env[i] - local, (double) i / fr - 0.010 }); // a hair early so the attack is kept
    }
    std::sort (peaks.begin(), peaks.end(), [] (auto& a, auto& b) { return a.first > b.first; });

    const double minGap = bpm > 0 ? juce::jmax (0.18, 60.0 / bpm) : 0.35;
    std::vector<double> picked;
    for (const auto& pk : peaks)
    {
        if ((int) picked.size() >= kNumPads) break;
        const double t = juce::jmax (0.0, pk.second);
        bool clash = false;
        for (double p : picked) if (std::abs (p - t) < minGap) { clash = true; break; }
        if (! clash) picked.push_back (t);
    }
    std::sort (picked.begin(), picked.end());
    for (size_t i = 0; i < picked.size(); ++i) cues[i] = picked[i];
    return cues;
}

} // namespace crate
