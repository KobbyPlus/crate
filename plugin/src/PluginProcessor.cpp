#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Tools.h"
#include <limits>

namespace crate
{

namespace
{
constexpr int kMaxRecent = 15;

std::unique_ptr<juce::XmlElement> toXml (const GrabInfo& i, const Analysis& a, const juce::String& tag = "grab")
{
    auto x = std::make_unique<juce::XmlElement> (tag);
    x->setAttribute ("url", i.url);
    x->setAttribute ("id", i.videoId);
    x->setAttribute ("title", i.title);
    x->setAttribute ("uploader", i.uploader);
    x->setAttribute ("duration", i.durationSec);
    x->setAttribute ("sampleRate", i.sampleRate);
    x->setAttribute ("file", i.audioFile.getFullPathName());
    x->setAttribute ("thumb", i.thumbFile.getFullPathName());
    x->setAttribute ("bpm", a.bpm);
    x->setAttribute ("rawBpm", a.rawBpm);
    x->setAttribute ("bpmConf", a.bpmConfidence);
    x->setAttribute ("key", a.key);
    x->setAttribute ("altKey", a.altKey);
    x->setAttribute ("keyConf", a.keyConfidence);
    x->setAttribute ("tuning", a.tuningCents);
    return x;
}

RecentGrab fromXml (const juce::XmlElement& x)
{
    RecentGrab r;
    r.info.url = x.getStringAttribute ("url");
    r.info.videoId = x.getStringAttribute ("id");
    r.info.title = x.getStringAttribute ("title");
    r.info.uploader = x.getStringAttribute ("uploader");
    r.info.durationSec = x.getDoubleAttribute ("duration");
    r.info.sampleRate = x.getDoubleAttribute ("sampleRate");
    if (auto f = x.getStringAttribute ("file"); juce::File::isAbsolutePath (f)) r.info.audioFile = juce::File (f);
    if (auto f = x.getStringAttribute ("thumb"); juce::File::isAbsolutePath (f)) r.info.thumbFile = juce::File (f);
    r.analysis.bpm = x.getDoubleAttribute ("bpm");
    r.analysis.rawBpm = x.getDoubleAttribute ("rawBpm");
    r.analysis.bpmConfidence = x.getDoubleAttribute ("bpmConf");
    r.analysis.key = x.getIntAttribute ("key", -1);
    r.analysis.altKey = x.getIntAttribute ("altKey", -1);
    r.analysis.keyConfidence = x.getDoubleAttribute ("keyConf");
    r.analysis.tuningCents = x.getDoubleAttribute ("tuning");
    r.analysis.durationSec = r.info.durationSec;
    return r;
}
} // namespace

// ================================================================== renderer

namespace
{
juce::String stemTag (int mask)
{
    if (mask == FlipSettings::allStems) return {};
    juce::StringArray on, off;
    for (int i = 0; i < kNumStems; ++i)
        ((mask >> i) & 1 ? on : off).add (juce::String (stemName (i)).toLowerCase());
    if (on.isEmpty()) return "silent";
    if (on.size() <= 2) return on.joinIntoString ("+") + " only";
    return "no " + off.joinIntoString ("+");
}

juce::String fileTags (const FlipSettings& f, double sourceBpm, int key)
{
    juce::StringArray tags;
    const double bpm = f.outputBpm (sourceBpm);
    if (bpm > 0) tags.add (Analyzer::formatBpm (std::round (bpm * 10.0) / 10.0) + " BPM");
    if (key >= 0) tags.add (Analyzer::keyShort (shiftedKey (key, f.totalSemitones (sourceBpm))));
    if (f.reverse) tags.add ("rev");
    auto s = tags.isEmpty() ? juce::String() : " [" + tags.joinIntoString (" ") + "]";
    if (auto st = stemTag (f.stemMask); st.isNotEmpty()) s << " (" << st << ")";
    return s;
}

juce::String baseTitle (const GrabInfo& info)
{
    auto title = info.title.isNotEmpty() ? info.title : info.audioFile.getFileNameWithoutExtension();
    if (info.title.isEmpty() && title.endsWithChar (']'))
        title = title.upToLastOccurrenceOf (" [", false, false);
    title = juce::File::createLegalFileName (title).trim();
    if (title.length() > 64) title = title.substring (0, 64).trim();
    return title.isEmpty() ? juce::String ("Crate") : title;
}

bool writeWav (const juce::File& file, const juce::AudioBuffer<float>& buf, double rate)
{
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
    if (! static_cast<juce::FileOutputStream*> (stream.get())->openedOk()) return false;
    juce::WavAudioFormat wav;
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate)
                                                   .withNumChannels (buf.getNumChannels()).withBitsPerSample (24));
    const bool ok = writer != nullptr && writer->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples());
    writer.reset();
    if (! ok) file.deleteFile();
    return ok;
}
} // namespace

// Renders in the background, a moment after the controls stop moving, so the files are ready
// by the time you drag: the flip of the whole beat, and the recorded chop.
class EditRenderer : private juce::Thread
{
public:
    struct Job
    {
        std::shared_ptr<juce::AudioBuffer<float>> audio;
        double rate = 44100.0, sourceBpm = 0.0;
        FlipSettings settings;
        GrabInfo info;
        int key = -1;
        bool wantEdit = false;
        ChopTake take;
        bool quantize = true;
    };

    explicit EditRenderer (CrateProcessor& p) : juce::Thread ("Crate renderer"), owner (p) { startThread(); }
    ~EditRenderer() override { signalThreadShouldExit(); notify(); stopThread (5000); }

    void request (Job j)
    {
        {
            const juce::ScopedLock sl (lock);
            job = std::move (j);
            hasJob = true;
            requestedAt = juce::Time::getMillisecondCounter();
            ++generation;
        }
        notify();
    }

    void cancel()
    {
        const juce::ScopedLock sl (lock);
        hasJob = false;
        ++generation;
    }

    CrateProcessor::RenderResult renderNow (const Job& j) { return render (j, [] { return false; }); }

private:
    static constexpr juce::uint32 kSettleMs = 450;

    void run() override
    {
        while (! threadShouldExit())
        {
            Job j;
            int gen = 0;
            int waitMs = -1;
            {
                const juce::ScopedLock sl (lock);
                if (hasJob)
                {
                    const auto age = juce::Time::getMillisecondCounter() - requestedAt;
                    if (age >= kSettleMs) { j = job; hasJob = false; gen = generation; }
                    else waitMs = (int) (kSettleMs - age);
                }
            }
            if (j.audio == nullptr)
            {
                wait (waitMs);
                continue;
            }

            owner.renderStarted();
            auto stop = [this, gen] { return threadShouldExit() || generation.load() != gen; };
            auto r = render (j, stop);
            if (stop())
            {
                r.editFile.deleteFile();
                r.chopFile.deleteFile();
                continue;
            }
            owner.renderFinished (std::move (r));
        }
    }

    CrateProcessor::RenderResult render (const Job& j, std::function<bool()> stop)
    {
        CrateProcessor::RenderResult r;
        r.settings = j.settings;
        r.takeId = j.take.id;
        r.quantize = j.quantize;
        r.rate = j.rate;
        r.hadEdit = j.wantEdit;
        r.hadChop = ! j.take.empty();

        auto dir = Tools::grabsDir();
        dir.createDirectory();
        const auto title = baseTitle (j.info);
        const auto tags = fileTags (j.settings, j.sourceBpm, j.key);

        if (j.wantEdit)
        {
            juce::AudioBuffer<float> processed;
            const float share = r.hadChop ? 0.7f : 0.95f;
            if (! renderFlip (*j.audio, j.rate, j.settings, j.sourceBpm, processed, stop,
                              [this, share] (float p) { owner.renderProgress (p * share); }))
            {
                if (! stop()) r.error = "Couldn't render.";
                return r;
            }
            auto file = dir.getNonexistentChildFile (title + " (flip)" + tags, ".wav", true);
            if (writeWav (file, processed, j.rate)) r.editFile = file;
            else r.error = "Couldn't save the flipped WAV to " + dir.getFullPathName();
        }

        if (r.hadChop && ! stop())
        {
            // The chop is played through the same sampler you heard, with the pads it was recorded with.
            Sampler::Context ctx;
            ctx.audio = j.audio.get();
            ctx.rate = j.rate;
            ctx.flip = j.settings;
            ctx.sourceBpm = j.sourceBpm;
            auto buf = Sampler::renderTake (ctx, j.take, j.quantize, j.settings.outputBpm (j.sourceBpm), stop);
            if (stop()) return r;
            auto chop = std::make_shared<juce::AudioBuffer<float>> (std::move (buf));
            auto file = dir.getNonexistentChildFile (title + " (chop)" + tags, ".wav", true);
            if (writeWav (file, *chop, j.rate))
            {
                r.chopFile = file;
                r.chopAudio = chop;
                r.chopWave = WaveDetail::make (*chop, j.rate);
            }
            else r.error = "Couldn't save the chop to " + dir.getFullPathName();
        }
        owner.renderProgress (1.0f);
        return r;
    }

