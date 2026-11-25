# SPECTRA

A VST3 instrument (and standalone app) for Windows. You drop in a sample and SPECTRA rebuilds it as a playable additive synth: hundreds of sine partials plus a shaped-noise layer.

Built with JUCE 8. JUCE is free for personal use. **If you plan to sell SPECTRA, read the JUCE licence terms first** (https://juce.com/legal/juce-8-licence/). Commercial use may need a paid JUCE licence, or releasing the source under the AGPLv3.

## Building

You need Visual Studio 2022 (or its Build Tools) with the *Desktop development with C++* workload, CMake and Git. All three are already on this PC.

Open PowerShell in this folder and run:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
```

The first run downloads JUCE (about 150 MB) and takes a few minutes. After that, rebuilds are quick.

Outputs:

| What | Where |
|---|---|
| VST3 plugin | `build\SPECTRA_artefacts\Release\VST3\SPECTRA.vst3` |
| Standalone app | `build\SPECTRA_artefacts\Release\Standalone\SPECTRA.exe` |
| Command-line tools | `build\spectra_*_artefacts\Release\spectra_*.exe` |

## Installing into FL Studio

1. Copy the plugin into `C:\Program Files\Common Files\VST3\CLAES LANNG PLUGINS\`, next to your other Claes Lanng plugins. Windows needs admin rights for that folder. Either drag `SPECTRA.vst3` there in Explorer and click *Continue* when Windows asks, or run `install.ps1` from an admin PowerShell. The script also removes any older copy from the VST3 root folder:
   ```powershell
   powershell -ExecutionPolicy Bypass -File "$env:USERPROFILE\Documents\SPECTRA\install.ps1"
   ```
2. **Close FL Studio before copying** if SPECTRA is already loaded in a project. Windows won't overwrite a plugin that's in use.
3. In FL Studio: **Options → Manage plugins → Find installed plugins** (or *Find more plugins*). SPECTRA shows up under *Installed → Generators → VST3*. Tick the star next to it to add it to your plugin database.
4. Add it to the Channel Rack like any other instrument.

## Using it

1. Drop a WAV, AIFF or FLAC on **A** (or on the partial map), or click **A** to browse. It takes about half a second to analyse.
2. Play. The note your sample was recorded at plays it back as recorded. Other notes transpose the partials, so the timing stays the same.
3. Optional: load a second sound on **B** and turn **Morph**.
4. Your project remembers the samples, analysis included, so you can move or delete the original files.
5. **Presets** (button next to A): factory settings, or *Save preset...* for a self-contained preset file in `Documents\SPECTRA\Presets`.

Hover any knob for a short explanation. Double-click a knob to reset it.

## Note names

FL Studio calls middle C (MIDI 60, 261.6 Hz) **C5**, and SPECTRA's UI uses the same names. Your test files' names don't match their measured pitch: `FLUTE C6.wav` measures 1047 Hz, for example. SPECTRA always uses the measured pitch. You can override it with the *Root Note* control.

## Validation

Every hand-off is checked with [pluginval](https://github.com/Tracktion/pluginval):

```powershell
.\tools\pluginval\pluginval.exe --strictness-level 10 --validate-in-process --validate build\SPECTRA_artefacts\Release\VST3\SPECTRA.vst3
```

See `MILESTONES.md` for what each milestone added and how to test it.
