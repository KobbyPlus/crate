#include "Grabber.h"
#include "Tools.h"

namespace crate
{

namespace
{
constexpr double kMaxSecondsInMemory = 12.0 * 60.0; // longer uploads still save in full, we just preview/analyse 12 minutes
constexpr int kPeakBuckets = 1400;
} // namespace

Grabber::Grabber (GrabSink& s) : juce::Thread ("Crate grabber"), sink (s)
{
    formats.registerBasicFormats();
}

Grabber::~Grabber()
{
    stopThread (8000);
}

juce::String Grabber::normaliseUrl (juce::String text)
{
    text = text.trim().unquoted().trim();
    if (text.isEmpty() || text.containsAnyOf (" \t\r\n"))
        return {};

    if (text.startsWithIgnoreCase ("file://"))
        return text; // local file links work too (and let the pipeline be tested offline)

    if (! text.startsWithIgnoreCase ("http://") && ! text.startsWithIgnoreCase ("https://"))
    {
        if (text.containsIgnoreCase ("youtu") || text.containsIgnoreCase ("soundcloud.com"))
            text = "https://" + text;
        else
            return {};
    }
    return text;
}

bool Grabber::startGrab (const juce::String& link)
{
    if (isThreadRunning())
        return false;
    mode = Mode::grab;
    url = link;
    return startThread();
}

bool Grabber::startReopen (const GrabInfo& info, const Analysis& analysis)
{
    if (isThreadRunning())
        return false;
    mode = Mode::reopen;
    reopenInfo = info;
    reopenAnalysis = analysis;
    return startThread();
}

bool Grabber::startUpdate()
{
    if (isThreadRunning())
        return false;
    mode = Mode::update;
    return startThread();
}

void Grabber::cancel()
{
    signalThreadShouldExit();
}

void Grabber::run()
{
    switch (mode)
    {
        case Mode::grab:   runGrab();   break;
        case Mode::reopen: runReopen(); break;
        case Mode::update: runUpdate(); break;
    }
}

void Grabber::fail (const juce::String& message)
{
    sink.setStatus (Stage::error, 0.0f, message);
}

juce::String Grabber::friendlyError (const juce::String& e)
{
    if (e.containsIgnoreCase ("not a bot") || e.containsIgnoreCase ("Sign in to confirm"))
        return "YouTube wants proof Crate isn't a bot. Wait a minute and try again, or update yt-dlp from the menu.";
    if (e.containsIgnoreCase ("Private video"))
        return "That video is private.";
    if (e.containsIgnoreCase ("age") && e.containsIgnoreCase ("restrict"))
        return "That video is age-restricted, so YouTube won't hand it over without a sign-in.";
    if (e.containsIgnoreCase ("Unsupported URL"))
        return "That link isn't something Crate can grab. Paste a YouTube video link.";
    if (e.containsIgnoreCase ("Video unavailable") || e.containsIgnoreCase ("has been removed"))
        return "That video isn't available.";
    if (e.containsIgnoreCase ("Unable to connect") || e.containsIgnoreCase ("proxy") || e.containsIgnoreCase ("getaddrinfo")
        || e.containsIgnoreCase ("timed out") || e.containsIgnoreCase ("Unable to download webpage") || e.containsIgnoreCase ("Connection"))
        return "Couldn't reach YouTube. Check your internet connection (or VPN) and try again.";
    if (e.containsIgnoreCase ("HTTP Error 403") || e.containsIgnoreCase ("Requested format is not available") || e.containsIgnoreCase ("challenge"))
        return "YouTube blocked the download. Update yt-dlp from the menu, then try again.";
    if (e.isEmpty())
        return "Couldn't grab that one. Update yt-dlp from the menu and try again.";
    return "Couldn't grab that one: " + e.upToFirstOccurrenceOf ("\n", false, false).substring (0, 160);
}

bool Grabber::loadAudio (const juce::File& file, GrabResult& result, juce::String& error)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->sampleRate <= 0)
    {
        error = "Couldn't open " + file.getFileName();
        return false;
    }

    const auto maxSamples = (juce::int64) (reader->sampleRate * kMaxSecondsInMemory);
    const int len = (int) juce::jmin (reader->lengthInSamples, maxSamples);
    const int chans = (int) juce::jlimit (1u, 2u, reader->numChannels);

    auto buf = std::make_shared<juce::AudioBuffer<float>> (chans, juce::jmax (1, len));
    reader->read (buf.get(), 0, len, 0, true, chans > 1);

    result.audio = buf;
    result.info.sampleRate = reader->sampleRate;
    result.info.durationSec = (double) reader->lengthInSamples / reader->sampleRate;
    result.peaks = std::make_shared<const std::vector<float>> (computePeaks (*buf, kPeakBuckets));
    return true;
}

