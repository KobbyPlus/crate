# Crate (plugin)

**Paste a YouTube link. Get the WAV, the BPM and the key. Flip the key and tempo, split stems, chop it on pads. Drag it into your DAW.**

A VST3 instrument (plus AU and a standalone app on Mac) in the same purple, black and red as the Crate browser extension. It works in any DAW that loads VST3 or Audio Units: FL Studio, Ableton Live, Logic Pro, Studio One, Bitwig, Cubase, Reaper and more. Pro Tools needs AAX, which this build doesn't include.

![Crate](docs/screenshot.png)

## What it does

- **Grab:** paste a link (or just hit Grab and it uses whatever you copied). Live progress while it downloads and converts.
- **WAV on disk:** saved to `Documents/Crate Grabs`, named like `Title [140 BPM F#m].wav`, so the clip name in your DAW tells you the tempo and key.
- **BPM, key and Camelot:** its own detector, with the relative key and the Camelot neighbours that mix cleanly. If the beat is labelled the other way (70 vs 140), click the number you want in the Half / Double tile.
- **Flip it:**
  - **KEY / DETUNE box:** shows the key you'll hear (like `Gm`) and how far it's shifted. KEY moves in semitones without changing the tempo; click DETUNE to fine tune in cents.
  - **Tempo box:** set any BPM without changing the key, or hit ×2, ½ or **SYNC** to match your project.
  - **Key lock off:** plays like a record, so faster also means higher (key and tempo move together).
  - **Reverse.**
  - Both boxes work like Serato Sample's: click the arrows, drag up and down, or scroll. Shift for fine steps, double-click to reset.
  - You hear every change live in Preview. A moment after you stop adjusting, Crate saves the flipped version as a new WAV (`Title (flip) [150 BPM Gm].wav`), and dragging the waveform hands your DAW that file. The original WAV is never changed.
- **Stems:** hit Split stems and Crate pulls the beat apart into Drums, Bass, Melody, Vocals, Guitar and Piano with Meta's Demucs v4 model (the 6-stem version). Click a stem to mute it, right-click to solo it. The mix you hear is what plays on the pads, what renders and what you drag. The first split downloads the model (about 55 MB). A split runs on your CPU in the background and takes a few minutes for a full beat (it shows a time estimate); it's cached, so reopening the beat is instant. Guitar and especially piano are the least clean stems; drums, bass and vocals are the strongest.
- **Pads and chops:** 16 pads, each starting at a chop point you can see as a numbered flag on the waveform. Find chops places them on the hits, or every bar / 2 beats / beat. Drag a flag to move it, or right-click a pad to set it to the playhead. Play pads with the mouse, your computer keyboard (1-8 and Q-I) or MIDI notes C3-D#4 from your DAW. Hold mode plays while you hold; One-shot plays to the next chop point.
- **Record a chop:** hit Record, play the pads, hit Record again. Your performance renders as its own WAV (`Title (chop) [150 BPM Gm].wav`) in the CHOP lane under the original, with your key, tempo and stem settings applied. Quantize snaps hits to 1/16 notes. Drag the original, the flip or the chop, whichever you want.
- **Play along with DAW:** the (flipped) beat follows your project's song position, so you can write over it without dragging it in. A MIDI note also plays it from the top.
- **Remembers:** the loaded beat and its flip save with your project. Recent grabs live in the menu.

## Install

Grab the zip for your system from the repo's **Actions** tab (latest "Crate plugin" run, Artifacts) or from a release tagged `plugin-v*`, then follow `INSTALL-WINDOWS.txt` or `INSTALL-MAC.txt` inside it.

The first grab downloads three free helpers (about 160 MB, one time) into Crate's own folder:

| Helper | Job |
|---|---|
| [yt-dlp](https://github.com/yt-dlp/yt-dlp) | Pulls the audio. Crate updates it every few days, since YouTube changes often. |
| [Deno](https://deno.com) | yt-dlp needs a JavaScript runtime for YouTube since late 2025. |
| [FFmpeg](https://ffmpeg.org) | Converts to WAV. On Mac, install it with `brew install ffmpeg`. |

If something already on your PATH provides one of these, Crate uses that instead.

## How it works

| File | Job |
|---|---|
| `src/Grabber.cpp` | Background job: runs yt-dlp, parses its progress, reads the metadata, names and saves the WAV |
| `src/Tools.cpp` | Finds or installs yt-dlp, FFmpeg and Deno; runs them without a console window |
| `src/Analyzer.cpp` | BPM (spectral-flux onsets, autocorrelation with a low-end groove check, then a phase-locked comb over the whole track) and key (peak-picked chroma with tuning correction, bass weighted, matched against major and natural-minor profiles) |
| `stems/crate_stems.cpp` | The stem splitter: [demucs.cpp](https://github.com/sevagh/demucs.cpp) (MIT) running Demucs v4 6-source, split across CPU threads. Runs as its own process (shipped inside the plugin bundle, with an AVX2 build picked automatically on CPUs that have it) so a long split never weighs on your DAW |
| `src/Pads.cpp` | Finding chop points (onsets or the beat grid) and assembling a recorded take into the chop WAV |
| `src/Flip.cpp` | Key and tempo: [Signalsmith Stretch](https://github.com/Signalsmith-Audio/signalsmith-stretch) (MIT) for independent pitch and time, windowed-sinc resampling for key-lock-off. A streaming player for live preview and an offline renderer for the WAV |
| `src/PluginProcessor.cpp` | State, preview, host sync, MIDI trigger, the background flip renderer, project save/restore, recent list |
| `src/PluginEditor.cpp` | The UI |
| `src/Theme.cpp` | Colours and the Inter font, shared with the extension |

The link is passed straight to yt-dlp as an argument (never through a shell) and after `--`, so a pasted link can't be read as an option.

## Build it yourself

Needs CMake 3.24+ and a C++17 compiler (Visual Studio 2022 on Windows, Xcode on Mac). JUCE, Signalsmith Stretch, demucs.cpp and Eigen download automatically.

```
cmake -S plugin -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target Crate_VST3 Crate_Standalone
```

The plugin lands in `build/Crate_artefacts/Release/VST3/Crate.vst3`.

## Tests

- `tests/make_test_beats.py` synthesises beats with a known BPM and key (trap, drill, triplet hats, boom bap with swing, house, R&B, a detuned one).
- `tests/check_analyzer.py <crate-analyze>` runs the detector on them and fails if any answer is wrong. Half/double time and relative keys count as soft misses.
- `tests/check_flip.py <crate-flip> <crate-analyze>` flips the test beats (key up and down, new tempos, key lock off, reverse) and checks that the analyzer hears the new BPM and key.
- `tests/check_stems.py <crate-stems> <model>` splits a synthetic beat whose drums, bass and music are known, and checks the stems against them. CI runs it with the real model on Windows and macOS.
- `crate-selftest` (Linux build) drives the real plugin code: recording a chop through the audio thread and checking every hit in the rendered WAV is the right slice, stems split/mute/solo/cache through the real job path, a full grab through yt-dlp and FFmpeg (`file://` links work offline), project save and restore, audio output, the live flip preview at a different host sample rate, and UI screenshots.

CI runs the analyzer and flip checks on Windows and macOS on every push.

## Fair use of beats

Crate is for previewing and sketching ideas with beats you have the right to use. Downloading a beat isn't a license to release a song on it; lease it or get the producer's OK first. YouTube's terms don't allow downloading most videos, so keep Crate for your own use.
