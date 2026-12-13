#include "Grabber.h"
#include "Tools.h"
#include <algorithm>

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
    signalThreadShouldExit();
    stopThread (5000);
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

bool Grabber::startImport (const juce::File& file)
{
    if (isThreadRunning())
        return false;
    mode = Mode::import;
    importSource = file;
    return startThread();
}

bool Grabber::looksLikeAudio (const juce::File& f)
{
    return f.hasFileExtension ("wav;wave;aif;aiff;aifc;flac;mp3;ogg;oga;opus;m4a;aac;alac;wma;caf;mp4;m4v;mov;mkv;webm;avi;3gp");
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

bool Grabber::startStems (const juce::File& audioFile)
{
    if (isThreadRunning())
    {
        // Run it as soon as the current job is done.
        const juce::ScopedLock sl (queueLock);
        queuedStems = audioFile;
        return true;
    }
    mode = Mode::stems;
    stemsSource = audioFile;
    return startThread();
}

juce::File Grabber::stemsFolderFor (const juce::File& f)
{
    // Keyed on the file's path, size and date, so a changed file gets fresh stems.
    const auto key = f.getFullPathName() + "|" + juce::String (f.getSize()) + "|" + juce::String (f.getLastModificationTime().toMilliseconds());
    return Tools::stemsCacheDir().getChildFile (juce::String::toHexString (key.hashCode64()));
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
        case Mode::stems:  runStems();  break;
        case Mode::import: runImport(); break;
    }

    for (;;)
    {
        juce::File next;
        {
            const juce::ScopedLock sl (queueLock);
            std::swap (next, queuedStems);
        }
        if (next == juce::File() || threadShouldExit()) break;
        stemsSource = next;
        runStems();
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

    if (! finishAsGrab (result, wav, work)) return;
    sink.grabFinished (std::move (result));
}

// Names the WAV the way your DAW will show it on the clip, "Title [140 BPM F#m].wav", and moves it into Crate Grabs.
bool Grabber::finishAsGrab (GrabResult& result, const juce::File& wav, const juce::File& work)
{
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
        fail ("Couldn't save the WAV into " + grabs.getFullPathName());
        return false;
    }
    result.info.audioFile = dest;
    work.deleteRecursively();
    result.isNewGrab = true;
    return true;
}

// ------------------------------------------------------------------ import

