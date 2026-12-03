#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Tools.h"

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

// ================================================================== flip renderer

// Renders the flipped beat to a WAV in the background, a moment after the controls stop moving,
// so the file is ready by the time you drag it into your DAW.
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
    };

    explicit EditRenderer (CrateProcessor& p) : juce::Thread ("Crate flip renderer"), owner (p) { startThread(); }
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

    // Same render, on the caller's thread (tests).
    juce::File renderNow (const Job& j, juce::String& error) { return render (j, error, [] { return false; }); }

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
                    if (age >= kSettleMs)
                    {
                        j = job;
                        hasJob = false;
                        gen = generation;
                    }
                    else
                    {
                        waitMs = (int) (kSettleMs - age);
                    }
                }
            }

            if (j.audio == nullptr)
            {
                wait (waitMs);
                continue;
            }

            owner.editStarted();
            juce::String error;
            auto stop = [this, gen] { return threadShouldExit() || generation.load() != gen; };
            auto file = render (j, error, stop);

            if (stop())
            {
                file.deleteFile();
                continue;
            }
            owner.editFinished (j.settings, file, error);
        }
    }

    juce::File render (const Job& j, juce::String& error, std::function<bool()> stop)
    {
        juce::AudioBuffer<float> out;
        if (! renderFlip (*j.audio, j.rate, j.settings, j.sourceBpm, out, stop,
                          [this] (float p) { owner.editProgress (p); }))
        {
            if (! stop()) error = "Couldn't render the flip.";
            return {};
        }

        // Name it like the grabs: "Title (flip) [150 BPM Am].wav"
        auto title = j.info.title.isNotEmpty() ? j.info.title : j.info.audioFile.getFileNameWithoutExtension();
        if (j.info.title.isEmpty() && title.endsWithChar (']'))
            title = title.upToLastOccurrenceOf (" [", false, false);
        title = juce::File::createLegalFileName (title).trim();
        if (title.length() > 70) title = title.substring (0, 70).trim();
        if (title.isEmpty()) title = "Crate";

        juce::StringArray tags;
        const double bpm = j.settings.outputBpm (j.sourceBpm);
        if (bpm > 0) tags.add (Analyzer::formatBpm (std::round (bpm * 10.0) / 10.0) + " BPM");
        if (j.key >= 0) tags.add (Analyzer::keyShort (shiftedKey (j.key, j.settings.totalSemitones (j.sourceBpm))));
        if (j.settings.reverse) tags.add ("rev");

        auto dir = Tools::grabsDir();
        dir.createDirectory();
        auto file = dir.getNonexistentChildFile (title + " (flip)" + (tags.isEmpty() ? juce::String() : " [" + tags.joinIntoString (" ") + "]"),
                                                 ".wav", true);

        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        if (! static_cast<juce::FileOutputStream*> (stream.get())->openedOk())
        {
            error = "Couldn't write to " + dir.getFullPathName();
            return {};
        }

        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions()
                                                       .withSampleRate (j.rate)
                                                       .withNumChannels (out.getNumChannels())
                                                       .withBitsPerSample (24));
        if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (out, 0, out.getNumSamples()))
        {
            writer.reset();
            file.deleteFile();
            error = "Couldn't save the flipped WAV.";
            return {};
        }
        writer.reset();
        return file;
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

    // A note in the piano roll plays the beat from the top; letting go stops it.
    for (const auto m : midi)
    {
        const auto msg = m.getMessage();
        if (msg.isNoteOn())
        {
            pendingSeek.store (0.0);
            previewing.store (true);
            midiNote = msg.getNoteNumber();
        }
        else if ((msg.isNoteOff() && msg.getNoteNumber() == midiNote) || msg.isAllNotesOff() || msg.isAllSoundOff())
        {
            previewing.store (false);
            midiNote = -1;
        }
    }
    midi.clear();

    const juce::SpinLock::ScopedTryLockType lock (audioLock);
    if (! lock.isLocked() || audio == nullptr || audio->getNumSamples() < 2)
        return;

    {
        const juce::SpinLock::ScopedTryLockType fl (flipLock);
        if (fl.isLocked())
            audioFlip = flip;
    }
    const double srcBpm = audioSourceBpm.load();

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

    const bool follow = followHost.load() && playing && hostSeconds >= 0.0;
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
    }

    if (! more && ! follow)
    {
        previewing.store (false);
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
        status.stage = Stage::ready;
        status.progress = 1.0f;
        status.message = result.isNewGrab ? "Saved to Crate Grabs. Drag the waveform into your project."
                                          : "Loaded. Drag the waveform into your project.";
        audioSourceBpm.store (shownBpm > 0 ? shownBpm : analysis.bpm);
    }

    if (restoringState)
    {
        // Reopening a project: keep its flip, and reuse the WAV it rendered (the project may point at it).
        restoringState = false;
        if (restoredEditFile.existsAsFile())
        {
            const juce::ScopedLock sl (stateLock);
            editFile = restoredEditFile;
            editSettings = getFlip();
            editState = EditState::ready;
            editDragged = true;
        }
        else
        {
            requestEdit();
        }
        restoredEditFile = juce::File();
    }
    else
    {
        // A different beat: start from an untouched flip.
        renderer->cancel();
        dropEdit (true);
        const juce::SpinLock::ScopedLockType fl (flipLock);
        flip = FlipSettings();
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

    Tools::toolsDir().deleteRecursively();
    setStatus (Stage::idle, 0.0f, "Helpers removed. Crate will download fresh copies on your next grab.");
}

