#include "Analyzer.h"
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>

namespace crate
{

namespace
{
constexpr double kPi = 3.14159265358979323846;

// Mixes to mono and resamples with a simple anti-alias filter in front.
std::vector<float> toMono (const juce::AudioBuffer<float>& audio)
{
    const int n = audio.getNumSamples();
    const int chans = juce::jmax (1, audio.getNumChannels());
    std::vector<float> mono ((size_t) n, 0.0f);

    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
    {
        const float* src = audio.getReadPointer (ch);
        for (int i = 0; i < n; ++i)
            mono[(size_t) i] += src[i] / (float) chans;
    }
    return mono;
}

std::vector<float> resample (std::vector<float> in, double srIn, double srOut)
{
    if (std::abs (srIn - srOut) < 0.5 || in.empty())
        return in;

    if (srOut < srIn)
    {
        // Two passes of a 2nd-order low-pass at 45% of the new rate.
        for (int pass = 0; pass < 2; ++pass)
        {
            juce::IIRFilter lp;
            lp.setCoefficients (juce::IIRCoefficients::makeLowPass (srIn, srOut * 0.45));
            lp.processSamples (in.data(), (int) in.size());
        }
    }

    const double ratio = srIn / srOut;
    const int outN = (int) std::floor ((double) in.size() / ratio) - 4;
    if (outN <= 0)
        return {};

    std::vector<float> out ((size_t) outN);
    juce::LagrangeInterpolator interp;
    interp.process (ratio, in.data(), out.data(), outN);
    return out;
}

std::vector<float> hann (int n)
{
    std::vector<float> w ((size_t) n);
    for (int i = 0; i < n; ++i)
        w[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * kPi * i / (n - 1)));
    return w;
}

float sampleAt (const std::vector<float>& v, double x)
{
    if (x <= 0.0) return v.empty() ? 0.0f : v.front();
    const auto i = (size_t) x;
    if (i + 1 >= v.size()) return v.empty() ? 0.0f : v.back();
    const float f = (float) (x - (double) i);
    return v[i] + (v[i + 1] - v[i]) * f;
}

// Log-normal tempo prior centred near 120 BPM. Producers label most beats in the 70-180 range.
double tempoPrior (double bpm)
{
    const double d = std::log2 (bpm / 118.0) / 0.8;
    return std::exp (-0.5 * d * d);
}

// Key profiles tuned for modern pop, hip-hop and R&B: the minor one is built around the natural
// (Aeolian) minor that trap and drill loops live in, so a flat-seven chord doesn't count against it.
constexpr std::array<double, 12> kMajorProfile { 1.00, 0.12, 0.50, 0.15, 0.75, 0.55, 0.15, 0.85, 0.15, 0.50, 0.25, 0.40 };
constexpr std::array<double, 12> kMinorProfile { 1.00, 0.15, 0.45, 0.75, 0.10, 0.55, 0.15, 0.85, 0.55, 0.15, 0.55, 0.20 };

double pearson (const std::array<double, 12>& a, const std::array<double, 12>& b)
{
    double ma = 0, mb = 0;
    for (int i = 0; i < 12; ++i) { ma += a[(size_t) i]; mb += b[(size_t) i]; }
    ma /= 12.0; mb /= 12.0;
    double num = 0, da = 0, db = 0;
    for (int i = 0; i < 12; ++i)
    {
        const double x = a[(size_t) i] - ma, y = b[(size_t) i] - mb;
        num += x * y; da += x * x; db += y * y;
    }
    return (da > 0 && db > 0) ? num / std::sqrt (da * db) : 0.0;
}
} // namespace

// ---------------------------------------------------------------- tempo

