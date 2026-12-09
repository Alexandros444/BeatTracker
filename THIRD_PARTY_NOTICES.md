# Third-party software

BeatTracker is distributed under the GNU Affero General Public License v3 (see `LICENSE`). It includes or links:

| Component | Version | Licence | Text |
| --- | --- | --- | --- |
| [JUCE](https://github.com/juce-framework/JUCE) | 8.0.18-security | AGPLv3 (open-source option) | `licenses/juce.md`, `LICENSE` |
| [Ableton Link](https://github.com/Ableton/link) | 3.1.5 | GPLv2 or later | `licenses/ableton-link.md` |
| [asio (standalone)](https://think-async.com/Asio/), used by Link | bundled with Link | Boost Software License 1.0 | `licenses/asio.txt` |
| [ONNX Runtime](https://github.com/microsoft/onnxruntime) | 1.32.0 | MIT | `licenses/onnxruntime.txt`, `licenses/onnxruntime-ThirdPartyNotices.txt` |
| [beat_this](https://github.com/CPJKU/beat_this) model (`final0`, `small0` checkpoints, exported to ONNX) | 1.1.0 | MIT | `licenses/beat_this.txt` |

The beat_this models are described in: Francesco Foscarin, Jan Schlüter, Gerhard Widmer,
"Beat this! Accurate beat tracking without DBN postprocessing", ISMIR 2024.
