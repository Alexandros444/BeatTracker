#pragma once

#include "Analyzer.h"
#include "AudioEngine.h"
#include "BeatClock.h"

#include <juce_core/juce_core.h>

#include <atomic>
#include <mutex>

// Reads 22050 Hz audio from the engine, runs beat_this on a sliding window and
// steers the beat clock with each new grid estimate.
class AnalysisThread : public juce::Thread
{
public:
    struct Config
    {
        juce::File modelFile;
        juce::File shortModelFile;  // small model for fast re-lock; none turns it off
        int threads = 4;
        float gateDb = -55.0f;  // no analysis while the input is quieter than this
        bt::Analyzer::Config analyzer;
    };

    struct Status
    {
        bool modelLoaded = false;
        juce::String error;
        double inferenceMs = 0.0;
        bt::GridEstimate last;
        double lastHostTime = 0.0;
    };

    AnalysisThread (AudioEngine& engine, bt::BeatClock& clock);
    ~AnalysisThread() override;

    void configure (const Config& config);   // any thread; takes effect on the next loop
    Status status() const;
    bool inputActive() const noexcept { return active.load(); }

    void run() override;

private:
    void applyPendingConfig();
    void loadShortModel();

    AudioEngine& engine;
    bt::BeatClock& clock;

    mutable std::mutex lock;
    Config pending;
    bool hasPending = false;
    Status current;

    Config config;
    std::unique_ptr<bt::Analyzer> analyzer;
    juce::File loadedModel, loadedShortModel;
    int loadedThreads = 0;
    int64_t samplesRead = 0, streamBase = 0;
    int generation = -1;
    std::atomic<bool> active { false };
};
