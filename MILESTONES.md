# Milestones and how to test them

## 1. Skeleton (basic sampler)

**What it does:** loads a WAV, AIFF or FLAC file and plays it back like a simple sampler, transposed from its detected root note. No resynthesis yet.

**pluginval:** strictness 5, including editor tests: SUCCESS.

**How to test:**
1. Run `build\RECAST_artefacts\Release\Standalone\RECAST.exe`. The first time, click *Options* (top left) and pick your audio device and MIDI keyboard.
2. Drag a file from `Desktop\Synth Testing Sounds` onto the big panel, or click **Load sample**.
3. The detected note should appear (for example *CELLO C6 → C5 (261.5 Hz)* in FL naming).
4. Play the on-screen keyboard or your MIDI keyboard. The root key plays the sample unchanged, and other keys transpose it (it speeds up and slows down like a tape).
5. In FL Studio, install it (see README), load RECAST on a channel, drop a sample on it and play notes from the piano roll.

## 2. Offline engine + test harness

**What it does:** the full analysis and resynthesis engine, plus command-line tools to test it.

- Analysis (`src/engine/Analysis.cpp`) works on left and right separately: YIN pitch, then the prototype's peak picking (Hann 4096/2048 window, 2x zero-padded zero-phase FFT, -80/-90 dB thresholds, parabolic interpolation, up to 256 peaks). After that comes **partial tracking** and assignment to oscillator slots sorted by importance. Each segment gets an exact frequency derived from the measured phases, so the oscillators land on the original phases. Last come the noise residual (128 ERB bands plus left/right coherence) and the transient.
- The synth (`src/engine/Synth.cpp`, `NoiseSynth.cpp`) is the same real-time engine the plugin uses: SSE complex-rotator oscillator bank, 32-sample amplitude ramps, partials above 0.45 x sample rate dropped, and FFT overlap-add shaped noise.

**Score at the original pitch (pass condition: average 80 or higher):**

| Sound | Prototype | RECAST engine |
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

