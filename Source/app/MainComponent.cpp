#include "MainComponent.h"

#include "HostTime.h"

namespace
{
const juce::Colour buttonColour (0xff262930);
const juce::Colour accent (0xff0088aa);

juce::String withSeparators (uint64_t n)
{
    auto s = juce::String ((juce::int64) n);
    for (int i = s.length() - 3; i > 0; i -= 3)
        s = s.substring (0, i) + "," + s.substring (i);
    return s;
}

juce::Path gearIcon()
{
    juce::Path p;
    p.addStar ({ 0.0f, 0.0f }, 8, 7.5f, 10.0f);
    p.addEllipse (-3.5f, -3.5f, 7.0f, 7.0f);
    p.setUsingNonZeroWinding (false);
    return p;
}

juce::Path infoIcon()
{
    juce::Path p;
    p.addEllipse (-10.0f, -10.0f, 20.0f, 20.0f);
    p.addEllipse (-8.0f, -8.0f, 16.0f, 16.0f);
    p.addEllipse (-1.4f, -6.0f, 2.8f, 2.8f);
    p.addRectangle (-1.2f, -1.8f, 2.4f, 7.5f);
    p.setUsingNonZeroWinding (false);
    return p;
}
} // namespace

void Meter::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    const float v = value ? juce::jlimit (0.0f, 1.0f, value()) : 0.0f;
    g.setColour (juce::Colour (0xff262930));
    g.fillRect (r);
    g.setColour (colour ? colour (v) : accent);
    g.fillRect (r.withWidth (r.getWidth() * v));
    if (label.isNotEmpty())
    {
        g.setColour (juce::Colours::white.withAlpha (0.85f));
        g.setFont (juce::FontOptions (11.0f));
        g.drawText (label, getLocalBounds().reduced (6, 0), juce::Justification::centredLeft);
    }
}

MainComponent::MainComponent (Engine& e) : engine (e)
{
    setWantsKeyboardFocus (true);
    addAndMakeVisible (chaser);

    bpmLabel.setJustificationType (juce::Justification::centred);
    bpmLabel.setColour (juce::Label::textColourId, juce::Colours::white);
    multiplierLabel.setFont (juce::FontOptions (16.0f, juce::Font::bold));
    multiplierLabel.setColour (juce::Label::textColourId, juce::Colour (0xffffb000));
    multiplierLabel.setJustificationType (juce::Justification::centredRight);
    statusLabel.setFont (juce::FontOptions (15.0f, juce::Font::bold));
    detailLabel.setFont (juce::FontOptions (12.0f));
    detailLabel.setColour (juce::Label::textColourId, juce::Colours::grey);
    for (auto* l : { &totalLabel, &sinceResetLabel })
    {
        l->setFont (juce::FontOptions (14.0f));
        l->setColour (juce::Label::textColourId, juce::Colours::lightgrey);
    }
    for (auto* l : { &bpmLabel, &multiplierLabel, &statusLabel, &detailLabel, &totalLabel, &sinceResetLabel })
    {
        l->setInterceptsMouseClicks (false, false); // right-click anywhere opens the menu
        addAndMakeVisible (l);
    }

    level.value = [this] { return (juce::Decibels::gainToDecibels (levelDisplay, -60.0f) + 60.0f) / 60.0f; };
    level.colour = [] (float v) { return v > 0.98f ? juce::Colours::red : juce::Colour (0xff3ad07a); };
    addAndMakeVisible (level);
    confidence.value = [this] { return (float) engine.clock.state (bt::hostNow()).confidence; };
    confidence.colour = [] (float) { return accent; };
    addAndMakeVisible (confidence);

    styleButton (tapButton, "Tap the tempo (Space)");
    styleButton (halfButton, "Half tempo (H)");
    styleButton (doubleButton, "Double tempo (D)");
    styleButton (holdButton, "Freeze the tempo and ignore the audio (F)");
    styleButton (resyncButton, "Make the nearest beat the downbeat (R)");
    styleButton (nudgeBackButton, "Nudge the beat 10 ms earlier (Left arrow)");
    styleButton (nudgeForwardButton, "Nudge the beat 10 ms later (Right arrow)");
    styleButton (linkButton, "Ableton Link on/off (L)");
    styleButton (topButton, "Keep this window on top (T)");
    styleButton (pinButton, "Pin the total: it stops counting until unpinned");
    styleButton (editButton, "Set the total beat count");
    styleButton (resetButton, "Reset the since-reset count");

    statsButton.setShape (infoIcon(), false, true, false);
    statsButton.setOnColours (juce::Colours::white, juce::Colours::white, juce::Colours::lightgrey);
    statsButton.shouldUseOnColours (true);
    settingsButton.setShape (gearIcon(), false, true, false);
    styleButton (statsButton, "Show or hide statistics (I)");
    styleButton (settingsButton, "Preferences (S)");

    tapButton.onClick = [this] { engine.perform (Action::Tap); };
    halfButton.onClick = [this] { engine.perform (Action::Half); };
    doubleButton.onClick = [this] { engine.perform (Action::Double); };
    resyncButton.onClick = [this] { engine.perform (Action::Resync); };
    nudgeBackButton.onClick = [this] { engine.perform (Action::NudgeBack); };
    nudgeForwardButton.onClick = [this] { engine.perform (Action::NudgeForward); };
    holdButton.onClick = [this] { engine.perform (Action::Hold); };
    statsButton.onClick = [this] { showStats = ! (bool) showStats.getValue(); };
    settingsButton.onClick = [this] { openSettings(); };
    editButton.onClick = [this] { editTotal(); };
    resetButton.onClick = [this] { engine.counter.resetSinceReset(); };
    pinButton.onClick = [this] { engine.counter.setPinned (! engine.counter.values().pinned); };

    for (auto* b : { &linkButton, &topButton })
        b->setClickingTogglesState (true);
    linkButton.getToggleStateValue().referTo (engine.settings.value (ids::linkEnabled));
    topButton.getToggleStateValue().referTo (engine.settings.value (ids::keepOnTop));

    showStats.referTo (engine.settings.value (ids::showStats));
    wholeBpm.referTo (engine.settings.value (ids::wholeBpm));
    showStats.addListener (this);

    statsShown = (bool) showStats.getValue();
    setSize (baseWidth, baseHeight + (statsShown ? statsHeight : 0));
    updateStatsVisibility();
    startTimerHz (30);
}

