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
#include "Tools.h"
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
        first.selectPad (4, false);
        first.setPadParam (PadParam::semitones, 5.0f);
        first.setPadParam (PadParam::favourite, 1.0f);
        first.setCueEnd (4, first.snapshot().pads[4].start + 0.5);
        first.setPadMode (PadMode::oneShot);
        first.getStateInformation (state);
        std::cout << "first:  bpm " << first.snapshot().analysis.bpm << ", shown " << first.snapshot().shownBpm << ", state " << state.getSize() << " bytes\n";
    }

    CrateProcessor second;
    second.setStateInformation (state.getData(), (int) state.getSize());
    if (! waitForReady (second)) return 2;
    auto s = second.snapshot();
    std::cout << "second: bpm " << s.analysis.bpm << ", shown " << s.shownBpm << ", key " << Analyzer::keyName (s.analysis.key)
              << ", wave bins " << (s.wave ? s.wave->bins.size() : 0) << ", file " << s.info.audioFile.getFileName() << "\n"
              << "pad 5:  key " << s.pads[4].semitones << ", star " << s.pads[4].favourite << ", end " << (s.pads[4].end - s.pads[4].start)
              << " s after start, one-shot " << (s.sampler.mode == PadMode::oneShot) << "\n"
              << "flip:   semitones " << s.flip.semitones << ", reverse " << s.flip.reverse
              << ", edit " << (s.editState == EditState::ready ? "ready: " + s.editFile.getFileName() : juce::String ("not ready")) << "\n";
    const bool padsOk = s.pads[4].semitones == 5 && s.pads[4].favourite && std::abs (s.pads[4].end - s.pads[4].start - 0.5) < 1e-6
                        && s.sampler.mode == PadMode::oneShot;
    return s.shownBpm > 0 && s.wave != nullptr && s.flip.semitones == -1 && s.flip.reverse && s.editState == EditState::ready && padsOk ? 0 : 2;
}

// Renders audio through processBlock: preview, MIDI pads, Keys mode, mapping, mono/poly, and stopping at the end.
static int runAudio (const juce::File& wav)
{
    CrateProcessor proc;
    proc.resetMappings();
    RecentGrab r;
    r.info.audioFile = wav;
    proc.reopen (r);
    if (! waitForReady (proc)) return 2;

    proc.prepareToPlay (44100.0, 512);
    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    auto block = [&] { proc.processBlock (buf, midi); midi.clear(); return buf.getRMSLevel (0, 0, 512); };
    auto loudest = [&] (int n) { float m = 0; for (int i = 0; i < n; ++i) m = juce::jmax (m, block()); return m; };
    bool ok = true;
    auto check = [&] (bool c, const juce::String& what) { std::cout << (c ? "  ok   " : "  FAIL ") << what << "\n"; ok = ok && c; };

    const float silent = block();
    proc.setPreviewPlaying (true);
    const float loud = loudest (40);
    proc.setPreviewPlaying (false);
    const float stopped = block();
    check (silent == 0.0f && loud > 0.01f && stopped == 0.0f, "preview plays and stops (" + juce::String (loud) + ")");

    // C1..D#2 play pads 1-16, like Serato and an MPC.
    midi.addEvent (juce::MidiMessage::noteOn (10, 38, (juce::uint8) 100), 0);   // D1 = pad 3
    const float padLoud = loudest (20);
    const int lit = proc.snapshot().activeMask;
    midi.addEvent (juce::MidiMessage::noteOff (10, 38), 0);
    block();
    const float afterRelease = loudest (3);
    check (padLoud > 0.01f && lit == (1 << 2) && afterRelease < 1e-4f && proc.snapshot().selectedPad == 2,
           "MIDI D1 plays pad 3, selects it, stops on release (" + juce::String (padLoud) + ")");

    // An unmapped note does nothing until Keys mode is on; then it plays the selected pad, pitched.
    midi.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 0);
    const float unmapped = loudest (10);
    midi.addEvent (juce::MidiMessage::noteOff (1, 64), 0); block();
    proc.setKeysMode (true);
    midi.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 0);
    const float keys = loudest (20);
    const int keysMask = proc.snapshot().activeMask;
    midi.addEvent (juce::MidiMessage::noteOff (1, 64), 0); block();
    const float keysOff = loudest (3);
    proc.setKeysMode (false);
    check (unmapped == 0.0f && keys > 0.01f && keysMask == (1 << 2) && keysOff < 1e-4f, "Keys mode plays the selected pad from the keyboard");

    // Learn: map a note and a knob.
    proc.bind ({ Source::Kind::note, 72, 1 }, { Control::pad, 7 });
    proc.bind ({ Source::Kind::cc, 21, 0 }, { Control::padLevel, 0 });
    midi.addEvent (juce::MidiMessage::noteOn (1, 72, (juce::uint8) 100), 0);
    loudest (2);
    const int mapped = proc.snapshot().activeMask;
    midi.addEvent (juce::MidiMessage::noteOff (1, 72), 0); block();
    midi.addEvent (juce::MidiMessage::controllerEvent (3, 21, 0), 0); block();
    proc.dispatchMidiActions();
    const float level = proc.snapshot().pads[7].level;
    check (mapped == (1 << 7) && level <= -39.9f, "learned note plays pad 8, learned knob turns its level down (" + juce::String (level) + " dB)");
    proc.resetMappings();

    // One-shot keeps playing after release; mono cuts the last hit, poly lets both ring.
    proc.setPadMode (PadMode::oneShot);
    midi.addEvent (juce::MidiMessage::noteOn (1, 36, (juce::uint8) 100), 0);
    midi.addEvent (juce::MidiMessage::noteOff (1, 36), 100);
    const float oneShot = loudest (6);
    midi.addEvent (juce::MidiMessage::noteOn (1, 37, (juce::uint8) 100), 0);
    loudest (4);
    const int monoMask = proc.snapshot().activeMask;
    proc.setVoiceMode (VoiceMode::poly);
    midi.addEvent (juce::MidiMessage::noteOn (1, 39, (juce::uint8) 100), 0);
    loudest (4);
    const int polyMask = proc.snapshot().activeMask;
    check (oneShot > 0.01f && monoMask == (1 << 1) && polyMask == ((1 << 1) | (1 << 3)),
           "one-shot rings past release; mono cuts, poly overlaps (" + juce::String (monoMask) + ", " + juce::String (polyMask) + ")");
    midi.addEvent (juce::MidiMessage::allSoundOff (1), 0);
    loudest (3);
    proc.setPadMode (PadMode::hold);
    proc.setVoiceMode (VoiceMode::mono);

    proc.seek (0.999);
    proc.setPreviewPlaying (true);
    for (int i = 0; i < 400; ++i) block();
    check (! proc.isPreviewPlaying(), "preview stops at the end");
    return ok ? 0 : 2;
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