double Analyzer::estimateTempo (const std::vector<float>& x, double& confidence, double& rawBpm)
{
    confidence = 0.0;
    rawBpm = 0.0;

    constexpr double sr = 22050.0;
    constexpr int order = 10, N = 1 << order, hop = 256;
    constexpr double fr = sr / hop; // onset frames per second (~86)

    if ((int) x.size() < N * 8)
        return 0.0;

    // 1. Onset strength: log-compressed spectral flux, for the full band and for the low end alone.
    //    The low band (kicks, 808s, snare bodies) carries the groove; hi-hat rolls and triplets
    //    in the full band would otherwise pull the tempo sideways.
    juce::dsp::FFT fft (order);
    const auto win = hann (N);
    std::vector<float> buf ((size_t) N * 2), prev ((size_t) N / 2 + 1, 0.0f);
    const int numFrames = ((int) x.size() - N) / hop + 1;
    const int maxBin = juce::jmin (N / 2, (int) (8000.0 / (sr / N)));
    const int lowBin = (int) (250.0 / (sr / N));
    std::vector<float> env ((size_t) numFrames, 0.0f), low ((size_t) numFrames, 0.0f);

    for (int f = 0; f < numFrames; ++f)
    {
        std::fill (buf.begin(), buf.end(), 0.0f);
        const float* src = x.data() + (size_t) f * hop;
        for (int i = 0; i < N; ++i)
            buf[(size_t) i] = src[i] * win[(size_t) i];

        fft.performFrequencyOnlyForwardTransform (buf.data(), true);

        float flux = 0.0f, lowFlux = 0.0f;
        for (int k = 1; k <= maxBin; ++k)
        {
            const float lm = std::log1p (100.0f * buf[(size_t) k]);
            const float rise = juce::jmax (0.0f, lm - prev[(size_t) k]);
            flux += rise;
            if (k <= lowBin) lowFlux += rise;
            prev[(size_t) k] = lm;
        }
        env[(size_t) f] = f == 0 ? 0.0f : flux;
        low[(size_t) f] = f == 0 ? 0.0f : lowFlux;
    }

    // 2. Remove the slow trend (about half a second), keep only the rises, normalise,
    //    and soften the peaks a little so periods that fall between frames still line up.
    auto condition = [numFrames] (std::vector<float>& e)
    {
        const int half = 21;
        std::vector<double> cs ((size_t) numFrames + 1, 0.0);
        for (int i = 0; i < numFrames; ++i)
            cs[(size_t) i + 1] = cs[(size_t) i] + e[(size_t) i];

        std::vector<float> out ((size_t) numFrames);
        for (int i = 0; i < numFrames; ++i)
        {
            const int a = juce::jmax (0, i - half), b = juce::jmin (numFrames, i + half + 1);
            const double mean = (cs[(size_t) b] - cs[(size_t) a]) / (b - a);
            out[(size_t) i] = (float) juce::jmax (0.0, e[(size_t) i] - mean);
        }
        e.swap (out);

        double sd = 0.0;
        for (auto v : e) sd += (double) v * v;
        sd = std::sqrt (sd / numFrames);
        if (sd <= 1e-9)
            return false;
        for (auto& v : e) v = (float) (v / sd);

        for (int pass = 0; pass < 2; ++pass)
        {
            auto at = [&] (int j) { return e[(size_t) juce::jlimit (0, numFrames - 1, j)]; };
            for (int i = 0; i < numFrames; ++i)
                out[(size_t) i] = (at (i - 2) + 4.0f * at (i - 1) + 6.0f * at (i) + 4.0f * at (i + 1) + at (i + 2)) / 16.0f;
            e.swap (out);
        }
        return true;
    };

    if (! condition (env))
        return 0.0;
    const bool haveLow = condition (low);

    // 3. Autocorrelation of each onset curve.
    const int maxLag = (int) std::ceil (fr * 60.0 / 30.0 * 2.2) + 2; // room for 4x the slowest period
    auto autocorr = [&] (const std::vector<float>& e)
    {
        std::vector<double> r ((size_t) maxLag + 1, 0.0);
        for (int lag = 1; lag <= maxLag && lag < numFrames; ++lag)
        {
            double s = 0.0;
            for (int i = 0; i + lag < numFrames; ++i)
                s += (double) e[(size_t) i] * e[(size_t) (i + lag)];
            r[(size_t) lag] = s / (numFrames - lag);
        }
        return r;
    };
    const auto acf = autocorr (env);
    const auto acfLow = haveLow ? autocorr (low) : std::vector<double> ((size_t) maxLag + 1, 0.0);

    auto at = [maxLag] (const std::vector<double>& r, double lag)
    {
        if (lag < 1.0 || lag >= (double) maxLag - 1.0) return 0.0;
        const auto i = (size_t) lag;
        const double f = lag - (double) i;
        return r[i] + (r[i + 1] - r[i]) * f;
    };

    // Score a tempo: its beat period, the bar-level periods it implies, its subdivision
    // (straight or triplet), and how well the kick/snare pattern repeats every bar.
    auto periodicity = [&] (double bpm)
    {
        const double L = 60.0 * fr / bpm;
        const double full = at (acf, L) + 0.5 * at (acf, 2.0 * L) + 0.5 * at (acf, 4.0 * L)
                          + 0.25 * juce::jmax (at (acf, L / 2.0), at (acf, L / 3.0));
        const double groove = at (acfLow, L) + 0.5 * at (acfLow, 2.0 * L) + at (acfLow, 4.0 * L);
        return full + 0.5 * groove;
    };

    // 4. Coarse scan, weighted by the tempo prior to settle half/double-time.
    double bestBpm = 0.0, bestScore = -1.0, sum = 0.0;
    int count = 0;
    for (double b = 55.0; b <= 210.0; b += 0.25)
    {
        const double s = juce::jmax (0.0, periodicity (b)) * tempoPrior (b);
        sum += s; ++count;
        if (s > bestScore) { bestScore = s; bestBpm = b; }
    }
    if (bestBpm <= 0.0 || bestScore <= 0.0)
        return 0.0;

    // Sharpen the coarse pick with a local search (no prior) so the refinement starts near the true peak.
    {
        double localBest = bestBpm, localScore = -1.0;
        for (double b = bestBpm - 1.0; b <= bestBpm + 1.0; b += 0.02)
        {
            const double s = periodicity (b);
            if (s > localScore) { localScore = s; localBest = b; }
        }
        bestBpm = localBest;
    }

    const double meanScore = sum / juce::jmax (1, count);
    confidence = juce::jlimit (0.0, 1.0, (bestScore / juce::jmax (1e-9, meanScore) - 1.0) / 4.0);

    // 5. Fine tempo: comb the whole track at many phases and keep the tightest grid.
    const auto& smooth = env;

    double fineBpm = bestBpm, fineScore = -1.0;
    const double lo = bestBpm * 0.988, hi = bestBpm * 1.012;
    for (double b = lo; b <= hi; b += 0.01)
    {
        const double P = 60.0 * fr / b;
        const int beats = (int) ((numFrames - 2) / P);
        if (beats < 8) break;

        double best = 0.0;
        for (double ph = 0.0; ph < P; ph += 0.5)
        {
            double s = 0.0;
            for (int i = 0; i < beats; ++i)
            {
                const double t = ph + i * P;
                s += sampleAt (smooth, t) + 0.5 * sampleAt (smooth, t + 0.5 * P);
            }
            best = juce::jmax (best, s / beats);
        }
        if (best > fineScore) { fineScore = best; fineBpm = b; }
    }

    rawBpm = fineBpm;

    // Beats made in a DAW sit on whole-number tempos. Snap when we're close.
    const double nearest = std::round (fineBpm);
    if (std::abs (fineBpm - nearest) <= 0.2)
        return nearest;

    const double half = std::round (fineBpm * 2.0) / 2.0;
    if (std::abs (fineBpm - half) <= 0.08)
        return half;

    return std::round (fineBpm * 10.0) / 10.0;
}

