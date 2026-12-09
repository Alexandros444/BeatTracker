#include "Analyzer.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace bt
{
Analyzer::Analyzer (std::unique_ptr<BeatThisModel> m, const Config& config)
    : model (std::move (m)), cfg (config)
{
}

void Analyzer::setConfig (const Config& config)
{
    cfg = config;
}

void Analyzer::setShortModel (std::unique_ptr<BeatThisModel> m)
{
    shortModel = std::move (m);
    disagreeHops = 0;
    overriding = false;
}

void Analyzer::reset()
{
    disagreeHops = 0;
    overriding = false;
    mel.reset();
    window.clear();
    newFrames.clear();
    totalFrames = totalSamples = lastAnalyzedFrame = 0;
}

void Analyzer::push (const float* samples, int count)
{
    newFrames.clear();
    const int produced = mel.push (samples, count, newFrames);
    totalSamples += count;
    totalFrames += produced;
    window.insert (window.end(), newFrames.begin(), newFrames.end());

    const size_t maxValues = (size_t) (cfg.windowSeconds * mel.framesPerSecond()) * (size_t) mel.numMels();
    if (window.size() > maxValues)
        window.erase (window.begin(), window.begin() + (std::ptrdiff_t) (window.size() - maxValues));
}

bool Analyzer::due() const
{
    const double fps = mel.framesPerSecond();
    return totalFrames >= (int64_t) (cfg.minSeconds * fps)
        && totalFrames - lastAnalyzedFrame >= (int64_t) std::max (1.0, cfg.hopSeconds * fps);
}

double Analyzer::streamSeconds() const
{
    return (double) totalSamples / sampleRate;
}

GridEstimate Analyzer::analyze (std::string& error)
{
    lastAnalyzedFrame = totalFrames;
    const int mels = mel.numMels();
    const int frames = (int) (window.size() / (size_t) mels);
    if (frames < 8 || model == nullptr)
        return {};

    flat.assign (window.begin(), window.end());
    const auto start = std::chrono::steady_clock::now();
    if (! model->run (flat.data(), frames, mels, beatLogits, downbeatLogits, error))
        return {};

    // Frame k of the stream is centred on sample k * hop, i.e. at k / fps seconds.
    const double fps = mel.framesPerSecond();
    const double windowStart = (double) (totalFrames - frames) / fps;
    const auto longGrid = estimateGrid (beatLogits, downbeatLogits, fps, windowStart, cfg.grid);

    const int shortFrames = (int) (cfg.shortSeconds * fps);
    if (shortModel == nullptr || shortFrames < 8 || shortFrames >= frames)
    {
        inferenceMs = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - start).count();
        overriding = false;
        return longGrid;
    }

    std::string shortError;
    GridEstimate shortGrid;
    const float* newest = flat.data() + (size_t) (frames - shortFrames) * (size_t) mels;
    if (shortModel->run (newest, shortFrames, mels, beatLogits, downbeatLogits, shortError))
    {
        auto grid = cfg.grid;
        grid.recencySeconds = cfg.shortRecencySeconds;
        shortGrid = estimateGrid (beatLogits, downbeatLogits, fps, (double) (totalFrames - shortFrames) / fps, grid);
    }
    inferenceMs = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - start).count();

    const auto previousShort = shortEstimate;
    shortEstimate = shortGrid;
    const bool trusted = shortGrid.valid && shortGrid.maxResidual < cfg.shortMaxResidual
                      && shortGrid.confidence >= cfg.shortMinConfidence;
    const bool steady = disagreeHops == 0 || (previousShort.valid && ! disagrees (previousShort, shortGrid));
    // Only a different tempo counts: with the same tempo, a short window that disagrees in
    // phase has usually locked onto off-beats (hi-hats, breakdowns), not a real change.
    const bool newTempo = ! longGrid.valid || std::abs (shortGrid.period - longGrid.period) > cfg.disagreeTempo * longGrid.period;
    if (trusted && steady && newTempo)
        disagreeHops = std::min (disagreeHops + 1, cfg.shortConfirmHops);
    else
        disagreeHops = 0;
    overriding = disagreeHops >= cfg.shortConfirmHops;
    return overriding ? shortGrid : longGrid;
}

bool Analyzer::disagrees (const GridEstimate& a, const GridEstimate& b) const
{
    if (std::abs (b.period - a.period) > cfg.disagreeTempo * a.period)
        return true;
    // Distance of b's newest beat from the nearest beat of grid a.
    const double offset = std::remainder ((b.anchorTime - a.anchorTime) / a.period, 1.0) * a.period;
    return std::abs (offset) > cfg.disagreePhase;
}
} // namespace bt
