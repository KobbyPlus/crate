#include "Tools.h"
#include <atomic>
#include <chrono>
#include <thread>

namespace crate
{

namespace
{
#if JUCE_WINDOWS
const char* const kExe = ".exe";
const char kPathSep = ';';
#else
const char* const kExe = "";
const char kPathSep = ':';
#endif

juce::File findIn (const juce::Array<juce::File>& dirs, const juce::String& name)
{
    for (const auto& d : dirs)
    {
        auto f = d.getChildFile (name + kExe);
        if (f.existsAsFile())
            return f;
    }
    return {};
}

juce::Array<juce::File> searchDirs()
{
    juce::Array<juce::File> dirs;
    dirs.add (Tools::toolsDir());

    for (const auto& p : juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("PATH", {}),
                                                         juce::String::charToString (kPathSep), "\""))
        if (p.trim().isNotEmpty() && juce::File::isAbsolutePath (p.trim()))
            dirs.addIfNotAlreadyThere (juce::File (p.trim()));

#if JUCE_MAC || JUCE_LINUX
    // Plugins launched from a Mac dock app don't inherit the shell PATH, so look where Homebrew and friends put things.
    for (const char* p : { "/opt/homebrew/bin", "/usr/local/bin", "/usr/bin" })
        dirs.addIfNotAlreadyThere (juce::File (p));
    dirs.addIfNotAlreadyThere (juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile (".deno/bin"));
#endif
    return dirs;
}

bool wanted (const juce::String& entryName, const juce::StringArray& patterns)
{
    const auto fileName = entryName.fromLastOccurrenceOf ("/", false, false);
    if (fileName.isEmpty())
        return false;
    for (const auto& p : patterns)
        if (fileName.matchesWildcard (p, true))
            return true;
    return false;
}
} // namespace

// ------------------------------------------------------------------ folders

juce::File Tools::crateDir()
{
#if JUCE_MAC
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Application Support/Crate");
#else
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Crate");
#endif
}

juce::File Tools::toolsDir()  { return crateDir().getChildFile ("tools"); }
juce::File Tools::thumbsDir() { return crateDir().getChildFile ("thumbs"); }

juce::File Tools::grabsDir()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Crate Grabs");
}

juce::File Tools::stemsCacheDir() { return crateDir().getChildFile ("stems"); }

juce::File Tools::stemsModelFile()
{
    return toolsDir().getChildFile ("ggml-model-htdemucs-6s-f16.bin");
}

juce::File Tools::findStemsTool()
{
    // Plugins: <bundle>/Contents/<arch or MacOS>/Crate  ->  <bundle>/Contents/Resources/crate-stems
    // Standalone on Windows: next to Crate.exe.
    const auto self = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
    juce::Array<juce::File> dirs { self.getParentDirectory().getParentDirectory().getChildFile ("Resources"),
                                   self.getParentDirectory(),
                                   toolsDir() };

    juce::StringArray names;
    if (juce::SystemStats::hasAVX2() && juce::SystemStats::hasFMA3())
        names.add ("crate-stems-avx2");
    names.add ("crate-stems");

    for (const auto& n : names)
        for (const auto& d : dirs)
        {
            auto f = d.getChildFile (n + kExe);
            if (f.existsAsFile())
                return f;
        }
    return {};
}

juce::String Tools::installStemsModel (Progress progress, ShouldStop shouldStop)
{
    auto model = stemsModelFile();
    if (model.existsAsFile() && model.getSize() > 40 * 1024 * 1024)
        return {};

    toolsDir().createDirectory();
    auto tmp = model.withFileExtension (".download");
    auto err = download ("https://huggingface.co/datasets/Retrobear/demucs.cpp/resolve/main/ggml-model-htdemucs-6s-f16.bin",
                         tmp, "the stems model", 0.0f, 1.0f, progress, shouldStop);
    if (err.isNotEmpty())
    {
        tmp.deleteFile();
        return err;
    }
    if (tmp.getSize() < 40 * 1024 * 1024)
    {
        tmp.deleteFile();
        return "The stems model download came back incomplete. Try again.";
    }
    model.deleteFile();
    return tmp.moveFileTo (model) ? juce::String() : "Couldn't save the stems model to " + toolsDir().getFullPathName();
}

bool ToolSet::ytdlpIsOurs() const
{
    return ytdlp.existsAsFile() && ytdlp.isAChildOf (Tools::toolsDir());
}

ToolSet Tools::locate()
{
    const auto dirs = searchDirs();
    ToolSet t;
    t.ytdlp = findIn (dirs, "yt-dlp");
    t.ffmpeg = findIn (dirs, "ffmpeg");
    t.deno = findIn (dirs, "deno");

    // yt-dlp wants ffprobe next to ffmpeg.
    if (t.ffmpeg.existsAsFile())
    {
        auto probe = t.ffmpeg.getSiblingFile (juce::String ("ffprobe") + kExe);
        if (probe.existsAsFile())
            t.ffprobe = probe;
    }
    return t;
}

bool Tools::canAutoInstall()
{
#if JUCE_WINDOWS || JUCE_MAC || JUCE_LINUX
    return true;
#else
    return false;
#endif
}

