#pragma once

#include "Engine.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>

// The window background and beat display: the four window edges light up in turn,
// top = beat 1, right = 2, bottom = 3, left = 4. Animated by the beat clock at the
// display's refresh rate; only the edges are redrawn each frame.
class ChaserView : public juce::Component
{
public:
    explicit ChaserView (Engine& engine);

    void paint (juce::Graphics& g) override;
    void resized() override;

    // Thickness of the edge bars for the current size.
    int edgeThickness() const;

private:
    // Bounding boxes of the four edge bars (for repainting) and their trapezoid shapes.
    std::array<juce::Rectangle<int>, 4> edges() const;
    std::array<juce::Path, 4> edgeShapes() const;

    Engine& engine;
    juce::VBlankAttachment vblank { this, [this] {
        for (const auto& r : edges())
            repaint (r);
    } };
};
