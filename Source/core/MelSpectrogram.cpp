#include "MelSpectrogram.h"

#include <algorithm>
#include <cmath>

namespace bt
{
namespace
{
    // Slaney mel scale (as librosa / torchaudio mel_scale="slaney").
    constexpr double fSp = 200.0 / 3.0;
    constexpr double minLogHz = 1000.0;
    constexpr double minLogMel = minLogHz / fSp;
    const double logStep = std::log (6.4) / 27.0;

    double hzToMel (double hz)
    {
        return hz < minLogHz ? hz / fSp : minLogMel + std::log (hz / minLogHz) / logStep;
    }

    double melToHz (double mel)
    {
        return mel < minLogMel ? mel * fSp : minLogHz * std::exp (logStep * (mel - minLogMel));
    }
} // namespace

MelSpectrogram::MelSpectrogram() : MelSpectrogram (Config {}) {}

MelSpectrogram::MelSpectrogram (const Config& config)
    : cfg (config), fft (config.nFft)
{
    const int n = cfg.nFft;
    window.resize ((size_t) n);
    for (int i = 0; i < n; ++i)
        window[(size_t) i] = 0.5 - 0.5 * std::cos (2.0 * M_PI * i / n); // periodic Hann

    // Triangular filters, no area normalisation (torchaudio melscale_fbanks, norm=None).
    const int nFreqs = n / 2 + 1;
    const double mMin = hzToMel (cfg.fMin), mMax = hzToMel (cfg.fMax);
    std::vector<double> fPts ((size_t) cfg.nMels + 2);
    for (int i = 0; i < cfg.nMels + 2; ++i)
        fPts[(size_t) i] = melToHz (mMin + (mMax - mMin) * i / (cfg.nMels + 1));

    filters.resize ((size_t) cfg.nMels);
    for (int m = 0; m < cfg.nMels; ++m)
    {
        const double lo = fPts[(size_t) m], mid = fPts[(size_t) m + 1], hi = fPts[(size_t) m + 2];
        for (int f = 0; f < nFreqs; ++f)
        {
            const double hz = (cfg.sampleRate / 2.0) * f / (nFreqs - 1);
            const double down = (hz - lo) / (mid - lo);
            const double up = (hi - hz) / (hi - mid);
            const double w = std::max (0.0, std::min (down, up));
            if (w > 0.0)
                filters[(size_t) m].emplace_back (f, w);
        }
    }

    scratch.resize ((size_t) n);
    reset();
}

void MelSpectrogram::reset()
{
    pending.assign ((size_t) cfg.nFft / 2, 0.0f);
}

void MelSpectrogram::computeFrame (const float* frame, float* melOut) const
{
    const int n = cfg.nFft;
    for (int i = 0; i < n; ++i)
        scratch[(size_t) i] = { frame[i] * window[(size_t) i], 0.0 };

    fft.forward (scratch);

    const double norm = 1.0 / std::sqrt ((double) n);
    thread_local std::vector<double> magnitude;
    magnitude.resize ((size_t) n / 2 + 1);
    for (int f = 0; f <= n / 2; ++f)
        magnitude[(size_t) f] = std::abs (scratch[(size_t) f]) * norm;

    for (int m = 0; m < cfg.nMels; ++m)
    {
        double sum = 0.0;
        for (const auto& [bin, weight] : filters[(size_t) m])
            sum += magnitude[(size_t) bin] * weight;
        melOut[m] = (float) std::log1p (cfg.logMultiplier * sum);
    }
}

int MelSpectrogram::push (const float* samples, int count, std::vector<float>& out)
{
    pending.insert (pending.end(), samples, samples + count);

    int produced = 0;
    size_t offset = 0;
    while (pending.size() - offset >= (size_t) cfg.nFft)
    {
        const size_t at = out.size();
        out.resize (at + (size_t) cfg.nMels);
        computeFrame (pending.data() + offset, out.data() + at);
        offset += (size_t) cfg.hop;
        ++produced;
    }
    pending.erase (pending.begin(), pending.begin() + (std::ptrdiff_t) offset);
    return produced;
}

std::vector<float> MelSpectrogram::compute (const std::vector<float>& audio) const
{
    const int pad = cfg.nFft / 2;
    const int len = (int) audio.size();
    if (len <= pad)
        return {};

    std::vector<float> padded ((size_t) (len + 2 * pad));
    for (int i = 0; i < pad; ++i)
    {
        padded[(size_t) i] = audio[(size_t) (pad - i)];                       // reflect start
        padded[(size_t) (pad + len + i)] = audio[(size_t) (len - 2 - i)];     // reflect end
    }
    std::copy (audio.begin(), audio.end(), padded.begin() + pad);

    const int frames = 1 + len / cfg.hop;
    std::vector<float> out ((size_t) frames * (size_t) cfg.nMels);
    for (int k = 0; k < frames; ++k)
        computeFrame (padded.data() + (size_t) k * (size_t) cfg.hop, out.data() + (size_t) k * (size_t) cfg.nMels);
    return out;
}
} // namespace bt
