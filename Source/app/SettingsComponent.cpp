#include "SettingsComponent.h"

namespace
{
// A colour swatch that opens a colour picker.
class ColourProperty : public juce::PropertyComponent
{
public:
    ColourProperty (const juce::Value& v, const juce::String& name) : juce::PropertyComponent (name), value (v)
    {
        addAndMakeVisible (swatch);
        swatch.onClick = [this] {
            auto picker = std::make_unique<Picker> (value);
            juce::CallOutBox::launchAsynchronously (std::move (picker), swatch.getScreenBounds(), nullptr);
        };
        refresh();
    }

    void refresh() override
    {
        const auto colour = juce::Colour::fromString (value.toString());
        swatch.setColour (juce::TextButton::buttonColourId, colour);
        swatch.setButtonText (colour.toDisplayString (false));
    }

private:
    struct Picker : juce::ColourSelector, juce::ChangeListener
    {
        explicit Picker (const juce::Value& v)
            : juce::ColourSelector (showColourAtTop | showSliders | showColourspace), target (v)
        {
            setCurrentColour (juce::Colour::fromString (target.toString()));
            addChangeListener (this);
            setSize (300, 300);
        }
        void changeListenerCallback (juce::ChangeBroadcaster*) override { target = getCurrentColour().toString(); }
        juce::Value target;
    };

    juce::Value value;
    juce::TextButton swatch;
};

// "Learn" button for one MIDI mapping, showing the current assignment.
class LearnProperty : public juce::PropertyComponent, private juce::Value::Listener
{
public:
    LearnProperty (Engine& e, const ActionInfo& i)
        : juce::PropertyComponent (i.label), engine (e), info (i), value (e.settings.value (*i.mappingId))
    {
        addAndMakeVisible (learn);
        addAndMakeVisible (clear);
        learn.onClick = [this] {
            if (engine.midi.learningAction() == (int) info.action)
                engine.midi.cancelLearn();
            else
                engine.midi.learn (info.action);
            refresh();
        };
        clear.onClick = [this] { value = juce::String(); };
        value.addListener (this);
        refresh();
    }

    void resized() override
    {
        auto r = getLookAndFeel().getPropertyComponentContentPosition (*this);
        clear.setBounds (r.removeFromRight (60).reduced (2));
        learn.setBounds (r.reduced (2));
    }

    void refresh() override
    {
        const bool armed = engine.midi.learningAction() == (int) info.action;
        learn.setButtonText (armed ? "Move a control on your MIDI device..." : MidiIo::describe (value.toString()) + "   (click to learn)");
    }

private:
    void valueChanged (juce::Value&) override { refresh(); }

    Engine& engine;
    const ActionInfo& info;
    juce::Value value;
    juce::TextButton learn, clear { "Clear" };
};

class PageWithPanel : public juce::Component
{
public:
    PageWithPanel()
    {
        addAndMakeVisible (panel);
    }
    void resized() override { panel.setBounds (getLocalBounds().reduced (4)); }
    juce::PropertyPanel panel;
};

struct SuffixSlider : juce::SliderPropertyComponent
{
    SuffixSlider (const juce::Value& v, const juce::String& name, double min, double max, double step, const juce::String& suffix)
        : juce::SliderPropertyComponent (v, name, min, max, step)
    {
        slider.setTextValueSuffix (suffix);
    }
};

juce::PropertyComponent* slider (Settings& s, const juce::Identifier& id, const juce::String& name,
                                 double min, double max, double step, const juce::String& suffix = {})
{
    return new SuffixSlider (s.value (id), name, min, max, step, suffix);
}

// A whole number typed into a box (digits only), kept within [min, max] when committed.
class NumberProperty : public juce::PropertyComponent, private juce::Value::Listener
{
public:
    NumberProperty (const juce::Value& v, const juce::String& name, int minValue, int maxValue)
        : juce::PropertyComponent (name), value (v), min (minValue), max (maxValue)
    {
        editor.setInputRestrictions (juce::String (maxValue).length(), "0123456789");
        editor.setJustification (juce::Justification::centredLeft);
        editor.onReturnKey = [this] { commit(); };
        editor.onFocusLost = [this] { commit(); };
        editor.onEscapeKey = [this] { refresh(); };
        addAndMakeVisible (editor);
        value.addListener (this);
        refresh();
    }

    ~NumberProperty() override { value.removeListener (this); }

