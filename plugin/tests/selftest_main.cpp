// crate-selftest: drives the real plugin code without a DAW.
//
//   crate-selftest grab <url>                        run a full grab and print what happens
//   crate-selftest shot <out.png> [beat.wav] [thumb.jpg] [state]
//        state = loaded (default), empty, busy, error
//
// The "grab" mode accepts file:// links so the whole yt-dlp -> FFmpeg -> analysis path
// can be tested on machines that can't reach YouTube.

#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <iostream>

using namespace crate;

static int runGrab (const juce::String& url)
{
    CrateProcessor proc;
    proc.grab (url);

    juce::String lastMessage;
    const auto start = juce::Time::getMillisecondCounter();
    for (;;)
    {
        auto s = proc.snapshot();
        if (s.status.message != lastMessage)
        {
            lastMessage = s.status.message;
            std::cout << "[" << (juce::Time::getMillisecondCounter() - start) << " ms] " << lastMessage << "\n";
        }
        if (s.status.stage == Stage::ready || s.status.stage == Stage::error)
        {
            std::cout << "stage: " << (s.status.stage == Stage::ready ? "ready" : "error") << "\n"
                      << "title: " << s.info.title << "\n"
                      << "file:  " << s.info.audioFile.getFullPathName() << " (" << s.info.audioFile.getSize() << " bytes)\n"
                      << "bpm:   " << Analyzer::formatBpm (s.analysis.bpm) << "\n"
                      << "key:   " << Analyzer::keyName (s.analysis.key) << " / " << Analyzer::camelot (s.analysis.key) << "\n"
                      << "secs:  " << s.info.durationSec << " @ " << s.info.sampleRate << "\n"
                      << "recent:" << proc.getRecent().size() << "\n";
            return s.status.stage == Stage::ready ? 0 : 2;
        }
        if (juce::Time::getMillisecondCounter() - start > 600000)
        {
            std::cout << "timed out\n";
            return 3;
        }
        juce::Thread::sleep (50);
    }
}

static bool waitForReady (CrateProcessor& proc)
{
    for (int i = 0; i < 1200; ++i)
    {
        auto s = proc.snapshot();
        if (s.status.stage == Stage::ready) return true;
        if (s.status.stage == Stage::error) { std::cout << "error: " << s.status.message << "\n"; return false; }
        juce::Thread::sleep (50);
    }
    return false;
}

// Loads a WAV like "Recent grabs" does, saves the plugin state like a DAW does, then restores it in a fresh instance.
static int runReopen (const juce::File& wav)
{
    juce::MemoryBlock state;
    {
        CrateProcessor first;
        RecentGrab r;
        r.info.audioFile = wav;
        r.info.title = wav.getFileNameWithoutExtension();
        first.reopen (r);
        if (! waitForReady (first)) return 2;
        first.setShownBpm (first.snapshot().analysis.bpm / 2.0);
        FlipSettings f;
        f.semitones = -1;
        f.reverse = true;
        first.setFlip (f);
        first.renderEditNow();
        first.getStateInformation (state);
        std::cout << "first:  bpm " << first.snapshot().analysis.bpm << ", shown " << first.snapshot().shownBpm << ", state " << state.getSize() << " bytes\n";
    }

    CrateProcessor second;
    second.setStateInformation (state.getData(), (int) state.getSize());
    if (! waitForReady (second)) return 2;
    auto s = second.snapshot();
    std::cout << "second: bpm " << s.analysis.bpm << ", shown " << s.shownBpm << ", key " << Analyzer::keyName (s.analysis.key)
              << ", peaks " << (s.peaks ? s.peaks->size() : 0) << ", file " << s.info.audioFile.getFileName() << "\n"
              << "flip:   semitones " << s.flip.semitones << ", reverse " << s.flip.reverse
              << ", edit " << (s.editState == EditState::ready ? "ready: " + s.editFile.getFileName() : juce::String ("not ready")) << "\n";
    return s.shownBpm > 0 && s.peaks != nullptr && s.flip.semitones == -1 && s.flip.reverse && s.editState == EditState::ready ? 0 : 2;
}

