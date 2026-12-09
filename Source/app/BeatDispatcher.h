#pragma once

#include "AnalysisThread.h"
#include "AudioEngine.h"
#include "BeatClock.h"
#include "BeatCounter.h"
#include "LinkSync.h"
#include "MidiIo.h"
#include "OscIo.h"

#include <juce_core/juce_core.h>

#include <atomic>

// A 1 ms high-resolution timer that turns the beat clock into output events:
// MIDI clock and notes, OSC, metronome, Link updates and the beat counter.
class BeatDispatcher : private juce::HighResolutionTimer
{
public:
    BeatDispatcher (bt::BeatClock&, AudioEngine&, AnalysisThread&, MidiIo&, OscIo&, LinkSync&, bt::BeatCounter&);
    ~BeatDispatcher() override;

    void start();
    void stop();

    // Positive: events fire earlier, to make up for latency further down the chain.
    std::atomic<double> latencySeconds { 0.0 };
    std::atomic<bool> metronome { false };
    std::atomic<bool> countOnlyWhenLocked { true };
    std::atomic<int> beatsPerBar { 4 };

    // For the UI.
    std::atomic<int64_t> lastBeat { 0 };
    std::atomic<int> lastBeatInBar { 0 };

private:
    void hiResTimerCallback() override;

    bt::BeatClock& clock;
    AudioEngine& audio;
    AnalysisThread& analysis;
    MidiIo& midi;
    OscIo& osc;
    LinkSync& link;
    bt::BeatCounter& counter;

    std::vector<bt::BeatClock::Event> events;
    double lastLinkUpdate = 0.0, lastPhaseSend = 0.0;
};
