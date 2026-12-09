#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// The app's look: the default dark JUCE style with square corners and no resize frame.
class SharpLookAndFeel : public juce::LookAndFeel_V4
{
public:
    void drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour& background,
                               bool highlighted, bool down) override
    {
        const auto bounds = button.getLocalBounds().toFloat();
        auto colour = background.withMultipliedAlpha (button.isEnabled() ? 1.0f : 0.5f);
        if (down || highlighted)
            colour = colour.contrasting (down ? 0.2f : 0.06f);
        g.setColour (colour);
        g.fillRect (bounds);
        g.setColour (button.findColour (juce::ComboBox::outlineColourId).withMultipliedAlpha (0.6f));
        g.drawRect (bounds, 1.0f);
    }

    void drawTickBox (juce::Graphics& g, juce::Component& c, float x, float y, float w, float h, bool ticked,
                      bool enabled, bool, bool) override
    {
        const juce::Rectangle<float> box (x, y, w, h);
        g.setColour (c.findColour (juce::ToggleButton::tickDisabledColourId));
        g.drawRect (box, 1.0f);
        if (ticked)
        {
            g.setColour (c.findColour (juce::ToggleButton::tickColourId).withMultipliedAlpha (enabled ? 1.0f : 0.5f));
            g.fillRect (box.reduced (w * 0.25f));
        }
    }

    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
    {
        const juce::Rectangle<int> r (0, 0, w, h);
        g.setColour (box.findColour (juce::ComboBox::backgroundColourId));
        g.fillRect (r);
        g.setColour (box.findColour (juce::ComboBox::outlineColourId));
        g.drawRect (r, 1);
        const juce::Rectangle<float> arrow ((float) w - 30.0f, 0.0f, 20.0f, (float) h);
        juce::Path p;
        p.startNewSubPath (arrow.getX() + 3.0f, arrow.getCentreY() - 2.0f);
        p.lineTo (arrow.getCentreX(), arrow.getCentreY() + 3.0f);
        p.lineTo (arrow.getRight() - 3.0f, arrow.getCentreY() - 2.0f);
        g.setColour (box.findColour (juce::ComboBox::arrowColourId).withAlpha (box.isEnabled() ? 0.9f : 0.2f));
        g.strokePath (p, juce::PathStrokeType (2.0f));
    }

    // The main window resizes from invisible edges; draw nothing for them.
    void drawResizableFrame (juce::Graphics&, int, int, const juce::BorderSize<int>&) override {}
};