// Renders audio through processBlock: preview, MIDI trigger, and stopping at the end.
static int runAudio (const juce::File& wav)
{
    CrateProcessor proc;
    RecentGrab r;
    r.info.audioFile = wav;
    proc.reopen (r);
    if (! waitForReady (proc)) return 2;

    proc.prepareToPlay (44100.0, 512);
    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    auto block = [&] { midi.clear(); proc.processBlock (buf, midi); return buf.getRMSLevel (0, 0, 512); };

    const float silent = block();
    proc.setPreviewPlaying (true);
    float loud = 0; for (int i = 0; i < 40; ++i) loud = juce::jmax (loud, block());
    proc.setPreviewPlaying (false);
    const float stopped = block();

    midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
    proc.processBlock (buf, midi);
    float midiLoud = 0; for (int i = 0; i < 40; ++i) midiLoud = juce::jmax (midiLoud, block());

    proc.seek (0.999);
    for (int i = 0; i < 400; ++i) block();
    const bool endedByItself = ! proc.isPreviewPlaying();

    std::cout << "idle rms " << silent << ", preview rms " << loud << ", after stop " << stopped
              << ", midi-triggered rms " << midiLoud << ", stops at end " << endedByItself << "\n";
    return (silent == 0.0f && loud > 0.01f && stopped == 0.0f && midiLoud > 0.01f && endedByItself) ? 0 : 2;
}

static void writeWav (const juce::File& f, const juce::AudioBuffer<float>& b, double sr)
{
    f.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (f);
    auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sr)
                                              .withNumChannels (b.getNumChannels()).withBitsPerSample (24));
    w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}

// Records the real-time preview (the audio-thread path) with a flip applied, at a host rate that
// differs from the file's, plus the background-rendered WAV. Both can then be checked with crate-analyze.
static int runFlipAudio (const juce::File& wav, const juce::File& outPrefix, int semis, double targetBpm, bool keyLock)
{
    CrateProcessor proc;
    RecentGrab r;
    r.info.audioFile = wav;
    proc.reopen (r);
    if (! waitForReady (proc)) return 2;

    FlipSettings f;
    f.semitones = semis;
    f.targetBpm = targetBpm;
    f.keyLock = keyLock;
    proc.setFlip (f);

    const double hostRate = 48000.0;
    const int block = 480; // an odd size on purpose
    proc.prepareToPlay (hostRate, block);
    proc.setPreviewPlaying (true);

    juce::AudioBuffer<float> rec (2, (int) (hostRate * 120));
    juce::AudioBuffer<float> buf (2, block);
    juce::MidiBuffer midi;
    int written = 0;
    bool finite = true;
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    while (proc.isPreviewPlaying() && written + block < rec.getNumSamples())
    {
        proc.processBlock (buf, midi);
        for (int c = 0; c < 2; ++c)
        {
            rec.copyFrom (c, written, buf, c, 0, block);
            for (int i = 0; i < block; ++i) finite = finite && std::isfinite (buf.getSample (c, i));
        }
        written += block;
    }
    const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;
    rec.setSize (2, written, true);
    writeWav (outPrefix.withFileExtension (".live.wav"), rec, hostRate);

    // Wait for the background render (it waits for the controls to settle first).
    juce::File edit;
    for (int i = 0; i < 400; ++i)
    {
        auto s = proc.snapshot();
        if (s.editState == EditState::ready) { edit = s.editFile; break; }
        juce::Thread::sleep (50);
    }
    const auto drag = proc.getDragFile();

    std::cout << "live: " << written / hostRate << " s of audio in " << (int) ms << " ms (" << (written / hostRate) / (ms / 1000.0)
              << "x real time), finite " << finite << "\n"
              << "edit: " << edit.getFileName() << " (" << edit.getSize() << " bytes), drag gives " << drag.getFileName() << "\n";
    if (edit.existsAsFile())
        edit.copyFileTo (outPrefix.withFileExtension (".render.wav"));
    return finite && edit.existsAsFile() && drag == edit ? 0 : 2;
}