// Records a chop by driving processBlock with pad hits, renders it, and checks that each hit in the
// rendered WAV really is the audio from that pad's chop point.
static int runChop (const juce::File& wav, const juce::File& outFile, bool withFlip)
{
    CrateProcessor proc;
    RecentGrab r;
    r.info.audioFile = wav;
    proc.reopen (r);
    if (! waitForReady (proc)) return 2;

    proc.setAutosetMode (AutosetMode::slicer);
    proc.setSliceBeats (2.0);
    proc.seek (0.0);
    proc.autoset();
    proc.selectPad (5, false);
    proc.setPadParam (PadParam::reverse, 1.0f);     // pad 6 plays its slice backwards
    if (withFlip)
    {
        FlipSettings f;
        f.semitones = 2;
        f.targetBpm = proc.snapshot().sourceBpm() * 1.1;
        proc.setFlip (f);
    }
    proc.setQuantize (! withFlip);

    const double hostRate = 44100.0;
    const int block = 441; // 10 ms
    proc.prepareToPlay (hostRate, block);
    juce::AudioBuffer<float> buf (2, block);
    juce::MidiBuffer midi;
    auto runFor = [&] (double seconds) { for (int i = 0; i < (int) std::lround (seconds * 100.0); ++i) proc.processBlock (buf, midi); };

    proc.toggleRecord();                              // armed
    runFor (0.3);                                     // nothing happens until the first hit
    proc.padPressed (0, true);  runFor (0.5);  proc.padPressed (0, false); runFor (0.5);
    proc.padPressed (2, true);  runFor (0.4);  proc.padPressed (2, false); runFor (0.6);
    proc.padPressed (5, true);  runFor (0.3);  proc.padPressed (5, false); runFor (0.2);
    proc.padPressed (1, true);  runFor (0.6);
    proc.toggleRecord();                              // stop (pad 1 still held: plays to the end of the take)
    proc.padPressed (1, false);

    proc.renderNow();
    auto s = proc.snapshot();
    std::cout << "take: " << (s.hasTake ? "yes" : "no") << ", chop " << (s.chopState == EditState::ready ? "ready" : "not ready")
              << ", " << s.chopSeconds << " s, file " << s.chopFile.getFileName() << "\n";
    if (s.chopState != EditState::ready) return 2;
    s.chopFile.copyFileTo (outFile);

    if (withFlip) return 0;

    // Neutral flip: the chop must be made of the original audio at the chop points.
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> a (fm.createReaderFor (wav)), c (fm.createReaderFor (s.chopFile));
    juce::AudioBuffer<float> orig ((int) a->numChannels, (int) a->lengthInSamples), chop ((int) c->numChannels, (int) c->lengthInSamples);
    a->read (&orig, 0, orig.getNumSamples(), 0, true, true);
    c->read (&chop, 0, chop.getNumSamples(), 0, true, true);
    const double rate = a->sampleRate;
    const double grid = 60.0 / s.sourceBpm() / 4.0;

    struct Hit { int pad; double t; };
    const Hit hits[] = { { 0, 0.0 }, { 2, 1.0 }, { 5, 2.0 }, { 1, 2.5 } };
    bool ok = true;
    for (const auto& h : hits)
    {
        const double t = std::round (h.t / grid) * grid;
        const int o = (int) std::lround (t * rate) + (int) (0.01 * rate);   // skip the 3 ms fade
        const auto& pad = s.pads[(size_t) h.pad];
        const bool rev = pad.reverse;
        const int src = rev ? (int) std::lround (pad.end * rate) - (int) (0.01 * rate)
                            : (int) std::lround (pad.start * rate) + (int) (0.01 * rate);
        double err = 0, ref = 0;
        for (int i = 0; i < (int) (0.1 * rate); ++i)
        {
            const float x = chop.getSample (0, o + i), y = orig.getSample (0, rev ? src - i : src + i);
            err += (x - y) * (x - y);
            ref += y * y;
        }
        const double snr = 10.0 * std::log10 (ref / juce::jmax (1e-12, err));
        std::cout << "  pad " << h.pad + 1 << " at " << t << " s: matches " << (rev ? "its slice backwards from " : "its start at ")
                  << (rev ? pad.end : pad.start) << " s with " << (int) snr << " dB SNR\n";
        ok = ok && snr > 40.0;
    }
    std::cout << "expected length ~" << std::ceil (3.0 / grid - 1e-6) * grid << " s, got " << s.chopSeconds << " s\n";
    return ok ? 0 : 2;
}

