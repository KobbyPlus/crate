// crate-stems: splits a beat into drums, bass, other (melody), vocals, guitar and piano
// with Meta's Demucs v4 (6-source) model, run through demucs.cpp (MIT, Sevag H).
//
//   crate-stems <model.bin> <in.wav> <out dir> [threads]
//
// Prints "PROGRESS 0.42" lines while it works and "DONE" at the end, so the plugin can
// show a progress bar. It runs as its own process so a long separation never weighs on the DAW,
// and the memory is handed back the moment it finishes.

#include <juce_audio_formats/juce_audio_formats.h>
#include <model.hpp>
#include <atomic>
#include <cstdio>
#include <iostream>
#include <mutex>
#include <thread>
#include <vector>

namespace
{
const char* const kStemNames[] = { "drums", "bass", "other", "vocals", "guitar", "piano" };
constexpr int kRate = demucscpp::SUPPORTED_SAMPLE_RATE; // 44100
constexpr int kOverlap = (int) (kRate * 0.75f);         // overlap between per-thread chunks, as in demucs.cpp's threaded driver

std::mutex printLock;

void report (float p)
{
    const std::lock_guard<std::mutex> l (printLock);
    std::printf ("PROGRESS %.3f\n", p);
    std::fflush (stdout);
}

// Reads any WAV, mixes/duplicates to stereo, resamples to 44.1 kHz.
bool loadStereo44k (const juce::File& file, Eigen::MatrixXf& out)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (file));
    if (r == nullptr || r->lengthInSamples <= 0) return false;

    const int n = (int) r->lengthInSamples;
    juce::AudioBuffer<float> buf ((int) juce::jmax (1u, r->numChannels), n + 512);
    buf.clear();
    r->read (&buf, 0, n, 0, true, true);

    const double ratio = r->sampleRate / kRate;
    const int outN = juce::jmax (1, (int) std::llround (n / ratio));
    out.resize (2, outN);

    for (int ch = 0; ch < 2; ++ch)
    {
        const float* src = buf.getReadPointer (juce::jmin (ch, buf.getNumChannels() - 1));
        std::vector<float> tmp ((size_t) outN);
        if (std::abs (ratio - 1.0) < 1e-9)
            std::copy (src, src + outN, tmp.begin());
        else
        {
            juce::WindowedSincInterpolator interp;
            interp.process (ratio, src, tmp.data(), outN);
        }
        for (int i = 0; i < outN; ++i) out (ch, i) = tmp[(size_t) i];
    }
    return true;
}

// Splits the song across threads (each chunk padded with overlap), runs Demucs on each,
// then crossfades the chunks back together. Same approach as demucs.cpp's threaded driver.
Eigen::Tensor3dXf separate (const demucscpp::demucs_model& model, const Eigen::MatrixXf& audio, int threads)
{
    const int total = (int) audio.cols();
    threads = juce::jlimit (1, 16, juce::jmin (threads, total / (kRate * 10) + 1)); // at least ~10 s per thread
    const int segLen = (int) std::ceil ((double) total / threads);
    const int sources = model.is_4sources ? 4 : 6;

    std::vector<Eigen::MatrixXf> segments;
    for (int i = 0; i < threads; ++i)
    {
        const int start = i * segLen, end = std::min (total, start + segLen);
        Eigen::MatrixXf seg = Eigen::MatrixXf::Zero (2, end - start + 2 * kOverlap);
        for (int j = 0; j < seg.cols(); ++j)
        {
            const int src = start - kOverlap + j;
            if (src >= 0 && src < total) seg.col (j) = audio.col (src);
        }
        segments.push_back (std::move (seg));
    }

    std::vector<float> progress ((size_t) threads, 0.0f);
    std::vector<Eigen::Tensor3dXf> outs ((size_t) threads);
    std::vector<std::thread> pool;
    std::atomic<int> lastReported { -1 };

    for (int i = 0; i < threads; ++i)
    {
        pool.emplace_back ([&, i]
        {
            demucscpp::ProgressCallback cb = [&, i] (float p, const std::string&)
            {
                progress[(size_t) i] = p;
                float sum = 0;
                for (auto v : progress) sum += v;
                const int pct = (int) (sum / threads * 1000.0f);
                if (pct > lastReported.exchange (pct))
                    report (0.05f + 0.9f * pct / 1000.0f);
            };
            outs[(size_t) i] = demucscpp::demucs_inference (model, segments[(size_t) i], cb);
        });
    }
    for (auto& t : pool) t.join();

    Eigen::Tensor3dXf result (sources, 2, total);
    result.setZero();
    std::vector<float> weightSum ((size_t) total, 0.0f);

    for (int i = 0; i < threads; ++i)
    {
        const int start = i * segLen;
        const auto& o = outs[(size_t) i];
        const int len = (int) o.dimension (2);
        for (int j = 0; j < len; ++j)
        {
            const int g = start - kOverlap + j;
            if (g < 0 || g >= total) continue;
            // Triangular weights inside the overlaps so neighbouring chunks crossfade.
            float w = 1.0f;
            if (j < 2 * kOverlap) w = (float) (j + 1) / (float) (2 * kOverlap);
            else if (j >= len - 2 * kOverlap) w = (float) (len - j) / (float) (2 * kOverlap);
            if (i == 0 && j < 2 * kOverlap && g < kOverlap) w = 1.0f;                    // song start: nothing to fade with
            if (i == threads - 1 && j >= len - 2 * kOverlap && g >= total - kOverlap) w = 1.0f; // song end

            weightSum[(size_t) g] += w;
            for (int s = 0; s < sources; ++s)
                for (int ch = 0; ch < 2; ++ch)
                    result (s, ch, g) += o (s, ch, j) * w;
        }
    }

    for (int g = 0; g < total; ++g)
        if (weightSum[(size_t) g] > 0)
            for (int s = 0; s < sources; ++s)
                for (int ch = 0; ch < 2; ++ch)
                    result (s, ch, g) /= weightSum[(size_t) g];

    return result;
}