// ---------------------------------------------------------------- key

int Analyzer::estimateKey (const std::vector<float>& x, double& confidence, double& tuningCents, int& altKey)
{
    confidence = 0.0;
    tuningCents = 0.0;
    altKey = -1;

    constexpr double sr = 11025.0;
    constexpr int order = 13, N = 1 << order, hop = 2048;

    if ((int) x.size() < N * 4)
        return -1;

    struct Peak { int frame; float midi; float mag; };
    std::vector<Peak> peaks;
    std::vector<float> frameEnergy;

    juce::dsp::FFT fft (order);
    const auto win = hann (N);
    std::vector<float> buf ((size_t) N * 2);
    const int numFrames = ((int) x.size() - N) / hop + 1;
    const int kMin = (int) std::floor (27.5 / (sr / N));
    const int kMax = juce::jmin (N / 2 - 2, (int) std::ceil (3520.0 / (sr / N)));

    for (int f = 0; f < numFrames; ++f)
    {
        std::fill (buf.begin(), buf.end(), 0.0f);
        const float* src = x.data() + (size_t) f * hop;
        for (int i = 0; i < N; ++i)
            buf[(size_t) i] = src[i] * win[(size_t) i];

        fft.performFrequencyOnlyForwardTransform (buf.data(), true);

        float frameMax = 0.0f;
        double energy = 0.0;
        for (int k = kMin; k <= kMax; ++k)
        {
            frameMax = juce::jmax (frameMax, buf[(size_t) k]);
            energy += (double) buf[(size_t) k] * buf[(size_t) k];
        }
        frameEnergy.push_back ((float) energy);
        if (frameMax <= 0.0f)
            continue;

        const float floorMag = frameMax * 0.03f;
        for (int k = juce::jmax (2, kMin); k <= kMax; ++k)
        {
            const float m = buf[(size_t) k];
            if (m < floorMag || m <= buf[(size_t) k - 1] || m < buf[(size_t) k + 1])
                continue;

            const double a = std::log (buf[(size_t) k - 1] + 1e-9), b = std::log (m + 1e-9), c = std::log (buf[(size_t) k + 1] + 1e-9);
            const double denom = a - 2.0 * b + c;
            const double p = std::abs (denom) > 1e-12 ? juce::jlimit (-0.5, 0.5, 0.5 * (a - c) / denom) : 0.0;
            const double freq = (k + p) * sr / N;
            if (freq < 27.5 || freq > 3520.0)
                continue;

            peaks.push_back ({ f, (float) (69.0 + 12.0 * std::log2 (freq / 440.0)), m });
        }
    }

    if (peaks.empty())
        return -1;

    // Tuning: circular mean of how far peaks sit from the equal-tempered grid.
    {
        double sx = 0.0, sy = 0.0;
        for (const auto& pk : peaks)
        {
            const double dev = pk.midi - std::round (pk.midi);
            sx += pk.mag * std::cos (2.0 * kPi * dev);
            sy += pk.mag * std::sin (2.0 * kPi * dev);
        }
        tuningCents = 100.0 * std::atan2 (sy, sx) / (2.0 * kPi);
    }
    const double tune = tuningCents / 100.0;

    // Per-frame chroma, bass (below E3) and the rest kept apart.
    const float maxEnergy = *std::max_element (frameEnergy.begin(), frameEnergy.end());
    std::array<double, 12> treble {}, bass {};
    std::array<float, 12> ft {}, fb {};
    int current = -1;

    auto flush = [&]
    {
        if (current < 0) return;
        if (frameEnergy[(size_t) current] > maxEnergy * 1e-4f)
        {
            const float st = std::accumulate (ft.begin(), ft.end(), 0.0f);
            const float sb = std::accumulate (fb.begin(), fb.end(), 0.0f);
            for (int i = 0; i < 12; ++i)
            {
                if (st > 0) treble[(size_t) i] += ft[(size_t) i] / st;
                if (sb > 0) bass[(size_t) i] += fb[(size_t) i] / sb;
            }
        }
        ft.fill (0.0f);
        fb.fill (0.0f);
    };

    for (const auto& pk : peaks)
    {
        if (pk.frame != current) { flush(); current = pk.frame; }
        const double m = pk.midi - tune;
        const int pc = ((int) std::lround (m) % 12 + 12) % 12;
        if (m < 52.0) fb[(size_t) pc] += pk.mag;
        else          ft[(size_t) pc] += pk.mag;
    }
    flush();

    const double st = std::accumulate (treble.begin(), treble.end(), 0.0);
    const double sb = std::accumulate (bass.begin(), bass.end(), 0.0);
    std::array<double, 12> chroma {};
    for (int i = 0; i < 12; ++i)
        chroma[(size_t) i] = (st > 0 ? treble[(size_t) i] / st : 0.0) + 0.6 * (sb > 0 ? bass[(size_t) i] / sb : 0.0);

    double best = -2.0, second = -2.0;
    int bestKey = -1;
    for (int k = 0; k < 24; ++k)
    {
        const int tonic = k % 12;
        const auto& prof = k < 12 ? kMajorProfile : kMinorProfile;
        std::array<double, 12> rot {};
        for (int pc = 0; pc < 12; ++pc)
            rot[(size_t) pc] = prof[(size_t) ((pc - tonic + 12) % 12)];

        const double r = pearson (chroma, rot);
        if (r > best) { second = best; altKey = bestKey; best = r; bestKey = k; }
        else if (r > second) { second = r; altKey = k; }
    }

    confidence = juce::jlimit (0.0, 1.0, (best - second) / 0.15 * 0.5 + juce::jmax (0.0, best - 0.5));
    return bestKey;
}