// Find samples, again for a new set, stars kept, Slicer, Random, Key shift pad, undo/redo.
static int runAutoset (const juce::File& wav)
{
    CrateProcessor proc;
    RecentGrab r;
    r.info.audioFile = wav;
    proc.reopen (r);
    if (! waitForReady (proc)) return 2;
    bool ok = true;
    auto check = [&] (bool c, const juce::String& what) { std::cout << (c ? "  ok   " : "  FAIL ") << what << "\n"; ok = ok && c; };
    auto starts = [] (const PadBank& b) { juce::StringArray s; for (auto& p : b) s.add (p.empty() ? "-" : juce::String (p.start, 2)); return s.joinIntoString (" "); };

    auto s = proc.snapshot();
    const double beat = 60.0 / s.sourceBpm();
    int filled = 0, onBeat = 0;
    for (const auto& p : s.pads)
    {
        if (p.empty()) continue;
        ++filled;
        const double off = std::fmod (p.start + 0.006 - s.firstBeat + 100 * beat, beat);
        if (juce::jmin (off, beat - off) < 0.05) ++onBeat;
    }
    std::cout << "first set: " << starts (s.pads) << "\n";
    check (filled == kNumPads && onBeat >= 14, "a fresh beat gets 16 pads on the beat (" + juce::String (onBeat) + " on the beat)");
    bool sorted = true;
    for (int i = 1; i < kNumPads; ++i) sorted = sorted && s.pads[(size_t) i].start > s.pads[(size_t) i - 1].start;
    check (sorted, "pads run in time order");

    proc.selectPad (3, false);
    proc.setPadParam (PadParam::favourite, 1.0f);
    const double starred = proc.snapshot().pads[3].start;
    proc.autoset();
    const auto second = proc.snapshot().pads;
    proc.autoset();
    const auto third = proc.snapshot().pads;
    std::cout << "second:    " << starts (second) << "\nthird:     " << starts (third) << "\n";
    int changed = 0;
    for (int i = 0; i < kNumPads; ++i) if (std::abs (second[(size_t) i].start - third[(size_t) i].start) > 1e-6) ++changed;
    check (second[3].start == starred && third[3].start == starred && third[3].favourite, "the starred pad stays put");
    check (changed >= 6, "pressing again gives a different set (" + juce::String (changed) + " pads moved)");

    proc.undo();
    check (proc.snapshot().pads == second, "undo brings the last set back");
    proc.redo();
    check (proc.snapshot().pads == third, "redo");

    proc.setAutosetMode (AutosetMode::slicer);
    proc.setSliceBeats (1.0);
    proc.seek (0.25);
    proc.autoset();
    s = proc.snapshot();
    bool even = true;
    double prev = -1;
    for (int i = 0; i < kNumPads; ++i)
    {
        const auto& p = s.pads[(size_t) i];
        if (i == 3) continue;   // still starred
        even = even && p.hasEnd() && std::abs (p.end - p.start - beat) < 1e-6 && (prev < 0 || p.start > prev);
        prev = p.start;
    }
    check (even, "Slicer: one-beat slices with ends, from " + juce::String (s.pads[0].start, 2) + " s");
    const double before = s.pads[0].start;
    proc.shiftSlicer (1);
    check (std::abs (proc.snapshot().pads[0].start - before - beat) < 1e-6, "the arrow moves the slices one slice on");

    proc.setAutosetMode (AutosetMode::random);
    proc.autoset();
    const auto rnd = proc.snapshot().pads;
    proc.autoset();
    check (rnd != proc.snapshot().pads, "Random rerolls");

    proc.selectPad (6, false);
    proc.setAutosetMode (AutosetMode::keyShift);
    proc.autoset();
    s = proc.snapshot();
    bool spread = true;
    for (int i = 0; i < kNumPads; ++i)
        if (i != 3) spread = spread && std::abs (s.pads[(size_t) i].start - s.pads[6].start) < 1e-9 && s.pads[(size_t) i].semitones == i - 8 + s.pads[6].semitones - (6 - 8);
    check (spread, "Key shift pad spreads one chop a semitone apart");
    return ok ? 0 : 2;
}