    CrateProcessor& owner;
    juce::CriticalSection lock;
    Job job;
    bool hasJob = false;
    juce::uint32 requestedAt = 0;
    std::atomic<int> generation { 0 };
};

// ================================================================== processor

CrateProcessor::CrateProcessor()
    : juce::AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    recEvents.reserve (8192);
    keysNoteDown.fill (-1);
    lastCcValue.fill (0);
    mappings = Mappings::load();
    midiMap.rebuild (mappings);
    renderer = std::make_unique<EditRenderer> (*this);
    startTimerHz (40);
}

CrateProcessor::~CrateProcessor()
{
    stopTimer();
    // Both background jobs report back into this object, so they must finish before anything here is torn down.
    grabber.shutdown();
    renderer.reset();
}

juce::PropertiesFile& CrateProcessor::settings()
{
    if (props == nullptr)
    {
        juce::PropertiesFile::Options o;
        o.applicationName = "Crate";
        o.storageFormat = juce::PropertiesFile::storeAsXML;
        o.millisecondsBeforeSaving = 0; // save straight away (we may be on the grabber thread, where timers don't belong)
        o.processLock = nullptr;
        Tools::crateDir().createDirectory();
        props = std::make_unique<juce::PropertiesFile> (Tools::crateDir().getChildFile ("Crate.settings"), o);
    }
    return *props;
}

bool CrateProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void CrateProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    hostRate = sampleRate > 0 ? sampleRate : 44100.0;
    maxBlock = juce::jmax (64, samplesPerBlock);
    player.prepare (hostRate, maxBlock);
    sampler.prepare (hostRate, maxBlock);
}

// ------------------------------------------------------------------ audio

namespace
{
// The deck and pads as the audio thread sees them this block.
thread_local Sampler::Context* currentContext = nullptr;
}

void CrateProcessor::handlePad (int pad, bool down, int semis, float velocity, int sampleOffset)
{
    auto* ctx = currentContext;
    if (ctx == nullptr || ctx->audio == nullptr) return;

    // pad < 0: Keys mode, which plays the selected pad.
    const bool fromKeys = pad < 0;
    const int keyIndex = juce::jlimit (0, 127, semis + 64);
    if (fromKeys)
    {
        if (down) pad = selectedPad.load();
        else
        {
            pad = keysNoteDown[(size_t) keyIndex];
            keysNoteDown[(size_t) keyIndex] = -1;
        }
    }
    if (pad < 0 || pad >= kNumPads) return;

    auto record = [&] (bool isDown)
    {
        if (recordState.load() != (int) RecordState::recording) return;
        const juce::SpinLock::ScopedTryLockType rl (recLock);
        if (rl.isLocked() && recEvents.size() < recEvents.capacity())
            recEvents.push_back ({ (double) (recClock + sampleOffset) / hostRate, pad, isDown, semis, velocity });
    };

    if (down)
    {
        if ((*ctx->pads)[(size_t) pad].empty()) return;
        if (fromKeys) keysNoteDown[(size_t) keyIndex] = pad;
        else
        {
            // Playing a pad selects it, like Serato (so the knobs and Keys mode follow what you play).
            selectedPad.store (pad);
            selection.store (1 << pad);
        }
        previewing.store (false);
        chopPlaying.store (false);
        sampler.noteOn (*ctx, pad, semis, velocity);

        if (recordState.load() == (int) RecordState::armed)
        {
            recordState.store ((int) RecordState::recording); // the take starts on the first hit
            recClock = -sampleOffset;
        }
        record (true);
        bump();
    }
    else
    {
        sampler.noteOff (*ctx, pad, semis);
        record (false);
    }
}

void CrateProcessor::queueAction (const Target& t, float value)
{
    const auto scope = actionFifo.write (1);
    if (scope.blockSize1 > 0) actionQueue[(size_t) scope.startIndex1] = { t.pack(), value };
    else if (scope.blockSize2 > 0) actionQueue[(size_t) scope.startIndex2] = { t.pack(), value };
}

void CrateProcessor::handleMidi (const juce::MidiMessage& msg, int offset)
{
    const int ch = msg.getChannel();
    if (msg.isNoteOn())
    {
        const int note = msg.getNoteNumber();
        midiData.store ((1 << 16) | (ch << 8) | note);
        ++midiSeq;
        const auto t = midiMap.note (ch, note);
        const float vel = msg.getFloatVelocity();
        if (t.control == Control::pad) handlePad (t.index, true, 0, vel, offset);
        else if (t.valid()) queueAction (t, 1.0f);
        else if (keysMode.load()) handlePad (-1, true, note - 60, vel, offset);   // middle C plays the pad as it is
    }
    else if (msg.isNoteOff())
    {
        const int note = msg.getNoteNumber();
        const auto t = midiMap.note (ch, note);
        if (t.control == Control::pad) handlePad (t.index, false, 0, 0.0f, offset);
        else if (! t.valid()) handlePad (-1, false, note - 60, 0.0f, offset);
    }
    else if (msg.isController())
    {
        const int cc = msg.getControllerNumber(), value = msg.getControllerValue();
        if (cc == 120 || cc == 123) { sampler.allOff (cc == 120); return; }   // all sound off / all notes off
        midiData.store ((2 << 16) | (ch << 8) | cc);
        ++midiSeq;
        const auto t = midiMap.cc (ch, cc);
        const int last = lastCcValue[(size_t) cc];
        lastCcValue[(size_t) cc] = value;
        if (t.control == Control::pad)
        {
            auto& isDown = ccPadDown[(size_t) juce::jlimit (0, kNumPads - 1, t.index)];
            if (value > 0 && ! isDown) { isDown = true; handlePad (t.index, true, 0, value / 127.0f, offset); }
            else if (value == 0 && isDown) { isDown = false; handlePad (t.index, false, 0, 0.0f, offset); }
        }
        else if (t.isContinuous()) queueAction (t, value / 127.0f);
        else if (t.valid() && value >= 64 && last < 64) queueAction (t, 1.0f);
    }
    else if (msg.isAllNotesOff() || msg.isAllSoundOff())
        sampler.allOff (msg.isAllSoundOff());
}

void CrateProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();
    const int total = buffer.getNumSamples();

    bool playing = false;
    double hostSeconds = -1.0;
    if (auto* ph = getPlayHead())
    {
        if (auto pos = ph->getPosition())
        {
            playing = pos->getIsPlaying();
            if (auto b = pos->getBpm()) hostBpm.store (*b);
            if (auto t = pos->getTimeInSeconds()) hostSeconds = *t;
        }
    }
    hostPlaying.store (playing);

    const juce::SpinLock::ScopedTryLockType lock (audioLock);
    if (! lock.isLocked())
    {
        midi.clear();
        return;
    }

    {
        const juce::SpinLock::ScopedTryLockType fl (flipLock);
        if (fl.isLocked())
            audioFlip = flip;
    }
    {
        const juce::SpinLock::ScopedTryLockType pl (padLock);
        if (pl.isLocked())
            audioPads = pads;
    }
    const double srcBpm = audioSourceBpm.load();

    Sampler::Context ctx;
    ctx.audio = audio.get();
    ctx.rate = audioRate;
    ctx.flip = audioFlip;
    ctx.sourceBpm = srcBpm;
    ctx.pads = &audioPads;
    ctx.settings = { (PadMode) padMode.load(), (VoiceMode) voiceMode.load(), velocityOn.load() };
    currentContext = &ctx;

    if (restartPlayer.exchange (false))
    {
        player.restart();
        sampler.allOff (true);
    }

    // ---- The whole beat (preview, or playing along with the DAW). Written first; pads are added on top.
    auto renderTransport = [&]
    {
        if (audio == nullptr || audio->getNumSamples() < 2) return;
        const auto& src = *audio;
        const int len = src.getNumSamples();

        if (audioFlip.reverse != lastAudioReverse)
        {
            // Reversing mirrors the position so the playhead stays on the same moment of the beat.
            lastAudioReverse = audioFlip.reverse;
            playPos = juce::jlimit (0.0, (double) len - 1.0, (double) len - 1.0 - playPos);
            player.restart();
        }

        const double seek = pendingSeek.exchange (-1.0);
        if (seek >= 0.0)
        {
            playPos = juce::jlimit (0.0, (double) len - 1.0, seek * len);
            player.restart();
        }

        const bool follow = followHost.load() && playing && hostSeconds >= 0.0 && ! sampler.isActive();
        if (follow)
        {
            // Where the beat should be at this point of the song, at the flipped tempo.
            const double wanted = hostSeconds * audioRate * audioFlip.tempoRatio (srcBpm);
            if (std::abs (wanted - playPos) > audioRate * 0.03)
            {
                playPos = wanted;
                player.restart();
            }
            if (playPos >= len - 1) { uiPlayPos.store (1.0); return; }
        }
        else if (! previewing.load())
        {
            player.restart();
            uiPlayPos.store (playPos / len);
            return;
        }

        bool more = true;
        for (int start = 0; start < total && more; start += maxBlock)
        {
            const int n = juce::jmin (maxBlock, total - start);
            juce::AudioBuffer<float> view (buffer.getArrayOfWritePointers(), buffer.getNumChannels(), start, n);
            more = player.render (src, audioRate, audioFlip, srcBpm, view, n, playPos);
        }
        if (! more && ! follow)
        {
            previewing.store (false);
            playPos = 0.0;
            player.restart();
        }
        uiPlayPos.store (playPos / len);
    };

    // ---- The recorded chop, when you press its play button.
    auto renderChop = [&]
    {
        if (chopAudio == nullptr || chopAudio->getNumSamples() < 2) { chopPlaying.store (false); return; }
        const auto& c = *chopAudio;
        const double step = chopRate / hostRate;
        for (int i = 0; i < total; ++i)
        {
            if (chopPos >= c.getNumSamples() - 1) { chopPlaying.store (false); chopPos = 0.0; break; }
            const int idx = (int) chopPos;
            const float frac = (float) (chopPos - idx);
            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            {
                const float* s = c.getReadPointer (juce::jmin (ch, c.getNumChannels() - 1));
                buffer.addSample (ch, i, s[idx] + (s[idx + 1] - s[idx]) * frac);
            }
            chopPos += step;
        }
        uiChopPos.store (chopPos / c.getNumSamples());
    };

    if (chopPlaying.load()) renderChop();
    else renderTransport();

    // ---- Pads: hits from the UI land at the start of the block, MIDI at its own sample.
    int rendered = 0;
    auto renderPadsUpTo = [&] (int upTo)
    {
        upTo = juce::jlimit (rendered, total, upTo);
        if (upTo > rendered)
        {
            sampler.render (ctx, buffer, rendered, upTo - rendered);
            rendered = upTo;
        }
    };

    {
        const auto scope = padFifo.read (padFifo.getNumReady());
        auto run = [&] (int start, int count)
        {
            for (int i = 0; i < count; ++i)
            {
                const auto& m = padQueue[(size_t) (start + i)];
                handlePad (m.pad, m.down, m.semitones, m.velocity, 0);
            }
        };
        run (scope.startIndex1, scope.blockSize1);
        run (scope.startIndex2, scope.blockSize2);
    }

    for (const auto m : midi)
    {
        renderPadsUpTo (m.samplePosition);
        handleMidi (m.getMessage(), m.samplePosition);
    }
    midi.clear();
    renderPadsUpTo (total);
    currentContext = nullptr;

    if (recordState.load() == (int) RecordState::recording)
    {
        recClock += total;
        recSeconds.store ((double) recClock / hostRate);
    }

    const int mask = sampler.activeMask();
    if (mask != activeMask.exchange (mask)) bump();
    shownPad.store (sampler.displayPad());
    shownSeconds.store (sampler.displaySeconds());
}
// ------------------------------------------------------------------ jobs

void CrateProcessor::setStatus (Stage stage, float progress, const juce::String& message)
{
    {
        const juce::ScopedLock sl (stateLock);
        status.stage = stage;
        status.progress = progress;
        status.message = message;
        if (stage == Stage::error && stemsState == StemsState::working)
            stemsState = StemsState::failed;
    }
    bump();
}

void CrateProcessor::showMessage (const juce::String& message)
{
    {
        const juce::ScopedLock sl (stateLock);
        if (status.busy()) return;
        status.message = message;
    }
    bump();
}

void CrateProcessor::grabFinished (GrabResult result)
{
    previewing.store (false);
    chopPlaying.store (false);
    const auto detail = result.audio != nullptr ? WaveDetail::make (*result.audio, result.info.sampleRate > 0 ? result.info.sampleRate : 44100.0)
                                                : std::make_shared<const WaveDetail>();

    std::shared_ptr<juce::AudioBuffer<float>> old;
    {
        const juce::SpinLock::ScopedLockType sl (audioLock);
        old = std::move (audio);
        audio = result.audio;
        audioRate = result.info.sampleRate > 0 ? result.info.sampleRate : 44100.0;
        playPos = 0.0;
        restartPlayer.store (true);
    }
    old.reset(); // free the previous beat here, not on the audio thread

    {
        const juce::ScopedLock sl (stateLock);
        const bool sameAsBefore = info.audioFile == result.info.audioFile;
        info = result.info;
        analysis = result.analysis;
        if (! (sameAsBefore && shownBpm > 0.0))
            shownBpm = analysis.bpm;
        wave = detail;
        originalAudio = result.audio;
        originalRate = audioRate;
        originalWave = detail;
        stemSet = StemSet();
        stemsState = StemsState::none;
        audioSourceBpm.store (shownBpm > 0 ? shownBpm : analysis.bpm);
    }

    if (restoringState)
    {
        // Reopening a project: keep its flip, pads and chop, and reuse the WAVs it rendered
        // (the project may point at them).
        restoringState = false;
        {
            const juce::ScopedLock sl (stateLock);
            if (restoredEditFile.existsAsFile())
            {
                editFile = restoredEditFile;
                editSettings = getFlip();
                editState = EditState::ready;
                editDragged = true;
            }
            if (restoredChopFile.existsAsFile() && ! take.empty())
            {
                chopFile = restoredChopFile;
                chopSettings = getFlip();
                chopTakeId = take.id;
                chopQuantize = quantize;
                chopState = EditState::ready;
                chopDragged = true;
            }
        }
        restoredEditFile = restoredChopFile = juce::File();
        requestRender(); // fills in whatever is missing (it skips what's already there)
    }
    else
    {
        // A different beat: untouched flip, fresh pads, no take.
        renderer->cancel();
        dropEdit (true);
        dropChop (true);
        {
            const juce::SpinLock::ScopedLockType fl (flipLock);
            flip = FlipSettings();
        }
        {
            const juce::ScopedLock sl (stateLock);
            take = ChopTake();
            undoStack.clear();
            redoStack.clear();
        }
        restoredPads = false;
    }

    if (! restoredPads)
    {
        // A fresh beat gets its pads filled with Find Samples, like loading a sample in Serato.
        autosetMode = AutosetMode::findSamples;
        autosetPress = 0;
        if (auto a = chopAnalysis())
        {
            AutosetRequest r;
            r.mode = AutosetMode::findSamples;
            setPads (crate::autoset (*a, PadBank(), r));
            autosetPress = 1;
        }
        else setPads (PadBank());
        selectedPad.store (0);
        selection.store (1);
    }
    restoredPads = false;

    {
        const juce::ScopedLock sl (stateLock);
        status.stage = Stage::ready;
        status.progress = 1.0f;
        status.message = result.isNewGrab ? "Saved to Crate Grabs. Play the pads, or drag the waveform into your project."
                                          : "Loaded. Play the pads, or drag the waveform into your project.";
    }
    addToRecent (result.info, result.analysis);
    uiPlayPos.store (0.0);
    bump();
}

void CrateProcessor::grab (const juce::String& text)
{
    const auto url = Grabber::normaliseUrl (text);
    if (url.isEmpty())
    {
        setStatus (Stage::error, 0.0f, "That doesn't look like a link. Copy the YouTube link and try again.");
        return;
    }
    if (! grabber.startGrab (url))
        showMessage ("Hang on, Crate is still working on the last one.");
}

void CrateProcessor::importFile (const juce::File& file)
{
    if (! file.existsAsFile())
        return setStatus (Stage::error, 0.0f, "Can't find " + file.getFileName() + ".");
    if (! grabber.startImport (file))
        showMessage ("Hang on, Crate is still working on the last one.");
}

void CrateProcessor::cancel()
{
    grabber.cancel();
}

void CrateProcessor::updateHelpers()
{
    if (! grabber.startUpdate())
        showMessage ("Hang on, Crate is busy.");
}

