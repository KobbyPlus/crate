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
- **Or bring your own file:** drag an audio or video file onto Crate (or use the folder button) and it gets the same treatment as a grab: a WAV in Crate Grabs named with its BPM and key, then flip, stems, pads and chops. WAV, MP3, FLAC, AIFF and OGG open directly; M4A, AAC, Opus, WMA and video files go through FFmpeg.
- **Pads, like Serato Sample:** 16 pads in a 4x4 grid, each a chop with its own start (a numbered flag on the waveform) and optional end (a tab under it). **Find samples** fills them with the best spots to sample, on the beat; press it again for a different set, and star the pads you want to keep. The other ways to fill them: **Slicer** (even slices from the playhead, with arrows to move them and a slice length from 1/16 to 4 bars), **Random**, and **Key shift pad** (the selected pad on every pad, a semitone apart). Every pad has its own **level, attack, release, filter, key (plus or minus 24 semitones), tempo (half to double) and reverse**, on top of the deck's key and tempo. **Hold** or **One-shot**, **Mono** or **Poly**, **Velocity**, and **Keys** mode, which plays the selected pad up and down your MIDI keyboard or your computer keyboard like an instrument. Undo and redo cover all pad edits. The waveform zooms with the scroll wheel and is coloured by frequency (lows red, mids violet, highs lavender).
- **Learn:** map any pad or control to a computer key, a MIDI pad or note, or a MIDI knob. Hit Learn, click the thing, then press the key, hit the pad or turn the knob. Mapping pads one after another moves on to the next pad, so you can click pad 1 and hit your controller's pads in order. Out of the box, pads play from Z X C V / A S D F / Q W E R / 1 2 3 4 (laid out like the grid) and MIDI notes C1 to D#2, the Serato and MPC standard. Mappings are saved once and work in every project.
- **Record a chop:** hit Record, play the pads, hit Record again. Your performance renders as its own WAV (`Title (chop) [150 BPM Gm].wav`) in the CHOP lane under the original, with your key, tempo and stem settings applied. It plays back exactly what you heard, including each pad's own key, tempo and envelope, using the pads as they were when you recorded. Quantize snaps hits to 1/16 notes. Drag the original, the flip or the chop, whichever you want.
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
| `src/Pads.cpp` | Autoset: Find samples (beats scored for a clear hit, a section change, a bar line and loudness, then the best or a fresh weighted draw), Slicer, Random, Key shift pad |
| `src/Sampler.cpp` | The pad engine: a voice per hit, each with its own stretcher, envelope and filter. Also renders recorded takes offline through the same engine |
| `src/Mapping.cpp` | Learn: key, MIDI note and MIDI knob mappings, saved once for all projects, with lock-free lookups for the audio thread |
| `src/Waveform.cpp` | The zoomable, frequency-coloured waveform data |
| `src/Flip.cpp` | Key and tempo: [Signalsmith Stretch](https://github.com/Signalsmith-Audio/signalsmith-stretch) (MIT) for independent pitch and time, windowed-sinc resampling for key-lock-off. A streaming player for live preview and an offline renderer for the WAV |
| `src/PluginProcessor.cpp` | State, preview, host sync, MIDI trigger, the background flip renderer, project save/restore, recent list |
| `src/PluginEditor.cpp` | The UI: one faceplate laid out at 1120 x 760 and scaled to any window size |
| `src/Theme.cpp` | Colours (shared with the extension), Inter for text and Barlow Condensed for readouts |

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
- `crate-selftest` (Linux build) drives the real plugin code: importing WAV, MP3, FLAC, M4A, MP4 and rejecting broken or silent files (`import`), a random stress test (`fuzz`), the editor's keyboard and Learn handling (`keys`), MIDI pads, Keys mode, learned notes and knobs, mono/poly and one-shot through the audio thread; Find samples, Slicer, Random, Key shift pad, stars and undo; recording a chop through the audio thread and checking every hit in the rendered WAV is the right slice, stems split/mute/solo/cache through the real job path, a full grab through yt-dlp and FFmpeg (`file://` links work offline), project save and restore, audio output, the live flip preview at a different host sample rate, and UI screenshots.

CI runs the analyzer and flip checks on Windows and macOS on every push.

## Fair use of beats

Crate is for previewing and sketching ideas with beats you have the right to use. Downloading a beat isn't a license to release a song on it; lease it or get the producer's OK first. YouTube's terms don't allow downloading most videos, so keep Crate for your own use.