// Closing Crate while a stem split is running (what FL does on a new project) must not keep the host waiting.
static int runShutdown (const juce::File& wav)
{
    auto* proc = new CrateProcessor();
    RecentGrab r;
    r.info.audioFile = wav;
    proc->reopen (r);
    if (! waitForReady (*proc)) return 2;
    proc->splitStems();
    for (int i = 0; i < 100 && proc->snapshot().status.stage != Stage::separating; ++i) juce::Thread::sleep (50);
    juce::Thread::sleep (1500);
    std::cout << "status while splitting: " << proc->snapshot().status.message << "\n";
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    delete proc;
    const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
    std::cout << "closing Crate mid-split took " << (int) ms << " ms\n";
    return ms < 1500 ? 0 : 2;
}

// Loading a file from the computer instead of a link: argv = files, each followed by the BPM it should find (0 = should fail).
static int runImport (const juce::StringArray& args)
{
    bool ok = true;
    for (int i = 0; i + 1 < args.size(); i += 2)
    {
        const juce::File f (args[i]);
        const double want = args[i + 1].getDoubleValue();
        CrateProcessor proc;
        proc.importFile (f);
        const bool ready = waitForReady (proc);
        const auto s = proc.snapshot();
        bool good;
        if (want <= 0)
            good = ! ready && s.status.stage == Stage::error;
        else
            good = ready && s.info.audioFile.existsAsFile() && s.info.audioFile.isAChildOf (Tools::grabsDir())
                && s.info.audioFile.hasFileExtension ("wav") && std::abs (s.analysis.bpm - want) < 1.0 && s.wave != nullptr
                && s.info.uploader == "From your computer";
        std::cout << (good ? "  ok   " : "  FAIL ") << f.getFileName() << " -> "
                  << (want <= 0 ? s.status.message : s.info.audioFile.getFileName() + " (" + juce::String (s.analysis.bpm, 1) + " BPM, "
                                                     + Analyzer::keyShort (s.analysis.key) + ", title \"" + s.info.title + "\")") << "\n";
        ok = ok && good;
    }
    return ok ? 0 : 2;
}

