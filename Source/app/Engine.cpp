#include "Engine.h"

#include "HostTime.h"

Engine::Engine()
    : counter (std::filesystem::path (Settings::folder().getChildFile ("counter.txt").getFullPathName().toWideCharPointer()))
{
    Settings::folder().createDirectory();
    settings.load();
    std::string error;
    counter.load (error);

    midi.onAction = [this] (Action a) { perform (a); };
    midi.onLearned = [this] (Action a, juce::String spec) {
        juce::MessageManager::callAsync ([this, a, spec] {
            settings.tree.setProperty (*actionInfos()[(size_t) a].mappingId, spec, nullptr);
            if (onMappingLearned)
                onMappingLearned();
        });
    };
    osc.onAction = [this] (Action a) { perform (a); };
    osc.onSetBpm = [this] (double bpm) { setManualBpm (bpm); };
}

Engine::~Engine()
{
    shutdown();
}

void Engine::start()
{
    const auto saved = settings.audioDeviceState();
    audioError = audio.start (saved.get());
    applyAll();
    analysis.startThread (juce::Thread::Priority::high);
    dispatcher.start();
    settings.tree.addListener (this);
    audio.deviceManager.addChangeListener (this);
    startTimer (1000); // saves changed settings within a second, the counter every 10 s
}

void Engine::shutdown()
{
    if (stopped)
        return;
    stopped = true;

    stopTimer();
    settings.tree.removeListener (this);
    audio.deviceManager.removeChangeListener (this);
    dispatcher.stop();
    analysis.stopThread (4000);
    if (auto state = audio.deviceManager.createStateXml())
        settings.setAudioDeviceState (state.get());
    audio.stop();
    link.setEnabled (false);
    settings.save();
    std::string error;
    counter.saveIfDirty (error);
}

void Engine::timerCallback()
{
    if (settingsDirty)
    {
        settingsDirty = false;
        settings.save();
    }
    if (++ticks % 10 == 0)
    {
        std::string error;
        counter.saveIfDirty (error);
    }
}

void Engine::changeListenerCallback (juce::ChangeBroadcaster*)
{
    auto state = audio.deviceManager.createStateXml();
    settings.setAudioDeviceState (state.get());
    settingsDirty = true;
}

juce::File Engine::modelFile() const
{
    const auto dir = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory().getChildFile ("models");
    return dir.getChildFile (settings[ids::model].toString() == "small" ? "beat_this_small.onnx" : "beat_this.onnx");
}

void Engine::perform (Action action)
{
    const double now = bt::hostNow() + dispatcher.latencySeconds.load();
    switch (action)
    {
        case Action::Tap: clock.tap (now); break;
        case Action::Resync: clock.resync (now); break;
        // Half and double toggle: pressing the active one returns to the detected tempo,
        // pressing the other switches straight to it (never x4 or 1/4).
        case Action::Half: clock.setMultiplier (now, clock.state (now).multiplier < 1.0 ? 1.0 : 0.5); break;
        case Action::Double: clock.setMultiplier (now, clock.state (now).multiplier > 1.0 ? 1.0 : 2.0); break;
        case Action::Hold: clock.setHold (! clock.state (now).hold); break;
        case Action::NudgeBack: clock.nudge (now, -0.010); break;
        case Action::NudgeForward: clock.nudge (now, 0.010); break;
    }
}

void Engine::setManualBpm (double bpm)
{
    if (bpm >= 20.0 && bpm <= 400.0)
        clock.setManualTempo (bt::hostNow(), bpm);
}

void Engine::valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier& p)
{
    settingsDirty = true;
    // Window and display settings are read by the UI directly; nothing to apply here.
    for (const auto* displayOnly : { &ids::windowState, &ids::showStats, &ids::wholeBpm, &ids::fontStyle, &ids::lockSize,
                                     &ids::keepOnTop, &ids::chaserPattern, &ids::mainColour, &ids::highlightColour })
        if (p == *displayOnly)
            return;
    if (p == ids::midiOutDevice || p == ids::midiInDevice || p == ids::midiClock || p == ids::midiStartStop
        || p == ids::midiBeatNotes || p == ids::midiChannel || p == ids::midiBeatNote || p == ids::midiDownbeatNote
        || p.toString().startsWith ("map"))
        applyMidi();
    else if (p.toString().startsWith ("osc"))
        applyOsc();
    else
        applyAll();
}

