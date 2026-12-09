#pragma once

#include "Fft.h"

#include <vector>

namespace bt
{
// Log-mel spectrogram in the input format of the beat_this model:
// 22050 Hz mono, 1024-point periodic Hann window, hop 441 (50 frames/s),
// 128 Slaney-scale mel bands from 30 Hz to 11 kHz, magnitude spectrum scaled
// by 1/sqrt(nFft), then log(1 + 1000 * mel).
class MelSpectrogram
{
public:
    struct Config
    {
        double sampleRate = 22050.0;
        int nFft = 1024;
        int hop = 441;
        int nMels = 128;
        double fMin = 30.0;
        double fMax = 11000.0;
        double logMultiplier = 1000.0;
    };

    MelSpectrogram();
    explicit MelSpectrogram (const Config& config);

    const Config& config() const noexcept { return cfg; }
    int numMels() const noexcept { return cfg.nMels; }
    double framesPerSecond() const noexcept { return cfg.sampleRate / cfg.hop; }

    // Streaming: feed mono samples at config().sampleRate. Each completed frame
    // (numMels() floats) is appended to `out`. Returns the number of new frames.
    // Frame k is centred on input sample k * hop (the stream starts with
    // nFft/2 zeros, like a centred STFT).
    int push (const float* samples, int count, std::vector<float>& out);
    void reset();

    // Offline: frames of a whole signal, centred with reflect padding (as torch.stft).
    std::vector<float> compute (const std::vector<float>& audio) const;

    // One frame from nFft consecutive samples.
    void computeFrame (const float* frame, float* melOut) const;

private:
    Config cfg;
    Fft fft;
    std::vector<double> window;
    std::vector<std::vector<std::pair<int, double>>> filters; // per mel: (bin, weight)
    std::vector<float> pending;
    mutable std::vector<std::complex<double>> scratch;
};
} // namespace bt
