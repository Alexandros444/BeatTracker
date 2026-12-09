#include "Engine.h"
#include "MainComponent.h"
#include "SharpLookAndFeel.h"

#include <juce_gui_extra/juce_gui_extra.h>

class BeatTrackerApplication : public juce::JUCEApplication, private juce::Value::Listener
{
public:
    const juce::String getApplicationName() override { return JUCE_APPLICATION_NAME_STRING; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override { return false; }

    void initialise (const juce::String&) override
    {
        juce::LookAndFeel::setDefaultLookAndFeel (&look);
        engine = std::make_unique<Engine>();
        engine->start();
        window = std::make_unique<MainWindow> (*engine);

        onTop.referTo (engine->settings.value (ids::keepOnTop));
        onTop.addListener (this);
        valueChanged (onTop);
    }

    void shutdown() override
    {
        onTop.removeListener (this);
        window = nullptr; // stores its position and size in the settings
        if (engine != nullptr)
            engine->shutdown();
        engine = nullptr;
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    }

    void systemRequestedQuit() override { quit(); }

    void anotherInstanceStarted (const juce::String&) override
    {
        if (window != nullptr)
        {
            window->setMinimised (false);
            window->toFront (true);
        }
    }

private:
    void valueChanged (juce::Value&) override
    {
        if (window != nullptr)
            window->setAlwaysOnTop ((bool) onTop.getValue());
    }

    // Borderless window: the content fills it, it is moved by dragging the background
    // (see MainComponent), and while unlocked it resizes from invisible 6 px edges.
    class MainWindow : public juce::DocumentWindow, private juce::Value::Listener
    {
    public:
        explicit MainWindow (Engine& e)
            : juce::DocumentWindow ("BeatTracker", juce::Colour (0xff15171b), 0), engine (e)
        {
            setUsingNativeTitleBar (false);
            setTitleBarHeight (0);
            setContentOwned (new MainComponent (engine), true);
            lockSize.referTo (engine.settings.value (ids::lockSize));
            lockSize.addListener (this);
            valueChanged (lockSize);
            if (auto* content = dynamic_cast<MainComponent*> (getContentComponent()))
                content->updateResizeLimits (content->minimumHeight());
            // The saved position and size are restored as they were (within the limits above).
            if (! restoreWindowStateFromString (engine.settings[ids::windowState].toString()))
                centreWithSize (getWidth(), getHeight());
            setVisible (true);
            if (auto* content = getContentComponent())
                content->grabKeyboardFocus();
            restored = true;
        }

        ~MainWindow() override
        {
            lockSize.removeListener (this);
            engine.settings.tree.setProperty (ids::windowState, getWindowStateAsString(), nullptr);
        }

        // Position and size go into the settings as they change (saved within a second).
        void moved() override
        {
            juce::DocumentWindow::moved();
            rememberState();
        }

        void resized() override
        {
            juce::DocumentWindow::resized();
            rememberState();
        }

        juce::BorderSize<int> getBorderThickness() const override { return juce::BorderSize<int> (6); }
        juce::BorderSize<int> getContentComponentBorder() const override { return {}; }

        void closeButtonPressed() override
        {
            juce::JUCEApplication::getInstance()->systemRequestedQuit();
        }

    private:
        void valueChanged (juce::Value&) override
        {
            setResizable (! (bool) lockSize.getValue(), false);
        }

        void rememberState()
        {
            if (restored && ! isMinimised())
                engine.settings.tree.setProperty (ids::windowState, getWindowStateAsString(), nullptr);
        }

        Engine& engine;
        juce::Value lockSize;
        bool restored = false; // ignore the moves and resizes made while setting up
    };

    SharpLookAndFeel look; // declared first: outlives the windows
    std::unique_ptr<Engine> engine;
    std::unique_ptr<MainWindow> window;
    juce::Value onTop;
};

START_JUCE_APPLICATION (BeatTrackerApplication)
