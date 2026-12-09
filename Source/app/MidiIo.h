#pragma once

#include "BeatClock.h"
#include "Settings.h"

#include <juce_audio_devices/juce_audio_devices.h>

#include <array>
#include <atomic>
#include <functional>
#include <mutex>

// MIDI output (24 ppq clock, start/stop, a note per beat) and MIDI input
// mapped to the manual controls, with MIDI learn.
class MidiIo : private juce::MidiInputCallback
{
public:
    struct OutConfig
    {
        bool clock = true;
        bool startStop = false;
        bool beatNotes = false;
        int channel = 1;
        int beatNote = 60;
        int downbeatNote = 62;
    };

    MidiIo();
    ~MidiIo() override;

    // Called on the MIDI input thread.
    std::function<void (Action)> onAction;
    std::function<void (Action, juce::String)> onLearned;

    juce::String setOutputDevice (const juce::String& identifier);   // returns an error or ""
    juce::String setInputDevice (const juce::String& identifier);
    void setOutConfig (const OutConfig& config);
    void setMapping (Action action, const juce::String& spec);       // "n36", "c20" or ""
    void learn (Action action) noexcept { learning.store ((int) action); }
    void cancelLearn() noexcept { learning.store (-1); }
    int learningAction() const noexcept { return learning.load(); }

    // Dispatcher thread
    void beat (const bt::BeatClock::Event& event, double now, bool locked);
    void clockTicks (int ticks);
    void service (double now);

    juce::String outputName() const;

    static juce::String describe (const juce::String& spec);

private:
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& message) override;
    void send (const juce::MidiMessage& message);

    mutable std::mutex outLock;
    std::unique_ptr<juce::MidiOutput> output;
    std::unique_ptr<juce::MidiInput> input;
    OutConfig config;

    std::mutex mapLock;
    std::array<juce::String, numActions> mapping;
    std::atomic<int> learning { -1 };

    std::vector<std::pair<double, juce::MidiMessage>> pendingOffs; // dispatcher thread only
    bool started = false;
};