MainComponent::~MainComponent()
{
    showStats.removeListener (this);
}

void MainComponent::styleButton (juce::Button& b, const juce::String& tip)
{
    b.setTooltip (tip);
    b.setWantsKeyboardFocus (false);
    b.setColour (juce::TextButton::buttonColourId, buttonColour);
    b.setColour (juce::TextButton::buttonOnColourId, accent);
    addAndMakeVisible (b);
}

void MainComponent::valueChanged (juce::Value&)
{
    const bool show = (bool) showStats.getValue();
    if (show == statsShown)
        return;
    statsShown = show;
    // Grow or shrink the window by the panel, keeping the rest as it is.
    setSize (getWidth(), juce::jmax (120, getHeight() + (show ? statsHeight : -statsHeight)));
    updateStatsVisibility();
}

void MainComponent::updateStatsVisibility()
{
    for (auto* c : std::initializer_list<juce::Component*> { &statusLabel, &detailLabel, &totalLabel, &sinceResetLabel, &confidence,
                                                              &holdButton, &resyncButton, &nudgeBackButton, &nudgeForwardButton,
                                                              &linkButton, &topButton, &pinButton, &editButton, &resetButton })
        c->setVisible (statsShown);
    statsButton.setToggleState (statsShown, juce::dontSendNotification);
    resized();
}

void MainComponent::openSettings()
{
    if (settingsWindow == nullptr)
        settingsWindow = std::make_unique<SettingsWindow> (engine);
    settingsWindow->setAlwaysOnTop ((bool) engine.settings[ids::keepOnTop]);
    settingsWindow->setVisible (true);
    settingsWindow->toFront (true);
}

void MainComponent::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        showMenu();
    else if (auto* window = getTopLevelComponent())
        windowDragger.startDraggingComponent (window, e);
}

void MainComponent::mouseDrag (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu())
        if (auto* window = getTopLevelComponent())
            windowDragger.dragComponent (window, e, nullptr);
}