void CrateProcessor::reinstallHelpers()
{
    if (grabber.isBusy())
        return showMessage ("Hang on, Crate is busy.");

    // Keep the stems model: it's big and doesn't go stale.
    auto model = Tools::stemsModelFile();
    auto keep = Tools::crateDir().getChildFile ("stems-model.keep");
    if (model.existsAsFile()) model.moveFileTo (keep);
    Tools::toolsDir().deleteRecursively();
    if (keep.existsAsFile())
    {
        Tools::toolsDir().createDirectory();
        keep.moveFileTo (model);
    }
    setStatus (Stage::idle, 0.0f, "Helpers removed. Crate will download fresh copies on your next grab.");
}

void CrateProcessor::reopen (const RecentGrab& item)
{
    if (! grabber.startReopen (item.info, item.analysis))
        showMessage ("Hang on, Crate is busy.");
}

// ------------------------------------------------------------------ stems

void CrateProcessor::splitStems()
{
    juce::File source;
    {
        const juce::ScopedLock sl (stateLock);
        source = info.audioFile;
        if (stemsState == StemsState::ready) return;
    }
    if (! source.existsAsFile())
        return showMessage ("Grab a beat first.");

    if (grabber.startStems (source))
    {
        {
            const juce::ScopedLock sl (stateLock);
            stemsState = StemsState::working;
        }
        bump();
    }
    else
        showMessage ("Hang on, Crate is busy.");
}

void CrateProcessor::stemsFinished (StemSet set)
{
    {
        const juce::ScopedLock sl (stateLock);
        if (set.source != info.audioFile) return; // a different beat was loaded meanwhile
        stemSet = std::move (set);
        stemsState = StemsState::ready;
        status.stage = Stage::ready;
        status.progress = 1.0f;
        status.message = "Stems ready. Click a stem to mute it, right-click to solo it.";
    }
    applyStemMix();
    requestRender();
    bump();
}

void CrateProcessor::applyStemMix()
{
    const int mask = getFlip().stemMask;

    std::shared_ptr<juce::AudioBuffer<float>> next;
    std::shared_ptr<const WaveDetail> nextWave;
    double nextRate = 44100.0;
    StemSet stems;
    {
        const juce::ScopedLock sl (stateLock);
        stems = stemSet;   // shared buffers: cheap to copy, and the mixing below runs without holding the lock
        next = originalAudio;
        nextRate = originalRate;
        nextWave = originalWave;
    }
    if (mask != FlipSettings::allStems && stems.valid())
    {
        int len = std::numeric_limits<int>::max();
        for (const auto& s : stems.stems) len = juce::jmin (len, s->getNumSamples());
        next = std::make_shared<juce::AudioBuffer<float>> (2, juce::jmax (1, len));
        next->clear();
        for (int i = 0; i < kNumStems; ++i)
            if ((mask >> i) & 1)
                for (int ch = 0; ch < 2; ++ch)
                    next->addFrom (ch, 0, *stems.stems[(size_t) i], ch, 0, len);
        nextRate = stems.rate;
        nextWave = WaveDetail::make (*next, nextRate);
    }
    {
        const juce::ScopedLock sl (stateLock);
        wave = nextWave;
    }

    std::shared_ptr<juce::AudioBuffer<float>> old;
    {
        const juce::SpinLock::ScopedLockType sl (audioLock);
        if (audio == next) return;
        playPos = playPos * nextRate / audioRate;  // same moment, new sample rate
        old = std::move (audio);
        audio = next;
        audioRate = nextRate;
        restartPlayer.store (true);
    }
    old.reset();
}

// ------------------------------------------------------------------ pads

void CrateProcessor::padPressed (int pad, bool down, int semis, float velocity)
{
    const auto scope = padFifo.write (1);
    if (scope.blockSize1 > 0) padQueue[(size_t) scope.startIndex1] = { pad, down, semis, velocity };
    else if (scope.blockSize2 > 0) padQueue[(size_t) scope.startIndex2] = { pad, down, semis, velocity };
}

void CrateProcessor::keysNote (int semis, bool down)
{
    padPressed (-1, down, semis, 1.0f);
}

PadBank CrateProcessor::getPads() const
{
    const juce::SpinLock::ScopedLockType pl (padLock);
    return pads;
}

void CrateProcessor::setPads (const PadBank& bank)
{
    {
        const juce::SpinLock::ScopedLockType pl (padLock);
        pads = bank;
    }
    bump();
}

void CrateProcessor::changePads (std::function<void (PadBank&)> edit)
{
    {
        const juce::SpinLock::ScopedLockType pl (padLock);
        edit (pads);
    }
    bump();
}

void CrateProcessor::setCue (int pad, double seconds)
{
    if (pad < 0 || pad >= kNumPads) return;
    double len = 0.0;
    {
        const juce::SpinLock::ScopedLockType sl (audioLock);
        len = audio != nullptr ? audio->getNumSamples() / audioRate : 0.0;
    }
    changePads ([&] (PadBank& b)
    {
        auto& p = b[(size_t) pad];
        if (seconds < 0.0) { p = PadParams(); return; }
        if (p.empty()) p = PadParams();
        p.start = len > 0 ? juce::jlimit (0.0, len - 0.01, seconds) : juce::jmax (0.0, seconds);
        if (p.end >= 0.0 && p.end <= p.start + 0.005) p.end = -1.0;
    });
}

void CrateProcessor::setCueEnd (int pad, double seconds)
{
    if (pad < 0 || pad >= kNumPads) return;
    changePads ([&] (PadBank& b)
    {
        auto& p = b[(size_t) pad];
        if (p.empty()) return;
        p.end = seconds > p.start + 0.005 ? seconds : -1.0;
    });
}

void CrateProcessor::setPadParam (PadParam param, float v)
{
    const int sel = selection.load() | (1 << juce::jlimit (0, kNumPads - 1, selectedPad.load()));
    changePads ([&] (PadBank& b)
    {
        for (int i = 0; i < kNumPads; ++i)
        {
            if (! ((sel >> i) & 1) || b[(size_t) i].empty()) continue;
            auto& p = b[(size_t) i];
            switch (param)
            {
                case PadParam::level:     p.level = juce::jlimit (-40.0f, 6.0f, v); break;
                case PadParam::attack:    p.attack = juce::jlimit (0.0f, 10.0f, v); break;
                case PadParam::release:   p.release = juce::jlimit (0.0f, 10.0f, v); break;
                case PadParam::filter:    p.filter = std::abs (v) < 0.02f ? 0.0f : juce::jlimit (-1.0f, 1.0f, v); break;
                case PadParam::semitones: p.semitones = juce::jlimit (-24, 24, juce::roundToInt (v)); break;
                case PadParam::tempo:     p.tempo = std::abs (v - 1.0f) < 0.004f ? 1.0f : juce::jlimit (0.5f, 2.0f, v); break;
                case PadParam::reverse:   p.reverse = v > 0.5f; break;
                case PadParam::favourite: p.favourite = v > 0.5f; break;
            }
        }
    });
}

void CrateProcessor::deleteSelectedPads()
{
    const int sel = selection.load() | (1 << juce::jlimit (0, kNumPads - 1, selectedPad.load()));
    pushUndo();
    changePads ([&] (PadBank& b)
    {
        for (int i = 0; i < kNumPads; ++i)
            if ((sel >> i) & 1) b[(size_t) i] = PadParams();
    });
}

void CrateProcessor::selectPad (int pad, bool add)
{
    if (pad < 0 || pad >= kNumPads) return;
    if (add)
    {
        int s = selection.load() ^ (1 << pad);
        if (s == 0) s = 1 << pad;
        selection.store (s);
        if ((s >> pad) & 1) selectedPad.store (pad);
        else for (int i = 0; i < kNumPads; ++i) if ((s >> i) & 1) { selectedPad.store (i); break; }
    }
    else
    {
        selection.store (1 << pad);
        selectedPad.store (pad);
    }
    bump();
}

void CrateProcessor::selectAll()
{
    const auto b = getPads();
    int s = 0;
    for (int i = 0; i < kNumPads; ++i) if (! b[(size_t) i].empty()) s |= 1 << i;
    selection.store (s != 0 ? s : 1 << selectedPad.load());
    bump();
}

void CrateProcessor::setPadMode (PadMode m)    { padMode.store ((int) m); bump(); }
void CrateProcessor::setVoiceMode (VoiceMode m) { voiceMode.store ((int) m); bump(); }
void CrateProcessor::setVelocity (bool on)      { velocityOn.store (on); bump(); }
void CrateProcessor::setKeysMode (bool on)      { keysMode.store (on); bump(); }
void CrateProcessor::setKeysOctave (int o)      { keysOctave.store (juce::jlimit (-3, 3, o)); bump(); }

// ------------------------------------------------------------------ autoset