// ------------------------------------------------------------------ running things

int Tools::run (const juce::StringArray& args, std::function<void (const juce::String&)> onLine, ShouldStop shouldStop)
{
    juce::ChildProcess proc;
    if (! proc.start (args, juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr))
        return -1;

    juce::MemoryOutputStream line;
    auto emit = [&]
    {
        if (line.getDataSize() > 0)
        {
            if (onLine) onLine (line.toUTF8().trimEnd());
            line.reset();
        }
    };

    // Reading the helper's output waits until it prints something, and a stem split can go a long
    // time between lines. So a watcher kills the helper the moment we're told to stop; that ends
    // the read straight away and Crate never keeps your DAW waiting (closing a project, a new session).
    std::atomic<bool> finished { false }, killed { false };
    std::thread watcher;
    if (shouldStop)
        watcher = std::thread ([&]
        {
            while (! finished.load())
            {
                if (shouldStop())
                {
                    killed.store (true);
                    proc.kill();
                    return;
                }
                std::this_thread::sleep_for (std::chrono::milliseconds (15));
            }
        });
    struct Join
    {
        std::atomic<bool>& done; std::thread& t;
        ~Join() { done.store (true); if (t.joinable()) t.join(); }
    } join { finished, watcher };

    // One byte at a time: JUCE's pipe read waits until it has filled the buffer,
    // and we want each progress line the moment yt-dlp prints it.
    char c = 0;
    for (;;)
    {
        if (killed.load() || (shouldStop && shouldStop()))
        {
            proc.kill();
            return -2;
        }

        if (proc.readProcessOutput (&c, 1) == 1)
        {
            if (c == '\n' || c == '\r') emit();
            else line.writeByte (c);
        }
        else if (! proc.isRunning())
        {
            if (killed.load()) return -2;
            break;
        }
        else
        {
            juce::Thread::sleep (5);
        }
    }
    emit();
    return (int) proc.getExitCode();
}

juce::String Tools::updateYtDlp (const ToolSet& tools)
{
    if (! tools.ytdlp.existsAsFile())
        return "yt-dlp isn't installed yet. It sets itself up on your first grab.";

    if (! tools.ytdlpIsOurs())
        return "Your yt-dlp came from somewhere else (" + tools.ytdlp.getParentDirectory().getFullPathName()
             + "). Update it the way you installed it.";

    juce::String last;
    const int code = run ({ tools.ytdlp.getFullPathName(), "-U", "--no-colors" },
                          [&] (const juce::String& l) { if (l.isNotEmpty()) last = l; }, {});

    if (code != 0)
        return "Couldn't update yt-dlp: " + last;
    if (last.containsIgnoreCase ("up to date"))
        return "yt-dlp is already up to date.";
    if (last.containsIgnoreCase ("Updated yt-dlp"))
        return last;
    return "yt-dlp: " + last;
}

// ------------------------------------------------------------------ installing

juce::String Tools::download (const juce::String& url, const juce::File& dest, const juce::String& label,
                              float from, float to, Progress progress, ShouldStop shouldStop)
{
    int status = 0;
    auto stream = juce::URL (url).createInputStream (
        juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
            .withConnectionTimeoutMs (30000)
            .withNumRedirectsToFollow (10)
            .withStatusCode (&status)
            .withExtraHeaders ("User-Agent: Crate-Plugin\r\n"));

    if (stream == nullptr)
        return "Couldn't reach GitHub to download " + label + ". Check your internet connection.";
    if (status != 0 && status != 200)
        return "Download of " + label + " failed (HTTP " + juce::String (status) + ").";

    dest.deleteFile();
    juce::FileOutputStream out (dest);
    if (! out.openedOk())
        return "Couldn't write to " + dest.getParentDirectory().getFullPathName();

    const auto total = stream->getTotalLength();
    juce::HeapBlock<char> chunk (1 << 16);
    juce::int64 got = 0;
    auto lastReport = juce::Time::getMillisecondCounter();

    while (! stream->isExhausted())
    {
        if (shouldStop && shouldStop())
        {
            out.flush();
            dest.deleteFile();
            return "Cancelled.";
        }

        const int n = stream->read (chunk.get(), 1 << 16);
        if (n < 0)
            return "Download of " + label + " was interrupted.";
        if (n == 0)
            break;

        out.write (chunk.get(), (size_t) n);
        got += n;

        const auto now = juce::Time::getMillisecondCounter();
        if (progress && now - lastReport > 120)
        {
            lastReport = now;
            const float frac = total > 0 ? (float) ((double) got / (double) total) : 0.0f;
            const auto mb = juce::String ((double) got / 1048576.0, 1) + (total > 0 ? " / " + juce::String (juce::roundToInt ((double) total / 1048576.0)) : juce::String()) + " MB";
            progress ("Setting up " + label + "  " + mb, from + (to - from) * frac);
        }
    }
    out.flush();

    if (total > 0 && got != total)
        return "Download of " + label + " was cut short. Try again.";
    return {};
}

