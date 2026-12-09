#pragma once

#include "BeatThisModel.h"
#include "GridEstimator.h"
#include "MelSpectrogram.h"

#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <vector>

namespace bt
{
// Sliding-window beat analysis: 22050 Hz mono audio in, beat grid out.
// Every `hopSeconds` the newest `windowSeconds` of spectrogram are run through
// the model and a grid is fitted. Stream time 0 is the first sample pushed.
//
// Fast re-lock: after a sudden tempo change the model keeps following the old
// grid for a few seconds, because the long window still holds the old tempo.
// With a short model set, each hop also analyses the newest `shortSeconds`.
// When that grid is self-consistent and has a different tempo from the long one for
// `shortConfirmHops` hops in a row (each short grid also agreeing with the one
// before), it is returned instead until they agree again.
class Analyzer
{
public:
    struct Config
    {
        double windowSeconds = 6.0;
        double hopSeconds = 0.5;
        double minSeconds = 3.0;   // no estimate before this much audio
        GridSettings grid;

        double shortSeconds = 3.0;         // short window length
        double shortRecencySeconds = 2.0;  // weight decay inside the short window
        int shortConfirmHops = 2;          // disagreeing hops in a row before switching
        double shortMaxResidual = 0.04;    // s; beats must sit this close to the short grid
        double shortMinConfidence = 0.3;   // short grids score lower: fewer beats
        double disagreeTempo = 0.03;       // relative period difference that counts as a new tempo
        double disagreePhase = 0.05;       // s; consecutive short grids must agree this closely
    };

    Analyzer (std::unique_ptr<BeatThisModel> model, const Config& config);

    void setConfig (const Config& config);

    // Model for the short window; nullptr turns fast re-lock off.
    void setShortModel (std::unique_ptr<BeatThisModel> shortModel);
    bool hasShortModel() const noexcept { return shortModel != nullptr; }

    // True when the last estimate came from the short window.
    bool usingShortWindow() const noexcept { return overriding; }
    const Config& config() const noexcept { return cfg; }

    void push (const float* samples, int count);

    // True when a new analysis is due.
    bool due() const;

    // Runs the model on the current window. Returns an invalid estimate on error.
    GridEstimate analyze (std::string& error);

    // Marks the current hop as handled without running the model (e.g. silence).
    void skip() noexcept { lastAnalyzedFrame = totalFrames; }

    double streamSeconds() const;          // audio time pushed so far
    double lastInferenceMs() const noexcept { return inferenceMs; }
    void reset();

    static constexpr double sampleRate = 22050.0;

private:
    bool disagrees (const GridEstimate& a, const GridEstimate& b) const; // tempo or phase

    std::unique_ptr<BeatThisModel> model, shortModel;
    Config cfg;
    GridEstimate shortEstimate; // previous short-window grid
    int disagreeHops = 0;
    bool overriding = false;
    MelSpectrogram mel;
    std::vector<float> newFrames;
    std::deque<float> window;      // frames x mels, oldest first
    int64_t totalFrames = 0;
    int64_t totalSamples = 0;
    int64_t lastAnalyzedFrame = 0;
    double inferenceMs = 0.0;
    std::vector<float> flat, beatLogits, downbeatLogits;
};
} // namespace bt
