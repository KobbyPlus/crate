#include "Pads.h"
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <cmath>
#include <numeric>

namespace crate
{

// ------------------------------------------------------------------ analysis

namespace
{
// Spectral-flux onset curve and RMS at ~86 frames per second.
void onsetAndEnergy (const juce::AudioBuffer<float>& audio, double rate, ChopAnalysis& a)
{
    constexpr int order = 10, N = 1 << order;
    const int hop = juce::jmax (1, (int) std::lround (rate / 86.0));
    a.frameRate = rate / hop;

    const int n = audio.getNumSamples();
    const int frames = juce::jmax (0, (n - N) / hop + 1);
    a.onset.assign ((size_t) frames, 0.0f);
    a.energy.assign ((size_t) frames, 0.0f);
    if (frames == 0) return;

    juce::dsp::FFT fft (order);
    std::vector<float> win ((size_t) N), buf ((size_t) N * 2), prev ((size_t) N / 2 + 1, 0.0f);
    for (int i = 0; i < N; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * i / (N - 1));
    const int maxBin = juce::jmin (N / 2, (int) (8000.0 / (rate / N)));
    const int chans = audio.getNumChannels();

    for (int f = 0; f < frames; ++f)
    {
        std::fill (buf.begin(), buf.end(), 0.0f);
        double sq = 0.0;
        for (int i = 0; i < N; ++i)
        {
            float v = 0.0f;
            for (int c = 0; c < chans; ++c) v += audio.getSample (c, f * hop + i);
            v /= (float) juce::jmax (1, chans);
            if (i >= (N - hop) / 2 && i < (N + hop) / 2) sq += (double) v * v;
            buf[(size_t) i] = v * win[(size_t) i];
        }
        a.energy[(size_t) f] = (float) std::sqrt (sq / hop);

        fft.performFrequencyOnlyForwardTransform (buf.data(), true);
        float flux = 0.0f;
        for (int k = 1; k <= maxBin; ++k)
        {
            const float lm = std::log1p (100.0f * buf[(size_t) k]);
            flux += juce::jmax (0.0f, lm - prev[(size_t) k]);
            prev[(size_t) k] = lm;
        }
        a.onset[(size_t) f] = f == 0 ? 0.0f : flux;
    }
}

// The phase that lines the beat grid up with the most onsets.
double firstBeatOf (const std::vector<float>& env, double frameRate, double bpm)
{
    const double period = 60.0 * frameRate / bpm;
    double bestPhase = 0.0, best = -1.0;
    for (double ph = 0.0; ph < period; ph += 0.25)
    {
        double s = 0.0;
        for (double t = ph; t < (double) env.size() - 1; t += period)
        {
            const auto i = (size_t) t;
            const double frac = t - (double) i;
            s += env[i] * (1.0 - frac) + env[i + 1] * frac;
        }
        if (s > best) { best = s; bestPhase = ph; }
    }
    return bestPhase / frameRate;
}

float percentile (std::vector<float> v, float p)
{
    if (v.empty()) return 0.0f;
    const auto k = (size_t) juce::jlimit (0.0f, (float) v.size() - 1.0f, p * (float) (v.size() - 1));
    std::nth_element (v.begin(), v.begin() + (long) k, v.end());
    return v[k];
}

float meanOver (const std::vector<float>& v, double from, double to)
{
    const auto a = (size_t) juce::jlimit (0.0, (double) v.size(), from);
    const auto b = (size_t) juce::jlimit (0.0, (double) v.size(), to);
    if (b <= a) return 0.0f;
    double s = 0.0;
    for (size_t i = a; i < b; ++i) s += v[i];
    return (float) (s / (double) (b - a));
}
} // namespace

ChopAnalysis ChopAnalysis::analyse (const juce::AudioBuffer<float>& audio, double rate, double bpm)
{
    ChopAnalysis a;
    if (audio.getNumSamples() < 4096 || rate <= 0) return a;
    a.length = audio.getNumSamples() / rate;
    onsetAndEnergy (audio, rate, a);
    a.bpm = bpm > 0 ? bpm : 0.0;
    if (a.bpm > 0 && ! a.onset.empty())
        a.firstBeat = firstBeatOf (a.onset, a.frameRate, a.bpm);
    return a;
}

double snapToBeat (const ChopAnalysis& a, double t)
{
    if (a.bpm <= 0) return juce::jmax (0.0, t);
    const double beat = 60.0 / a.bpm;
    double s = a.firstBeat + std::round ((t - a.firstBeat) / beat) * beat;
    while (s < 0.0) s += beat;
    return s;
}

// ------------------------------------------------------------------ autoset

namespace
{
struct Candidate
{
    double time;
    float score;
};

// Every beat that's worth starting a sample on, scored the way a producer would look for one:
// a clear hit right on the beat, at a section change or a bar line, and not in a quiet stretch.
std::vector<Candidate> sampleCandidates (const ChopAnalysis& a)
{
    std::vector<Candidate> out;
    if (! a.valid()) return out;

    const double fr = a.frameRate;
    const float onsetRef = juce::jmax (1e-6f, percentile (a.onset, 0.95f));
    const float energyMax = juce::jmax (1e-9f, *std::max_element (a.energy.begin(), a.energy.end()));
    auto loudDb = [&] (double fromSec, double toSec)
    {
        return 20.0f * std::log10 (juce::jmax (1e-9f, meanOver (a.energy, fromSec * fr, toSec * fr)) / energyMax);
    };
    auto peakNear = [&] (double t, int radius, double* where)
    {
        const int c = (int) std::lround (t * fr);
        float best = 0.0f;
        int bi = c;
        for (int i = c - radius; i <= c + radius; ++i)
            if (i > 0 && i < (int) a.onset.size() && a.onset[(size_t) i] > best) { best = a.onset[(size_t) i]; bi = i; }
        if (where != nullptr) *where = bi / fr;
        return best;
    };

    if (a.bpm > 0)
    {
        const double beat = 60.0 / a.bpm, bar = beat * 4.0;

        // Which beat of the bar is the downbeat: the one where the hits land hardest.
        std::array<double, 4> phaseWeight {};
        int k = 0;
        for (double t = a.firstBeat; t < a.length; t += beat, ++k)
            phaseWeight[(size_t) (k % 4)] += peakNear (t, 2, nullptr) * meanOver (a.energy, t * fr, (t + beat) * fr);
        const int downbeat = (int) (std::max_element (phaseWeight.begin(), phaseWeight.end()) - phaseWeight.begin());

        k = 0;
        for (double t = a.firstBeat; t < a.length - beat * 0.5; t += beat, ++k)
        {
            const float db = loudDb (t, t + beat);
            if (db < -30.0f) continue;   // silence, a fade, the tail

            double hitAt = t;
            const float hit = peakNear (t, 3, &hitAt);
            const float on = juce::jmin (1.2f, hit / onsetRef);
            const float around = meanOver (a.onset, (t - bar) * fr, (t + bar) * fr);
            const float clarity = juce::jlimit (0.0f, 1.0f, (hit / juce::jmax (1e-6f, around) - 1.0f) / 3.0f);

            const float before = meanOver (a.energy, (t - 2 * bar) * fr, t * fr);
            const float after = meanOver (a.energy, t * fr, (t + 2 * bar) * fr);
            const float novelty = juce::jlimit (0.0f, 1.0f, std::abs (std::log ((after + 1e-6f) / (before + 1e-6f))) / 1.2f);

            const int beatInBar = ((k - downbeat) % 4 + 4) % 4;
            const float barBonus = beatInBar == 0 ? 1.0f : (beatInBar == 2 ? 0.45f : 0.0f);
            const float loud = 0.55f + 0.45f * juce::jlimit (0.0f, 1.0f, (db + 30.0f) / 30.0f);

            float score = (0.40f * on + 0.20f * clarity + 0.20f * novelty + 0.20f * barBonus) * loud;

            // Start right on the hit if it's within a hair of the beat, a few ms early so the attack is kept.
            double start = t;
            if (hit > onsetRef * 0.35f && std::abs (hitAt - t) < 0.045) start = hitAt - 0.006;
            out.push_back ({ juce::jmax (0.0, start), score });
        }
        return out;
    }

    // No steady tempo: the onsets that stand out from their neighbourhood.
    for (size_t i = 2; i + 2 < a.onset.size(); ++i)
    {
        if (a.onset[i] <= a.onset[i - 1] || a.onset[i] < a.onset[i + 1]) continue;
        const float local = meanOver (a.onset, (double) i - 20.0, (double) i + 21.0);
        if (a.onset[i] < local * 1.4f) continue;
        const double t = (double) i / fr;
        if (loudDb (t, t + 0.4) < -30.0f) continue;
        out.push_back ({ juce::jmax (0.0, t - 0.006), juce::jmin (1.5f, (a.onset[i] - local) / onsetRef) });
    }
    return out;
}

// Picks `want` times: the best ones on the first press, a fresh weighted draw on every press after.
std::vector<double> pick (std::vector<Candidate> cands, int want, const std::vector<double>& keep,
                          double minGap, int press, bool weighted)
{
    std::vector<double> picked;
    if (want <= 0 || cands.empty()) return picked;

    juce::Random rng (0x5EED + press * 7919);
    auto clashes = [&] (double t, double gap)
    {
        for (double p : picked) if (std::abs (p - t) < gap) return true;
        for (double p : keep)   if (std::abs (p - t) < gap) return true;
        return false;
    };

    // Relax the spacing if the beat is too short to fit them all.
    for (double gap : { minGap * 2.0, minGap, minGap * 0.5 })
    {
        std::vector<Candidate> pool;
        for (const auto& c : cands) if (! clashes (c.time, gap)) pool.push_back (c);

        while ((int) picked.size() < want && ! pool.empty())
        {
            size_t idx = 0;
            if (! weighted || press == 0)
            {
                idx = (size_t) (std::max_element (pool.begin(), pool.end(), [] (auto& x, auto& y) { return x.score < y.score; }) - pool.begin());
            }
            else
            {
                double total = 0.0;
                for (const auto& c : pool) total += std::pow (juce::jmax (0.01f, c.score), 3.0f);
                double r = rng.nextDouble() * total;
                for (idx = 0; idx + 1 < pool.size(); ++idx)
                {
                    r -= std::pow (juce::jmax (0.01f, pool[idx].score), 3.0f);
                    if (r <= 0.0) break;
                }
            }
            const double t = pool[idx].time;
            picked.push_back (t);
            pool.erase (std::remove_if (pool.begin(), pool.end(), [&] (const Candidate& c) { return std::abs (c.time - t) < gap; }), pool.end());
        }
        if ((int) picked.size() >= want) break;
    }
    std::sort (picked.begin(), picked.end());
    return picked;
}
} // namespace

PadBank autoset (const ChopAnalysis& a, const PadBank& current, const AutosetRequest& r)
{
    PadBank bank = current;
    std::vector<int> free;
    std::vector<double> keep;
    for (int i = 0; i < kNumPads; ++i)
    {
        if (current[(size_t) i].favourite && ! current[(size_t) i].empty()) keep.push_back (current[(size_t) i].start);
        else free.push_back (i);
    }
    if (free.empty() || ! a.valid()) return bank;

    const double beat = a.bpm > 0 ? 60.0 / a.bpm : 0.5;
    std::vector<PadParams> fills;

    switch (r.mode)
    {
        case AutosetMode::findSamples:
        case AutosetMode::random:
        {
            std::vector<Candidate> cands;
            if (r.mode == AutosetMode::findSamples)
                cands = sampleCandidates (a);
            else
            {
                // Anywhere on the beat grid that isn't silent, all equally likely.
                const float energyMax = juce::jmax (1e-9f, *std::max_element (a.energy.begin(), a.energy.end()));
                for (double t = a.bpm > 0 ? a.firstBeat : 0.0; t < a.length - beat * 0.5; t += a.bpm > 0 ? beat : 0.25)
                    if (20.0f * std::log10 (juce::jmax (1e-9f, meanOver (a.energy, t * a.frameRate, (t + beat) * a.frameRate)) / energyMax) > -30.0f)
                        cands.push_back ({ t, 1.0f });
            }
            const bool random = r.mode == AutosetMode::random;
            const auto times = pick (cands, (int) free.size(), keep, a.bpm > 0 ? beat * 0.99 : 0.3,
                                     random ? r.press + 1 : r.press, true);
            for (double t : times) { PadParams p; p.start = t; fills.push_back (p); }
            break;
        }
        case AutosetMode::slicer:
        {
            const double len = juce::jmax (0.02, r.sliceBeats * beat);
            const double start = juce::jlimit (0.0, juce::jmax (0.0, a.length - len), a.bpm > 0 ? snapToBeat (a, r.playhead) : r.playhead);
            for (int i = 0; i < (int) free.size(); ++i)
            {
                const double s = start + i * len;
                if (s >= a.length - 0.01) break;
                PadParams p;
                p.start = s;
                p.end = juce::jmin (a.length, s + len);
                fills.push_back (p);
            }
            break;
        }
        case AutosetMode::keyShift:
        {
            const auto base = current[(size_t) juce::jlimit (0, kNumPads - 1, r.selectedPad)];
            if (base.empty()) return bank;
            for (int i = 0; i < kNumPads; ++i)
            {
                auto& p = bank[(size_t) i];
                if (p.favourite && ! p.empty()) continue;
                p = base;
                p.favourite = false;
                p.semitones = juce::jlimit (-24, 24, base.semitones + (i - 8));   // pad 9 plays it as it is
            }
            return bank;
        }
    }

    for (size_t i = 0; i < free.size(); ++i)
        bank[(size_t) free[i]] = i < fills.size() ? fills[i] : PadParams();
    return bank;
}

} // namespace crate
