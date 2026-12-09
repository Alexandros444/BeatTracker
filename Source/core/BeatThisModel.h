#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace bt
{
// Runs the beat_this network (ONNX export) on a log-mel spectrogram.
// Input: frames x 128 mel values. Output: one beat logit and one downbeat logit
// per frame (logit > 0 means probability > 0.5).
class BeatThisModel
{
public:
    ~BeatThisModel();

    static std::unique_ptr<BeatThisModel> load (const std::filesystem::path& modelFile,
                                                int threads,
                                                std::string& error);

    bool run (const float* spect, int frames, int mels,
              std::vector<float>& beatLogits,
              std::vector<float>& downbeatLogits,
              std::string& error);

private:
    BeatThisModel();
    struct Impl;
    std::unique_ptr<Impl> impl;
};

// Frames whose logit is above `threshold` and is the maximum within +-radius
// frames. Plateaus of equal maxima yield a single (middle) frame.
std::vector<int> pickPeaks (const std::vector<float>& logits, float threshold = 0.0f, int radius = 3);
} // namespace bt
