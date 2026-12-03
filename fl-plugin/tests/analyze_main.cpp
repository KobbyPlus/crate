// crate-analyze: prints the BPM and key Crate finds for one or more audio files.
// Usage: crate-analyze beat1.wav [beat2.mp3 ...]

#include <juce_audio_formats/juce_audio_formats.h>
#include "Analyzer.h"
#include <iostream>

int main (int argc, char* argv[])
{
    if (argc < 2)
    {
        std::cerr << "usage: crate-analyze <file> [file...]\n";
        return 1;
    }

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();

    for (int i = 1; i < argc; ++i)
    {
        juce::File file (juce::File::getCurrentWorkingDirectory().getChildFile (argv[i]));
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        if (reader == nullptr)
        {
            std::cout << file.getFileName() << "\tcould not read\n";
            continue;
        }

        juce::AudioBuffer<float> buf ((int) reader->numChannels, (int) reader->lengthInSamples);
        reader->read (&buf, 0, (int) reader->lengthInSamples, 0, true, true);

        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const auto a = crate::Analyzer::analyze (buf, reader->sampleRate);
        const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;

        std::cout << file.getFileName() << "\t"
                  << "bpm=" << crate::Analyzer::formatBpm (a.bpm) << " (raw " << a.rawBpm << ", conf " << a.bpmConfidence << ")\t"
                  << "key=" << crate::Analyzer::keyName (a.key) << " [" << crate::Analyzer::camelot (a.key) << "]"
                  << " alt=" << crate::Analyzer::keyName (a.altKey)
                  << " (conf " << a.keyConfidence << ", tuning " << a.tuningCents << "c)\t"
                  << (int) ms << "ms\n";
    }
    return 0;
}
