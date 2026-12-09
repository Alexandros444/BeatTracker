#include "Settings.h"

const std::array<ActionInfo, numActions>& actionInfos()
{
    static const std::array<ActionInfo, numActions> infos { {
        { Action::Tap, "Tap", "tap", &ids::mapTap },
        { Action::Resync, "Resync (downbeat now)", "resync", &ids::mapResync },
        { Action::Half, "Half tempo", "half", &ids::mapHalf },
        { Action::Double, "Double tempo", "double", &ids::mapDouble },
        { Action::Hold, "Hold (freeze tempo)", "hold", &ids::mapHold },
        { Action::NudgeBack, "Nudge back 10 ms", "nudgeback", &ids::mapNudgeBack },
        { Action::NudgeForward, "Nudge forward 10 ms", "nudgeforward", &ids::mapNudgeForward },
    } };
    return infos;
}

Settings::Settings()
{
    applyDefaults();
}

juce::File Settings::folder()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("BeatTracker");
}

void Settings::applyDefaults()
{
    auto setDefault = [this] (const juce::Identifier& id, const juce::var& v) {
        if (! tree.hasProperty (id))
            tree.setProperty (id, v, nullptr);
    };
    setDefault (ids::inputGainDb, 0.0);
    setDefault (ids::gateDb, -55.0);
    setDefault (ids::model, "full");
    setDefault (ids::windowSeconds, 6.0);
    setDefault (ids::hopSeconds, 0.5);
    setDefault (ids::threads, 4);
    setDefault (ids::minBpm, 70.0);
    setDefault (ids::maxBpm, 180.0);
    setDefault (ids::beatsPerBar, 4);
    setDefault (ids::strictDownbeat, true);
    setDefault (ids::minConfidence, 0.25);
    setDefault (ids::tempoStability, "balanced");
    setDefault (ids::fastRelock, true);
    setDefault (ids::latencyMs, 0.0);
    setDefault (ids::linkEnabled, true);
    setDefault (ids::linkStartStop, false);
    setDefault (ids::midiOutDevice, "");
    setDefault (ids::midiClock, true);
    setDefault (ids::midiStartStop, false);
    setDefault (ids::midiBeatNotes, false);
    setDefault (ids::midiChannel, 1);
    setDefault (ids::midiBeatNote, 60);
    setDefault (ids::midiDownbeatNote, 62);
    setDefault (ids::midiInDevice, "");
    for (const auto& info : actionInfos())
        setDefault (*info.mappingId, "");
    setDefault (ids::oscOutEnabled, false);
    setDefault (ids::oscHost, "127.0.0.1");
    setDefault (ids::oscPort, 7000);
    setDefault (ids::oscPrefix, "/beattracker");
    setDefault (ids::oscSendPhase, false);
    setDefault (ids::oscInEnabled, false);
    setDefault (ids::oscInPort, 7001);
    setDefault (ids::metronomeEnabled, false);
    setDefault (ids::metronomeLevel, 0.5);
    setDefault (ids::chaserPattern, "Four Beat");
    setDefault (ids::mainColour, "ff2a2d34");
    setDefault (ids::highlightColour, "ff00c8ff");
    setDefault (ids::keepOnTop, false);
    setDefault (ids::showStats, false);
    setDefault (ids::wholeBpm, false);
    setDefault (ids::fontStyle, "techno");
    setDefault (ids::lockSize, true);
    setDefault (ids::windowState, "");
    setDefault (ids::countOnlyWhenLocked, true);
}

void Settings::load()
{
    const auto file = folder().getChildFile ("settings.xml");
    if (auto xml = juce::parseXML (file))
    {
        auto loaded = juce::ValueTree::fromXml (*xml);
        if (loaded.isValid())
        {
            // Copy into the existing tree so Values bound to it stay valid.
            for (int i = 0; i < loaded.getNumProperties(); ++i)
            {
                const auto name = loaded.getPropertyName (i);
                tree.setProperty (name, loaded[name], nullptr);
            }
            if (auto audio = loaded.getChildWithName ("AudioDevice"); audio.isValid())
                audioXml = audio["xml"].toString();
        }
    }
    applyDefaults();
}

void Settings::save() const
{
    auto copy = tree.createCopy();
    copy.removeAllChildren (nullptr);
    if (audioXml.isNotEmpty())
    {
        juce::ValueTree audio ("AudioDevice");
        audio.setProperty ("xml", audioXml, nullptr);
        copy.appendChild (audio, nullptr);
    }
    folder().createDirectory();
    if (auto xml = copy.createXml())
        xml->writeTo (folder().getChildFile ("settings.xml"));
}

std::unique_ptr<juce::XmlElement> Settings::audioDeviceState() const
{
    return audioXml.isEmpty() ? nullptr : juce::parseXML (audioXml);
}

void Settings::setAudioDeviceState (const juce::XmlElement* xml)
{
    audioXml = xml != nullptr ? xml->toString (juce::XmlElement::TextFormat().singleLine().withoutHeader()) : juce::String();
}