// ------------------------------------------------------------------ grab

void Grabber::runGrab()
{
    auto stop = [this] { return threadShouldExit(); };

    // 1. Tools.
    auto tools = Tools::locate();
    if (! tools.ready() || ! tools.deno.existsAsFile())
    {
        sink.setStatus (Stage::setup, 0.0f, "First grab: setting up Crate's free helpers (one time, about 160 MB)");
        auto err = Tools::installMissing ([this] (const juce::String& msg, float p) { sink.setStatus (Stage::setup, p, msg); }, stop);
        if (stop()) return fail ("Cancelled.");
        tools = Tools::locate();
        if (! tools.ready())
            return fail (err.isNotEmpty() ? err : "Couldn't set up yt-dlp and FFmpeg.");
        // A missing Deno isn't fatal; yt-dlp still gets some formats without it.
    }

    // YouTube changes often and old yt-dlp builds stop working, so keep ours fresh (checked every few days).
    auto stamp = Tools::toolsDir().getChildFile ("last-update-check");
    if (tools.ytdlpIsOurs())
    {
        if (! stamp.existsAsFile())
        {
            stamp.replaceWithText ("fresh install"); // just downloaded the latest
        }
        else if (stamp.getLastModificationTime() < juce::Time::getCurrentTime() - juce::RelativeTime::days (3))
        {
            sink.setStatus (Stage::setup, -1.0f, "Keeping yt-dlp up to date...");
            stamp.replaceWithText (Tools::updateYtDlp (tools));
            if (stop()) return fail ("Cancelled.");
        }
    }

    // 2. Download + convert with yt-dlp.
    sink.setStatus (Stage::fetching, -1.0f, "Finding the beat...");

    auto work = Tools::crateDir().getChildFile ("work").getChildFile (juce::String (juce::Time::currentTimeMillis()));
    work.createDirectory();

    juce::StringArray args { tools.ytdlp.getFullPathName(),
                             "--ignore-config", "--no-playlist", "--newline", "--no-colors", "--progress",
                             "--force-overwrites", "--no-mtime", "--no-part",
                             "-f", "bestaudio/best",
                             "-x", "--audio-format", "wav",
                             "--ffmpeg-location", tools.ffmpeg.getParentDirectory().getFullPathName(),
                             "--write-info-json", "--write-thumbnail", "--convert-thumbnails", "jpg",
                             "-o", work.getChildFile ("%(id)s.%(ext)s").getFullPathName() };
    if (tools.deno.existsAsFile())
        args.addArray ({ "--js-runtimes", "deno:" + tools.deno.getFullPathName() });
    if (url.startsWithIgnoreCase ("file:"))
        args.add ("--enable-file-urls"); // only used by Crate's own tests
    args.add ("--");                     // whatever follows is a link, never an option
    args.add (url);

    juce::String errorLine;
    juce::StringArray log;
    log.add ("Crate grab: " + url);
    log.add (args.joinIntoString (" "));

    const int code = Tools::run (args, [&] (const juce::String& line)
    {
        log.add (line);

        if (line.startsWith ("ERROR:"))
        {
            errorLine = line.fromFirstOccurrenceOf ("ERROR:", false, false).trim();
            return;
        }

        if (line.startsWith ("[download]") && line.containsChar ('%'))
        {
            const auto pctText = line.substring (10).upToFirstOccurrenceOf ("%", false, false).trim();
            const float pct = pctText.getFloatValue();
            auto size = line.fromFirstOccurrenceOf ("% of", false, false).trim().removeCharacters ("~").trim()
                            .upToFirstOccurrenceOf (" ", false, false).replace ("MiB", " MB").replace ("KiB", " KB");
            sink.setStatus (Stage::downloading, pct / 100.0f,
                            "Downloading  " + juce::String ((int) pct) + "%" + (size.isNotEmpty() ? "  of " + size : juce::String()));
        }
        else if (line.startsWith ("[ExtractAudio]"))
        {
            sink.setStatus (Stage::converting, -1.0f, "Converting to WAV...");
        }
    }, stop);

    Tools::crateDir().getChildFile ("last-grab.log").replaceWithText (log.joinIntoString ("\n"));

    if (stop() || code == -2)
    {
        work.deleteRecursively();
        return fail ("Cancelled.");
    }
    if (code == -1)
    {
        work.deleteRecursively();
        return fail ("Couldn't start yt-dlp. Try \"Reinstall helpers\" from the menu.");
    }

    auto wavs = work.findChildFiles (juce::File::findFiles, false, "*.wav");
    if (code != 0 || wavs.isEmpty())
    {
        work.deleteRecursively();
        return fail (friendlyError (errorLine));
    }

    // 3. What is it?
    GrabResult result;
    result.info.url = url;
    const auto wav = wavs.getFirst();
    result.info.videoId = wav.getFileNameWithoutExtension();

    auto jsons = work.findChildFiles (juce::File::findFiles, false, "*.info.json");
    if (! jsons.isEmpty())
    {
        const auto meta = juce::JSON::parse (jsons.getFirst());
        result.info.title = meta.getProperty ("title", {}).toString();
        result.info.uploader = meta.getProperty ("uploader", meta.getProperty ("channel", {})).toString();
        const auto page = meta.getProperty ("webpage_url", {}).toString();
        if (page.isNotEmpty()) result.info.url = page;
    }
    if (result.info.title.isEmpty())
        result.info.title = result.info.videoId;

    auto thumbs = work.findChildFiles (juce::File::findFiles, false, "*.jpg");
    if (! thumbs.isEmpty())
    {
        Tools::thumbsDir().createDirectory();
        auto dest = Tools::thumbsDir().getChildFile (juce::File::createLegalFileName (result.info.videoId) + ".jpg");
        dest.deleteFile();
        if (thumbs.getFirst().moveFileTo (dest))
            result.info.thumbFile = dest;
    }

    // 4. BPM + key.
    sink.setStatus (Stage::analyzing, 0.0f, "Finding the BPM and key...");
    juce::String err;
    if (! loadAudio (wav, result, err))
    {
        work.deleteRecursively();
        return fail (err);
    }

    result.analysis = Analyzer::analyze (*result.audio, result.info.sampleRate,
                                         [this] (float p) { sink.setStatus (Stage::analyzing, p, "Finding the BPM and key..."); },
                                         stop);
    result.analysis.durationSec = result.info.durationSec;
    if (stop())
    {
        work.deleteRecursively();
        return fail ("Cancelled.");
    }

    // 5. Give it a name your DAW will show on the clip: "Title [140 BPM F#m].wav"
    auto base = juce::File::createLegalFileName (result.info.title).trim();
    if (base.length() > 80) base = base.substring (0, 80).trim();
    if (base.isEmpty()) base = "Crate grab";

    juce::StringArray tags;
    if (result.analysis.hasBpm()) tags.add (Analyzer::formatBpm (result.analysis.bpm) + " BPM");
    if (result.analysis.hasKey()) tags.add (Analyzer::keyShort (result.analysis.key));
    if (! tags.isEmpty()) base << " [" << tags.joinIntoString (" ") << "]";

    auto grabs = Tools::grabsDir();
    grabs.createDirectory();
    auto dest = grabs.getNonexistentChildFile (base, ".wav", true);
    if (! wav.moveFileTo (dest))
    {
        work.deleteRecursively();
        return fail ("Couldn't save the WAV into " + grabs.getFullPathName());
    }
    result.info.audioFile = dest;
    work.deleteRecursively();

    result.isNewGrab = true;
    sink.grabFinished (std::move (result));
}

