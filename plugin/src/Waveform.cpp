#include "Waveform.h"
#include <cmath>

namespace crate
{

std::shared_ptr<const WaveDetail> WaveDetail::make (const juce::AudioBuffer<float>& audio, double rate, int samplesPerBin)
{
    auto d = std::make_shared<WaveDetail>();
    const int n = audio.getNumSamples(), chans = audio.getNumChannels();
    if (n < 2 || chans < 1 || rate <= 0) return d;

    samplesPerBin = juce::jmax (8, samplesPerBin);
    d->secondsPerBin = samplesPerBin / rate;
    d->lengthSeconds = n / rate;
    d->bins.resize ((size_t) ((n + samplesPerBin - 1) / samplesPerBin));

    // Two one-pole low-passes split the sound into lows (< ~250 Hz), mids and highs (> ~2.5 kHz).
    const float aLow = 1.0f - std::exp (-2.0f * juce::MathConstants<float>::pi * 250.0f / (float) rate);
    const float aMid = 1.0f - std::exp (-2.0f * juce::MathConstants<float>::pi * 2500.0f / (float) rate);
    float lp1 = 0.0f, lp2 = 0.0f;

    const float* l = audio.getReadPointer (0);
    const float* r = audio.getReadPointer (juce::jmin (1, chans - 1));
    for (size_t b = 0; b < d->bins.size(); ++b)
    {
        const int s = (int) b * samplesPerBin, e = juce::jmin (n, s + samplesPerBin);
        float peak = 0.0f, lo = 0.0f, mi = 0.0f, hi = 0.0f;
        for (int i = s; i < e; ++i)
        {
            const float x = 0.5f * (l[i] + r[i]);
            peak = juce::jmax (peak, std::abs (l[i]), std::abs (r[i]));
            lp1 += aLow * (x - lp1);
            lp2 += aMid * (x - lp2);
            lo += std::abs (lp1);
            mi += std::abs (lp2 - lp1);
            hi += std::abs (x - lp2);
        }
        const float k = 1.0f / (float) juce::jmax (1, e - s);
        d->bins[b] = { peak, lo * k, mi * k, hi * k };
    }
    return d;
}

WaveDetail::Bin WaveDetail::range (double from, double to) const
{
    Bin out { 0, 0, 0, 0 };
    if (bins.empty() || secondsPerBin <= 0) return out;
    auto a = (long) std::floor (from / secondsPerBin), b = (long) std::ceil (to / secondsPerBin);
    a = juce::jlimit (0L, (long) bins.size() - 1, a);
    b = juce::jlimit (a + 1, (long) bins.size(), b);
    for (long i = a; i < b; ++i)
    {
        const auto& x = bins[(size_t) i];
        out.peak = juce::jmax (out.peak, x.peak);
        out.low += x.low; out.mid += x.mid; out.high += x.high;
    }
    const float k = 1.0f / (float) (b - a);
    out.low *= k; out.mid *= k; out.high *= k;
    return out;
}

} // namespace crate
