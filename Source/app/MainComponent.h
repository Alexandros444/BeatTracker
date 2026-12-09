#pragma once

#include "ChaserView.h"
#include "Engine.h"
#include "SettingsComponent.h"

#include <juce_gui_basics/juce_gui_basics.h>

// A thin horizontal bar meter with an optional label.
class Meter : public juce::Component
{
public:
    std::function<float()> value;   // 0..1
    std::function<juce::Colour (float)> colour;
    juce::String label;

    void paint (juce::Graphics& g) override;
};

// Minimal main window: beat frame, BPM, level, TAP / half / double, and a
// toggleable statistics panel. Drag the background to move the window; right-click
// for every control.
class MainComponent : public juce::Component, private juce::Timer, private juce::Value::Listener
{
public:
    explicit MainComponent (Engine& engine);
    ~MainComponent() override;

    void resized() override;
    bool keyPressed (const juce::KeyPress& key) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;

    void openSettings();

private:
    void timerCallback() override;
    void valueChanged (juce::Value&) override;
    void updateStatsVisibility();
    void showMenu();
    void editTotal();
    void styleButton (juce::Button& b, const juce::String& tip);

    static constexpr int baseWidth = 400;
    static constexpr int baseHeight = 260;
    static constexpr int statsHeight = 168;

    Engine& engine;
    ChaserView chaser { engine };

    // Always visible
    juce::Label bpmLabel, multiplierLabel;
    Meter level;
    juce::TextButton tapButton { "TAP" }, halfButton { "1/2" }, doubleButton { "x2" };
    juce::ShapeButton statsButton { "Statistics", juce::Colours::grey, juce::Colours::white, juce::Colours::lightgrey };
    juce::ShapeButton settingsButton { "Settings", juce::Colours::grey, juce::Colours::white, juce::Colours::lightgrey };

    // Statistics panel
    juce::Label statusLabel, detailLabel, totalLabel, sinceResetLabel;
    Meter confidence;
    juce::TextButton holdButton { "HOLD" }, resyncButton { "RESYNC" }, nudgeBackButton { "<" }, nudgeForwardButton { ">" },
        linkButton { "LINK" }, topButton { "ON TOP" }, pinButton { "PIN" }, editButton { "EDIT" }, resetButton { "RESET" };

    juce::Value showStats, wholeBpm;
    juce::ComponentDragger windowDragger;
    float levelDisplay = 0.0f;
    bool statsShown = false;
    std::unique_ptr<SettingsWindow> settingsWindow;
    std::unique_ptr<juce::AlertWindow> totalEditor;
    juce::TooltipWindow tooltips { this };
};