bool writeStem (const juce::File& file, const Eigen::Tensor3dXf& stems, int s)
{
    const int n = (int) stems.dimension (2);
    juce::AudioBuffer<float> buf (2, n);
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < n; ++i)
            buf.setSample (ch, i, stems (s, ch, i));

    file.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
    auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (kRate)
                                              .withNumChannels (2).withBitsPerSample (24));
    return w != nullptr && w->writeFromAudioSampleBuffer (buf, 0, n);
}
} // namespace

int main (int argc, char* argv[])
{
    if (argc < 4)
    {
        std::cerr << "usage: crate-stems <model.bin> <in.wav> <out dir> [threads]\n";
        return 1;
    }

    const auto cwd = juce::File::getCurrentWorkingDirectory();
    const auto modelFile = cwd.getChildFile (juce::String::fromUTF8 (argv[1]));
    const auto inFile = cwd.getChildFile (juce::String::fromUTF8 (argv[2]));
    const auto outDir = cwd.getChildFile (juce::String::fromUTF8 (argv[3]));
    // Each worker needs roughly 1.5 GB, so size the pool by both cores and memory (leaving room for the DAW).
    const int cores = juce::jmax (1, juce::SystemStats::getNumPhysicalCpus());
    const int byMemory = juce::jmax (1, (juce::SystemStats::getMemorySizeInMegabytes() - 6000) / 1600);
    const int threads = argc > 4 ? juce::String (argv[4]).getIntValue()
                                 : juce::jlimit (1, 6, juce::jmin (cores, byMemory));

    report (0.0f);
    Eigen::MatrixXf audio;
    if (! loadStereo44k (inFile, audio))
    {
        std::cout << "ERROR couldn't read " << inFile.getFullPathName() << std::endl;
        return 2;
    }

    auto model = std::make_unique<demucscpp::demucs_model>();
    if (! demucscpp::load_demucs_model (modelFile.getFullPathName().toStdString(), model.get()))
    {
        std::cout << "ERROR couldn't load the stems model" << std::endl;
        return 3;
    }
    report (0.05f);

    const auto stems = separate (*model, audio, juce::jmax (1, threads));
    model.reset();

    report (0.96f);
    outDir.createDirectory();
    const int sources = (int) stems.dimension (0);
    for (int s = 0; s < sources; ++s)
    {
        if (! writeStem (outDir.getChildFile (juce::String (kStemNames[s]) + ".wav"), stems, s))
        {
            std::cout << "ERROR couldn't write the stems" << std::endl;
            return 4;
        }
    }

    report (1.0f);
    std::cout << "DONE " << sources << std::endl;
    return 0;
}
