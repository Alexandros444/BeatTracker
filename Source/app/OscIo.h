#pragma once

#include "BeatClock.h"
#include "Settings.h"

#include <juce_osc/juce_osc.h>

#include <atomic>
#include <functional>
#include <mutex>

// OSC output of beats, tempo and phase; OSC input for the manual controls.
//
// Output (prefix defaults to /beattracker):
//   <prefix>/beat i:beatInBar(1..n) i:beatNumber     on every beat
//   <prefix>/downbeat i:barNumber                    on every downbeat
//   <prefix>/bpm f                                   on every beat
//   <prefix>/confidence f (0..1)                     on every beat
//   <prefix>/phase f (0..beatsPerBar)                ~30 times a second, if enabled
// Input:
//   <prefix>/tap, /resync, /half, /double, /hold, /nudgeback, /nudgeforward
//   <prefix>/bpm f   sets the tempo by hand
class OscIo : private juce::OSCReceiver::Listener<juce::OSCReceiver::RealtimeCallback>
{
public:
    OscIo();
    ~OscIo() override;

    std::function<void (Action)> onAction;     // OSC thread
    std::function<void (double)> onSetBpm;     // OSC thread

    juce::String setOutput (bool enabled, const juce::String& host, int port, const juce::String& prefix, bool sendPhase);
    juce::String setInput (bool enabled, int port);

    void beat (const bt::BeatClock::Event& event, const bt::BeatClock::State& state, int beatsPerBar);
    void phase (const bt::BeatClock::State& state, int beatsPerBar);
    bool wantsPhase() const noexcept { return sendPhase.load(); }

private:
    void oscMessageReceived (const juce::OSCMessage& message) override;
    void sendTo (const juce::String& suffix, const juce::OSCArgument& a);
    void sendTo (const juce::String& suffix, const juce::OSCArgument& a, const juce::OSCArgument& b);

    std::mutex lock;
    juce::OSCSender sender;
    juce::OSCReceiver receiver;
    bool outConnected = false;
    juce::String outHost, outPrefix;
    int outPort = 0;
    std::atomic<bool> sendPhase { false };
    bool inConnected = false;
    int inPort = 0;
    juce::String inPrefix;
};