// The editor's keyboard handling: pad keys, Keys mode, learning a key, leaving Learn.
static int runKeys (const juce::File& wav)
{
    CrateProcessor proc;
    proc.resetMappings();
    RecentGrab r;
    r.info.audioFile = wav;
    proc.reopen (r);
    if (! waitForReady (proc)) return 2;
    proc.prepareToPlay (44100.0, 512);
    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    auto block = [&] { proc.processBlock (buf, midi); return buf.getRMSLevel (0, 0, 512); };
    bool ok = true;
    auto check = [&] (bool c, const juce::String& what) { std::cout << (c ? "  ok   " : "  FAIL ") << what << "\n"; ok = ok && c; };

    std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
    auto* ce = dynamic_cast<CrateEditor*> (ed.get());
    ce->refreshNow();

    ce->keyPressed (juce::KeyPress ('c'));                 // C = pad 3
    block();
    const float loud = block();
    check ((proc.snapshot().activeMask & (1 << 2)) != 0 && loud > 0.001f, "the C key plays pad 3");
    ce->keyStateChanged (false);                          // nothing is really held here, so it's a release
    block(); block();
    check (proc.snapshot().activeMask == 0, "letting go stops it");

    proc.setKeysMode (true);
    ce->refreshNow();
    ce->keyPressed (juce::KeyPress ('h'));                 // H = A, 9 semitones up, on the selected pad
    block();
    check (proc.snapshot().activeMask == (1 << 2), "in Keys mode H plays the selected pad");
    ce->keyStateChanged (false);
    block(); block();
    ce->keyPressed (juce::KeyPress ('x'));                 // octave up
    check (proc.snapshot().keysOctave == 1, "X moves Keys up an octave");
    proc.setKeysMode (false);

    ce->setLearnForTest (true, { Control::pad, 4 });
    ce->keyPressed (juce::KeyPress ('m'));
    check (proc.getMappings().forKey ('M') == Target { Control::pad, 4 }, "Learn: M now plays pad 5");
    check (proc.getMappings().forKey ('A') == Target(), "pad 5's old key A is free again");
    ce->keyPressed (juce::KeyPress ('m'));                 // the same key again right away is ignored, not put on pad 6
    check (proc.getMappings().forKey ('M') == Target { Control::pad, 4 }, "a repeat doesn't move it to the next pad");
    ce->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
    ce->keyPressed (juce::KeyPress ('m'));
    block();
    check ((proc.snapshot().activeMask & (1 << 4)) != 0, "after Esc, M plays pad 5");
    ce->keyStateChanged (false);
    proc.resetMappings();
    return ok ? 0 : 2;
}