juce::String Tools::extract (const juce::File& zipFile, const juce::StringArray& wantedNames, const juce::File& destDir)
{
    juce::ZipFile zip (zipFile);
    if (zip.getNumEntries() == 0)
        return "The download for " + zipFile.getFileNameWithoutExtension() + " looks broken.";

    int extracted = 0;
    for (int i = 0; i < zip.getNumEntries(); ++i)
    {
        const auto* entry = zip.getEntry (i);
        if (entry == nullptr || ! wanted (entry->filename, wantedNames))
            continue;

        std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (i));
        if (in == nullptr)
            continue;

        auto target = destDir.getChildFile (entry->filename.fromLastOccurrenceOf ("/", false, false));
        target.deleteFile();
        juce::FileOutputStream out (target);
        if (! out.openedOk())
            return "Couldn't write " + target.getFullPathName();
        out.writeFromInputStream (*in, -1);
        out.flush();
#if ! JUCE_WINDOWS
        target.setExecutePermission (true);
#endif
        ++extracted;
    }
    return extracted > 0 ? juce::String() : "Couldn't find the program inside " + zipFile.getFileName();
}

juce::String Tools::installMissing (Progress progress, ShouldStop shouldStop)
{
    auto dir = toolsDir();
    if (! dir.createDirectory())
        return "Couldn't create " + dir.getFullPathName();

    const auto have = locate();

    struct Step
    {
        juce::String label, url, saveAs;     // saveAs set = plain file, otherwise a zip
        juce::StringArray fromZip;
        float weight;
    };
    std::vector<Step> steps;
    const juce::String gh = "https://github.com/";

#if JUCE_WINDOWS
    if (! have.ytdlp.existsAsFile())
        steps.push_back ({ "yt-dlp", gh + "yt-dlp/yt-dlp/releases/latest/download/yt-dlp.exe", "yt-dlp.exe", {}, 24 });
    if (! have.deno.existsAsFile())
        steps.push_back ({ "Deno", gh + "denoland/deno/releases/latest/download/deno-x86_64-pc-windows-msvc.zip", {}, { "deno.exe" }, 43 });
    if (! have.ffmpeg.existsAsFile())
        steps.push_back ({ "FFmpeg", gh + "yt-dlp/FFmpeg-Builds/releases/download/latest/ffmpeg-master-latest-win64-gpl-shared.zip", {},
                           { "ffmpeg.exe", "ffprobe.exe", "*.dll" }, 92 });
#elif JUCE_MAC
    if (! have.ytdlp.existsAsFile())
        steps.push_back ({ "yt-dlp", gh + "yt-dlp/yt-dlp/releases/latest/download/yt-dlp_macos", "yt-dlp", {}, 37 });
    if (! have.deno.existsAsFile())
    {
       #if JUCE_ARM
        steps.push_back ({ "Deno", gh + "denoland/deno/releases/latest/download/deno-aarch64-apple-darwin.zip", {}, { "deno" }, 39 });
       #else
        steps.push_back ({ "Deno", gh + "denoland/deno/releases/latest/download/deno-x86_64-apple-darwin.zip", {}, { "deno" }, 42 });
       #endif
    }
    if (! have.ffmpeg.existsAsFile())
        return "Crate needs FFmpeg. Install Homebrew (brew.sh), run  brew install ffmpeg  in Terminal, then grab again.";
#else
    if (! have.ytdlp.existsAsFile())
        steps.push_back ({ "yt-dlp", gh + "yt-dlp/yt-dlp/releases/latest/download/yt-dlp_linux", "yt-dlp", {}, 41 });
    if (! have.deno.existsAsFile())
        steps.push_back ({ "Deno", gh + "denoland/deno/releases/latest/download/deno-x86_64-unknown-linux-gnu.zip", {}, { "deno" }, 42 });
    if (! have.ffmpeg.existsAsFile())
        return "Crate needs FFmpeg. Install it with your package manager (for example  sudo apt install ffmpeg), then grab again.";
#endif

    float totalWeight = 0;
    for (auto& s : steps) totalWeight += s.weight;

    float done = 0;
    for (auto& s : steps)
    {
        const float from = done / totalWeight, to = (done + s.weight) / totalWeight;
        auto tmp = dir.getChildFile (s.label + ".download");

        auto err = download (s.url, tmp, s.label, from, to, progress, shouldStop);
        if (err.isNotEmpty())
        {
            tmp.deleteFile();
            return err;
        }

        if (s.saveAs.isNotEmpty())
        {
            auto target = dir.getChildFile (s.saveAs);
            target.deleteFile();
            if (! tmp.moveFileTo (target))
                return "Couldn't save " + s.label + " to " + dir.getFullPathName();
#if ! JUCE_WINDOWS
            target.setExecutePermission (true);
#endif
        }
        else
        {
            if (progress) progress ("Unpacking " + s.label + "...", to);
            err = extract (tmp, s.fromZip, dir);
            tmp.deleteFile();
            if (err.isNotEmpty())
                return err;
        }
        done += s.weight;
    }

    if (progress) progress ("Tools ready.", 1.0f);
    return {};
}

} // namespace crate