static int runShot (const juce::File& out, const juce::File& wav, const juce::File& thumbFile, const juce::String& state)
{
    CrateProcessor proc;

    if (state == "loaded" && wav.existsAsFile())
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (wav));
        if (r == nullptr) { std::cerr << "can't read wav\n"; return 1; }

        GrabResult g;
        g.audio = std::make_shared<juce::AudioBuffer<float>> ((int) r->numChannels, (int) r->lengthInSamples);
        r->read (g.audio.get(), 0, (int) r->lengthInSamples, 0, true, true);
        g.info.title = "DARK Travis Scott x Metro Boomin Type Beat - \"Late Night\"";
        g.info.uploader = "prod. nightshift";
        g.info.url = "https://www.youtube.com/watch?v=example";
        g.info.sampleRate = r->sampleRate;
        g.info.durationSec = (double) r->lengthInSamples / r->sampleRate;
        g.info.thumbFile = thumbFile;
        g.analysis = Analyzer::analyze (*g.audio, r->sampleRate);
        g.info.audioFile = wav.getSiblingFile (g.info.title.removeCharacters ("\"") + " [" + Analyzer::formatBpm (g.analysis.bpm) + " BPM "
                                               + Analyzer::keyShort (g.analysis.key) + "].wav");
        g.peaks = std::make_shared<const std::vector<float>> (computePeaks (*g.audio, 1400));
        proc.grabFinished (std::move (g));
        proc.seek (0.37);

        if (state == "loaded")
        {
            FlipSettings f;
            f.semitones = 2;
            f.targetBpm = 150;
            proc.setFlip (f);
            proc.renderEditNow();
        }
    }
    else if (state == "busy")
    {
        proc.setStatus (Stage::downloading, 0.42f, "Downloading  42%  of 4.12 MB");
    }
    else if (state == "error")
    {
        proc.setStatus (Stage::error, 0.0f, "YouTube blocked the download. Update yt-dlp from the menu, then try again.");
    }

    std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
    if (auto* ce = dynamic_cast<CrateEditor*> (ed.get()))
        ce->refreshNow();

    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
    out.deleteFile();
    juce::FileOutputStream os (out);
    juce::PNGImageFormat png;
    if (! png.writeImageToStream (img, os)) { std::cerr << "png write failed\n"; return 1; }
    std::cout << "wrote " << out.getFullPathName() << "\n";
    return 0;
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc < 3)
    {
        std::cerr << "usage: crate-selftest grab <url> | shot <out.png> [beat.wav] [thumb.jpg] [state]\n";
        return 1;
    }

    const juce::String mode (argv[1]);
    auto cwd = juce::File::getCurrentWorkingDirectory();
    if (mode == "grab")
        return runGrab (argv[2]);
    if (mode == "flipaudio" && argc >= 7)
        return runFlipAudio (cwd.getChildFile (argv[2]), cwd.getChildFile (argv[3]),
                             juce::String (argv[4]).getIntValue(), juce::String (argv[5]).getDoubleValue(),
                             juce::String (argv[6]).getIntValue() != 0);
    if (mode == "audio")
        return runAudio (cwd.getChildFile (argv[2]));
    if (mode == "reopen")
        return runReopen (cwd.getChildFile (argv[2]));
    if (mode == "shot")
        return runShot (cwd.getChildFile (argv[2]),
                        argc > 3 ? cwd.getChildFile (argv[3]) : juce::File(),
                        argc > 4 ? cwd.getChildFile (argv[4]) : juce::File(),
                        argc > 5 ? juce::String (argv[5]) : juce::String ("loaded"));
    return 1;
}