// Thousands of random actions mixed with audio blocks of random sizes. Fails on a crash, a hang,
// or anything that isn't finite and sane in the output.
static int runFuzz (const juce::File& wav, int seed, int steps)
{
    CrateProcessor proc;
    RecentGrab r;
    r.info.audioFile = wav;
    proc.reopen (r);
    if (! waitForReady (proc)) return 2;
    juce::Random rng (seed);
    proc.prepareToPlay (rng.nextBool() ? 48000.0 : 44100.0, 512);
    juce::AudioBuffer<float> buf (2, 4096);
    juce::MidiBuffer midi;
    float peak = 0.0f;
    bool sane = true;

    auto any = [&] (float lo, float hi) { return lo + rng.nextFloat() * (hi - lo); };
    for (int step = 0; step < steps; ++step)
    {
        const auto s = proc.snapshot();
        switch (rng.nextInt (30))
        {
            case 0: case 1: case 2:
                midi.addEvent (juce::MidiMessage::noteOn (1 + rng.nextInt (16), 30 + rng.nextInt (50), (juce::uint8) (1 + rng.nextInt (127))), rng.nextInt (256)); break;
            case 3: case 4:
                midi.addEvent (juce::MidiMessage::noteOff (1 + rng.nextInt (16), 30 + rng.nextInt (50)), rng.nextInt (256)); break;
            case 5: midi.addEvent (juce::MidiMessage::controllerEvent (1 + rng.nextInt (16), rng.nextInt (128), rng.nextInt (128)), rng.nextInt (256)); break;
            case 6: proc.padPressed (rng.nextInt (kNumPads), rng.nextBool()); break;
            case 7: proc.keysNote (rng.nextInt (37) - 12, rng.nextBool()); break;
            case 8: proc.setPadMode (rng.nextBool() ? PadMode::hold : PadMode::oneShot); proc.setVoiceMode (rng.nextBool() ? VoiceMode::mono : VoiceMode::poly); break;
            case 9: proc.setVelocity (rng.nextBool()); proc.setKeysMode (rng.nextBool()); proc.setKeysOctave (rng.nextInt (9) - 4); break;
            case 10:
            {
                FlipSettings f = s.flip;
                f.semitones = rng.nextInt (25) - 12; f.cents = rng.nextInt (101) - 50;
                f.targetBpm = rng.nextBool() ? 0.0 : s.sourceBpm() * any (0.3f, 3.0f);
                f.keyLock = rng.nextInt (4) != 0; f.reverse = rng.nextInt (4) == 0;
                proc.setFlip (f);
                break;
            }
            case 11: proc.setPadParam ((PadParam) rng.nextInt (8), any (-30.0f, 30.0f)); break;
            case 12: proc.setPadParam ((PadParam) rng.nextInt (8), any (-1.0f, 2.0f)); break;
            case 13: proc.setCue (rng.nextInt (kNumPads), rng.nextInt (8) == 0 ? -1.0 : any (-5.0f, (float) s.lengthSeconds + 5.0f)); break;
            case 14: proc.setCueEnd (rng.nextInt (kNumPads), any (-1.0f, (float) s.lengthSeconds + 5.0f)); break;
            case 15: proc.setAutosetMode ((AutosetMode) rng.nextInt (4)); proc.autoset(); break;
            case 16: proc.setSliceBeats (any (0.1f, 20.0f)); proc.shiftSlicer (rng.nextInt (3) - 1); break;
            case 17: proc.pushUndo(); if (rng.nextBool()) proc.undo(); else proc.redo(); break;
            case 18: proc.toggleRecord(); break;
            case 19: if (rng.nextInt (6) == 0) proc.clearTake(); else proc.setQuantize (rng.nextBool()); break;
            case 20: proc.setChopPlaying (rng.nextBool()); break;
            case 21: proc.setPreviewPlaying (rng.nextBool()); proc.seek (rng.nextDouble()); break;
            case 22: if (rng.nextInt (5) == 0) proc.deleteSelectedPads(); else proc.selectPad (rng.nextInt (kNumPads), rng.nextBool()); break;
            case 23: proc.selectAll(); break;
            case 24: proc.perform ({ (Control) (1 + rng.nextInt ((int) Control::count - 1)), rng.nextInt (kNumPads) }, rng.nextFloat()); break;
            case 25: proc.dispatchMidiActions(); break;
            case 26: if (rng.nextInt (40) == 0) { midi.addEvent (juce::MidiMessage::allNotesOff (1), 0); } break;
            case 27: if (rng.nextInt (30) == 0) proc.setShownBpm (s.analysis.bpm * (rng.nextBool() ? 0.5 : 1.0)); break;
            case 28: if (rng.nextInt (200) == 0) proc.renderNow(); break;
            case 29: if (rng.nextInt (100) == 0) proc.prepareToPlay (rng.nextBool() ? 96000.0 : 44100.0, 64 + rng.nextInt (2048)); break;
        }

        const int n = 1 + rng.nextInt (rng.nextInt (8) == 0 ? 4096 : 1024);
        juce::AudioBuffer<float> view (buf.getArrayOfWritePointers(), 2, 0, n);
        juce::MidiBuffer m;
        for (const auto e : midi) if (e.samplePosition < n) m.addEvent (e.getMessage(), e.samplePosition);
        midi.clear();
        proc.processBlock (view, m);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i)
            {
                const float x = view.getSample (c, i);
                if (! std::isfinite (x) || std::abs (x) > 64.0f) sane = false;
                peak = juce::jmax (peak, std::abs (x));
            }
        if (! sane) { std::cout << "bad output at step " << step << "\n"; break; }
    }

    proc.renderNow();
    juce::MemoryBlock state;
    proc.getStateInformation (state);
    CrateProcessor again;
    again.setStateInformation (state.getData(), (int) state.getSize());
    waitForReady (again);
    const auto s = proc.snapshot(), s2 = again.snapshot();
    auto close = [] (const PadParams& a, const PadParams& b)
    {
        return std::abs (a.start - b.start) < 1e-9 && std::abs (a.end - b.end) < 1e-9 && std::abs (a.level - b.level) < 1e-5f
            && std::abs (a.attack - b.attack) < 1e-5f && std::abs (a.release - b.release) < 1e-5f && a.semitones == b.semitones
            && std::abs (a.tempo - b.tempo) < 1e-5f && std::abs (a.filter - b.filter) < 1e-5f && a.reverse == b.reverse && a.favourite == b.favourite;
    };
    bool same = true;
    for (int i = 0; i < kNumPads; ++i) same = same && close (s.pads[(size_t) i], s2.pads[(size_t) i]);
    for (int i = 0; i < kNumPads && ! same; ++i)
    {
        const auto& a = s.pads[(size_t) i]; const auto& b = s2.pads[(size_t) i];
        if (close (a, b)) continue;
        std::cout.precision (17);
        std::cout << "  pad " << i + 1 << ": start " << a.start << "/" << b.start << " end " << a.end << "/" << b.end << " level " << a.level << "/" << b.level
                  << " att " << a.attack << "/" << b.attack << " rel " << a.release << "/" << b.release << " semis " << a.semitones << "/" << b.semitones
                  << " tempo " << a.tempo << "/" << b.tempo << " filter " << a.filter << "/" << b.filter << " rev " << a.reverse << "/" << b.reverse
                  << " fav " << a.favourite << "/" << b.favourite << "\n";
    }
    std::cout << "seed " << seed << ": " << steps << " steps, peak " << peak << ", output " << (sane ? "sane" : "BAD")
              << ", state round-trip " << (same ? "ok" : "DIFFERENT") << "\n";
    return sane && same ? 0 : 2;
}

