#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

#include <array>

namespace ids
{
#define BT_ID(name) inline const juce::Identifier name { #name };
// Input and analysis
BT_ID (inputGainDb)
BT_ID (gateDb)
BT_ID (model)
BT_ID (windowSeconds)
BT_ID (hopSeconds)
BT_ID (threads)
BT_ID (minBpm)
BT_ID (maxBpm)
BT_ID (beatsPerBar)
BT_ID (strictDownbeat)
BT_ID (minConfidence)
BT_ID (tempoStability)
BT_ID (fastRelock)
BT_ID (latencyMs)
// Ableton Link
BT_ID (linkEnabled)
BT_ID (linkStartStop)
// MIDI
BT_ID (midiOutDevice)
BT_ID (midiClock)
BT_ID (midiStartStop)
BT_ID (midiBeatNotes)
BT_ID (midiChannel)
BT_ID (midiBeatNote)
BT_ID (midiDownbeatNote)
BT_ID (midiInDevice)
BT_ID (mapTap)
BT_ID (mapResync)
BT_ID (mapHalf)
BT_ID (mapDouble)
BT_ID (mapHold)
BT_ID (mapNudgeBack)
BT_ID (mapNudgeForward)
// OSC
BT_ID (oscOutEnabled)
BT_ID (oscHost)
BT_ID (oscPort)
BT_ID (oscPrefix)
BT_ID (oscSendPhase)
BT_ID (oscInEnabled)
BT_ID (oscInPort)
// Metronome
BT_ID (metronomeEnabled)
BT_ID (metronomeLevel)
// Display
BT_ID (chaserPattern)
BT_ID (mainColour)
BT_ID (highlightColour)
BT_ID (keepOnTop)
BT_ID (showStats)
BT_ID (wholeBpm)
BT_ID (fontStyle)
BT_ID (lockSize)
BT_ID (windowState)
// Counter
BT_ID (countOnlyWhenLocked)
#undef BT_ID
} // namespace ids

// Manual controls, reachable from keys, buttons, MIDI and OSC.
enum class Action
{
    Tap,
    Resync,
    Half,
    Double,
    Hold,
    NudgeBack,
    NudgeForward
};
constexpr int numActions = 7;

struct ActionInfo
{
    Action action;
    const char* label;     // shown in the UI
    const char* oscName;   // OSC address suffix
    const juce::Identifier* mappingId;
};

const std::array<ActionInfo, numActions>& actionInfos();

inline const juce::StringArray& chaserPatterns()
{
    static const juce::StringArray names { "Four Beat", "Chase", "Bounce", "Fill", "Flash", "Downbeat", "Pulse" };
    return names;
}

// All user settings in one ValueTree, saved as XML in %APPDATA%\BeatTracker.
class Settings
{
public:
    Settings();

    juce::ValueTree tree { "BeatTrackerSettings" };

    juce::Value value (const juce::Identifier& id) { return tree.getPropertyAsValue (id, nullptr); }
    juce::var operator[] (const juce::Identifier& id) const { return tree[id]; }

    void load();
    void save() const;

    std::unique_ptr<juce::XmlElement> audioDeviceState() const;
    void setAudioDeviceState (const juce::XmlElement* xml);

    static juce::File folder();

private:
    void applyDefaults();
    juce::String audioXml;
};