    void refresh() override { editor.setText (juce::String ((int) value.getValue()), juce::dontSendNotification); }

private:
    void commit()
    {
        const auto typed = editor.getText();
        if (typed.isNotEmpty())
            value = juce::jlimit (min, max, typed.getIntValue());
        refresh(); // shows the stored number, e.g. after clamping or an empty box
    }

    void valueChanged (juce::Value&) override { refresh(); }

    juce::Value value;
    juce::TextEditor editor;
    int min, max;
};

juce::PropertyComponent* number (Settings& s, const juce::Identifier& id, const juce::String& name, int min, int max)
{
    return new NumberProperty (s.value (id), name, min, max);
}

juce::PropertyComponent* toggle (Settings& s, const juce::Identifier& id, const juce::String& name)
{
    return new juce::BooleanPropertyComponent (s.value (id), name, "On");
}

juce::PropertyComponent* text (Settings& s, const juce::Identifier& id, const juce::String& name)
{
    return new juce::TextPropertyComponent (s.value (id), name, 200, false);
}

juce::PropertyComponent* midiDeviceChoice (Settings& s, const juce::Identifier& id, const juce::String& name, bool outputs)
{
    juce::StringArray names { "None" };
    juce::Array<juce::var> values { juce::var (juce::String()) };
    const auto devices = outputs ? juce::MidiOutput::getAvailableDevices() : juce::MidiInput::getAvailableDevices();
    for (const auto& d : devices)
    {
        names.add (d.name);
        values.add (d.identifier);
    }
    const auto current = s[id].toString();
    if (current.isNotEmpty() && ! values.contains (current))
    {
        names.add ("(not connected) " + current);
        values.add (current);
    }
    return new juce::ChoicePropertyComponent (s.value (id), name, names, values);
}
} // namespace

SettingsComponent::SettingsComponent (Engine& e) : engine (e)
{
    const auto bg = getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId);
    tabs.addTab ("Audio", bg, makeAudioPage(), true);
    tabs.addTab ("Tracking", bg, makeTrackingPage(), true);
    tabs.addTab ("Outputs", bg, makeOutputsPage(), true);
    tabs.addTab ("Control", bg, makeControlPage(), true);
    tabs.addTab ("Display", bg, makeDisplayPage(), true);
    addAndMakeVisible (tabs);
    setSize (560, 640);
}

SettingsComponent::~SettingsComponent()
{
    engine.midi.cancelLearn();
}

void SettingsComponent::resized()
{
    tabs.setBounds (getLocalBounds());
}

juce::Component* SettingsComponent::makeAudioPage()
{
    struct AudioPage : juce::Component
    {
        AudioPage (Engine& e)
            : selector (e.audio.deviceManager, 1, 16, 0, 2, false, false, false, false)
        {
            addAndMakeVisible (selector);
            addAndMakeVisible (panel);
            auto& s = e.settings;
            panel.addSection ("Input", {
                slider (s, ids::inputGainDb, "Input gain", -24.0, 36.0, 0.5, " dB"),
                slider (s, ids::gateDb, "Silence threshold", -90.0, -20.0, 1.0, " dB"),
            });
            panel.addSection ("Metronome", {
                toggle (s, ids::metronomeEnabled, "Click on beats"),
                slider (s, ids::metronomeLevel, "Click level", 0.0, 1.0, 0.01),
            });
        }
        void resized() override
        {
            auto r = getLocalBounds().reduced (4);
            panel.setBounds (r.removeFromBottom (190));
            selector.setBounds (r);
        }
        juce::AudioDeviceSelectorComponent selector;
        juce::PropertyPanel panel;
    };
    return new AudioPage (engine);
}

