#include "Flip.h"
#include <signalsmith-stretch/signalsmith-stretch.h>

namespace crate
{

using Stretch = signalsmith::stretch::SignalsmithStretch<float, void>;

int shiftedKey (int key, double semitones, int* residualCents)
{
    const long nearest = std::lround (semitones);
    if (residualCents != nullptr)
        *residualCents = (int) std::lround ((semitones - (double) nearest) * 100.0);
    if (key < 0) return -1;
    const int mode = key >= 12 ? 12 : 0;
    return mode + (int) (((key % 12) + nearest) % 12 + 12) % 12;
}

namespace
{
// Copies the source (reversed if asked) with some silent padding, so interpolators can read ahead safely.
juce::AudioBuffer<float> prepareInput (const juce::AudioBuffer<float>& src, bool reverse, int pad)
{
    const int n = src.getNumSamples(), chans = src.getNumChannels();
    juce::AudioBuffer<float> buf (chans, n + pad);
    buf.clear();
    for (int c = 0; c < chans; ++c)
    {
        const float* s = src.getReadPointer (c);
        float* d = buf.getWritePointer (c);
        if (reverse)
            for (int i = 0; i < n; ++i) d[i] = s[n - 1 - i];
        else
            std::copy (s, s + n, d);
    }
    return buf;
}

void keepUnderFullScale (juce::AudioBuffer<float>& b)
{
    const float peak = b.getMagnitude (0, b.getNumSamples());
    if (peak > 0.989f)
        b.applyGain (0.989f / peak);
}
} // namespace

// ------------------------------------------------------------------ offline

bool renderFlip (const juce::AudioBuffer<float>& source, double sampleRate,
                 const FlipSettings& s, double sourceBpm,
                 juce::AudioBuffer<float>& out,
                 std::function<bool()> shouldStop, std::function<void (float)> progress)
{
    auto stop = [&] { return shouldStop && shouldStop(); };
    const int n = source.getNumSamples(), chans = source.getNumChannels();
    if (n < 2 || chans < 1) return false;

    const double ratio = s.tempoRatio (sourceBpm);
    const double pitch = s.pitchFactor (sourceBpm);
    const int outLen = juce::jmax (1, (int) std::llround (n / ratio));
    auto input = prepareInput (source, s.reverse, 512);
    out.setSize (chans, outLen, false, false, true);
    out.clear();

    // Plain resampling: no change at all, or "key lock off" where pitch follows speed (like a record).
    if (s.isPureResample (sourceBpm) || n < 16384)
    {
        if (std::abs (ratio - 1.0) < 1e-9 && std::abs (pitch - 1.0) < 1e-9)
        {
            for (int c = 0; c < chans; ++c)
                out.copyFrom (c, 0, input, c, 0, juce::jmin (n, outLen));
        }
        else
        {
            for (int c = 0; c < chans; ++c)
            {
                juce::WindowedSincInterpolator interp;
                interp.process (ratio, input.getReadPointer (c), out.getWritePointer (c), outLen);
                if (stop()) return false;
            }
        }
        if (progress) progress (1.0f);
        keepUnderFullScale (out);
        return true;
    }

    // Independent key and tempo: Signalsmith Stretch (MIT licensed phase vocoder).
    Stretch st;
    st.presetDefault (chans, (float) sampleRate);
    st.setTransposeFactor ((float) pitch);

    const float rate = (float) n / (float) outLen;
    const int seekLength = st.outputSeekLength (rate);

    std::vector<const float*> in ((size_t) chans);
    std::vector<float*> o ((size_t) chans);
    for (int c = 0; c < chans; ++c) in[(size_t) c] = input.getReadPointer (c);

    st.outputSeek (in.data(), seekLength);

    const int outputIndex = outLen - (int) (seekLength / rate);
    const juce::int64 inTotal = n - seekLength;
    int done = 0;
    juce::int64 inDone = 0;

    while (done < outputIndex)
    {
        if (stop()) return false;

        const int chunk = juce::jmin (8192, outputIndex - done);
        const auto inEnd = (juce::int64) std::llround ((double) (done + chunk) * (double) inTotal / (double) outputIndex);
        const int inCount = (int) (inEnd - inDone);

        for (int c = 0; c < chans; ++c)
        {
            in[(size_t) c] = input.getReadPointer (c) + seekLength + inDone;
            o[(size_t) c] = out.getWritePointer (c) + done;
        }
        st.process (in.data(), inCount, o.data(), chunk);

        done += chunk;
        inDone = inEnd;
        if (progress) progress ((float) done / (float) juce::jmax (1, outputIndex));
    }

    for (int c = 0; c < chans; ++c)
        o[(size_t) c] = out.getWritePointer (c) + outputIndex;
    st.flush (o.data(), outLen - outputIndex, rate);

    keepUnderFullScale (out);
    if (progress) progress (1.0f);
    return true;
}

// ------------------------------------------------------------------ real time

FlipPlayer::FlipPlayer() = default;
FlipPlayer::~FlipPlayer() = default;

void FlipPlayer::prepare (double rate, int maxBlockSize)
{
    hostRate = rate > 0 ? rate : 44100.0;
    stretch = std::make_unique<Stretch>();
    stretch->presetDefault (2, (float) hostRate);

    const size_t scratchSize = (size_t) juce::jmax (1 << 17, maxBlockSize * 20);
    scratchL.assign (scratchSize, 0.0f);
    scratchR.assign (scratchSize, 0.0f);
    outL.assign ((size_t) juce::jmax (1, maxBlockSize), 0.0f);
    outR.assign ((size_t) juce::jmax (1, maxBlockSize), 0.0f);

    // Run one seek now so the stretcher sizes its internal buffers here, not on the audio thread.
    const float* ptrs[2] = { scratchL.data(), scratchR.data() };
    stretch->outputSeek (ptrs, stretch->outputSeekLength (1.0f));
    needsSeek = true;
}

void FlipPlayer::fill (const juce::AudioBuffer<float>& src, bool reverse, juce::int64 start, int count)
{
    const auto len = (juce::int64) src.getNumSamples();
    const float* l = src.getReadPointer (0);
    const float* r = src.getReadPointer (juce::jmin (1, src.getNumChannels() - 1));
    count = juce::jmin (count, (int) scratchL.size());

    for (int i = 0; i < count; ++i)
    {
        const auto j = start + i;
        if (j < 0 || j >= len)
        {
            scratchL[(size_t) i] = scratchR[(size_t) i] = 0.0f;
            continue;
        }
        const auto idx = reverse ? len - 1 - j : j;
        scratchL[(size_t) i] = l[idx];
        scratchR[(size_t) i] = r[idx];
    }
}

bool FlipPlayer::render (const juce::AudioBuffer<float>& src, double sourceRate,
                         const FlipSettings& s, double sourceBpm,
                         juce::AudioBuffer<float>& out, int numSamples, double& position)
{
    const int len = src.getNumSamples();
    const int outChans = out.getNumChannels();
    if (stretch == nullptr || len < 2 || outChans == 0)
        return false;

    const double ratio = s.tempoRatio (sourceBpm);
    const double step = ratio * sourceRate / hostRate; // source samples per output sample

    if (s.reverse != lastReverse)
    {
        lastReverse = s.reverse;
        needsSeek = true;
    }

    if (position >= len - 1)
        return false;

    // Pure resample (no change, or key lock off): cheap and exact.
    if (s.isPureResample (sourceBpm) || numSamples > (int) outL.size())
    {
        needsSeek = true;
        const float* l = src.getReadPointer (0);
        const float* r = src.getReadPointer (juce::jmin (1, src.getNumChannels() - 1));
        for (int i = 0; i < numSamples; ++i)
        {
            if (position >= len - 1)
            {
                for (int c = 0; c < outChans; ++c) out.clear (c, i, numSamples - i);
                return false;
            }
            const int idx = (int) position;
            const float frac = (float) (position - idx);
            const int a = s.reverse ? len - 1 - idx : idx;
            const int b = s.reverse ? juce::jmax (0, a - 1) : juce::jmin (len - 1, a + 1);
            const float vl = l[a] + (l[b] - l[a]) * frac;
            const float vr = r[a] + (r[b] - r[a]) * frac;
            out.setSample (0, i, outChans > 1 ? vl : 0.5f * (vl + vr));
            if (outChans > 1) out.setSample (1, i, vr);
            position += step;
        }
        return true;
    }

    const float* inPtrs[2] = { scratchL.data(), scratchR.data() };
    float* outPtrs[2] = { outL.data(), outR.data() };

    if (needsSeek)
    {
        const int seekLen = juce::jmin ((int) scratchL.size(), stretch->outputSeekLength ((float) step));
        fill (src, s.reverse, (juce::int64) position, seekLen);
        stretch->outputSeek (inPtrs, seekLen);
        feedPos = position + seekLen;
        feedFrac = 0.0;
        needsSeek = false;
    }

    // Feeding source-rate samples and playing them at the host rate shifts pitch by
    // sourceRate/hostRate, so fold that correction into the transpose.
    stretch->setTransposeFactor ((float) (s.pitchFactor (sourceBpm) * sourceRate / hostRate));

    const double want = numSamples * step + feedFrac;
    const int inCount = juce::jmin ((int) scratchL.size(), (int) want);
    feedFrac = want - inCount;

    fill (src, s.reverse, (juce::int64) feedPos, inCount);
    stretch->process (inPtrs, inCount, outPtrs, numSamples);
    feedPos += inCount;
    position += numSamples * step;

    if (outChans > 1)
    {
        out.copyFrom (0, 0, outL.data(), numSamples);
        out.copyFrom (1, 0, outR.data(), numSamples);
    }
    else
    {
        for (int i = 0; i < numSamples; ++i)
            out.setSample (0, i, 0.5f * (outL[(size_t) i] + outR[(size_t) i]));
    }
    return position < len - 1;
}

} // namespace crate