std::shared_ptr<const ChopAnalysis> CrateProcessor::chopAnalysis()
{
    std::shared_ptr<juce::AudioBuffer<float>> a;
    double rate;
    {
        const juce::SpinLock::ScopedLockType sl (audioLock);
        a = audio;
        rate = audioRate;
    }
    if (a == nullptr) return nullptr;
    double bpm;
    {
        const juce::ScopedLock sl (stateLock);
        bpm = shownBpm > 0 ? shownBpm : analysis.bpm;
        if (analysisCache != nullptr && analysisFor == a.get() && std::abs (analysisBpm - bpm) < 1e-6)
            return analysisCache;
    }
    auto fresh = std::make_shared<const ChopAnalysis> (ChopAnalysis::analyse (*a, rate, bpm));
    const juce::ScopedLock sl (stateLock);
    analysisCache = fresh;
    analysisFor = a.get();
    analysisBpm = bpm;
    return fresh;
}

void CrateProcessor::setAutosetMode (AutosetMode m)
{
    autosetMode = m;
    autosetPress = 0;
    bump();
}

void CrateProcessor::setSliceBeats (double beats)
{
    sliceBeats = juce::jlimit (0.25, 16.0, beats);
    if (autosetMode == AutosetMode::slicer) shiftSlicer (0);
    bump();
}

void CrateProcessor::autoset()
{
    auto a = chopAnalysis();
    if (a == nullptr || ! a->valid())
        return showMessage ("Grab a beat first.");

    const auto snap = snapshot();
    AutosetRequest r;
    r.mode = autosetMode;
    r.press = autosetPress++;
    r.sliceBeats = sliceBeats;
    r.selectedPad = selectedPad.load();
    const double axis = getPlayPosition() * snap.lengthSeconds;
    r.playhead = snap.flip.reverse ? snap.lengthSeconds - axis : axis;

    if (r.mode == AutosetMode::keyShift && snap.pads[(size_t) r.selectedPad].empty())
        return showMessage ("Pick a pad with a chop on it first, then Key Shift Pad spreads it across the pads.");

    pushUndo();
    const auto bank = crate::autoset (*a, getPads(), r);
    setPads (bank);
    if (r.mode == AutosetMode::slicer)
        for (const auto& p : bank) if (! p.empty() && ! p.favourite) { slicerStart = p.start; break; }

    int kept = 0;
    for (const auto& p : bank) if (p.favourite && ! p.empty()) ++kept;
    const juce::String keptText = kept > 0 ? " Your " + juce::String (kept) + " starred pad" + (kept == 1 ? " stayed put." : "s stayed put.") : juce::String();
    switch (r.mode)
    {
        case AutosetMode::findSamples: showMessage ((r.press == 0 ? "Found the best spots to sample." : "Another set of samples.") + juce::String (" Press Find again for more.") + keptText); break;
        case AutosetMode::random:      showMessage ("Random chops on the beat. Press again to reroll." + keptText); break;
        case AutosetMode::slicer:      showMessage ("Sliced from the playhead. Use the arrows to move the slices." + keptText); break;
        case AutosetMode::keyShift:    showMessage ("Pad " + juce::String (r.selectedPad + 1) + " is on every pad now, a semitone apart. Pad 9 plays it as it was."); break;
    }
}

void CrateProcessor::shiftSlicer (int direction)
{
    auto a = chopAnalysis();
    if (a == nullptr || ! a->valid()) return;
    const double beat = a->bpm > 0 ? 60.0 / a->bpm : 0.5;
    AutosetRequest r;
    r.mode = AutosetMode::slicer;
    r.sliceBeats = sliceBeats;
    r.playhead = juce::jmax (0.0, slicerStart + direction * sliceBeats * beat);
    pushUndo();
    const auto bank = crate::autoset (*a, getPads(), r);
    setPads (bank);
    for (const auto& p : bank) if (! p.empty() && ! p.favourite) { slicerStart = p.start; break; }
    autosetMode = AutosetMode::slicer;
    bump();
}

// ------------------------------------------------------------------ undo

void CrateProcessor::pushUndo()
{
    const auto now = getPads();
    {
        const juce::ScopedLock sl (stateLock);
        if (! undoStack.empty() && undoStack.back() == now) return;
        undoStack.push_back (now);
        if (undoStack.size() > 100) undoStack.erase (undoStack.begin());
        redoStack.clear();
    }
    bump();
}

void CrateProcessor::undo()
{
    PadBank prev;
    {
        const juce::ScopedLock sl (stateLock);
        if (undoStack.empty()) return;
        prev = undoStack.back();
        undoStack.pop_back();
        redoStack.push_back (getPads());
    }
    setPads (prev);
}

void CrateProcessor::redo()
{
    PadBank next;
    {
        const juce::ScopedLock sl (stateLock);
        if (redoStack.empty()) return;
        next = redoStack.back();
        redoStack.pop_back();
        undoStack.push_back (getPads());
    }
    setPads (next);
}

// ------------------------------------------------------------------ mapping

void CrateProcessor::bind (const Source& s, const Target& t)
{
    mappings.bind (s, t);
    mappings.save();
    midiMap.rebuild (mappings);
    bump();
}

void CrateProcessor::clearMapping (const Target& t)
{
    mappings.clear (t);
    mappings.save();
    midiMap.rebuild (mappings);
    bump();
}

void CrateProcessor::resetMappings()
{
    mappings = Mappings::defaults();
    mappings.save();
    midiMap.rebuild (mappings);
    bump();
}

bool CrateProcessor::lastMidi (int& seq, Source& source) const
{
    const int s = midiSeq.load();
    if (s == seq) return false;
    seq = s;
    const int d = midiData.load();
    source.kind = (d >> 16) == 2 ? Source::Kind::cc : Source::Kind::note;
    source.channel = (d >> 8) & 0xff;
    source.number = d & 0x7f;
    return true;
}

void CrateProcessor::dispatchMidiActions()
{
    // Knob moves are squashed to the latest value per control; button presses all run.
    std::vector<std::pair<Target, float>> todo;
    const auto scope = actionFifo.read (actionFifo.getNumReady());
    auto collect = [&] (int start, int count)
    {
        for (int i = 0; i < count; ++i)
        {
            const auto& m = actionQueue[(size_t) (start + i)];
            const auto t = Target::unpack (m.target);
            if (t.isContinuous())
            {
                bool replaced = false;
                for (auto& x : todo) if (x.first == t) { x.second = m.value; replaced = true; }
                if (replaced) continue;
            }
            todo.push_back ({ t, m.value });
        }
    };
    collect (scope.startIndex1, scope.blockSize1);
    collect (scope.startIndex2, scope.blockSize2);
    for (const auto& x : todo) perform (x.first, x.second);
}

void CrateProcessor::changeFlipFor (std::function<void (FlipSettings&, double)> edit)
{
    auto f = getFlip();
    double src;
    {
        const juce::ScopedLock sl (stateLock);
        src = shownBpm > 0 ? shownBpm : analysis.bpm;
    }
    edit (f, src);
    setFlip (f);
}

