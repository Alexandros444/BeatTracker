#pragma once

#include "ChaserView.h"
#include "Engine.h"
#include "SettingsComponent.h"
#include "SharpLookAndFeel.h"

#include <juce_gui_basics/juce_gui_basics.h>

// A thin horizontal bar meter with an optional label.
class Meter : public juce::Component
{
public:
    std::function<float()> value;   // 0..1
    std::function<juce::Colour (float)> colour;
    juce::String label;
    juce::FontOptions font { 12.0f };

    void paint (juce::Graphics& g) override;
};

// Large text drawn from its glyph outlines, scaled so a reference string (the widest
// value it will show) fills the area; the scale and baseline stay put as the text changes.
class BigText : public juce::Component
{
public:
    void setText (const juce::String& newText);
    void setTextColour (juce::Colour newColour);
    void setFont (const juce::FontOptions& newFont);
    void setWidest (const juce::String& newWidest);

    void paint (juce::Graphics& g) override;

private:
    juce::Path outline (const juce::String& s) const;

    juce::String text, widest = "888.8";
    juce::FontOptions font { 100.0f };
    juce::Colour colour = juce::Colours::white;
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

    // Smallest size at which everything fits; the height grows with the statistics panel.
    static constexpr int minimumWidth = 240;
    int minimumHeight() const;
    void updateResizeLimits (int minHeight);

private:
    void timerCallback() override;
    void valueChanged (juce::Value&) override;
    void updateStatsVisibility();
    void applyFonts();
    void showMenu();
    void editTotal();
    void styleButton (juce::Button& b, const juce::String& tip);

    static constexpr int baseWidth = 400;
    static constexpr int baseHeight = 310;    // default size
    static constexpr int smallestHeight = 200;
    static constexpr int statsHeight = 168;

    Engine& engine;
    DisplayLookAndFeel look; // before the children that use it
    ChaserView chaser { engine };

    // Always visible
    BigText bpmDisplay;
    juce::Label multiplierLabel;
    Meter level;
    juce::TextButton tapButton { "TAP" }, halfButton { "1/2" }, doubleButton { "x2" }, syncButton { "SYNC" };
    juce::ShapeButton statsButton { "Statistics", juce::Colours::grey, juce::Colours::white, juce::Colours::lightgrey };
    juce::ShapeButton settingsButton { "Settings", juce::Colours::grey, juce::Colours::white, juce::Colours::lightgrey };

    // Statistics panel
    juce::Label statusLabel, detailLabel, totalLabel, sinceResetLabel;
    Meter confidence;
    juce::TextButton holdButton { "HOLD" }, nudgeBackButton { "<" }, nudgeForwardButton { ">" },
        linkButton { "LINK" }, topButton { "ON TOP" }, pinButton { "PIN" }, editButton { "EDIT" }, resetButton { "RESET" };

    juce::Value showStats, wholeBpm, fontStyle;
    juce::ComponentDragger windowDragger;
    float levelDisplay = 0.0f;
    bool statsShown = false;
    std::unique_ptr<SettingsWindow> settingsWindow;
    std::unique_ptr<juce::AlertWindow> totalEditor;
    juce::TooltipWindow tooltips { this };
};