**Tools** (in `build\recast_*_artefacts\Release\`):

```powershell
# Analyse + resynthesise all test sounds, score them, and render -12 / 0 / +12 semitones:
.\build\recast_render_artefacts\Release\recast_render.exe --score --semis 0,-12,12 --out renders "$env:USERPROFILE\Desktop\Synth Testing Sounds"
```

```powershell
# Score any render against its original:
.\build\recast_score_artefacts\Release\recast_score.exe "original.wav" "render.wav"
```

```powershell
# Detected pitch per file:
.\build\recast_info_artefacts\Release\recast_info.exe "$env:USERPROFILE\Desktop\Synth Testing Sounds"
```

`--layers` also writes sines-only and noise-only files, and `--mode proto` renders the prototype port for comparison.

**How to test:** run the first command, then open `renders\` and compare each `[engine +0]` file with its original.

## 3. Playable synth

**What it does:** the plugin now plays the resynthesised sound and no longer plays the sample back.

- Loading a sample runs the analysis on a background thread (about 0.2–0.5 s for a 4-second sound). The finished model is handed to the audio thread without locks.
- **16-voice polyphony.** When you go past 16, the oldest note is stolen (released notes first) with a 5 ms fade, so there are no clicks.
- Every voice is the additive engine from milestone 2, transposed by changing the oscillator frequencies (*ratio x note frequency*), so playback speed doesn't change with pitch. Partials above 0.45 x the sample rate are dropped, so high notes don't alias.
- ADSR, velocity sensitivity, pitch bend (default ±2 semitones, adjustable), glide and sustain pedal (CC64) all work.
- **Quality** caps the partials per voice: Eco 64, Normal 128, High 256, Ultra 512.
- The oscillator kernel uses AVX2/FMA when the CPU has it (yours does) and SSE otherwise.

**CPU** (16 voices held at once, stereo, 48 kHz, on this PC's i5-6600K): about 30 % of one core with every partial, 14 % at Eco, and about 12 % for the noise-heavy shaker. A single note costs about 2 %. Measure it yourself with:

```powershell
.\build\recast_bench_artefacts\Release\recast_bench.exe "$env:USERPROFILE\Desktop\Synth Testing Sounds\PAD C5.wav"
```

**Listening renders:** `renders\m3\` holds every test sound an octave down (`-12`), at the original pitch (`+0`) and an octave up (`+12`). `renders\m3\plugin test - cello.wav` is the real plugin playing a chord, an octave-down note with pitch bend, a fast 20-note run on the sustain pedal (voice stealing), and an octave-up note.

**pluginval:** strictness 5: SUCCESS. `recast_plugintest` (drives the real processor with MIDI) passes.

**How to test:**
1. Install the new build (see README). Close FL Studio first so the old copy can be replaced.
2. Load RECAST in FL Studio, drop `CELLO C6.wav` on it, and wait for "Analysing..." to change to the note name.
3. Play chords across the keyboard. Each note should sound like the cello at that pitch, at the same speed (unlike milestone 1's tape-style speed-up).
4. Try the knobs: Attack/Release for the envelope, Glide (then play legato lines), Bend (move the pitch wheel), Partials (turn it down to hear the sound get simpler), Quality.
5. Play more than 16 notes on the sustain pedal. Older notes should drop out smoothly, without clicks.

## 4. Noise and transient layers

**Noise layer:** the residual (original minus sines) is stored as a spectral envelope: 128 ERB bands per 5.8 ms frame, plus how strongly left and right are correlated in each band. On playback it becomes white noise shaped by that envelope (random-phase FFT overlap-add, sine window at 50 % overlap). Calibration check (`recast_render --selftest --maxpeaks 0`): white noise in, noise out at **-0.04 dB**. Uncorrelated stereo noise stays uncorrelated, and mono noise stays mono (L/R correlation 1.00), so wide and centred sounds keep their image.

**Transient layer:** the first 30 ms of the residual after the onset is stored as a short sample. On playback it is mixed in and crossfaded into the noise model over 8 ms. It fixes the "slightly soft attacks" heard in the original test:

| | Transient off | 15 ms | 25 ms | **30 ms (used)** | 40 ms |
|---|---|---|---|---|---|
| Average score | 82.6 | 83.3 | 83.7 | **83.8** | 84.0 |

Biggest gains: Mallet 81.0 → 86.8, Perc hit 79.5 → 81+, Guitar 91.8 → 93.0.

**Unpitched sounds** (shaker, noise): the pitch defaults to C4 in FL naming (130.8 Hz, C3 in standard naming), and the noise layer always follows the played note, so the whole sound transposes.

**Controls:** *Harm/Noise* (left = sines only, centre = both, right = noise only), *Transient* (0–100 %), and *Noise Follows Pitch* (on/off in the host's parameter list; the switch arrives in the UI in milestone 6).

**Renders:** `renders\m4\` holds -12 / +0 / +12 for every sound, plus `[sines]` and `[noise]` files so you can hear each layer on its own.

**pluginval:** strictness 5: SUCCESS.

**How to test:** load `PERC HIT.wav` or `MALLET C6.wav` and turn *Transient* between 0 % and 100 % while playing. At 0 % the attack is softer. Turn *Harm/Noise* fully left, then fully right, to hear each layer alone. Load `SHAKER C5.wav` and play up and down the keyboard: it should transpose like a sampled shaker.

## 5. Stretch, Freeze, Loop, Morph, Formant

**What it does:**
- **Speed / Stretch (0.25–4x):** changes how fast the analysis frames play without changing pitch. Measured: the cello's audible length goes 2.26 s → 4.52 s at x0.5 with the same brightness.
- **Position:** where in the sample each note starts.
- **Freeze:** holds the current frame indefinitely. The partials keep oscillating, so you get a steady drone.
- **Loop** (start, end, crossfade) is **crossfaded in the partial domain**. Before the loop end, each partial glides in frequency and level toward its matching partial at the loop start. At the wrap, the oscillators are re-assigned, so every partial keeps its phase. No click spikes were found, even with the crossfade at 0 %.
- **Morph A↔B:** harmonic *n* of A blends with harmonic *n* of B (log-frequency and level interpolation). Partials without a partner crossfade, and the noise and transient layers blend too. B is transposed to the played note like A, and follows A's position as a fraction of its length.
- **Formant shift (±12 st)** and **Formant preserve** use a spectral envelope stored per frame: a line through the strongest partial near each harmonic. Check: cello brightness (spectral centroid) at -6 / 0 / +6 st is 449 / 552 / 739 Hz. At +7 st, formant preserve brings the brightness back from 825 to 668 Hz (the original is 552).
- **Blur** smooths partial levels over time (0–500 ms). **Inharmonicity** stretches (+) or squeezes (-) the upper partials like a piano or bell.

The noise layer follows loop, morph and formant as well.

**Renders:** `renders\m5\` has stretch x0.5 and x2, freeze, loop with and without crossfade, formant ±6, +7 st with and without formant preserve, blur, inharmonicity, and morph sweeps (cello→flute, pad→violin). Make new ones with:

```powershell
.\build\recast_demo_artefacts\Release\recast_demo.exe "$env:USERPROFILE\Desktop\Synth Testing Sounds\CELLO C6.wav" "$env:USERPROFILE\Desktop\Synth Testing Sounds\FLUTE C6.wav"
```

**pluginval:** strictness 5: SUCCESS. The score at the original pitch is still 83.8.

**How to test:** listen to the renders first. In FL Studio these controls appear in the host's parameter list (the plugin's ▼ menu → *Browse parameters*). The proper knobs and the Slot B loader come in milestone 6.

## 6. Full UI

Follows `reference\RECAST concept.png`: dark theme, teal `#5ee0c8` for harmonics and controls, pink `#ff6fa8` for noise. Screenshots: `renders\ui_100.png` (100 %) and `renders\ui_150.png` (150 %).

- **Header:** an **A** and a **B** slot. Click to load, drop a file on them, right-click to clear. Next to them: detected note (FL naming), Hz, number of partials and sample rate.
- **Partial map:** time × frequency (log scale). Brightness shows partial level, and the pink haze is the noise layer. It shows a teal **playhead for every sounding voice**, the start-position marker (it becomes the **FREEZE** marker when frozen) and the **loop region** with its crossfade zone. Click or drag on the map to set the start position. Right-click for loop start/end. Drop a file on it to load slot A. The **LOOP** and **FREEZE** buttons sit above it.
- **Harmonic / noise balance:** one bar per harmonic (or per frequency band for unpitched sounds), teal = sines and pink = noise, live at the newest voice's playhead. When nothing plays it shows the average over the sound. The morph amount is shown top right.
- **Reshape:** Morph, Stretch, Formant, Inharm., Partials, Blur.
- **Playback / Tone / Amp / Global groups:** every other parameter, plus the *Formant preserve* and *Noise follows pitch* switches. Double-click a knob to reset it, hover for a tooltip.
- **Keyboard:** A0–C8, FL naming (middle C = C5). It lights up for notes from FL's piano roll too.
- **Footer:** CPU use and voice count, or the last error (for example an unreadable file).
- **Resizable:** drag the bottom-right corner. Everything is drawn as vectors and scales together, so it stays sharp at any size and at 100 % or 150 % Windows scaling. The size is saved with the project.
- Not in v1: *Paint / Erase* partials on the map (planned for v2, per the brief).

Engine fixes made while testing the UI: morph used 7x the CPU it should (a slow rounding call in the harmonic matching); it's now about 2x plain playback, as expected for two oscillator banks. Formant processing got faster maths (75 % → 55 % for 16 voices).

**pluginval:** strictness 5, including editor tests: SUCCESS.

**How to test:** install the build (README), open RECAST in FL Studio, and drop `PAD C5.wav` on **A** and `VOILIN C6.wav` on **B**. Hold a chord: you should see one playhead per note moving across the map and the balance bars moving. Turn **Morph**, click **LOOP** and **FREEZE**, and drag on the map. Resize the window from the corner.

## 7. Polish

**Projects reopen without the original samples.** The analysis of both slots is stored inside the project in a compact, gzip-compressed form: 16-bit dB amplitudes, 16-bit log frequency ratios (0.4 cent steps), 8-bit phase residuals and 8-bit noise bands, all delta-coded per partial. That's about 55 KB to 1 MB per 4-second sample, roughly the size of the WAV or smaller. Restoring is instant, and the sound is identical: the score is 83.8 before and after a save/restore (`recast_render --roundtrip`). If the stored data is missing (projects saved with milestones 1–6), RECAST re-analyses the original file from its saved path.

**Presets** (header button, shows the current preset name):
- *Factory presets* change settings on whatever samples are loaded: Init, Faithful, Frozen Drone, Slow Motion x4, Glass, Dark Body, Breath, Morph Pad, Pluck, Lo-Fi Partials.
- *Save preset...* writes a self-contained `.recast` file (settings plus both samples' analysis) to `Documents\Claes Lanng Plugins\RECAST\Presets\`. Saved presets appear in the menu. *Open presets folder* opens that folder in Explorer.

**CPU** (16 voices held, stereo, 48 kHz, 256-sample blocks, this PC's i5-6600K; 100 % = one of its 4 cores):

| Case | Eco (64) | Normal (128) | High (256) | Ultra (512) |
|---|---|---|---|---|
| Cello | 13.6 % | 18.0 % | 26.5 % | 29.5 % |
| Pad (detuned, noisy) | 15.9 % | 23.1 % | 36.5 % | 40.5 % |
| Shaker (mostly noise) | 9.9 % | 11.0 % | 12.9 % | 13.6 % |
| Cello + loop crossfading | | | | 50.6 % |
| Cello + formant +3 | | | | 51.7 % |
| Cello morphing into flute | | | | 66.5 % |

A single voice is about 2 %. Profiling found and fixed three hot spots: SSE → AVX2 oscillator kernel (2x), noise overlap 75 % → 50 % with a sine window, and slow rounding and transcendental maths in the morph and formant paths (morph went from 148 % to 66 %).

**pluginval: strictness 10, all 25 test groups: SUCCESS** (final build). `recast_plugintest` also passes: MIDI, voice stealing, release-to-silence, instant state restore, factory and user presets.

**Known limits / ideas for v2:**
- Paint and erase partials on the map (from the brief).
- Loading a new sample stops the notes that are playing (no fade).
- Morph uses B's analysis at the same relative position as A, and B doesn't get its own loop crossfade.
- Very long samples (up to 60 s) take a few seconds to analyse and make large projects.

**How to test:**
1. Install the final build (README).
2. In FL Studio, load RECAST, drop in `CELLO C6.wav`, pick *Factory presets → Frozen Drone*, and play.
3. Save the FL project, **rename or move the cello WAV**, then reopen the project. RECAST should still play the cello.
4. Click the preset button → *Save preset...*. Open a fresh RECAST instance and load your preset from the menu.

## v1.0.0 update (after your first listen)

- **Sample B is tuned automatically.** B's partials are stored relative to its own detected pitch, so it always plays at the note you press, in tune with A. The detected note now shows on both sample buttons (for example *A · CELLO C6 · C5*, *B · FLUTE C6 · C7*).
  - **B Root** (Reshape panel): set B's real note if detection picked the wrong octave. Auto = detected.
  - **B Tune**: ±24 semitones in cent steps, to detune or layer B an octave up or down.
  - Check: with only B sounding, B Tune +12 roughly doubles its brightness (441 → 1017 Hz) and B Root one octave up halves it (441 → 189 Hz). The noise layer only moves too if *Noise follows pitch* is on, which is why the factors aren't exactly 2x and 0.5x.
- **Preset arrows** either side of the preset name step through the factory presets, then your saved ones, and wrap around.
- **24 factory presets** (14 new): Bell Tower, Shimmer, Underwater, Glitch Loop, Time Smear, Hollow, Whisper, Glide Lead, Soft Keys, Stretched Strings, Sub Body, Detuned Ghost, Freeze Scan, Morph Swell.
- **Vendor "Claes Lanng Plugins", version 1.0.0.** Shown under the logo, in the About page and in the plugin's VST3 info. FL Studio lists it under that vendor. The internal plugin ID didn't change, so projects that already use RECAST still open.
- **About page:** click the RECAST logo. It shows the version, vendor, build date, what RECAST does and quick tips. Click anywhere or press Esc to close.
- **Hover help everywhere:** every knob, button, switch, sample slot, the partial map, the balance bars, the preset arrows and the info box explain what they do, most with a practical tip.
- `install.ps1` now installs to `C:\Program Files\Common Files\VST3\CLAES LANNG PLUGINS\RECAST.vst3` (next to your other plugins there) and removes the older copy from the VST3 root.

**Checks:** score 83.8 (unchanged), `recast_plugintest` all passed (including preset arrows), pluginval strictness 10: SUCCESS. Screenshots: `renders\ui_100.png`, `renders\ui_150.png`, `renders\ui_about.png`.

## v1.1.0: RECAST

- **Renamed to RECAST**: everywhere in the UI, the VST3 (`RECAST.vst3`), the standalone app, the tools (`recast_*`) and the code. The internal plugin ID didn't change, so FL Studio projects that used SPECTRA open with RECAST, and so do SPECTRA presets (`.spectra` files still load). `install.ps1` removes old `SPECTRA.vst3` copies so FL doesn't list the plugin twice. Presets now live in `Documents\Claes Lanng Plugins\RECAST\Presets`. Your "LEAD SYNTH sustained note" preset was copied there.
- **Swap A ⇄ B** (button between the slots): B becomes the main sound and A the morph target; click again to swap back. Root note overrides move with their sounds, and notes you're holding keep playing.
- **A / B focus** on the partial map: the tabs next to *PARTIAL MAP* show either sample; the balance view follows. Dropping a file on the map loads it into the shown slot.
- **Smart loops:**
  - **FIND** searches the sustained part of A for the start/end pair that sounds most alike (level per frequency band, partial frequencies and vibrato position, noise), preferring longer loops, and turns Loop on.
  - **SNAP** (on by default) quietly moves your loop points to the nearest matching moments. The map shows the loop actually played, with dashed lines at your knob positions.
  - The wrap always crossfades for at least 10 ms in the partial domain, even at X-Fade 0 %.
  - RECAST loops partials, not the waveform, and the oscillators keep their phase through the wrap, so there are no waveform zero crossings to snap to. Matching spectra is the equivalent here.
  - With your "LEAD SYNTH sustained note" preset I found no ticks from two octaves down to two octaves up (`recast_presetrender` checks for high-frequency bursts and level dips at every wrap). FIND picks points whose ends match better than the hand-set ones (match cost 0.9 against 2.1).
- **Poly / Mono** (GLOBAL group): Mono plays one voice with legato. Overlapping notes glide with *Glide* and don't restart the envelope, and releasing a key returns to the previous held key (last-note priority). The *Glide Lead* preset uses Mono.
- **Undo / Redo** (curved arrows left of the presets, or Ctrl+Z / Ctrl+Y): up to 100 steps covering knobs, buttons, presets, swaps and loaded or cleared samples. Host automation isn't recorded as undo steps.
- **Redesigned knobs:** the same dial size across each panel, a glow on the value arc, a shaded cap with a pointer and an end dot, small-caps labels, and the value highlighted on hover. The UI is wider (1280 x 760 design size) so nothing is squeezed, and RESHAPE is two rows of four.
- **Skins:** Midnight (original), Ember (warm amber/violet), Arctic (light). Pick one from the *Skin* button in the footer. It applies to all RECAST windows and is remembered.
- **Presets** are listed and stepped through as *Init* first, then A–Z, factory and user alike.

**Checks:** `recast_plugintest` covers mono/poly voice counts, A/B swap and swap back, FIND, undo/redo of a loop and of a cleared sample, alphabetical preset order and the preset arrows. Score at the original pitch: 83.8 (unchanged).
