// crate-flip: renders a flip of a WAV the same way the plugin's export does.
// Usage: crate-flip in.wav out.wav <semitones> <cents> <targetBpm|0> <keylock 1|0> <reverse 1|0>
// The source BPM comes from Crate's own analyzer, as in the plugin.

#include <juce_audio_formats/juce_audio_formats.h>
#include "Analyzer.h"
#include "Flip.h"
#include <iostream>

int main (int argc, char* argv[])
{
    if (argc < 8)
    {
        std::cerr << "usage: crate-flip in.wav out.wav semitones cents targetBpm keylock reverse\n";
        return 1;
    }

    auto cwd = juce::File::getCurrentWorkingDirectory();
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (cwd.getChildFile (argv[1])));
    if (reader == nullptr) { std::cerr << "can't read input\n"; return 1; }

    juce::AudioBuffer<float> src ((int) reader->numChannels, (int) reader->lengthInSamples);
    reader->read (&src, 0, (int) reader->lengthInSamples, 0, true, true);
    const double sr = reader->sampleRate;

    const auto analysis = crate::Analyzer::analyze (src, sr);

    crate::FlipSettings s;
    s.semitones = juce::String (argv[3]).getIntValue();
    s.cents = juce::String (argv[4]).getIntValue();
    s.targetBpm = juce::String (argv[5]).getDoubleValue();
    s.keyLock = juce::String (argv[6]).getIntValue() != 0;
    s.reverse = juce::String (argv[7]).getIntValue() != 0;

    juce::AudioBuffer<float> out;
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    if (! crate::renderFlip (src, sr, s, analysis.bpm, out))
    {
        std::cerr << "render failed\n";
        return 2;
    }
    const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;

    auto outFile = cwd.getChildFile (argv[2]);
    outFile.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (outFile);
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sr)
                                                   .withNumChannels (out.getNumChannels()).withBitsPerSample (24));
    if (writer == nullptr) { std::cerr << "can't write output\n"; return 1; }
    writer->writeFromAudioSampleBuffer (out, 0, out.getNumSamples());

    std::cout << "source bpm " << analysis.bpm << " key " << crate::Analyzer::keyName (analysis.key)
              << " -> expected bpm " << s.outputBpm (analysis.bpm)
              << " key " << crate::Analyzer::keyName (crate::shiftedKey (analysis.key, s.totalSemitones (analysis.bpm)))
              << " | " << src.getNumSamples() << " -> " << out.getNumSamples() << " samples in " << (int) ms << " ms\n";
    return 0;
}