void CrateProcessor::perform (const Target& t, float v)
{
    static juce::uint32 lastKnobTime = 0;
    static Target lastKnob;
    auto knobUndo = [&]
    {
        const auto now = juce::Time::getMillisecondCounter();
        if (lastKnob != t || now - lastKnobTime > 1000) pushUndo();
        lastKnob = t;
        lastKnobTime = now;
    };
    const auto snap = snapshot();
    const auto& sel = snap.pads[(size_t) juce::jlimit (0, kNumPads - 1, snap.selectedPad)];

    switch (t.control)
    {
        case Control::none: case Control::count: break;
        case Control::pad:         padPressed (t.index, v > 0.5f); break;
        case Control::play:        setPreviewPlaying (! isPreviewPlaying()); break;
        case Control::playAlong:   setFollowHost (! getFollowHost()); break;
        case Control::record:      toggleRecord(); break;
        case Control::clearTake:   clearTake(); break;
        case Control::playChop:    if (snap.chopState == EditState::ready) setChopPlaying (! isChopPlaying()); break;
        case Control::quantize:    setQuantize (! snap.quantize); break;
        case Control::padMode:     setPadMode (snap.sampler.mode == PadMode::hold ? PadMode::oneShot : PadMode::hold); break;
        case Control::voiceMode:   setVoiceMode (snap.sampler.voices == VoiceMode::mono ? VoiceMode::poly : VoiceMode::mono); break;
        case Control::velocity:    setVelocity (! snap.sampler.velocity); break;
        case Control::keysMode:    setKeysMode (! snap.keysMode); break;
        case Control::octaveDown:  setKeysOctave (snap.keysOctave - 1); break;
        case Control::octaveUp:    setKeysOctave (snap.keysOctave + 1); break;
        case Control::findSamples: autoset(); break;
        case Control::slicerLeft:  shiftSlicer (-1); break;
        case Control::slicerRight: shiftSlicer (1); break;
        case Control::undo:        undo(); break;
        case Control::redo:        redo(); break;

        case Control::key:
        {
            const int semis = juce::roundToInt (v * 24.0f - 12.0f);
            changeFlipFor ([semis] (FlipSettings& f, double src)
            {
                if (f.keyLock) f.semitones = semis;
                else if (src > 0) f.targetBpm = semis == 0 ? 0.0 : src * std::pow (2.0, semis / 12.0);
            });
            break;
        }
        case Control::keyUp:
        case Control::keyDown:
        {
            const int d = t.control == Control::keyUp ? 1 : -1;
            changeFlipFor ([d] (FlipSettings& f, double src)
            {
                if (f.keyLock) f.semitones += d;
                else if (src > 0) f.targetBpm = f.outputBpm (src) * std::pow (2.0, d / 12.0);
            });
            break;
        }
        case Control::detune:
        {
            const int cents = juce::roundToInt (v * 100.0f - 50.0f);
            changeFlipFor ([cents] (FlipSettings& f, double) { if (f.keyLock) f.cents = cents; });
            break;
        }
        case Control::tempo:
            changeFlipFor ([v] (FlipSettings& f, double src)
            {
                if (src <= 0) return;
                f.targetBpm = std::abs (v - 0.5f) < 0.008f ? 0.0 : std::round (src * (0.75 + 0.5 * v));   // +/-25%, whole BPMs
            });
            break;
        case Control::tempoUp:
        case Control::tempoDown:
        {
            const double d = t.control == Control::tempoUp ? 1.0 : -1.0;
            changeFlipFor ([d] (FlipSettings& f, double src) { if (src > 0) f.targetBpm = std::round (f.outputBpm (src)) + d; });
            break;
        }
        case Control::sync:
        {
            const double host = getHostBpm();
            if (host <= 0) { showMessage ("Your DAW hasn't sent a tempo yet. Press play once, then hit SYNC."); break; }
            changeFlipFor ([host] (FlipSettings& f, double) { f.targetBpm = host; });
            break;
        }
        case Control::tempoDouble: changeFlipFor ([] (FlipSettings& f, double src) { if (src > 0) f.targetBpm = f.outputBpm (src) * 2.0; }); break;
        case Control::tempoHalf:   changeFlipFor ([] (FlipSettings& f, double src) { if (src > 0) f.targetBpm = f.outputBpm (src) / 2.0; }); break;
        case Control::keyLock:     changeFlipFor ([] (FlipSettings& f, double) { f.keyLock = ! f.keyLock; f.semitones = 0; f.cents = 0; }); break;
        case Control::reverse:     changeFlipFor ([] (FlipSettings& f, double) { f.reverse = ! f.reverse; }); break;
        case Control::resetFlip:   changeFlipFor ([] (FlipSettings& f, double) { const int m = f.stemMask; f = FlipSettings(); f.stemMask = m; }); break;
        case Control::stem:
            if (snap.stemsState == StemsState::ready)
                changeFlipFor ([i = t.index] (FlipSettings& f, double) { f.stemMask ^= (1 << juce::jlimit (0, kNumStems - 1, i)); });
            else showMessage ("Split the stems first.");
            break;

        case Control::padLevel:   knobUndo(); setPadParam (PadParam::level, -40.0f + v * 46.0f); break;
        case Control::padAttack:  knobUndo(); setPadParam (PadParam::attack, 10.0f * v * v * v); break;
        case Control::padRelease: knobUndo(); setPadParam (PadParam::release, 10.0f * v * v * v); break;
        case Control::padFilter:  knobUndo(); setPadParam (PadParam::filter, v * 2.0f - 1.0f); break;
        case Control::padKey:     knobUndo(); setPadParam (PadParam::semitones, (float) juce::roundToInt (v * 48.0f - 24.0f)); break;
        case Control::padTempo:   knobUndo(); setPadParam (PadParam::tempo, 0.5f * std::pow (4.0f, v)); break;
        case Control::padReverse:   pushUndo(); setPadParam (PadParam::reverse, sel.reverse ? 0.0f : 1.0f); break;
        case Control::padFavourite: pushUndo(); setPadParam (PadParam::favourite, sel.favourite ? 0.0f : 1.0f); break;
    }
}

// ------------------------------------------------------------------ recording

void CrateProcessor::toggleRecord()
{
    const auto rs = (RecordState) recordState.load();
    if (rs == RecordState::off)
    {
        {
            const juce::SpinLock::ScopedLockType rl (recLock);
            recEvents.clear();
        }
        recSeconds.store (0.0);
        recordState.store ((int) RecordState::armed);
        showMessage ("Recording starts on your first pad hit.");
        bump();
        return;
    }

    recordState.store ((int) RecordState::off);
    if (rs == RecordState::armed)
    {
        showMessage ("Nothing recorded.");
        bump();
        return;
    }

    ChopTake t;
    {
        const juce::SpinLock::ScopedLockType rl (recLock);
        t.events = recEvents;
    }
    t.length = recSeconds.load();
    t.id = nextTakeId++;
    t.pads = getPads();
    t.settings = { (PadMode) padMode.load(), (VoiceMode) voiceMode.load(), velocityOn.load() };
    if (t.empty())
    {
        showMessage ("Nothing recorded.");
        bump();
        return;
    }

    {
        const juce::ScopedLock sl (stateLock);
        take = std::move (t);
    }
    dropChop (true);
    requestRender();
    showMessage ("Rendering your chop...");
    bump();
}

void CrateProcessor::setQuantize (bool q)
{
    {
        const juce::ScopedLock sl (stateLock);
        quantize = q;
    }
    requestRender();
    bump();
}

void CrateProcessor::clearTake()
{
    {
        const juce::ScopedLock sl (stateLock);
        take = ChopTake();
    }
    chopPlaying.store (false);
    dropChop (true);
    requestRender();
    bump();
}

void CrateProcessor::setChopPlaying (bool shouldPlay)
{
    if (shouldPlay)
    {
        {
            const juce::SpinLock::ScopedLockType sl (audioLock);
            chopPos = 0.0;
        }
        previewing.store (false);
    }
    chopPlaying.store (shouldPlay);
    bump();
}

// ------------------------------------------------------------------ recent

juce::Array<RecentGrab> CrateProcessor::getRecent() const
{
    juce::Array<RecentGrab> out;
    auto* self = const_cast<CrateProcessor*> (this);
    if (auto xml = self->settings().getXmlValue ("recent"))
        for (auto* e : xml->getChildIterator())
            out.add (fromXml (*e));
    return out;
}

double CrateProcessor::getUiScale()
{
    return settings().getDoubleValue ("uiScale", 0.0);
}

void CrateProcessor::setUiScale (double scale)
{
    settings().setValue ("uiScale", scale);
    settings().saveIfNeeded();
}

void CrateProcessor::addToRecent (const GrabInfo& i, const Analysis& a)
{
    juce::XmlElement list ("recent");
    list.addChildElement (toXml (i, a).release());

    for (const auto& r : getRecent())
        if (r.info.audioFile != i.audioFile && list.getNumChildElements() < kMaxRecent)
            list.addChildElement (toXml (r.info, r.analysis).release());

    settings().setValue ("recent", &list);
    settings().saveIfNeeded();
}

// ------------------------------------------------------------------ editor API

Snapshot CrateProcessor::snapshot() const
{
    Snapshot s;
    {
        const juce::ScopedLock sl (stateLock);
        s.status = status;
        s.info = info;
        s.analysis = analysis;
        s.shownBpm = shownBpm;
        s.wave = wave;
        s.editState = editState;
        s.editProgress = renderProgressValue;
        s.editFile = editFile;
        s.stemsState = stemsState;
        s.quantize = quantize;
        s.hasTake = ! take.empty();
        s.chopState = chopState;
        s.chopFile = chopFile;
        s.chopWave = chopWave;
        s.autosetMode = autosetMode;
        s.sliceBeats = sliceBeats;
        s.canUndo = ! undoStack.empty();
        s.canRedo = ! redoStack.empty();
        if (analysisCache != nullptr && analysisCache->bpm > 0) s.firstBeat = analysisCache->firstBeat;
    }
    {
        const juce::SpinLock::ScopedLockType sl (audioLock);
        s.lengthSeconds = audio != nullptr ? audio->getNumSamples() / audioRate : 0.0;
        s.chopSeconds = chopAudio != nullptr ? chopAudio->getNumSamples() / chopRate : 0.0;
    }
    s.pads = getPads();
    s.sampler = { (PadMode) padMode.load(), (VoiceMode) voiceMode.load(), velocityOn.load() };
    s.selectedPad = selectedPad.load();
    s.selection = selection.load() | (1 << juce::jlimit (0, kNumPads - 1, s.selectedPad));
    s.keysMode = keysMode.load();
    s.keysOctave = keysOctave.load();
    s.activeMask = activeMask.load();
    s.recordState = (RecordState) recordState.load();
    s.recordSeconds = recSeconds.load();
    s.version = version.load();
    s.flip = getFlip();
    return s;
}

