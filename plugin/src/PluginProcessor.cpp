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
    ~EditRenderer() override { stopThread (10000); }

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

        juce::AudioBuffer<float> processed;
        if (! renderFlip (*j.audio, j.rate, j.settings, j.sourceBpm, processed, stop,
                          [this] (float p) { owner.renderProgress (p * 0.9f); }))
        {
            if (! stop()) r.error = "Couldn't render.";
            return r;
        }

        auto dir = Tools::grabsDir();
        dir.createDirectory();
        const auto title = baseTitle (j.info);
        const auto tags = fileTags (j.settings, j.sourceBpm, j.key);

        if (j.wantEdit)
        {
            auto file = dir.getNonexistentChildFile (title + " (flip)" + tags, ".wav", true);
            if (writeWav (file, processed, j.rate)) r.editFile = file;
            else r.error = "Couldn't save the flipped WAV to " + dir.getFullPathName();
        }

        if (r.hadChop && ! stop())
        {
            auto chop = std::make_shared<juce::AudioBuffer<float>> (
                assembleChop (processed, j.rate, j.settings.tempoRatio (j.sourceBpm), j.take, j.quantize, j.settings.outputBpm (j.sourceBpm)));
            auto file = dir.getNonexistentChildFile (title + " (chop)" + tags, ".wav", true);
            if (writeWav (file, *chop, j.rate))
            {
                r.chopFile = file;
                r.chopAudio = chop;
                r.chopPeaks = std::make_shared<const std::vector<float>> (computePeaks (*chop, 1400));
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
    for (auto& c : cues) c.store (-1.0);
    recEvents.reserve (8192);
    renderer = std::make_unique<EditRenderer> (*this);
}

CrateProcessor::~CrateProcessor()
{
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
}

// ------------------------------------------------------------------ audio

double CrateProcessor::axisOf (double cueSeconds) const
{
    const double lenSec = audio != nullptr ? audio->getNumSamples() / audioRate : 0.0;
    return audioFlip.reverse ? lenSec - cueSeconds : cueSeconds;
}

void CrateProcessor::handlePad (int pad, bool down, int sampleOffset)
{
    if (pad < 0 || pad >= kNumPads || audio == nullptr) return;
    const auto mode = (PadMode) padMode.load();

    auto record = [&] (const PadEvent& e)
    {
        const juce::SpinLock::ScopedTryLockType rl (recLock);
        if (rl.isLocked() && recEvents.size() < recEvents.capacity())
            recEvents.push_back (e);
    };

    if (down)
    {
        const double cue = cues[(size_t) pad].load();
        if (cue < 0.0) return;

        const double axis = axisOf (cue);
        playPos = juce::jmax (0.0, axis * audioRate);
        player.restart();
        previewing.store (true);
        chopPlaying.store (false);
        midiNote = -1;
        activePad.store (pad);

        // One-shot plays on to the next chop point along the way it's playing.
        padEndAxis = -1.0;
        if (mode == PadMode::oneShot)
            for (int i = 0; i < kNumPads; ++i)
            {
                const double c = cues[(size_t) i].load();
                if (c < 0.0) continue;
                const double a = axisOf (c);
                if (a > axis + 0.01 && (padEndAxis < 0.0 || a < padEndAxis)) padEndAxis = a;
            }

        const int rs = recordState.load();
        if (rs == (int) RecordState::armed)
        {
            recordState.store ((int) RecordState::recording); // the take starts on the first hit
            recClock = -sampleOffset;
        }
        if (recordState.load() == (int) RecordState::recording)
            record ({ (double) (recClock + sampleOffset) / hostRate, pad, true, axis, padEndAxis });
    }
    else if (activePad.load() == pad && mode == PadMode::hold)
    {
        previewing.store (false);
        activePad.store (-1);
        if (recordState.load() == (int) RecordState::recording)
            record ({ (double) (recClock + sampleOffset) / hostRate, pad, false, 0.0, -1.0 });
    }
}

void CrateProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();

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
    const double srcBpm = audioSourceBpm.load();

    if (restartPlayer.exchange (false))
        player.restart();

    // Pads from the UI.
    {
        const auto scope = padFifo.read (padFifo.getNumReady());
        for (int i = 0; i < scope.blockSize1; ++i) handlePad (padQueue[(size_t) (scope.startIndex1 + i)].first, padQueue[(size_t) (scope.startIndex1 + i)].second, 0);
        for (int i = 0; i < scope.blockSize2; ++i) handlePad (padQueue[(size_t) (scope.startIndex2 + i)].first, padQueue[(size_t) (scope.startIndex2 + i)].second, 0);
    }

    // MIDI: C3 and up (notes 48-63) play pads 1-16, anything else plays the beat from the top.
    for (const auto m : midi)
    {
        const auto msg = m.getMessage();
        const int note = msg.getNoteNumber();
        const bool isPadNote = note >= 48 && note < 48 + kNumPads;
        if (msg.isNoteOn())
        {
            if (isPadNote) handlePad (note - 48, true, m.samplePosition);
            else
            {
                pendingSeek.store (0.0);
                previewing.store (true);
                chopPlaying.store (false);
                activePad.store (-1);
                midiNote = note;
            }
        }
        else if (msg.isNoteOff())
        {
            if (isPadNote) handlePad (note - 48, false, m.samplePosition);
            else if (note == midiNote) { previewing.store (false); midiNote = -1; }
        }
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
        {
            previewing.store (false);
            activePad.store (-1);
            midiNote = -1;
        }
    }
    midi.clear();

    if (recordState.load() == (int) RecordState::recording)
    {
        recClock += buffer.getNumSamples();
        recSeconds.store ((double) recClock / hostRate);
    }

    // Playing back the recorded chop.
    if (chopPlaying.load())
    {
        if (chopAudio == nullptr || chopAudio->getNumSamples() < 2)
        {
            chopPlaying.store (false);
        }
        else
        {
            const auto& c = *chopAudio;
            const double step = chopRate / hostRate;
            for (int i = 0; i < buffer.getNumSamples(); ++i)
            {
                if (chopPos >= c.getNumSamples() - 1) { chopPlaying.store (false); chopPos = 0.0; break; }
                const int idx = (int) chopPos;
                const float frac = (float) (chopPos - idx);
                for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                {
                    const float* s = c.getReadPointer (juce::jmin (ch, c.getNumChannels() - 1));
                    buffer.setSample (ch, i, s[idx] + (s[idx + 1] - s[idx]) * frac);
                }
                chopPos += step;
            }
            uiChopPos.store (chopPos / c.getNumSamples());
            return;
        }
    }

    if (audio == nullptr || audio->getNumSamples() < 2)
        return;

    const auto& src = *audio;
    const int len = src.getNumSamples();

    // Reversing mirrors the position so the playhead stays on the same moment of the beat.
    if (audioFlip.reverse != lastAudioReverse)
    {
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

    const bool follow = followHost.load() && playing && hostSeconds >= 0.0 && activePad.load() < 0;
    if (follow)
    {
        // Where the beat should be at this point of the song, at the flipped tempo.
        const double wanted = hostSeconds * audioRate * audioFlip.tempoRatio (srcBpm);
        if (std::abs (wanted - playPos) > audioRate * 0.03)
        {
            playPos = wanted;
            player.restart();
        }
        if (playPos >= len - 1)
        {
            uiPlayPos.store (1.0);
            return;
        }
    }
    else if (! previewing.load())
    {
        player.restart();
        uiPlayPos.store (playPos / len);
        return;
    }

    // Render in chunks no bigger than the block size we prepared for.
    const int total = buffer.getNumSamples();
    bool more = true;
    for (int start = 0; start < total && more; start += maxBlock)
    {
        const int n = juce::jmin (maxBlock, total - start);
        juce::AudioBuffer<float> view (buffer.getArrayOfWritePointers(), buffer.getNumChannels(), start, n);
        more = player.render (src, audioRate, audioFlip, srcBpm, view, n, playPos);

        // A one-shot pad stops at the next chop point.
        if (activePad.load() >= 0 && padEndAxis >= 0.0 && playPos / audioRate >= padEndAxis)
        {
            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                buffer.clear (ch, start + n, total - (start + n));
            previewing.store (false);
            activePad.store (-1);
            more = true;
            break;
        }
    }

    if (! more && ! follow)
    {
        previewing.store (false);
        activePad.store (-1);
        playPos = 0.0;
        player.restart();
    }

    uiPlayPos.store (playPos / len);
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
    activePad.store (-1);

    std::shared_ptr<juce::AudioBuffer<float>> old;
    {
        const juce::SpinLock::ScopedLockType sl (audioLock);
        old = std::move (audio);
        audio = result.audio;
        audioRate = result.info.sampleRate > 0 ? result.info.sampleRate : 44100.0;
        playPos = 0.0;
    }
    old.reset(); // free the previous beat here, not on the audio thread

    {
        const juce::ScopedLock sl (stateLock);
        const bool sameAsBefore = info.audioFile == result.info.audioFile;
        info = result.info;
        analysis = result.analysis;
        if (! (sameAsBefore && shownBpm > 0.0))
            shownBpm = analysis.bpm;
        peaks = result.peaks;
        originalAudio = result.audio;
        originalRate = audioRate;
        originalPeaks = result.peaks;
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
        }
        restoredCues = false;
    }

    if (! restoredCues)
        findChops (analysis.bpm > 0 ? ChopMode::bars : ChopMode::transients);
    restoredCues = false;

    {
        const juce::ScopedLock sl (stateLock);
        status.stage = Stage::ready;
        status.progress = 1.0f;
        status.message = result.isNewGrab ? "Saved to Crate Grabs. Drag the waveform into your project."
                                          : "Loaded. Drag the waveform into your project.";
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
    std::shared_ptr<const std::vector<float>> nextPeaks;
    double nextRate = 44100.0;
    {
        const juce::ScopedLock sl (stateLock);
        if (mask == FlipSettings::allStems || ! stemSet.valid())
        {
            next = originalAudio;
            nextRate = originalRate;
            nextPeaks = originalPeaks;
        }
        else
        {
            int len = std::numeric_limits<int>::max();
            for (const auto& s : stemSet.stems) len = juce::jmin (len, s->getNumSamples());
            next = std::make_shared<juce::AudioBuffer<float>> (2, juce::jmax (1, len));
            next->clear();
            for (int i = 0; i < kNumStems; ++i)
                if ((mask >> i) & 1)
                    for (int ch = 0; ch < 2; ++ch)
                        next->addFrom (ch, 0, *stemSet.stems[(size_t) i], ch, 0, len);
            nextRate = stemSet.rate;
            nextPeaks = std::make_shared<const std::vector<float>> (computePeaks (*next, 1400));
        }
        peaks = nextPeaks;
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

void CrateProcessor::padPressed (int pad, bool down)
{
    const auto scope = padFifo.write (1);
    if (scope.blockSize1 > 0) padQueue[(size_t) scope.startIndex1] = { pad, down };
    else if (scope.blockSize2 > 0) padQueue[(size_t) scope.startIndex2] = { pad, down };
    bump();
}

void CrateProcessor::setCue (int pad, double seconds)
{
    if (pad < 0 || pad >= kNumPads) return;
    cues[(size_t) pad].store (seconds);
    bump();
}

void CrateProcessor::findChops (ChopMode mode)
{
    std::shared_ptr<juce::AudioBuffer<float>> a;
    double rate;
    {
        const juce::SpinLock::ScopedLockType sl (audioLock);
        a = audio;
        rate = audioRate;
    }
    if (a == nullptr) return;
    double bpm;
    {
        const juce::ScopedLock sl (stateLock);
        bpm = shownBpm > 0 ? shownBpm : analysis.bpm;
    }
    const auto points = findChopPoints (*a, rate, bpm, mode);
    for (int i = 0; i < kNumPads; ++i)
        cues[(size_t) i].store (points[(size_t) i]);
    bump();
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
        activePad.store (-1);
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
        s.peaks = peaks;
        s.editState = editState;
        s.editProgress = renderProgressValue;
        s.editFile = editFile;
        s.stemsState = stemsState;
        s.quantize = quantize;
        s.hasTake = ! take.empty();
        s.chopState = chopState;
        s.chopFile = chopFile;
        s.chopPeaks = chopPeaks;
    }
    {
        const juce::SpinLock::ScopedLockType sl (audioLock);
        s.lengthSeconds = audio != nullptr ? audio->getNumSamples() / audioRate : 0.0;
        s.chopSeconds = chopAudio != nullptr ? chopAudio->getNumSamples() / chopRate : 0.0;
    }
    for (int i = 0; i < kNumPads; ++i) s.cues[(size_t) i] = cues[(size_t) i].load();
    s.padMode = (PadMode) padMode.load();
    s.activePad = activePad.load();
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
    activePad.store (-1);
    midiNote = -1;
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
        chopPeaks = nullptr;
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
                chopPeaks = r.chopPeaks;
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

void CrateProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::XmlElement root ("Crate");
    root.setAttribute ("version", 2);
    root.setAttribute ("follow", followHost.load());
    root.setAttribute ("padMode", padMode.load());
    {
        const juce::ScopedLock sl (stateLock);
        root.setAttribute ("shownBpm", shownBpm);
        root.setAttribute ("quantize", quantize);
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
            for (const auto& e : take.events)
            {
                auto* x = t->createNewChildElement ("hit");
                x->setAttribute ("t", e.time);
                x->setAttribute ("pad", e.pad);
                x->setAttribute ("down", e.down);
                x->setAttribute ("a0", e.axisStart);
                x->setAttribute ("a1", e.axisEnd);
            }
        }
    }

    auto* c = root.createNewChildElement ("cues");
    for (int i = 0; i < kNumPads; ++i)
        c->setAttribute ("p" + juce::String (i), cues[(size_t) i].load());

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
    if (auto* c = xml->getChildByName ("cues"))
    {
        for (int i = 0; i < kNumPads; ++i)
            cues[(size_t) i].store (c->getDoubleAttribute ("p" + juce::String (i), -1.0));
        restoredCues = true;
    }
    {
        const juce::ScopedLock sl (stateLock);
        quantize = xml->getBoolAttribute ("quantize", true);
        take = ChopTake();
        if (auto* t = xml->getChildByName ("take"))
        {
            take.length = t->getDoubleAttribute ("length");
            take.id = t->getIntAttribute ("id", 1);
            nextTakeId = take.id + 1;
            for (auto* h : t->getChildIterator())
                take.events.push_back ({ h->getDoubleAttribute ("t"), h->getIntAttribute ("pad"), h->getBoolAttribute ("down"),
                                         h->getDoubleAttribute ("a0"), h->getDoubleAttribute ("a1", -1.0) });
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