juce::Component* SettingsComponent::makeTrackingPage()
{
    auto* page = new PageWithPanel();
    auto& s = engine.settings;
    page->panel.addSection ("Tempo", {
        new juce::ChoicePropertyComponent (s.value (ids::tempoStability), "Tempo stability",
                                           { "Responsive (follows every change)", "Balanced (holds through drops)", "Stable (slowest to change)" },
                                           { "responsive", "balanced", "stable" }),
        toggle (s, ids::fastRelock, "Fast re-lock after tempo changes"),
        slider (s, ids::minBpm, "Lowest BPM", 40.0, 150.0, 1.0),
        slider (s, ids::maxBpm, "Highest BPM", 80.0, 300.0, 1.0),
        slider (s, ids::beatsPerBar, "Beats per bar", 1.0, 16.0, 1.0),
        toggle (s, ids::strictDownbeat, "Strict downbeat lock"),
        slider (s, ids::minConfidence, "Minimum confidence", 0.05, 0.9, 0.01),
    });
    page->panel.addSection ("Timing", {
        slider (s, ids::latencyMs, "Latency compensation", -250.0, 250.0, 1.0, " ms"),
    });
    page->panel.addSection ("Beat engine", {
        new juce::ChoicePropertyComponent (s.value (ids::model), "Model", { "Full (most accurate)", "Small (less CPU)" }, { "full", "small" }),
        slider (s, ids::windowSeconds, "Analysis window", 3.0, 12.0, 0.5, " s"),
        slider (s, ids::hopSeconds, "Update interval", 0.1, 2.0, 0.05, " s"),
        slider (s, ids::threads, "CPU threads", 1.0, 16.0, 1.0),
    });
    page->panel.addSection ("Beat counter", {
        toggle (s, ids::countOnlyWhenLocked, "Count only tracked beats"),
    });
    return page;
}

juce::Component* SettingsComponent::makeOutputsPage()
{
    auto* page = new PageWithPanel();
    auto& s = engine.settings;
    page->panel.addSection ("Ableton Link", {
        toggle (s, ids::linkEnabled, "Link"),
        toggle (s, ids::linkStartStop, "Start/stop sync"),
    });
    page->panel.addSection ("MIDI output", {
        midiDeviceChoice (s, ids::midiOutDevice, "Device", true),
        toggle (s, ids::midiClock, "MIDI clock (24 ppq)"),
        toggle (s, ids::midiStartStop, "Start / stop messages"),
        toggle (s, ids::midiBeatNotes, "Note on every beat"),
        slider (s, ids::midiChannel, "Channel", 1.0, 16.0, 1.0),
        slider (s, ids::midiBeatNote, "Beat note", 0.0, 127.0, 1.0),
        slider (s, ids::midiDownbeatNote, "Downbeat note", 0.0, 127.0, 1.0),
    });
    page->panel.addSection ("OSC output", {
        toggle (s, ids::oscOutEnabled, "OSC output"),
        text (s, ids::oscHost, "Host / IP address"),
        number (s, ids::oscPort, "Port", 1, 65535),
        text (s, ids::oscPrefix, "Address prefix"),
        toggle (s, ids::oscSendPhase, "Send phase continuously"),
    });
    return page;
}

juce::Component* SettingsComponent::makeControlPage()
{
    auto* page = new PageWithPanel();
    auto& s = engine.settings;
    juce::Array<juce::PropertyComponent*> mappings;
    mappings.add (midiDeviceChoice (s, ids::midiInDevice, "MIDI input device", false));
    for (const auto& info : actionInfos())
        mappings.add (new LearnProperty (engine, info));
    page->panel.addSection ("MIDI control", mappings);
    page->panel.addSection ("OSC input", {
        toggle (s, ids::oscInEnabled, "OSC input"),
        number (s, ids::oscInPort, "Listen on port", 1, 65535),
    });
    return page;
}

juce::Component* SettingsComponent::makeDisplayPage()
{
    auto* page = new PageWithPanel();
    auto& s = engine.settings;
    juce::Array<juce::var> patternValues;
    for (const auto& name : chaserPatterns())
        patternValues.add (name);
    page->panel.addSection ("Beat display", {
        new juce::ChoicePropertyComponent (s.value (ids::chaserPattern), "Pattern", chaserPatterns(), patternValues),
        new ColourProperty (s.value (ids::mainColour), "Main colour"),
        new ColourProperty (s.value (ids::highlightColour), "Highlight colour"),
        toggle (s, ids::keepOnTop, "Keep on top"),
        toggle (s, ids::lockSize, "Lock window size"),
        toggle (s, ids::showStats, "Show statistics"),
        toggle (s, ids::wholeBpm, "Show BPM as a whole number"),
        new juce::ChoicePropertyComponent (s.value (ids::fontStyle), "Font", { "Normal", "Techno", "Minimal" },
                                           { "normal", "techno", "minimal" }),
    });
    return page;
}

SettingsWindow::SettingsWindow (Engine& engine)
    : juce::DocumentWindow ("BeatTracker Preferences",
                            juce::Desktop::getInstance().getDefaultLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId),
                            juce::DocumentWindow::closeButton)
{
    setUsingNativeTitleBar (true);
    setContentOwned (new SettingsComponent (engine), true);
    setResizable (true, false);
    centreWithSize (getWidth(), getHeight());
}
