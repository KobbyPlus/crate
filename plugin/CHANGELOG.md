# Crate plugin changelog

## 0.5.2

- Fixed: FL Studio still froze ("not responding") on a new project or when closing, even with Crate idle. Crate kept its fonts and logo in global storage, and on Windows those hold on to Direct2D / DirectWrite. They were only let go when FL unloaded Crate's DLL, and shutting Direct2D down at that point deadlocks. They now belong to the Crate window and are released when it closes.
- New Windows test in the build: a small host loads Crate like a DAW, draws its window, closes it and unloads the DLL, and fails if any step hangs.

## 0.5.1

- Fixed: FL Studio could freeze ("one moment", then "not responding") when you started a new project or closed one while Crate was splitting stems or downloading. Crate waited for its helper program to print its next progress line before it could stop, and a stem split can go a long time between lines. Crate now stops its helpers the instant it's closed, so closing takes a moment, not minutes.
- Mixing stems no longer holds a lock the DAW also needs when saving.

## 0.5.0

- **Load audio files, not just links.** Drag a file anywhere onto Crate, click the folder button next to Grab, or paste a file's path into the link box. WAV, MP3, FLAC, AIFF and OGG open straight away; M4A, AAC, Opus, WMA and video files (MP4, MOV, MKV, WebM) go through FFmpeg. Crate makes a WAV of it in Crate Grabs, named with its BPM and key, and everything else works the same: flip, stems, pads, chops, drag out.
- A broken or silent file gets a clear message instead of loading noise.

## 0.4.2

- Fixed: after typing in the link box, the pad keys typed into it instead of playing pads. Clicking anywhere else now hands the keyboard back to the pads.
- Fixed: a pad key or Keys note could stay stuck on if the window lost focus while you held it. Holding keys are let go when Crate loses focus.
- Fixed: in Keys mode the ' key could get stuck on Windows. Keys now runs A to ; (C up to the next E).
- Fixed: in Learn, turning a knob kept re-saving it, and controllers whose pads send CC messages mapped one pad to two. Repeats of what you just mapped are ignored.
- Fixed: a tiny click when a pad played right up to the end of the beat.
- Fixed: scrolling a knob added an undo step for every notch. One scroll is now one undo step.
- Fixed: a size picked on a big screen could open Crate bigger than a smaller screen. It now always fits.
- New tests: a random stress test (thousands of mixed actions and odd buffer sizes), keyboard and Learn handling, and a memory-checker run of all tests.

## 0.4.1

- Fixed: you couldn't leave Learn mode, because the Learn layer covered the Learn button. The button now reads Done while you're learning and always works.

## 0.4.0

- **New look.** One machined faceplate with a glass screen, rubber pads with light strips, real knobs, readouts in Barlow Condensed. Resize the window by dragging its corner, or pick a size in the menu (70% to 150%); everything scales together, so it looks the same at every size.
- **Learn mappings.** Map any pad or control to a computer key, a MIDI pad or note, or a MIDI knob. Pads map one after another, so you can hit your controller's pads in order. Defaults: Z X C V / A S D F / Q W E R / 1 2 3 4 and MIDI C1 to D#2 (Serato and MPC standard). Saved once for every project. Unmapped MIDI notes now tell you what to do instead of doing something unexpected.
- **Serato-style Autoset.** Find samples picks the best spots to sample on the beat and gives a new set every press; star pads to keep them. Also Slicer (with arrows and slice length), Random and Key shift pad.
- **Per-pad sound.** Level, attack, release, filter, key (plus or minus 24), tempo (half to double, with x2 and 1/2) and reverse, on top of the deck. Pads can have an end. Shift-click or Select all to change several pads at once.
- **Mono / Poly, Velocity and Keys mode** (play the selected pad chromatically from a MIDI keyboard, or from the computer keyboard with A as the original pitch and Z / X for octaves).
- **Pads are a 4x4 grid** like an MPC and the MPK mini: pad 1 bottom left.
- **Undo and redo** for pad edits (up to 100 steps, Ctrl+Z / Ctrl+Shift+Z).
- **Zoomable waveform** coloured by frequency, with an overview strip, beat grid, and Shift to snap a flag to the beat.
- Recorded chops now play back through the pad engine with the pads as they were when you recorded, so the WAV matches what you heard exactly.
- Projects saved with 0.3 still open: their chop points come back as pads.

## 0.3.0

- **Stems:** split a beat into Drums, Bass, Melody, Vocals, Guitar and Piano (Demucs v4, 6-stem). Click to mute, right-click to solo. Splits are cached per beat.
- **Pads:** 16 Serato-style pads with chop points shown as numbered flags on the waveform. Find chops on the hits or on the beat grid, drag flags to move them, right-click a pad to set it to the playhead. Play with the mouse, keys 1-8 / Q-I, or MIDI notes C3-D#4. Hold or One-shot mode.
- **Record a chop:** record a pad performance and it renders as its own WAV in a CHOP lane under the original, with key, tempo and stems applied. Optional 1/16 quantize. Drag the original, the flip or the chop.
- The window is reorganised to fit it all: link and Grab in the header, BPM/key/Camelot tiles beside the track, the original/half/double tempo choice now in the menu.

## 0.2.0

- Flip controls laid out like Serato Sample: a KEY / DETUNE box that shows the key letter you'll hear and the shift, and a tempo box with SYNC, ×2 and ½. Shift the key (semitones) and fine tune (cents) without touching the tempo, change the tempo without touching the key, halve, double or sync to your project, turn key lock off to play it like a record, and reverse it. You hear changes live.
- The flipped version saves as a new WAV (`Title (flip) [150 BPM Gm].wav`) a moment after you stop adjusting, so you can drag it straight into your DAW. The original is never changed.
- No longer FL-only: the wording and docs now cover any DAW that loads VST3 or Audio Units.

## 0.1.0

First version: grab a beat from a YouTube link, get the WAV with its BPM and key, drag it into your DAW.