// ------------------------------------------------------------------ reopen

void Grabber::runReopen()
{
    if (! reopenInfo.audioFile.existsAsFile())
        return fail ("Can't find " + reopenInfo.audioFile.getFileName() + " anymore. Was it moved or deleted?");

    sink.setStatus (Stage::analyzing, -1.0f, "Loading " + reopenInfo.audioFile.getFileNameWithoutExtension() + "...");

    GrabResult result;
    result.info = reopenInfo;
    juce::String err;
    if (! loadAudio (reopenInfo.audioFile, result, err))
        return fail (err);

    // Keep whatever the user saw last time; only re-analyse if we never had numbers.
    result.analysis = reopenAnalysis;
    if (! result.analysis.hasBpm() && ! result.analysis.hasKey())
        result.analysis = Analyzer::analyze (*result.audio, result.info.sampleRate, {}, [this] { return threadShouldExit(); });
    result.analysis.durationSec = result.info.durationSec;

    result.isNewGrab = false;
    sink.grabFinished (std::move (result));
}

// ------------------------------------------------------------------ update

void Grabber::runUpdate()
{
    sink.setStatus (Stage::setup, -1.0f, "Checking for a newer yt-dlp...");
    auto tools = Tools::locate();
    const auto msg = Tools::updateYtDlp (tools);
    sink.setStatus (Stage::idle, 0.0f, msg);
}

} // namespace crate