// How much CPU 8 pitched pads ringing at once take.
static int runBench (const juce::File& wav, int voicesAtOnce)
{
    CrateProcessor proc;
    RecentGrab r;
    r.info.audioFile = wav;
    proc.reopen (r);
    if (! waitForReady (proc)) return 2;
    proc.setVoiceMode (VoiceMode::poly);
    proc.setPadMode (PadMode::oneShot);
    auto bank = proc.getPads();
    for (auto& p : bank) { p.semitones = 3; p.tempo = 1.2f; p.end = -1.0; }
    proc.setPads (bank);
    proc.prepareToPlay (48000.0, 256);
    juce::AudioBuffer<float> buf (2, 256);
    juce::MidiBuffer midi;
    const int blocks = 48000 * 10 / 256;
    double worst = 0;
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    for (int i = 0; i < blocks; ++i)
    {
        if (i % 40 == 0)
            for (int p = 0; p < voicesAtOnce; ++p) midi.addEvent (juce::MidiMessage::noteOn (1, 36 + p, (juce::uint8) 100), p * 4);
        const auto b0 = juce::Time::getMillisecondCounterHiRes();
        proc.processBlock (buf, midi);
        worst = juce::jmax (worst, juce::Time::getMillisecondCounterHiRes() - b0);
        midi.clear();
    }
    const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
    std::cout << voicesAtOnce << " pitched hits at once: 10 s of audio in " << (int) ms << " ms (" << 10000.0 / ms << "x real time), worst block "
              << worst << " ms of " << 256 / 48.0 << " ms\n";
    return 0;
}

// Splits stems through the real Grabber/processor path using whatever crate-stems the Tools find
// (the test script installs a stand-in), then mutes and solos stems and renders.
static int runStems (const juce::File& wav)
{
    CrateProcessor proc;
    RecentGrab r;
    r.info.audioFile = wav;
    proc.reopen (r);
    if (! waitForReady (proc)) return 2;

    proc.splitStems();
    for (int i = 0; i < 1200 && proc.snapshot().stemsState == StemsState::working; ++i) juce::Thread::sleep (50);
    auto s = proc.snapshot();
    std::cout << "stems: " << (s.stemsState == StemsState::ready ? "ready" : "NOT ready") << " (" << s.status.message << ")\n";
    if (s.stemsState != StemsState::ready) return 2;

    FlipSettings f;
    f.stemMask = FlipSettings::allStems & ~1;   // no drums
    proc.setFlip (f);
    proc.renderNow();
    s = proc.snapshot();
    std::cout << "no drums: " << s.editFile.getFileName() << " (" << (s.editState == EditState::ready ? "ready" : "not ready") << ")\n";
    if (s.editState != EditState::ready) return 2;

    f.stemMask = 1;                              // drums only
    proc.setFlip (f);
    proc.renderNow();
    s = proc.snapshot();
    std::cout << "drums only: " << s.editFile.getFileName() << "\n";

    // Reopen: the stems load from the cache, no split needed.
    CrateProcessor again;
    again.reopen (r);
    if (! waitForReady (again)) return 2;
    for (int i = 0; i < 100 && again.snapshot().stemsState != StemsState::ready; ++i) juce::Thread::sleep (50);
    std::cout << "reopened: stems " << (again.snapshot().stemsState == StemsState::ready ? "loaded from cache" : "missing") << "\n";
    return s.editState == EditState::ready && again.snapshot().stemsState == StemsState::ready ? 0 : 2;
}