// ---------------------------------------------------------------- top level

Analysis Analyzer::analyze (const juce::AudioBuffer<float>& audio, double sampleRate, Progress progress, ShouldStop shouldStop)
{
    Analysis a;
    if (audio.getNumSamples() == 0 || sampleRate <= 0)
        return a;

    a.durationSec = audio.getNumSamples() / sampleRate;
    auto report = [&] (float p) { if (progress) progress (p); };
    auto stop = [&] { return shouldStop && shouldStop(); };

    report (0.05f);
    auto mono = toMono (audio);
    auto m22 = resample (std::move (mono), sampleRate, 22050.0);
    if (stop()) return a;

    report (0.25f);
    a.bpm = estimateTempo (m22, a.bpmConfidence, a.rawBpm);
    if (stop()) return a;

    report (0.6f);
    auto m11 = resample (m22, 22050.0, 11025.0);
    a.key = estimateKey (m11, a.keyConfidence, a.tuningCents, a.altKey);

    report (1.0f);
    return a;
}

// ---------------------------------------------------------------- display

namespace
{
const char* const kMajorNames[] = { "C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
const char* const kMinorNames[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "G#", "A", "Bb", "B" };
}

juce::String Analyzer::keyName (int key)
{
    if (key < 0 || key > 23) return "?";
    return key < 12 ? juce::String (kMajorNames[key]) + " major"
                    : juce::String (kMinorNames[key - 12]) + " minor";
}

juce::String Analyzer::keyShort (int key)
{
    if (key < 0 || key > 23) return "?";
    return key < 12 ? juce::String (kMajorNames[key]) : juce::String (kMinorNames[key - 12]) + "m";
}

juce::String Analyzer::camelot (int key)
{
    if (key < 0 || key > 23) return "?";
    const bool minor = key >= 12;
    const int majorTonic = minor ? (key - 12 + 3) % 12 : key;
    const int number = ((majorTonic * 7) % 12 + 7) % 12 + 1;
    return juce::String (number) + (minor ? "A" : "B");
}

juce::String Analyzer::relativeKey (int key)
{
    if (key < 0 || key > 23) return {};
    return key < 12 ? keyName (12 + (key + 9) % 12) : keyName ((key - 12 + 3) % 12);
}

juce::String Analyzer::formatBpm (double bpm)
{
    if (bpm <= 0) return "?";
    if (std::abs (bpm - std::round (bpm)) < 0.01) return juce::String ((int) std::lround (bpm));
    return juce::String (bpm, 1);
}

std::vector<float> computePeaks (const juce::AudioBuffer<float>& audio, int numBuckets)
{
    std::vector<float> peaks ((size_t) juce::jmax (1, numBuckets), 0.0f);
    const int n = audio.getNumSamples();
    if (n == 0) return peaks;

    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
    {
        const float* d = audio.getReadPointer (ch);
        for (int b = 0; b < numBuckets; ++b)
        {
            const int s = (int) ((int64_t) b * n / numBuckets);
            const int e = juce::jmax (s + 1, (int) ((int64_t) (b + 1) * n / numBuckets));
            float m = 0.0f;
            for (int i = s; i < e && i < n; ++i)
                m = juce::jmax (m, std::abs (d[i]));
            peaks[(size_t) b] = juce::jmax (peaks[(size_t) b], m);
        }
    }

    const float top = *std::max_element (peaks.begin(), peaks.end());
    if (top > 0.0f)
        for (auto& p : peaks) p /= top;
    return peaks;
}

} // namespace crate