void MainComponent::showMenu()
{
    const auto state = engine.clock.state (bt::hostNow());
    auto toggleSetting = [this] (const juce::Identifier& id) {
        return [this, id] { engine.settings.tree.setProperty (id, ! (bool) engine.settings[id], nullptr); };
    };

    juce::PopupMenu menu;
    menu.addItem ("Tap  (Space)", [this] { engine.perform (Action::Tap); });
    menu.addItem ("Half tempo  (H)", [this] { engine.perform (Action::Half); });
    menu.addItem ("Double tempo  (D)", [this] { engine.perform (Action::Double); });
    menu.addItem ("Resync downbeat  (R)", [this] { engine.perform (Action::Resync); });
    menu.addItem ("Hold tempo  (F)", true, state.hold, [this] { engine.perform (Action::Hold); });
    menu.addItem ("Nudge earlier  (Left)", [this] { engine.perform (Action::NudgeBack); });
    menu.addItem ("Nudge later  (Right)", [this] { engine.perform (Action::NudgeForward); });
    menu.addSeparator();
    menu.addItem ("Ableton Link  (L)", true, (bool) engine.settings[ids::linkEnabled], toggleSetting (ids::linkEnabled));
    menu.addItem ("Keep on top  (T)", true, (bool) engine.settings[ids::keepOnTop], toggleSetting (ids::keepOnTop));
    menu.addItem ("Lock window size", true, (bool) engine.settings[ids::lockSize], toggleSetting (ids::lockSize));
    menu.addItem ("Show statistics  (I)", true, statsShown, toggleSetting (ids::showStats));
    menu.addItem ("BPM as whole number", true, (bool) engine.settings[ids::wholeBpm], toggleSetting (ids::wholeBpm));
    juce::PopupMenu stability;
    for (const auto& [value, name] : { std::pair { "responsive", "Responsive" }, std::pair { "balanced", "Balanced" }, std::pair { "stable", "Stable" } })
    {
        const auto v = juce::String (value);
        stability.addItem (name, true, engine.settings[ids::tempoStability].toString() == v,
                           [this, v] { engine.settings.tree.setProperty (ids::tempoStability, v, nullptr); });
    }
    menu.addSubMenu ("Tempo stability", stability);
    menu.addSeparator();
    menu.addItem ("Preferences...  (S)", [this] { openSettings(); });
    menu.addSeparator();
    menu.addItem ("Minimise", [this] {
        if (auto* window = dynamic_cast<juce::ResizableWindow*> (getTopLevelComponent()))
            window->setMinimised (true);
    });
    menu.addItem ("Quit", [] { juce::JUCEApplication::getInstance()->systemRequestedQuit(); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
}

void MainComponent::editTotal()
{
    totalEditor = std::make_unique<juce::AlertWindow> ("Total beats", "Set the total beat count:", juce::MessageBoxIconType::NoIcon, this);
    totalEditor->addTextEditor ("total", juce::String ((juce::int64) engine.counter.values().total));
    totalEditor->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    totalEditor->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    totalEditor->enterModalState (true, juce::ModalCallbackFunction::create ([this] (int result) {
        if (result == 1 && totalEditor != nullptr)
        {
            const auto text = totalEditor->getTextEditorContents ("total").retainCharacters ("0123456789");
            if (text.isNotEmpty())
                engine.counter.setTotal ((uint64_t) text.getLargeIntValue());
        }
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)] {
            if (safe != nullptr)
                safe->totalEditor.reset();
        });
    }), false);
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    const auto c = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());
    if (key == juce::KeyPress::spaceKey)          engine.perform (Action::Tap);
    else if (key == juce::KeyPress::leftKey)      engine.perform (Action::NudgeBack);
    else if (key == juce::KeyPress::rightKey)     engine.perform (Action::NudgeForward);
    else if (c == 'h')                            engine.perform (Action::Half);
    else if (c == 'd')                            engine.perform (Action::Double);
    else if (c == 'r')                            engine.perform (Action::Resync);
    else if (c == 'f')                            engine.perform (Action::Hold);
    else if (c == 'l')                            linkButton.triggerClick();
    else if (c == 't')                            topButton.triggerClick();
    else if (c == 'i')                            showStats = ! (bool) showStats.getValue();
    else if (c == 's')                            openSettings();
    else
        return false;
    return true;
}