void CrateProcessor::reopen (const RecentGrab& item)
{
    if (! grabber.startReopen (item.info, item.analysis))
        showMessage ("Hang on, Crate is busy.");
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
    const juce::ScopedLock sl (stateLock);
    s.status = status;
    s.info = info;
    s.analysis = analysis;
    s.shownBpm = shownBpm;
    s.peaks = peaks;
    s.editState = editState;
    s.editProgress = editProgressValue;
    s.editFile = editFile;
    s.version = version.load();
    s.flip = getFlip();
    return s;
}

void CrateProcessor::setPreviewPlaying (bool shouldPlay)
{
    previewing.store (shouldPlay);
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

    {
        const juce::SpinLock::ScopedLockType fl (flipLock);
        flip = f;
    }
    requestEdit();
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
    editProgressValue = 0.0f;
}

void CrateProcessor::requestEdit()
{
    const auto f = getFlip();

    EditRenderer::Job job;
    {
        const juce::ScopedLock sl (stateLock);
        job.sourceBpm = shownBpm > 0 ? shownBpm : analysis.bpm;
        job.info = info;
        job.key = analysis.key;
        job.settings = f;

        if (editState == EditState::ready && editSettings.sameAs (f) && editFile.existsAsFile())
            return;
    }
    {
        const juce::SpinLock::ScopedLockType sl (audioLock);
        job.audio = audio;
        job.rate = audioRate;
    }

    dropEdit (true);
    if (job.audio == nullptr || f.isNeutral (job.sourceBpm))
    {
        renderer->cancel();
        return;
    }

    {
        const juce::ScopedLock sl (stateLock);
        editState = EditState::waiting;
    }
    renderer->request (std::move (job));
}

void CrateProcessor::editStarted()
{
    {
        const juce::ScopedLock sl (stateLock);
        editState = EditState::rendering;
        editProgressValue = 0.0f;
    }
    bump();
}

void CrateProcessor::editProgress (float p)
{
    {
        const juce::ScopedLock sl (stateLock);
        editProgressValue = p;
    }
    bump();
}

void CrateProcessor::editFinished (const FlipSettings& settings, const juce::File& file, const juce::String& error)
{
    {
        const juce::ScopedLock sl (stateLock);
        if (! settings.sameAs (getFlip()))
        {
            file.deleteFile(); // the knobs moved on while we were rendering
            return;
        }
        if (file.existsAsFile())
        {
            editFile = file;
            editSettings = settings;
            editDragged = false;
            editState = EditState::ready;
        }
        else
        {
            editState = EditState::failed;
            if (! status.busy()) status.message = error.isNotEmpty() ? error : "Couldn't render the flip.";
        }
    }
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

juce::File CrateProcessor::renderEditNow()
{
    EditRenderer::Job job;
    {
        const juce::ScopedLock sl (stateLock);
        job.sourceBpm = shownBpm > 0 ? shownBpm : analysis.bpm;
        job.info = info;
        job.key = analysis.key;
    }
    {
        const juce::SpinLock::ScopedLockType sl (audioLock);
        job.audio = audio;
        job.rate = audioRate;
    }
    job.settings = getFlip();
    if (job.audio == nullptr) return {};

    renderer->cancel();
    juce::String error;
    auto file = renderer->renderNow (job, error);
    editFinished (job.settings, file, error);
    return file;
}

// ------------------------------------------------------------------ state

void CrateProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::XmlElement root ("Crate");
    root.setAttribute ("version", 1);
    root.setAttribute ("follow", followHost.load());
    {
        const juce::ScopedLock sl (stateLock);
        root.setAttribute ("shownBpm", shownBpm);
        if (info.audioFile != juce::File())
            root.addChildElement (toXml (info, analysis).release());
        if (editState == EditState::ready)
            root.setAttribute ("editFile", editFile.getFullPathName());
    }
    const auto f = getFlip();
    auto* x = root.createNewChildElement ("flip");
    x->setAttribute ("semitones", f.semitones);
    x->setAttribute ("cents", f.cents);
    x->setAttribute ("targetBpm", f.targetBpm);
    x->setAttribute ("keyLock", f.keyLock);
    x->setAttribute ("reverse", f.reverse);
    copyXmlToBinary (root, destData);
}

void CrateProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName ("Crate"))
        return;

    followHost.store (xml->getBoolAttribute ("follow", false));

    if (auto* x = xml->getChildByName ("flip"))
    {
        FlipSettings f;
        f.semitones = x->getIntAttribute ("semitones");
        f.cents = x->getIntAttribute ("cents");
        f.targetBpm = x->getDoubleAttribute ("targetBpm");
        f.keyLock = x->getBoolAttribute ("keyLock", true);
        f.reverse = x->getBoolAttribute ("reverse", false);
        const juce::SpinLock::ScopedLockType fl (flipLock);
        flip = f;
    }
    if (auto path = xml->getStringAttribute ("editFile"); juce::File::isAbsolutePath (path))
        restoredEditFile = juce::File (path);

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