void CrateProcessor::setPreviewPlaying (bool shouldPlay)
{
    if (shouldPlay) chopPlaying.store (false);
    previewing.store (shouldPlay);
    bump();
}

double CrateProcessor::getPlayPosition() const
{
    return juce::jlimit (0.0, 1.0, uiPlayPos.load());
}

void CrateProcessor::seek (double proportion)
{
    pendingSeek.store (juce::jlimit (0.0, 1.0, proportion));
    uiPlayPos.store (proportion);
}

void CrateProcessor::setShownBpm (double bpm)
{
    double old = 0.0;
    {
        const juce::ScopedLock sl (stateLock);
        old = shownBpm > 0 ? shownBpm : analysis.bpm;
        shownBpm = bpm;
        audioSourceBpm.store (bpm);
    }

    // Relabelling the source tempo (70 vs 140) shouldn't change how fast the flip plays.
    auto f = getFlip();
    if (f.targetBpm > 0 && old > 0)
    {
        f.targetBpm *= bpm / old;
        setFlip (f);
    }
    bump();
}

// ------------------------------------------------------------------ flip

FlipSettings CrateProcessor::getFlip() const
{
    const juce::SpinLock::ScopedLockType fl (flipLock);
    return flip;
}

void CrateProcessor::setFlip (const FlipSettings& wanted)
{
    auto f = wanted;
    f.semitones = juce::jlimit (-12, 12, f.semitones);
    f.cents = juce::jlimit (-50, 50, f.cents);
    f.stemMask &= FlipSettings::allStems;

    double src = 0.0;
    {
        const juce::ScopedLock sl (stateLock);
        src = shownBpm > 0 ? shownBpm : analysis.bpm;
    }
    if (src <= 0 || f.targetBpm <= 0)
        f.targetBpm = 0.0;
    else
    {
        f.targetBpm = juce::jlimit (src * FlipSettings::minRatio, src * FlipSettings::maxRatio, f.targetBpm);
        if (std::abs (f.targetBpm - src) < 1e-6) f.targetBpm = 0.0;
    }

    int oldMask;
    {
        const juce::SpinLock::ScopedLockType fl (flipLock);
        oldMask = flip.stemMask;
        flip = f;
    }
    if (oldMask != f.stemMask)
        applyStemMix();

    requestRender();
    bump();
}

void CrateProcessor::dropEdit (bool deleteFileIfUnused)
{
    const juce::ScopedLock sl (stateLock);
    if (deleteFileIfUnused && ! editDragged && editFile.existsAsFile())
        editFile.deleteFile();
    editFile = juce::File();
    editDragged = false;
    editState = EditState::none;
}

void CrateProcessor::dropChop (bool deleteFileIfUnused)
{
    {
        const juce::ScopedLock sl (stateLock);
        if (deleteFileIfUnused && ! chopDragged && chopFile.existsAsFile())
            chopFile.deleteFile();
        chopFile = juce::File();
        chopDragged = false;
        chopState = EditState::none;
        chopWave = nullptr;
    }
    chopPlaying.store (false);
    std::shared_ptr<juce::AudioBuffer<float>> old;
    {
        const juce::SpinLock::ScopedLockType sl (audioLock);
        old = std::move (chopAudio);
        chopPos = 0.0;
    }
}

void CrateProcessor::requestRender()
{
    const auto f = getFlip();

    EditRenderer::Job job;
    bool editCurrent = false, chopCurrent = false;
    {
        const juce::ScopedLock sl (stateLock);
        job.sourceBpm = shownBpm > 0 ? shownBpm : analysis.bpm;
        job.info = info;
        job.key = analysis.key;
        job.settings = f;
        job.take = take;
        job.quantize = quantize;

        editCurrent = editState == EditState::ready && editSettings.sameAs (f) && editFile.existsAsFile();
        chopCurrent = chopState == EditState::ready && chopSettings.sameAs (f) && chopTakeId == take.id
                      && chopQuantize == quantize && chopFile.existsAsFile();
    }
    {
        const juce::SpinLock::ScopedLockType sl (audioLock);
        job.audio = audio;
        job.rate = audioRate;
    }

    const bool needEdit = ! f.isNeutral (job.sourceBpm);
    const bool needChop = ! job.take.empty();

    if (! needEdit) dropEdit (true);
    else if (! editCurrent) dropEdit (true);
    if (! needChop) dropChop (true);
    else if (! chopCurrent) dropChop (true);

    job.wantEdit = needEdit && ! editCurrent;
    if (! (needChop && ! chopCurrent)) job.take = ChopTake();

    if (job.audio == nullptr || (! job.wantEdit && job.take.empty()))
    {
        renderer->cancel();
        return;
    }

    {
        const juce::ScopedLock sl (stateLock);
        if (job.wantEdit) editState = EditState::waiting;
        if (! job.take.empty()) chopState = EditState::waiting;
    }
    renderer->request (std::move (job));
}

void CrateProcessor::renderStarted()
{
    {
        const juce::ScopedLock sl (stateLock);
        if (editState == EditState::waiting) editState = EditState::rendering;
        if (chopState == EditState::waiting) chopState = EditState::rendering;
        renderProgressValue = 0.0f;
    }
    bump();
}

void CrateProcessor::renderProgress (float p)
{
    {
        const juce::ScopedLock sl (stateLock);
        renderProgressValue = p;
    }
    bump();
}

void CrateProcessor::renderFinished (RenderResult r)
{
    const auto f = getFlip();
    {
        const juce::ScopedLock sl (stateLock);
        if (! r.settings.sameAs (f))
        {
            // The knobs moved on while we were rendering.
            r.editFile.deleteFile();
            r.chopFile.deleteFile();
            return;
        }

        if (r.hadEdit)
        {
            if (r.editFile.existsAsFile())
            {
                editFile = r.editFile;
                editSettings = r.settings;
                editDragged = false;
                editState = EditState::ready;
            }
            else editState = EditState::failed;
        }

        if (r.hadChop)
        {
            if (r.takeId != take.id || r.quantize != quantize)
                r.chopFile.deleteFile();
            else if (r.chopFile.existsAsFile())
            {
                chopFile = r.chopFile;
                chopSettings = r.settings;
                chopTakeId = r.takeId;
                chopQuantize = r.quantize;
                chopDragged = false;
                chopState = EditState::ready;
                chopWave = r.chopWave;
                if (! status.busy()) status.message = "Chop ready. Drag it from the CHOP lane.";
            }
            else chopState = EditState::failed;
        }

        if (r.error.isNotEmpty() && ! status.busy())
            status.message = r.error;
    }

    if (r.chopAudio != nullptr)
    {
        const juce::SpinLock::ScopedLockType sl (audioLock);
        std::swap (chopAudio, r.chopAudio);
        chopRate = r.rate;
        chopPos = 0.0;
    }
    r.chopAudio.reset();
    bump();
}

juce::File CrateProcessor::getDragFile()
{
    const auto f = getFlip();
    {
        const juce::ScopedLock sl (stateLock);
        const double src = shownBpm > 0 ? shownBpm : analysis.bpm;
        if (f.isNeutral (src))
            return info.audioFile;

        if (editState == EditState::ready && editSettings.sameAs (f) && editFile.existsAsFile())
        {
            editDragged = true; // your project may now point at it, so Crate won't delete it
            return editFile;
        }
    }
    showMessage ("Still rendering your flip. Try the drag again in a second.");
    return {};
}

juce::File CrateProcessor::getChopDragFile()
{
    {
        const juce::ScopedLock sl (stateLock);
        if (chopState == EditState::ready && chopFile.existsAsFile())
        {
            chopDragged = true;
            return chopFile;
        }
        if (take.empty())
            return {};
    }
    showMessage ("Still rendering your chop. Try the drag again in a second.");
    return {};
}

void CrateProcessor::renderNow()
{
    requestRender();
    EditRenderer::Job job;
    {
        const juce::ScopedLock sl (stateLock);
        job.sourceBpm = shownBpm > 0 ? shownBpm : analysis.bpm;
        job.info = info;
        job.key = analysis.key;
        job.take = take;
        job.quantize = quantize;
    }
    {
        const juce::SpinLock::ScopedLockType sl (audioLock);
        job.audio = audio;
        job.rate = audioRate;
    }
    job.settings = getFlip();
    job.wantEdit = ! job.settings.isNeutral (job.sourceBpm);
    if (job.audio == nullptr) return;

    renderer->cancel();
    auto r = renderer->renderNow (job);
    renderFinished (std::move (r));
}