void MainComponent::timerCallback()
{
    const double now = bt::hostNow();
    const auto state = engine.clock.state (now + engine.dispatcher.latencySeconds.load());

    juce::String bpmText = "---";
    if (state.running)
        bpmText = (bool) wholeBpm.getValue() ? juce::String (juce::roundToInt (state.bpm)) : juce::String (state.bpm, 1);
    bpmLabel.setText (bpmText, juce::dontSendNotification);
    bpmLabel.setColour (juce::Label::textColourId, state.locked || state.hold ? juce::Colours::white : juce::Colours::grey);
    multiplierLabel.setText (state.multiplier == 1.0 ? juce::String()
                                                     : (state.multiplier > 1.0 ? "x" + juce::String ((int) state.multiplier)
                                                                               : "1/" + juce::String ((int) std::lround (1.0 / state.multiplier))),
                             juce::dontSendNotification);

    levelDisplay = juce::jmax (engine.audio.takePeakLevel(), levelDisplay * 0.85f);
    level.repaint();
    holdButton.setToggleState (state.hold, juce::dontSendNotification);

    if (! statsShown)
        return;

    const auto status = engine.analysis.status();
    juce::String text;
    juce::Colour colour;
    if (! status.modelLoaded)                  { text = "Beat engine not loaded"; colour = juce::Colours::red; }
    else if (state.hold)                       { text = "Hold"; colour = juce::Colour (0xffffb000); }
    else if (state.tapping)                    { text = "Tap"; colour = juce::Colour (0xffffb000); }
    else if (! engine.analysis.inputActive())  { text = "No input"; colour = juce::Colours::grey; }
    else if (state.locked)                     { text = "Locked"; colour = juce::Colour (0xff3ad07a); }
    else                                       { text = "Listening..."; colour = juce::Colours::lightgrey; }
    statusLabel.setText (text, juce::dontSendNotification);
    statusLabel.setColour (juce::Label::textColourId, colour);

    juce::StringArray details;
    if (status.error.isNotEmpty())
        details.add (status.error);
    if (status.last.valid)
        details.add ("detected " + juce::String (status.last.bpm(), 1));
    details.add ("engine " + juce::String (juce::roundToInt (status.inferenceMs)) + " ms");
    if (engine.link.isEnabled())
        details.add ("Link " + juce::String (engine.link.numPeers()));
    if (auto midiName = engine.midi.outputName(); midiName.isNotEmpty())
        details.add ("MIDI " + midiName);
    for (const auto& err : { engine.audioError, engine.midiError, engine.oscError })
        if (err.isNotEmpty())
            details.add (err);
    detailLabel.setText (details.joinIntoString ("  |  "), juce::dontSendNotification);
    detailLabel.setTooltip (details.joinIntoString ("\n"));

    confidence.label = "CONFIDENCE " + juce::String (juce::roundToInt (state.confidence * 100.0)) + "%";
    confidence.repaint();

    const auto counter = engine.counter.values();
    totalLabel.setText ("Total beats  " + withSeparators (counter.total), juce::dontSendNotification);
    sinceResetLabel.setText ("Since reset  " + withSeparators (counter.sinceReset), juce::dontSendNotification);
    pinButton.setToggleState (counter.pinned, juce::dontSendNotification);
}

void MainComponent::resized()
{
    chaser.setBounds (getLocalBounds());
    auto r = getLocalBounds().reduced (chaser.edgeThickness() + 8);

    if (statsShown)
    {
        auto stats = r.removeFromBottom (statsHeight - 12);
        r.removeFromBottom (12);

        auto row = stats.removeFromTop (22);
        statusLabel.setBounds (row.removeFromLeft (row.getWidth() / 3));
        confidence.setBounds (row.reduced (0, 3));
        stats.removeFromTop (2);
        detailLabel.setBounds (stats.removeFromTop (18));
        stats.removeFromTop (6);

        row = stats.removeFromTop (28);
        const juce::Array<juce::Button*> controls { &holdButton, &resyncButton, &nudgeBackButton, &nudgeForwardButton, &linkButton, &topButton };
        const int weights[] = { 3, 4, 1, 1, 3, 3 };
        const int unit = (row.getWidth() - 4 * (controls.size() - 1)) / 15;
        for (int i = 0; i < controls.size(); ++i)
        {
            controls[i]->setBounds (row.removeFromLeft (i == controls.size() - 1 ? row.getWidth() : unit * weights[i]));
            row.removeFromLeft (4);
        }
        stats.removeFromTop (8);

        row = stats.removeFromTop (26);
        editButton.setBounds (row.removeFromRight (54));
        row.removeFromRight (4);
        pinButton.setBounds (row.removeFromRight (54));
        totalLabel.setBounds (row);
        stats.removeFromTop (4);
        row = stats.removeFromTop (26);
        resetButton.setBounds (row.removeFromRight (112));
        sinceResetLabel.setBounds (row);
    }

    auto buttons = r.removeFromBottom (34);
    const int gap = 6;
    const int w = (buttons.getWidth() - 2 * gap) / 4;
    halfButton.setBounds (buttons.removeFromLeft (w));
    buttons.removeFromLeft (gap);
    tapButton.setBounds (buttons.removeFromLeft (w * 2));
    buttons.removeFromLeft (gap);
    doubleButton.setBounds (buttons);
    r.removeFromBottom (8);
    level.setBounds (r.removeFromBottom (5));
    r.removeFromBottom (4);

    // Icons in the top-right corner; the BPM takes the rest.
    auto icons = r.withHeight (20).withLeft (r.getRight() - 46);
    statsButton.setBounds (icons.removeFromLeft (20));
    icons.removeFromLeft (6);
    settingsButton.setBounds (icons);

    bpmLabel.setBounds (r);
    bpmLabel.setFont (juce::FontOptions ((float) juce::jmin (r.getHeight() * 0.95, r.getWidth() * 0.30), juce::Font::bold));
    multiplierLabel.setBounds (r.removeFromBottom (22).removeFromRight (60));
}