static int runShot (const juce::File& out, const juce::File& wav, const juce::File& thumbFile, const juce::String& state)
{
    CrateProcessor proc;

    const bool learnShot = state == "learn";
    const bool dropShot = state == "drop";
    if ((state == "loaded" || learnShot) && wav.existsAsFile())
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

        if (state == "loaded" || learnShot)
        {
            // Stand-in stems so the stems row shows its toggles.
            StemSet set;
            set.source = proc.snapshot().info.audioFile;
            juce::AudioFormatManager fm2;
            fm2.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> rr (fm2.createReaderFor (wav));
            for (int i = 0; i < kNumStems; ++i)
            {
                auto b = std::make_shared<juce::AudioBuffer<float>> (2, (int) rr->lengthInSamples);
                rr->read (b.get(), 0, b->getNumSamples(), 0, true, true);
                b->applyGain (1.0f / kNumStems);
                set.stems[(size_t) i] = b;
            }
            set.rate = rr->sampleRate;
            proc.stemsFinished (std::move (set));

            FlipSettings f;
            f.semitones = 2;
            f.targetBpm = 150;
            f.stemMask = FlipSettings::allStems & ~(1 << 3); // vocals off
            proc.setFlip (f);

            proc.prepareToPlay (44100.0, 441);
            juce::AudioBuffer<float> b (2, 441);
            juce::MidiBuffer m;
            auto runFor = [&] (double secs) { for (int i = 0; i < (int) (secs * 100); ++i) proc.processBlock (b, m); };
            proc.toggleRecord();
            for (int p : { 0, 3, 0, 5, 2, 7, 1, 4 }) { proc.padPressed (p, true); runFor (0.21); proc.padPressed (p, false); runFor (0.2); }
            proc.toggleRecord();
            proc.renderNow();
            proc.selectPad (5, false);
            proc.setPadParam (PadParam::semitones, 3.0f);
            proc.setPadParam (PadParam::filter, -0.35f);
            proc.setPadParam (PadParam::release, 0.18f);
            proc.setPadParam (PadParam::favourite, 1.0f);
            proc.setCueEnd (5, proc.snapshot().pads[5].start + 0.8);
            proc.selectPad (9, false);
            proc.setPadParam (PadParam::reverse, 1.0f);
            proc.selectPad (5, false);
            proc.padPressed (3, true);
            proc.processBlock (b, m);
            proc.seek (0.37);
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
    {
        ce->setSize (kBaseW, kBaseH);
        if (learnShot) ce->setLearnForTest (true, { Control::pad, 4 });
        if (dropShot) ce->setDropHoverForTest (true);
        ce->refreshNow();
        if (learnShot)
        {
            // In Learn, clicks on mappable things go to the overlay; the Done button and the menu still work.
            ce->setVisible (true);
            auto* done = ce->getComponentAt (1024, 27);
            auto* menu = ce->getComponentAt (1086, 27);
            auto* pad = ce->getComponentAt (kBaseW - 52, kBaseH - 70);
            std::cout << "learn: done button " << (dynamic_cast<juce::Button*> (done) != nullptr ? "clickable" : "BLOCKED")
                      << ", menu " << (dynamic_cast<juce::Button*> (menu) != nullptr ? "clickable" : "BLOCKED")
                      << ", pad goes to " << (dynamic_cast<LearnOverlay*> (pad) != nullptr ? "learn" : "WRONG") << "\n";
        }
    }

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
    if (mode == "chop" && argc >= 4)
        return runChop (cwd.getChildFile (argv[2]), cwd.getChildFile (argv[3]), argc > 4 && juce::String (argv[4]) == "flip");
    if (mode == "shutdown")
        return runShutdown (cwd.getChildFile (argv[2]));
    if (mode == "import")
    {
        juce::StringArray rest;
        for (int i = 2; i < argc; ++i) rest.add (cwd.getChildFile (argv[i]).getFullPathName());
        for (int i = 3; i < argc; i += 2) rest.set (i - 2, argv[i]);   // the BPMs aren't paths
        return runImport (rest);
    }
    if (mode == "keys")
        return runKeys (cwd.getChildFile (argv[2]));
    if (mode == "fuzz")
        return runFuzz (cwd.getChildFile (argv[2]), argc > 3 ? juce::String (argv[3]).getIntValue() : 1,
                        argc > 4 ? juce::String (argv[4]).getIntValue() : 3000);
    if (mode == "bench")
        return runBench (cwd.getChildFile (argv[2]), argc > 3 ? juce::String (argv[3]).getIntValue() : 8);
    if (mode == "autoset")
        return runAutoset (cwd.getChildFile (argv[2]));
    if (mode == "stems")
        return runStems (cwd.getChildFile (argv[2]));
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
