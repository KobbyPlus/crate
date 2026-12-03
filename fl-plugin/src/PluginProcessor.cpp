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

CrateProcessor::CrateProcessor()
    : juce::AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
}

CrateProcessor::~CrateProcessor()
{
    // The grabber reports back into this object, so it must finish before anything here is torn down.
    grabber.shutdown();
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

void CrateProcessor::prepareToPlay (double sampleRate, int)
{
    hostRate = sampleRate > 0 ? sampleRate : 44100.0;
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

    const auto& src = *audio;
    const int len = src.getNumSamples();

    const double seek = pendingSeek.exchange (-1.0);
    if (seek >= 0.0)
        playPos = juce::jlimit (0.0, (double) len - 1.0, seek * len);

    const bool follow = followHost.load() && playing && hostSeconds >= 0.0;
    if (follow)
        playPos = hostSeconds * audioRate;
    else if (! previewing.load())
    {
        uiPlayPos.store (playPos / len);
        return;
    }

    const double step = audioRate / hostRate;
    const int outChans = buffer.getNumChannels();
    const int srcChans = src.getNumChannels();

    for (int i = 0; i < buffer.getNumSamples(); ++i)
    {
        if (playPos < 0.0)
        {
            playPos += step;
            continue;
        }
        if (playPos >= len - 1)
        {
            if (! follow)
            {
                previewing.store (false);
                playPos = 0.0;
            }
            break;
        }

        const int idx = (int) playPos;
        const float frac = (float) (playPos - idx);
        for (int ch = 0; ch < outChans; ++ch)
        {
            const float* s = src.getReadPointer (juce::jmin (ch, srcChans - 1));
            buffer.setSample (ch, i, s[idx] + (s[idx + 1] - s[idx]) * frac);
        }
        playPos += step;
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
        status.message = result.isNewGrab ? "Saved to Crate Grabs. Drag the waveform into your Playlist."
                                          : "Loaded. Drag the waveform into your Playlist.";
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
    s.version = version.load();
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
    {
        const juce::ScopedLock sl (stateLock);
        shownBpm = bpm;
    }
    bump();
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
    }
    copyXmlToBinary (root, destData);
}

void CrateProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName ("Crate"))
        return;

    followHost.store (xml->getBoolAttribute ("follow", false));

    if (auto* g = xml->getChildByName ("grab"))
    {
        auto r = fromXml (*g);
        {
            const juce::ScopedLock sl (stateLock);
            info = r.info;
            analysis = r.analysis;
            shownBpm = xml->getDoubleAttribute ("shownBpm", r.analysis.bpm);
        }
        bump();
        if (r.info.audioFile.existsAsFile())
            grabber.startReopen (r.info, r.analysis);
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
