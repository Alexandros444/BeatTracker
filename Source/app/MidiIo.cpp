#include "MidiIo.h"

MidiIo::MidiIo() = default;

MidiIo::~MidiIo()
{
    if (input != nullptr)
        input->stop();
    std::lock_guard g (outLock);
    if (output != nullptr && started)
        output->sendMessageNow (juce::MidiMessage::midiStop());
}

juce::String MidiIo::setOutputDevice (const juce::String& identifier)
{
    std::lock_guard g (outLock);
    if (output != nullptr && output->getIdentifier() == identifier)
        return {};
    output.reset();
    started = false;
    if (identifier.isEmpty())
        return {};
    output = juce::MidiOutput::openDevice (identifier);
    return output != nullptr ? juce::String() : "Could not open the MIDI output";
}

juce::String MidiIo::setInputDevice (const juce::String& identifier)
{
    if (input != nullptr && input->getIdentifier() == identifier)
        return {};
    if (input != nullptr)
        input->stop();
    input.reset();
    if (identifier.isEmpty())
        return {};
    input = juce::MidiInput::openDevice (identifier, this);
    if (input == nullptr)
        return "Could not open the MIDI input";
    input->start();
    return {};
}

void MidiIo::setOutConfig (const OutConfig& newConfig)
{
    std::lock_guard g (outLock);
    if (output != nullptr && started && ! newConfig.startStop)
    {
        output->sendMessageNow (juce::MidiMessage::midiStop());
        started = false;
    }
    config = newConfig;
    config.channel = juce::jlimit (1, 16, config.channel);
}

void MidiIo::setMapping (Action action, const juce::String& spec)
{
    std::lock_guard g (mapLock);
    mapping[(size_t) action] = spec.trim().toLowerCase();
}

juce::String MidiIo::outputName() const
{
    std::lock_guard g (outLock);
    return output != nullptr ? output->getName() : juce::String();
}

juce::String MidiIo::describe (const juce::String& spec)
{
    if (spec.startsWith ("n"))
        return "Note " + juce::MidiMessage::getMidiNoteName (spec.substring (1).getIntValue(), true, true, 3);
    if (spec.startsWith ("c"))
        return "CC " + spec.substring (1);
    return "-";
}

void MidiIo::send (const juce::MidiMessage& message)
{
    if (output != nullptr)
        output->sendMessageNow (message);
}

void MidiIo::beat (const bt::BeatClock::Event& event, double now, bool locked)
{
    std::lock_guard g (outLock);
    if (output == nullptr)
        return;

    if (config.startStop)
    {
        if (locked && ! started && event.beatInBar == 0)
        {
            send (juce::MidiMessage::midiStart());
            started = true;
        }
        else if (! locked && started)
        {
            send (juce::MidiMessage::midiStop());
            started = false;
        }
    }

    if (config.beatNotes)
    {
        const int note = event.beatInBar == 0 ? config.downbeatNote : config.beatNote;
        send (juce::MidiMessage::noteOn (config.channel, note, (juce::uint8) (event.beatInBar == 0 ? 127 : 100)));
        pendingOffs.emplace_back (now + 0.05, juce::MidiMessage::noteOff (config.channel, note));
    }
}

void MidiIo::clockTicks (int ticks)
{
    std::lock_guard g (outLock);
    if (output == nullptr || ! config.clock)
        return;
    for (int i = 0; i < ticks; ++i)
        send (juce::MidiMessage::midiClock());
}

void MidiIo::service (double now)
{
    std::lock_guard g (outLock);
    for (auto it = pendingOffs.begin(); it != pendingOffs.end();)
    {
        if (it->first <= now)
        {
            send (it->second);
            it = pendingOffs.erase (it);
        }
        else
        {
            ++it;
        }
    }
}

void MidiIo::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& message)
{
    juce::String spec;
    if (message.isNoteOn())
        spec = "n" + juce::String (message.getNoteNumber());
    else if (message.isController() && message.getControllerValue() >= 64)
        spec = "c" + juce::String (message.getControllerNumber());
    else
        return;

    if (const int armed = learning.exchange (-1); armed >= 0)
    {
        setMapping ((Action) armed, spec);
        if (onLearned)
            onLearned ((Action) armed, spec);
        return;
    }

    std::array<juce::String, numActions> current;
    {
        std::lock_guard g (mapLock);
        current = mapping;
    }
    for (int i = 0; i < numActions; ++i)
        if (current[(size_t) i].isNotEmpty() && current[(size_t) i] == spec && onAction)
            onAction ((Action) i);
}
