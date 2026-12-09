#pragma once

#include "Engine.h"

#include <juce_audio_utils/juce_audio_utils.h>

// Preferences: Audio, Tracking, Outputs (Link, MIDI, OSC, metronome),
// Control (MIDI/OSC mapping with learn) and Display.
class SettingsComponent : public juce::Component
{
public:
    explicit SettingsComponent (Engine& engine);
    ~SettingsComponent() override;

    void resized() override;

private:
    juce::Component* makeAudioPage();
    juce::Component* makeTrackingPage();
    juce::Component* makeOutputsPage();
    juce::Component* makeControlPage();
    juce::Component* makeDisplayPage();

    Engine& engine;
    juce::TabbedComponent tabs { juce::TabbedButtonBar::TabsAtTop };
};

class SettingsWindow : public juce::DocumentWindow
{
public:
    explicit SettingsWindow (Engine& engine);
    void closeButtonPressed() override { setVisible (false); }
};
