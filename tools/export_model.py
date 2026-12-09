"""Export the open-source beat_this model (CPJKU/beat_this, MIT) to ONNX and
write reference data for the C++ tests.

Usage: python export_model.py <BeatTracker project dir>
"""

import json
import pathlib
import sys

import numpy as np
import torch

from beat_this.inference import load_model
from beat_this.preprocessing import LogMelSpect

SR = 22050
BPM = 128.0


class Wrapper(torch.nn.Module):
    def __init__(self, model):
        super().__init__()
        self.model = model

    def forward(self, spect):
        out = self.model(spect)
        return out["beat"], out["downbeat"]


def drum_loop(seconds: float, bpm: float, sr: int) -> np.ndarray:
    """4/4 pattern: kick on beats 1 and 3, snare on 2 and 4, hi-hat eighths,
    accented crash on every downbeat, bass note per beat."""
    rng = np.random.default_rng(1)
    n = int(seconds * sr)
    out = np.zeros(n, dtype=np.float64)
    period = 60.0 / bpm

    def add(at: float, sound: np.ndarray):
        i = int(round(at * sr))
        if i >= n:
            return
        j = min(n, i + len(sound))
        out[i:j] += sound[: j - i]

    t = np.arange(int(0.4 * sr)) / sr
    kick = np.sin(2 * np.pi * (50 + 100 * np.exp(-t * 30)) * t) * np.exp(-t * 12)
    snare = (rng.standard_normal(len(t)) * 0.6 + np.sin(2 * np.pi * 190 * t)) * np.exp(-t * 20)
    hat = rng.standard_normal(int(0.05 * sr)) * np.exp(-np.arange(int(0.05 * sr)) / sr * 90) * 0.3
    crash = rng.standard_normal(int(0.8 * sr)) * np.exp(-np.arange(int(0.8 * sr)) / sr * 5) * 0.25
    bass_t = np.arange(int(period * sr)) / sr

    beat = 0
    while beat * period < seconds:
        at = beat * period
        in_bar = beat % 4
        if in_bar in (0, 2):
            add(at, kick)
        else:
            add(at, snare * 0.8)
        if in_bar == 0:
            add(at, crash)
        add(at, hat)
        add(at + period / 2, hat * 0.7)
        note = [55.0, 55.0, 65.4, 73.4][(beat // 4) % 4]
        add(at, 0.3 * np.sin(2 * np.pi * note * bass_t) * np.exp(-bass_t * 3))
        beat += 1
    return (out / np.max(np.abs(out)) * 0.8).astype(np.float32)


def main():
    root = pathlib.Path(sys.argv[1]).resolve()
    checkpoint = sys.argv[2] if len(sys.argv) > 2 else "final0"
    models = root / "models"
    ref = root / "Tests" / "reference"
    models.mkdir(parents=True, exist_ok=True)
    ref.mkdir(parents=True, exist_ok=True)

    model = load_model(checkpoint, device="cpu").eval()
    wrapper = Wrapper(model).eval()

    onnx_path = models / f"beat_this_{checkpoint}.onnx"
    dummy = torch.zeros(1, 400, 128)
    torch.onnx.export(
        wrapper,
        (dummy,),
        str(onnx_path),
        input_names=["spect"],
        output_names=["beat", "downbeat"],
        dynamic_axes={"spect": {1: "frames"}, "beat": {1: "frames"}, "downbeat": {1: "frames"}},
        opset_version=17,
        dynamo=False,
    )
    print("exported", onnx_path, onnx_path.stat().st_size, "bytes")

    # Reference signal, spectrogram and logits.
    audio = drum_loop(12.0, BPM, SR)
    mel = LogMelSpect()(torch.from_numpy(audio)).numpy().astype(np.float32)  # frames x 128
    with torch.inference_mode():
        beat, down = wrapper(torch.from_numpy(mel)[None])
    beat = beat[0].numpy().astype(np.float32)
    down = down[0].numpy().astype(np.float32)

    import onnxruntime as ort

    sess = ort.InferenceSession(str(onnx_path), providers=["CPUExecutionProvider"])
    ob, od = sess.run(["beat", "downbeat"], {"spect": mel[None]})
    err = float(max(np.max(np.abs(ob[0] - beat)), np.max(np.abs(od[0] - down))))
    print("onnx vs torch max abs diff:", err)
    if err > 1e-2:
        raise SystemExit("ONNX export does not match PyTorch")
    if checkpoint != "final0":
        return  # reference data is generated with the default model only

    audio.tofile(ref / "audio.f32")
    mel.tofile(ref / "mel.f32")
    beat.tofile(ref / "beat.f32")
    down.tofile(ref / "downbeat.f32")
    (ref / "meta.json").write_text(
        json.dumps({"sampleRate": SR, "bpm": BPM, "samples": len(audio), "frames": int(mel.shape[0]), "mels": int(mel.shape[1])})
    )
    peaks = [int(i) for i in range(1, len(beat) - 1) if beat[i] > 0 and beat[i] >= beat[i - 1] and beat[i] >= beat[i + 1]]
    print("frames", mel.shape, "beat peaks (frames):", peaks[:12], "...")


if __name__ == "__main__":
    main()
