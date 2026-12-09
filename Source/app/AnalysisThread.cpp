#include "AnalysisThread.h"

#include "HostTime.h"

AnalysisThread::AnalysisThread (AudioEngine& e, bt::BeatClock& c)
    : juce::Thread ("Beat analysis"), engine (e), clock (c)
{
}

AnalysisThread::~AnalysisThread()
{
    stopThread (4000);
}

void AnalysisThread::configure (const Config& newConfig)
{
    std::lock_guard g (lock);
    pending = newConfig;
    hasPending = true;
    notify();
}

AnalysisThread::Status AnalysisThread::status() const
{
    std::lock_guard g (lock);
    return current;
}

void AnalysisThread::applyPendingConfig()
{
    Config next;
    {
        std::lock_guard g (lock);
        if (! hasPending)
            return;
        next = pending;
        hasPending = false;
    }

    const bool reload = analyzer == nullptr || next.modelFile != loadedModel || next.threads != loadedThreads;
    const bool reloadShort = reload || next.shortModelFile != loadedShortModel;
    config = next;
    if (! reload)
    {
        analyzer->setConfig (config.analyzer);
        if (reloadShort)
            loadShortModel();
        return;
    }

    std::string error;
    auto model = bt::BeatThisModel::load (config.modelFile.getFullPathName().toWideCharPointer(), config.threads, error);
    {
        std::lock_guard g (lock);
        current.modelLoaded = model != nullptr;
        current.error = model != nullptr ? juce::String() : "Could not load the beat model " + config.modelFile.getFullPathName() + ": " + juce::String (error);
    }
    loadedModel = config.modelFile;
    loadedThreads = config.threads;
    analyzer = model != nullptr ? std::make_unique<bt::Analyzer> (std::move (model), config.analyzer) : nullptr;
    loadShortModel();
    streamBase = samplesRead;
}

void AnalysisThread::loadShortModel()
{
    loadedShortModel = config.shortModelFile;
    if (analyzer == nullptr)
        return;
    std::unique_ptr<bt::BeatThisModel> shortModel;
    std::string error;
    if (config.shortModelFile != juce::File())
        shortModel = bt::BeatThisModel::load (config.shortModelFile.getFullPathName().toWideCharPointer(), config.threads, error);
    analyzer->setShortModel (std::move (shortModel)); // fast re-lock stays off if the model is missing
}

void AnalysisThread::run()
{
    std::vector<float> buffer (4096);

    while (! threadShouldExit())
    {
        applyPendingConfig();

        if (const int gen = engine.streamGeneration(); gen != generation)
        {
            generation = gen;
            if (analyzer != nullptr)
                analyzer->reset();
            streamBase = samplesRead;
        }

        const int n = engine.readAnalysisSamples (buffer.data(), (int) buffer.size());
        if (n == 0)
        {
            wait (5);
            continue;
        }
        samplesRead += n;
        if (analyzer == nullptr)
            continue;
        analyzer->push (buffer.data(), n);

        const bool isActive = engine.inputLevelDb() > config.gateDb;
        active.store (isActive);
        if (! analyzer->due())
            continue;

        // Behind by more than one hop (slow machine): catch up on audio first.
        if (engine.pendingAnalysisSamples() > (int) (config.analyzer.hopSeconds * AudioEngine::analysisRate))
            continue;

        if (! isActive)
        {
            clock.applyEstimate (bt::hostNow(), 0.5, 0.0, 0, 0.0, 0.0); // reports zero confidence
            analyzer->skip();
            continue;
        }

        std::string error;
        const auto estimate = analyzer->analyze (error);
        const double now = bt::hostNow();
        const double base = (double) streamBase / AudioEngine::analysisRate;
        if (estimate.valid)
        {
            const double anchorHost = engine.streamTimeToHost (base + estimate.anchorTime);
            clock.applyEstimate (now, estimate.period, anchorHost, estimate.downbeatIndex,
                                 estimate.confidence, estimate.downbeatConfidence);
        }
        else
        {
            clock.applyEstimate (now, 0.5, 0.0, 0, 0.0, 0.0);
        }

        std::lock_guard g (lock);
        current.inferenceMs = analyzer->lastInferenceMs();
        current.last = estimate;
        current.lastHostTime = now;
        if (! error.empty())
            current.error = juce::String (error);
    }
}