// ------------------------------------------------------------------ state

namespace
{
void writePads (juce::XmlElement& parent, const PadBank& bank, const juce::String& tag)
{
    auto* x = parent.createNewChildElement (tag);
    for (int i = 0; i < kNumPads; ++i)
    {
        const auto& p = bank[(size_t) i];
        auto* e = x->createNewChildElement ("pad");
        e->setAttribute ("i", i);
        e->setAttribute ("start", p.start);
        e->setAttribute ("end", p.end);
        e->setAttribute ("level", p.level);
        e->setAttribute ("attack", p.attack);
        e->setAttribute ("release", p.release);
        e->setAttribute ("semis", p.semitones);
        e->setAttribute ("tempo", p.tempo);
        e->setAttribute ("filter", p.filter);
        e->setAttribute ("reverse", p.reverse);
        e->setAttribute ("fav", p.favourite);
    }
}

PadBank readPads (const juce::XmlElement& x)
{
    PadBank b;
    for (auto* e : x.getChildIterator())
    {
        const int i = e->getIntAttribute ("i", -1);
        if (i < 0 || i >= kNumPads) continue;
        auto& p = b[(size_t) i];
        p.start = e->getDoubleAttribute ("start", -1.0);
        p.end = e->getDoubleAttribute ("end", -1.0);
        p.level = (float) e->getDoubleAttribute ("level", 0.0);
        p.attack = (float) e->getDoubleAttribute ("attack", 0.0);
        p.release = (float) e->getDoubleAttribute ("release", 0.0);
        p.semitones = e->getIntAttribute ("semis", 0);
        p.tempo = (float) e->getDoubleAttribute ("tempo", 1.0);
        p.filter = (float) e->getDoubleAttribute ("filter", 0.0);
        p.reverse = e->getBoolAttribute ("reverse", false);
        p.favourite = e->getBoolAttribute ("fav", false);
    }
    return b;
}
} // namespace

void CrateProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::XmlElement root ("Crate");
    root.setAttribute ("version", 3);
    root.setAttribute ("follow", followHost.load());
    root.setAttribute ("padMode", padMode.load());
    root.setAttribute ("voiceMode", voiceMode.load());
    root.setAttribute ("velocity", velocityOn.load());
    root.setAttribute ("keysMode", keysMode.load());
    root.setAttribute ("keysOctave", keysOctave.load());
    root.setAttribute ("selected", selectedPad.load());
    {
        const juce::ScopedLock sl (stateLock);
        root.setAttribute ("shownBpm", shownBpm);
        root.setAttribute ("quantize", quantize);
        root.setAttribute ("autoset", (int) autosetMode);
        root.setAttribute ("sliceBeats", sliceBeats);
        if (info.audioFile != juce::File())
            root.addChildElement (toXml (info, analysis).release());
        if (editState == EditState::ready)
            root.setAttribute ("editFile", editFile.getFullPathName());
        if (chopState == EditState::ready)
            root.setAttribute ("chopFile", chopFile.getFullPathName());

        if (! take.empty())
        {
            auto* t = root.createNewChildElement ("take");
            t->setAttribute ("length", take.length);
            t->setAttribute ("id", take.id);
            t->setAttribute ("padMode", (int) take.settings.mode);
            t->setAttribute ("voiceMode", (int) take.settings.voices);
            t->setAttribute ("velocity", take.settings.velocity);
            writePads (*t, take.pads, "pads");
            auto* hits = t->createNewChildElement ("hits");
            for (const auto& e : take.events)
            {
                auto* x = hits->createNewChildElement ("hit");
                x->setAttribute ("t", e.time);
                x->setAttribute ("pad", e.pad);
                x->setAttribute ("down", e.down);
                x->setAttribute ("semis", e.semitones);
                x->setAttribute ("vel", e.velocity);
            }
        }
    }

    writePads (root, getPads(), "pads");

    const auto f = getFlip();
    auto* x = root.createNewChildElement ("flip");
    x->setAttribute ("semitones", f.semitones);
    x->setAttribute ("cents", f.cents);
    x->setAttribute ("targetBpm", f.targetBpm);
    x->setAttribute ("keyLock", f.keyLock);
    x->setAttribute ("reverse", f.reverse);
    x->setAttribute ("stems", f.stemMask);
    copyXmlToBinary (root, destData);
}

void CrateProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName ("Crate"))
        return;

    followHost.store (xml->getBoolAttribute ("follow", false));
    padMode.store (xml->getIntAttribute ("padMode", (int) PadMode::hold));
    voiceMode.store (xml->getIntAttribute ("voiceMode", (int) VoiceMode::mono));
    velocityOn.store (xml->getBoolAttribute ("velocity", false));
    keysMode.store (xml->getBoolAttribute ("keysMode", false));
    keysOctave.store (xml->getIntAttribute ("keysOctave", 0));
    const int sel = juce::jlimit (0, kNumPads - 1, xml->getIntAttribute ("selected", 0));
    selectedPad.store (sel);
    selection.store (1 << sel);

    if (auto* x = xml->getChildByName ("flip"))
    {
        FlipSettings f;
        f.semitones = x->getIntAttribute ("semitones");
        f.cents = x->getIntAttribute ("cents");
        f.targetBpm = x->getDoubleAttribute ("targetBpm");
        f.keyLock = x->getBoolAttribute ("keyLock", true);
        f.reverse = x->getBoolAttribute ("reverse", false);
        f.stemMask = x->getIntAttribute ("stems", FlipSettings::allStems);
        const juce::SpinLock::ScopedLockType fl (flipLock);
        flip = f;
    }

    PadBank bank;
    if (auto* p = xml->getChildByName ("pads"))
    {
        bank = readPads (*p);
        restoredPads = true;
    }
    else if (auto* c = xml->getChildByName ("cues"))   // Crate 0.3
    {
        for (int i = 0; i < kNumPads; ++i)
            bank[(size_t) i].start = c->getDoubleAttribute ("p" + juce::String (i), -1.0);
        restoredPads = true;
    }
    setPads (bank);

    {
        const juce::ScopedLock sl (stateLock);
        quantize = xml->getBoolAttribute ("quantize", true);
        autosetMode = (AutosetMode) juce::jlimit (0, 3, xml->getIntAttribute ("autoset", 0));
        sliceBeats = xml->getDoubleAttribute ("sliceBeats", 4.0);
        undoStack.clear();
        redoStack.clear();
        take = ChopTake();
        if (auto* t = xml->getChildByName ("take"))
        {
            take.length = t->getDoubleAttribute ("length");
            take.id = t->getIntAttribute ("id", 1);
            nextTakeId = take.id + 1;
            take.settings.mode = (PadMode) t->getIntAttribute ("padMode", padMode.load());
            take.settings.voices = (VoiceMode) t->getIntAttribute ("voiceMode", (int) VoiceMode::mono);
            take.settings.velocity = t->getBoolAttribute ("velocity", false);
            take.pads = t->getChildByName ("pads") != nullptr ? readPads (*t->getChildByName ("pads")) : bank;
            const auto* hits = t->getChildByName ("hits");
            for (auto* h : (hits != nullptr ? *hits : *t).getChildIterator())
                if (h->hasTagName ("hit"))
                    take.events.push_back ({ h->getDoubleAttribute ("t"), h->getIntAttribute ("pad"), h->getBoolAttribute ("down"),
                                             h->getIntAttribute ("semis", 0), (float) h->getDoubleAttribute ("vel", 1.0) });
        }
    }
    if (auto path = xml->getStringAttribute ("editFile"); juce::File::isAbsolutePath (path))
        restoredEditFile = juce::File (path);
    if (auto path = xml->getStringAttribute ("chopFile"); juce::File::isAbsolutePath (path))
        restoredChopFile = juce::File (path);

    if (auto* g = xml->getChildByName ("grab"))
    {
        auto r = fromXml (*g);
        {
            const juce::ScopedLock sl (stateLock);
            info = r.info;
            analysis = r.analysis;
            shownBpm = xml->getDoubleAttribute ("shownBpm", r.analysis.bpm);
            audioSourceBpm.store (shownBpm);
        }
        bump();
        if (r.info.audioFile.existsAsFile())
        {
            restoringState = true;
            grabber.startReopen (r.info, r.analysis);
        }
        else
            setStatus (Stage::error, 0.0f, "Can't find " + r.info.audioFile.getFileName() + ". Grab it again from the link.");
    }
}

juce::AudioProcessorEditor* CrateProcessor::createEditor()
{
    return new CrateEditor (*this);
}

} // namespace crate

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new crate::CrateProcessor();
}
