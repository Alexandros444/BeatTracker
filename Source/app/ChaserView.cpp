#include "ChaserView.h"

#include "HostTime.h"

namespace
{
const juce::Colour background (0xff15171b);
} // namespace

ChaserView::ChaserView (Engine& e) : engine (e)
{
    setOpaque (true);
    setInterceptsMouseClicks (false, false);
}

int ChaserView::edgeThickness() const
{
    // About 7.5% of the width, so it doesn't change when the statistics panel opens.
    return juce::jlimit (12, 80, juce::jmin (getWidth() * 3 / 40, getHeight() / 6));
}

std::array<juce::Rectangle<int>, 4> ChaserView::edges() const
{
    const auto b = getLocalBounds();
    const int t = edgeThickness();
    return { b.withHeight (t),                       // beat 1: top
             b.withLeft (b.getRight() - t),          // beat 2: right
             b.withTop (b.getBottom() - t),          // beat 3: bottom
             b.withWidth (t) };                      // beat 4: left
}

std::array<juce::Path, 4> ChaserView::edgeShapes() const
{
    // Each bar runs into both corners and is cut on the diagonal, so neighbours meet without overlapping.
    const auto w = (float) getWidth(), h = (float) getHeight(), t = (float) edgeThickness();
    auto quad = [] (juce::Point<float> a, juce::Point<float> b, juce::Point<float> c, juce::Point<float> d) {
        juce::Path p;
        p.addQuadrilateral (a.x, a.y, b.x, b.y, c.x, c.y, d.x, d.y);
        return p;
    };
    return { quad ({ 0, 0 }, { w, 0 }, { w - t, t }, { t, t }),             // top
             quad ({ w, 0 }, { w, h }, { w - t, h - t }, { w - t, t }),     // right
             quad ({ w, h }, { 0, h }, { t, h - t }, { w - t, h - t }),     // bottom
             quad ({ 0, h }, { 0, 0 }, { t, t }, { t, h - t }) };           // left
}

void ChaserView::resized()
{
    repaint();
}

void ChaserView::paint (juce::Graphics& g)
{
    g.fillAll (background);

    const auto& settings = engine.settings;
    const auto main = juce::Colour::fromString (settings[ids::mainColour].toString());
    const auto highlight = juce::Colour::fromString (settings[ids::highlightColour].toString());
    const auto pattern = settings[ids::chaserPattern].toString();
    const auto state = engine.clock.state (bt::hostNow() + engine.dispatcher.latencySeconds.load());

    const auto shapes = edgeShapes();
    std::array<float, 4> amount {};

    if (state.running)
    {
        const double phase = state.phase;
        const double frac = phase - std::floor (phase);
        const int current = state.beatInBar % 4;
        const float decay = (float) std::pow (1.0 - frac, 2.0); // 1 on the beat, fading out

        for (int i = 0; i < 4; ++i)
        {
            float a = 0.0f;
            if (pattern == "Flash")
                a = decay * (state.beatInBar == 0 ? 1.0f : 0.7f);
            else if (pattern == "Downbeat")
                a = state.beatInBar == 0 ? decay : 0.0f;
            else if (pattern == "Pulse")
                a = (float) (0.5 + 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi * frac));
            else if (pattern == "Chase")
            {
                const int behind = (current - i + 4) % 4; // 0 = current beat
                a = juce::jmax (0.0f, 1.0f - ((float) behind + (float) frac) / 2.0f);
            }
            else if (pattern == "Bounce")
            {
                const int step = (int) (((int64_t) std::floor (phase) % 6 + 6) % 6); // 0 1 2 3 2 1
                a = i == (step < 4 ? step : 6 - step) ? 0.35f + 0.65f * decay : 0.0f;
            }
            else if (pattern == "Fill")
                a = i < current ? 0.6f : (i == current ? 0.6f + 0.4f * decay : 0.0f);
            else // Four Beat
                a = i == current ? 0.35f + 0.65f * decay : 0.0f;
            amount[(size_t) i] = a;
        }
    }

    const float dim = state.running && state.locked ? 1.0f : 0.45f; // dimmed while searching
    for (size_t i = 0; i < 4; ++i)
    {
        g.setColour (main.interpolatedWith (highlight, juce::jlimit (0.0f, 1.0f, amount[i])).withMultipliedBrightness (dim));
        g.fillPath (shapes[i]);
    }
}
