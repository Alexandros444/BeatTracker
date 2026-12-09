# BeatTracker

Open-source live beat tracker for Windows. It listens to an audio input, finds tempo, beats and downbeats with the
[beat_this](https://github.com/CPJKU/beat_this) neural network, and drives lights and other software through
Ableton Link, MIDI and OSC.

## Download

Get the latest `BeatTracker-<version>-win-x64.zip` from the Releases page, unzip it anywhere and run
`BeatTracker.exe`. It needs 64-bit Windows 10 or 11 and the Microsoft Visual C++ Redistributable (x64), which most
PCs already have; if Windows says a DLL such as `MSVCP140.dll` is missing, install it from
https://aka.ms/vs/17/release/vc_redist.x64.exe.

## Run

`BeatTracker.exe` (in a build: `build\BeatTracker_artefacts\Release\BeatTracker.exe`). Pick your audio input with the gear icon (Preferences > Audio). The window has no title bar: drag its background to move it. It shows the BPM, the input level, a SYNC button (makes the nearest beat the downbeat) and 1/2 / TAP / x2 (1/2 and x2 switch on and off: x2 at 100 BPM gives 200, pressed again back to 100; pressing one while the other is on switches over); the four window edges light up on beats 1 to 4 (top, right, bottom, left). The (i) icon shows statistics (status, confidence, beat counter and more controls). Right-click anywhere for every control, including Lock window size (on by default; unlock it to resize from the window edges), Minimise and Quit.

| Key | Action |
| --- | --- |
| Space | Tap tempo |
| H / D | Half / double tempo on or off |
| R | Resync: the nearest beat becomes the downbeat |
| F | Hold (freeze tempo, ignore audio) |
| Left / Right | Nudge the beat 10 ms earlier / later |
| L / T / I / S | Link on/off, keep on top, statistics, preferences |

Settings and the window position and size are kept in `%APPDATA%\BeatTracker\settings.xml`, saved within a second
of any change, so they carry over to the next start. The total beat count is the plain-text file `counter.txt`
(`total=...`), saved every 10 seconds and on exit.

## Features

- Beat engine: beat_this (full or small model) on a sliding window (default 6 s, updated every 0.5 s), with
  ONNX Runtime on the CPU. A beat clock predicts beats between updates.
- Tempo range folding, half/double, tap tempo, resync, hold, nudge, strict downbeat lock, latency compensation.
- Tempo stability (Preferences > Tracking, or right-click): Responsive follows every change; Balanced (default) holds the
  tempo and beat through drops and confirms a new tempo after 1.5 s; Stable confirms after 4 s and smooths the most.
  Half/double readings count as the same tempo, and a phase jump needs clear downbeats to be accepted.
- Fast re-lock (Preferences > Tracking, on by default): each update also runs the small model on the newest 3 s.
  When it steadily hears a different tempo than the 6 s window, it takes over until both agree, so a sudden tempo
  change is followed sooner (in the test: 6.0 s to 4.8 s with Balanced). Same-tempo disagreements (off-beats) are ignored.
- Beat display on the window edges with patterns (Four Beat, Chase, Bounce, Fill, Flash, Downbeat, Pulse) and your
  own colours; keep on top; optional whole-number BPM; Normal, Techno or Minimal font (right-click > Font).
- Ableton Link (tempo and bar phase, optional start/stop sync).
- MIDI out: 24 ppq clock, start/stop, a note on every beat (separate downbeat note).
- MIDI in: map Tap, Resync, Half, Double, Hold and Nudge to notes or CCs with MIDI learn.
- OSC out (prefix default `/beattracker`): `/beat i(beat in bar) i(beat number)`, `/downbeat i(bar)`, `/bpm f`,
  `/confidence f`, optional `/phase f` 30 times a second.
- OSC in: `/tap`, `/resync`, `/half`, `/double`, `/hold`, `/nudgeback`, `/nudgeforward`, `/bpm f`.
- Metronome click on the audio output.
- Local total beat counter.

## Build

Needs Visual Studio 2022 Build Tools (C++), CMake 3.24+, Git, and the two model files in `models\`:
`beat_this_final0.onnx` and `beat_this_small0.onnx`. Either copy them from a release zip (`models\beat_this.onnx`
and `models\beat_this_small.onnx`, renamed) or export them from the official checkpoints:

```powershell
py -3.12 -m venv tools\.venv
tools\.venv\Scripts\python.exe -m pip install torch torchaudio onnx onnxscript onnxruntime "beat_this @ git+https://github.com/CPJKU/beat_this"
tools\.venv\Scripts\python.exe -I tools\export_model.py .            # beat_this_final0.onnx + test reference data
tools\.venv\Scripts\python.exe -I tools\export_model.py . small0     # beat_this_small0.onnx
```

Then build, test and package:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
cd build\Release; .\CoreTests.exe; cd ..\..
powershell -File tools\package_release.ps1    # dist\BeatTracker-<version>-win-x64.zip
```

CMake downloads ONNX Runtime 1.32.0 (win-x64, checked by SHA-256) into `third_party\` and fetches JUCE 8.0.18 and
Ableton Link 3.1.5 (or uses clones in `third_party\JUCE` and `third_party\link`).

## Licences

BeatTracker is free software under the GNU Affero General Public License v3 (`LICENSE`). It uses JUCE (AGPLv3),
Ableton Link (GPLv2+), ONNX Runtime (MIT) and the beat_this models (MIT); see `THIRD_PARTY_NOTICES.md`.
