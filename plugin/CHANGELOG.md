# Crate plugin changelog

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