void Engine::applyAll()
{
    audio.setInputGainDb ((float) (double) settings[ids::inputGainDb]);
    audio.setMetronome ((bool) settings[ids::metronomeEnabled], (float) (double) settings[ids::metronomeLevel]);
    dispatcher.metronome.store ((bool) settings[ids::metronomeEnabled]);
    dispatcher.latencySeconds.store ((double) settings[ids::latencyMs] / 1000.0);
    dispatcher.countOnlyWhenLocked.store ((bool) settings[ids::countOnlyWhenLocked]);
    dispatcher.beatsPerBar.store (juce::jlimit (1, 16, (int) settings[ids::beatsPerBar]));

    link.setEnabled ((bool) settings[ids::linkEnabled]);
    link.setStartStopSync ((bool) settings[ids::linkStartStop]);

    applyAnalysis();
    applyMidi();
    applyOsc();
}

void Engine::applyAnalysis()
{
    const auto stabilityName = settings[ids::tempoStability].toString();
    const auto stability = stabilityName == "responsive" ? bt::BeatClock::Stability::Responsive
                         : stabilityName == "stable"     ? bt::BeatClock::Stability::Stable
                                                         : bt::BeatClock::Stability::Balanced;
    auto tuning = bt::BeatClock::withStability (clock.tuning(), stability);
    tuning.beatsPerBar = juce::jlimit (1, 16, (int) settings[ids::beatsPerBar]);
    tuning.strictDownbeat = (bool) settings[ids::strictDownbeat];
    tuning.minConfidence = (double) settings[ids::minConfidence];
    clock.setTuning (tuning);

    AnalysisThread::Config config;
    config.modelFile = modelFile();
    if ((bool) settings[ids::fastRelock])
        config.shortModelFile = modelFile().getSiblingFile ("beat_this_small.onnx");
    config.threads = juce::jlimit (1, 16, (int) settings[ids::threads]);
    config.gateDb = (float) (double) settings[ids::gateDb];
    config.analyzer.windowSeconds = juce::jlimit (3.0, 20.0, (double) settings[ids::windowSeconds]);
    config.analyzer.hopSeconds = juce::jlimit (0.1, 2.0, (double) settings[ids::hopSeconds]);
    config.analyzer.minSeconds = juce::jmin (3.0, config.analyzer.windowSeconds);
    config.analyzer.grid.minBpm = juce::jlimit (30.0, 300.0, (double) settings[ids::minBpm]);
    config.analyzer.grid.maxBpm = juce::jlimit (config.analyzer.grid.minBpm * 2.0, 400.0, (double) settings[ids::maxBpm]);
    config.analyzer.grid.beatsPerBar = tuning.beatsPerBar;
    analysis.configure (config);
}

void Engine::applyMidi()
{
    MidiIo::OutConfig out;
    out.clock = (bool) settings[ids::midiClock];
    out.startStop = (bool) settings[ids::midiStartStop];
    out.beatNotes = (bool) settings[ids::midiBeatNotes];
    out.channel = (int) settings[ids::midiChannel];
    out.beatNote = juce::jlimit (0, 127, (int) settings[ids::midiBeatNote]);
    out.downbeatNote = juce::jlimit (0, 127, (int) settings[ids::midiDownbeatNote]);

    midiError = midi.setOutputDevice (settings[ids::midiOutDevice].toString());
    midi.setOutConfig (out);
    const auto inError = midi.setInputDevice (settings[ids::midiInDevice].toString());
    if (inError.isNotEmpty())
        midiError = midiError.isEmpty() ? inError : midiError + "; " + inError;

    for (const auto& info : actionInfos())
        midi.setMapping (info.action, settings[*info.mappingId].toString());
}

void Engine::applyOsc()
{
    oscError = osc.setOutput ((bool) settings[ids::oscOutEnabled], settings[ids::oscHost].toString(),
                              (int) settings[ids::oscPort], settings[ids::oscPrefix].toString(),
                              (bool) settings[ids::oscSendPhase]);
    const auto inError = osc.setInput ((bool) settings[ids::oscInEnabled], (int) settings[ids::oscInPort]);
    if (inError.isNotEmpty())
        oscError = oscError.isEmpty() ? inError : oscError + "; " + inError;
}
