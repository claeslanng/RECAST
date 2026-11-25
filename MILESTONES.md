# Milestones and how to test them

## 1. Skeleton (basic sampler)

**What it does:** loads a WAV, AIFF or FLAC file and plays it back like a simple sampler, transposed from its detected root note. No resynthesis yet.

**pluginval:** strictness 5, including editor tests: SUCCESS.

**How to test:**
1. Run `build\SPECTRA_artefacts\Release\Standalone\SPECTRA.exe`. The first time, click *Options* (top left) and pick your audio device and MIDI keyboard.
2. Drag a file from `Desktop\Synth Testing Sounds` onto the big panel, or click **Load sample**.
3. The detected note should appear (for example *CELLO C6 → C5 (261.5 Hz)* in FL naming).
4. Play the on-screen keyboard or your MIDI keyboard. The root key plays the sample unchanged, and other keys transpose it (it speeds up and slows down like a tape).
5. In FL Studio, install it (see README), load SPECTRA on a channel, drop a sample on it and play notes from the piano roll.
