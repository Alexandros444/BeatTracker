#pragma once

#include "AnalysisThread.h"
#include "AudioEngine.h"
#include "BeatClock.h"
#include "BeatCounter.h"
#include "BeatDispatcher.h"
#include "LinkSync.h"
#include "MidiIo.h"
#include "OscIo.h"
#include "Settings.h"

// Owns every part of the app and keeps them in step with the settings.
class Engine : private juce::ValueTree::Listener, private juce::Timer, private juce::ChangeListener
{
public:
    Engine();
    ~Engine() override;

    void start();
    void shutdown();

    // Thread-safe: keys, buttons, MIDI and OSC all come through here.
    void perform (Action action);
    void setManualBpm (double bpm);

    juce::File modelFile() const;

    Settings settings;
    bt::BeatCounter counter;
    bt::BeatClock clock;
    AudioEngine audio;
    AnalysisThread analysis { audio, clock };
    MidiIo midi;
    OscIo osc;
    LinkSync link;
    BeatDispatcher dispatcher { clock, audio, analysis, midi, osc, link, counter };

    // Latest problems opening devices, for the UI.
    juce::String midiError, oscError, audioError;

    // Called on the message thread when MIDI learn assigned a mapping.
    std::function<void()> onMappingLearned;

private:
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier& property) override;
    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override; // audio device changed
    void applyAll();
    void applyAnalysis();
    void applyMidi();
    void applyOsc();

    bool stopped = false;
    bool settingsDirty = false; // saved on the next timer tick, so changes survive a crash or a kill
    int ticks = 0;
};
