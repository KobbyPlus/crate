# Crate for FL Studio

**Paste a YouTube link. Get the WAV, the BPM and the key. Drag it into your Playlist.**

A VST3 plugin (plus AU and a standalone app on Mac) in the same purple, black and red as the Crate browser extension. It replaces the "YouTube converter tab + BPM/key website" routine with one box inside FL.

![Crate for FL Studio](docs/screenshot.png)

## What it does

- **Grab:** paste a link (or just hit Grab and it uses whatever you copied). Live progress while it downloads and converts.
- **WAV on disk:** saved to `Documents/Crate Grabs`, named like `Title [140 BPM F#m].wav`, so the clip name in FL tells you the tempo and key.
- **BPM:** its own detector, checked against half and double time. Click it to copy. If the beat is labelled the other way (70 vs 140), click the number you want in the Half / Double tile.
- **Key + Camelot:** with the relative key (same notes) and the Camelot neighbours that mix cleanly. Flags tracks that sit off A440.
- **Drag to FL:** drag the waveform onto the Playlist or a channel. Click the waveform to preview from that spot.
- **Play along with FL:** the beat follows FL's song position while FL plays, so you can write over it without dragging it in. A note in the piano roll also plays it from the top.
- **Remembers:** the loaded beat saves with your FL project. Recent grabs live in the menu.

## Install

Grab the zip for your system from the repo's **Actions** tab (latest "Crate for FL Studio" run, Artifacts) or from a release tagged `fl-v*`, then follow `INSTALL-WINDOWS.txt` or `INSTALL-MAC.txt` inside it.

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
| `src/PluginProcessor.cpp` | State, preview playback, host sync, MIDI trigger, project save/restore, recent list |
| `src/PluginEditor.cpp` | The UI |
| `src/Theme.cpp` | Colours and the Inter font, shared with the extension |

The link is passed straight to yt-dlp as an argument (never through a shell) and after `--`, so a pasted link can't be read as an option.

## Build it yourself

Needs CMake 3.22+ and a C++17 compiler (Visual Studio 2022 on Windows, Xcode on Mac). JUCE downloads automatically.

```
cmake -S fl-plugin -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target Crate_VST3 Crate_Standalone
```

The plugin lands in `build/Crate_artefacts/Release/VST3/Crate.vst3`.

## Tests

- `tests/make_test_beats.py` synthesises beats with a known BPM and key (trap, drill, triplet hats, boom bap with swing, house, R&B, a detuned one).
- `tests/check_analyzer.py <crate-analyze>` runs the detector on them and fails the build if any answer is wrong. Half/double time and relative keys count as soft misses. CI runs this on every push.
- `crate-selftest` (Linux build) drives the real plugin code: a full grab through yt-dlp and FFmpeg (`file://` links work offline), project save and restore, audio output, and UI screenshots.

## Fair use of beats

Crate is for previewing and sketching ideas with beats you have the right to use. Downloading a beat isn't a license to release a song on it; lease it or get the producer's OK first. YouTube's terms don't allow downloading most videos, so keep Crate for your own use.
