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

## 2. Offline engine + test harness

**What it does:** the full analysis and resynthesis engine, plus command-line tools to test it.

- Analysis (`src/engine/Analysis.cpp`) works on left and right separately: YIN pitch, then the prototype's peak picking (Hann 4096/2048 window, 2x zero-padded zero-phase FFT, -80/-90 dB thresholds, parabolic interpolation, up to 256 peaks). After that comes **partial tracking** and assignment to oscillator slots sorted by importance. Each segment gets an exact frequency derived from the measured phases, so the oscillators land on the original phases. Last come the noise residual (128 ERB bands plus left/right coherence) and the transient.
- The synth (`src/engine/Synth.cpp`, `NoiseSynth.cpp`) is the same real-time engine the plugin uses: SSE complex-rotator oscillator bank, 32-sample amplitude ramps, partials above 0.45 x sample rate dropped, and FFT overlap-add shaped noise.

**Score at the original pitch (pass condition: average 80 or higher):**

| Sound | Prototype | SPECTRA engine |
|---|---|---|
| Bass | 88 | 90.0 |
| Cello | 87 | 84.6 |
| Fat synth | 83 | 79.5 |
| Flute | 87 | 83.0 |
| Guitar | 92 | 93.0 |
| Lead synth | 83 | 82.7 |
| Mallet | 78 | 86.7 |
| Pad | 82 | 78.9 |
| Perc hit | 78 | 80.9 |
| Piano | 89 | 89.4 |
| Shaker | 75 | 79.4 |
| Violin | 74 | 74.4 |
| **Average** | **83** | **83.6** |

The checker was validated first. A C++ port of the Python prototype scores 82.7 with it, against the prototype's published 83 (11 of 12 sounds within about 1 point).

Departures from the brief, each chosen because it scored better:
- **Noise envelope: 128 ERB bands** instead of about 64. 64 bands blurred the harmonic structure above 5 kHz: violin went from 69.7 to 74.1.
- **Frame hop N/8** instead of N/4. Bass gained 3.4 and Cello 1.5, with no extra synthesis CPU.
- Analysis runs at the file's own sample rate. The model is stored in seconds and frequency ratios, so it plays at any host rate without resampling the audio first.

**Tools** (in `build\spectra_*_artefacts\Release\`):

```powershell
# Analyse + resynthesise all test sounds, score them, and render -12 / 0 / +12 semitones:
.\build\spectra_render_artefacts\Release\spectra_render.exe --score --semis 0,-12,12 --out renders "$env:USERPROFILE\Desktop\Synth Testing Sounds"
```

```powershell
# Score any render against its original:
.\build\spectra_score_artefacts\Release\spectra_score.exe "original.wav" "render.wav"
```

```powershell
# Detected pitch per file:
.\build\spectra_info_artefacts\Release\spectra_info.exe "$env:USERPROFILE\Desktop\Synth Testing Sounds"
```

`--layers` also writes sines-only and noise-only files, and `--mode proto` renders the prototype port for comparison.

**How to test:** run the first command, then open `renders\` and compare each `[engine +0]` file with its original.