void Grabber::runImport()
{
    auto stop = [this] { return threadShouldExit(); };
    const auto src = importSource;
    if (! src.existsAsFile())
        return fail ("Can't find " + src.getFileName() + ".");

    sink.setStatus (Stage::converting, -1.0f, "Loading " + src.getFileName() + "...");
    auto work = Tools::crateDir().getChildFile ("work").getChildFile (juce::String (juce::Time::currentTimeMillis()));
    work.createDirectory();
    const auto wav = work.getChildFile ("import.wav");

    // 1. Make a WAV of it: copy a WAV, decode what JUCE can read, and hand anything else (M4A, video...) to FFmpeg.
    // JUCE's MP3 reader will "decode" any file it's given, so only trust it with something that starts like an MP3.
    auto looksLikeMp3 = [] (const juce::File& f)
    {
        juce::FileInputStream in (f);
        juce::uint8 h[10] {};
        if (! in.openedOk() || in.read (h, 10) != 10) return false;
        juce::int64 at = 0;
        if (h[0] == 'I' && h[1] == 'D' && h[2] == '3')   // skip the ID3 tag
            at = 10 + ((h[6] & 0x7f) << 21 | (h[7] & 0x7f) << 14 | (h[8] & 0x7f) << 7 | (h[9] & 0x7f));
        juce::uint8 s[4] {};
        if (! in.setPosition (at) || in.read (s, 4) != 4) return false;
        return s[0] == 0xff && (s[1] & 0xe0) == 0xe0 && (s[1] & 0x18) != 0x08 && (s[1] & 0x06) != 0 && (s[2] & 0xf0) != 0xf0;
    };

    bool made = false;
    std::unique_ptr<juce::AudioFormatReader> reader;
    if (! src.hasFileExtension ("mp3") || looksLikeMp3 (src))
        reader.reset (formats.createReaderFor (src));
    if (reader != nullptr && reader->sampleRate > 0)
    {
        if (src.hasFileExtension ("wav;wave"))
            made = src.copyFileTo (wav);
        else
        {
            juce::WavAudioFormat wavFormat;
            std::unique_ptr<juce::OutputStream> out (wav.createOutputStream());
            const int chans = (int) juce::jlimit (1u, 2u, reader->numChannels);
            std::unique_ptr<juce::AudioFormatWriter> writer;
            if (out != nullptr)
                writer = wavFormat.createWriterFor (out, juce::AudioFormatWriterOptions()
                                                             .withSampleRate (reader->sampleRate)
                                                             .withNumChannels (chans)
                                                             .withBitsPerSample (24));
            if (writer != nullptr)
            {
                juce::AudioBuffer<float> chunk (chans, 65536);
                made = true;
                for (juce::int64 pos = 0; pos < reader->lengthInSamples && made; pos += chunk.getNumSamples())
                {
                    if (stop()) break;
                    const int n = (int) juce::jmin ((juce::int64) chunk.getNumSamples(), reader->lengthInSamples - pos);
                    reader->read (&chunk, 0, n, pos, true, chans > 1);
                    made = writer->writeFromAudioSampleBuffer (chunk, 0, n);
                    sink.setStatus (Stage::converting, (float) pos / (float) juce::jmax ((juce::int64) 1, reader->lengthInSamples),
                                    "Converting " + src.getFileName() + " to WAV...");
                }
            }
        }
    }
    if (! made && ! stop())
    {
        auto tools = Tools::locate();
        if (! tools.ffmpeg.existsAsFile())
        {
            sink.setStatus (Stage::setup, 0.0f, "This file needs FFmpeg: setting up Crate's free helpers (one time, about 160 MB)");
            Tools::installMissing ([this] (const juce::String& msg, float p) { sink.setStatus (Stage::setup, p, msg); }, stop);
            tools = Tools::locate();
        }
        if (tools.ffmpeg.existsAsFile() && ! stop())
        {
            sink.setStatus (Stage::converting, -1.0f, "Converting " + src.getFileName() + " to WAV...");
            juce::StringArray log;
            const int code = Tools::run ({ tools.ffmpeg.getFullPathName(), "-hide_banner", "-nostdin", "-y",
                                           "-i", src.getFullPathName(), "-vn", "-map", "0:a:0", "-c:a", "pcm_s24le",
                                           wav.getFullPathName() },
                                         [&] (const juce::String& line) { log.add (line); }, stop);
            Tools::crateDir().getChildFile ("last-grab.log").replaceWithText ("Crate import: " + src.getFullPathName() + "\n" + log.joinIntoString ("\n"));
            made = code == 0 && wav.getSize() > 1000;
        }
    }
    if (stop())
    {
        work.deleteRecursively();
        return fail ("Cancelled.");
    }
    if (! made)
    {
        work.deleteRecursively();
        return fail ("Crate can't read " + src.getFileName() + ". Try a WAV, MP3, FLAC, AIFF, M4A or a video file.");
    }

    // 2. What is it? The file name, minus any [BPM key] tags an earlier export added.
    GrabResult result;
    auto title = src.getFileNameWithoutExtension().trim();
    for (const char* tag : { " (flip)", " (chop)" })
        if (title.containsIgnoreCase (tag)) title = title.upToFirstOccurrenceOf (tag, false, true).trim();
    if (title.endsWithChar (']') && title.lastIndexOfChar ('[') > 0 && title.fromLastOccurrenceOf ("[", false, false).containsIgnoreCase ("BPM"))
        title = title.upToLastOccurrenceOf ("[", false, false).trim();
    result.info.title = title.isNotEmpty() ? title : src.getFileName();
    result.info.uploader = "From your computer";
    result.info.videoId = "file-" + juce::String::toHexString ((src.getFullPathName() + juce::String (src.getSize())).hashCode64());

    // 3. BPM + key.
    sink.setStatus (Stage::analyzing, 0.0f, "Finding the BPM and key...");
    juce::String err;
    if (! loadAudio (wav, result, err))
    {
        work.deleteRecursively();
        return fail (err);
    }
    if (result.audio->getMagnitude (0, result.audio->getNumSamples()) < 1e-5f || result.info.durationSec < 0.25)
    {
        work.deleteRecursively();
        return fail (src.getFileName() + " has no sound in it.");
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

    if (! finishAsGrab (result, wav, work)) return;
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

    // Stems split earlier for this WAV load straight from the cache.
    stemsSource = reopenInfo.audioFile;
    runStems (true);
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

// ------------------------------------------------------------------ stems

namespace crate
{

void Grabber::runStems (bool cacheOnly)
{
    auto stop = [this] { return threadShouldExit(); };
    const auto source = stemsSource;
    if (! source.existsAsFile())
        return fail ("Can't find the WAV to split.");

    auto folder = stemsFolderFor (source);
    auto stemFile = [&folder] (int i) { return folder.getChildFile (juce::String (stemFileName (i)) + ".wav"); };
    auto haveAll = [&]
    {
        for (int i = 0; i < kNumStems; ++i)
            if (! stemFile (i).existsAsFile()) return false;
        return true;
    };

    if (! haveAll() && cacheOnly)
        return;

    if (! haveAll())
    {
        const auto tool = Tools::findStemsTool();
        if (! tool.existsAsFile())
            return fail ("The stem splitter is missing from this copy of Crate. Reinstall the plugin.");

        if (! Tools::stemsModelFile().existsAsFile())
        {
            sink.setStatus (Stage::setup, 0.0f, "First split: downloading the stems model (about 55 MB, one time)");
            auto err = Tools::installStemsModel ([this] (const juce::String& msg, float p) { sink.setStatus (Stage::setup, p, msg); }, stop);
            if (stop()) return fail ("Cancelled.");
            if (err.isNotEmpty()) return fail (err);
        }

        sink.setStatus (Stage::separating, 0.0f, "Splitting stems...");
        auto work = folder.getSiblingFile (folder.getFileName() + ".partial");
        work.deleteRecursively();
        work.createDirectory();

        juce::String errorLine, lastLine;
        juce::StringArray log;
        const auto started = juce::Time::getMillisecondCounter();
        const int code = Tools::run ({ tool.getFullPathName(), Tools::stemsModelFile().getFullPathName(),
                                       source.getFullPathName(), work.getFullPathName() },
                                     [&] (const juce::String& line)
                                     {
                                         log.add (line);
                                         if (line.startsWith ("PROGRESS "))
                                         {
                                             const float p = line.substring (9).getFloatValue();
                                             const auto secs = (juce::Time::getMillisecondCounter() - started) / 1000.0;
                                             juce::String eta;
                                             if (p > 0.08f && p < 0.99f)
                                             {
                                                 const int left = (int) std::ceil (secs / p * (1.0 - p));
                                                 eta = "  (about " + (left >= 60 ? juce::String (left / 60) + " min " + juce::String (left % 60) + " s"
                                                                                 : juce::String (left) + " s") + " left)";
                                             }
                                             sink.setStatus (Stage::separating, p, "Splitting stems  " + juce::String ((int) (p * 100)) + "%" + eta);
                                         }
                                         else if (line.startsWith ("ERROR "))
                                             errorLine = line.substring (6);
                                     },
                                     stop);
        Tools::crateDir().getChildFile ("last-stems.log").replaceWithText (log.joinIntoString ("\n"));

        if (stop() || code == -2)
        {
            work.deleteRecursively();
            return fail ("Cancelled.");
        }
        if (code != 0)
        {
            work.deleteRecursively();
            return fail (errorLine.isNotEmpty() ? "Couldn't split stems: " + errorLine
                                                : "Couldn't split stems (the splitter stopped). Your computer may be low on memory.");
        }

        folder.deleteRecursively();
        if (! work.moveFileTo (folder))
            return fail ("Couldn't save the stems.");

        // Keep the cache from growing forever: hold on to the 12 most recent beats.
        auto all = Tools::stemsCacheDir().findChildFiles (juce::File::findDirectories, false);
        std::sort (all.begin(), all.end(), [] (const juce::File& a, const juce::File& b)
                   { return a.getLastModificationTime() > b.getLastModificationTime(); });
        for (int i = 12; i < all.size(); ++i)
            all.getReference (i).deleteRecursively();
    }

    if (! haveAll())
        return fail ("Couldn't split stems.");

    sink.setStatus (Stage::separating, 1.0f, "Loading stems...");
    StemSet set;
    set.source = source;
    for (int i = 0; i < kNumStems; ++i)
    {
        if (threadShouldExit()) return;
        std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (stemFile (i)));
        if (r == nullptr)
            return fail ("Couldn't read the stems.");
        const int len = (int) juce::jmin (r->lengthInSamples, (juce::int64) (r->sampleRate * 12.0 * 60.0));
        auto buf = std::make_shared<juce::AudioBuffer<float>> (2, juce::jmax (1, len));
        r->read (buf.get(), 0, len, 0, true, true);
        set.stems[(size_t) i] = buf;
        set.rate = r->sampleRate;
    }
    folder.setLastModificationTime (juce::Time::getCurrentTime());
    sink.stemsFinished (std::move (set));
}

} // namespace crate
