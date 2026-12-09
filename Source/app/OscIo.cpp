#include "OscIo.h"

OscIo::OscIo()
{
    receiver.addListener (this);
}

OscIo::~OscIo()
{
    receiver.removeListener (this);
    receiver.disconnect();
    sender.disconnect();
}

juce::String OscIo::setOutput (bool enabled, const juce::String& host, int port, const juce::String& prefix, bool phase)
{
    std::lock_guard g (lock);
    sendPhase.store (enabled && phase);
    auto cleanPrefix = prefix.trim().trimCharactersAtEnd ("/");
    if (cleanPrefix.isNotEmpty() && ! cleanPrefix.startsWith ("/"))
        cleanPrefix = "/" + cleanPrefix;
    outPrefix = cleanPrefix;
    inPrefix = cleanPrefix;

    if (! enabled)
    {
        if (outConnected)
            sender.disconnect();
        outConnected = false;
        return {};
    }
    if (outConnected && host == outHost && port == outPort)
        return {};
    sender.disconnect();
    outHost = host;
    outPort = port;
    outConnected = sender.connect (host, port);
    return outConnected ? juce::String() : "Could not open OSC output to " + host + ":" + juce::String (port);
}

juce::String OscIo::setInput (bool enabled, int port)
{
    std::lock_guard g (lock);
    if (! enabled)
    {
        if (inConnected)
            receiver.disconnect();
        inConnected = false;
        return {};
    }
    if (inConnected && port == inPort)
        return {};
    receiver.disconnect();
    inPort = port;
    inConnected = receiver.connect (port);
    return inConnected ? juce::String() : "Could not listen for OSC on port " + juce::String (port);
}

void OscIo::sendTo (const juce::String& suffix, const juce::OSCArgument& a)
{
    try
    {
        sender.send (juce::OSCMessage (juce::OSCAddressPattern (outPrefix + suffix), a));
    }
    catch (const juce::OSCException&)
    {
        // An invalid prefix: nothing is sent.
    }
}

void OscIo::sendTo (const juce::String& suffix, const juce::OSCArgument& a, const juce::OSCArgument& b)
{
    try
    {
        sender.send (juce::OSCMessage (juce::OSCAddressPattern (outPrefix + suffix), a, b));
    }
    catch (const juce::OSCException&)
    {
    }
}

void OscIo::beat (const bt::BeatClock::Event& event, const bt::BeatClock::State& state, int beatsPerBar)
{
    std::lock_guard g (lock);
    if (! outConnected)
        return;
    sendTo ("/beat", juce::OSCArgument ((juce::int32) (event.beatInBar + 1)), juce::OSCArgument ((juce::int32) event.beat));
    if (event.beatInBar == 0)
    {
        const auto bar = (int64_t) std::floor ((double) event.beat / juce::jmax (1, beatsPerBar));
        sendTo ("/downbeat", juce::OSCArgument ((juce::int32) bar));
    }
    sendTo ("/bpm", juce::OSCArgument ((float) state.bpm));
    sendTo ("/confidence", juce::OSCArgument ((float) state.confidence));
}

void OscIo::phase (const bt::BeatClock::State& state, int beatsPerBar)
{
    std::lock_guard g (lock);
    if (! outConnected || ! state.running)
        return;
    const double bar = juce::jmax (1, beatsPerBar);
    sendTo ("/phase", juce::OSCArgument ((float) (state.phase - bar * std::floor (state.phase / bar))));
}

void OscIo::oscMessageReceived (const juce::OSCMessage& message)
{
    juce::String address = message.getAddressPattern().toString();
    juce::String prefix;
    {
        std::lock_guard g (lock);
        prefix = inPrefix;
    }
    if (prefix.isNotEmpty())
    {
        if (! address.startsWith (prefix))
            return;
        address = address.substring (prefix.length());
    }
    const auto name = address.trimCharactersAtStart ("/").toLowerCase();

    if (name == "bpm")
    {
        if (! message.isEmpty() && message[0].isFloat32() && onSetBpm)
            onSetBpm (message[0].getFloat32());
        else if (! message.isEmpty() && message[0].isInt32() && onSetBpm)
            onSetBpm (message[0].getInt32());
        return;
    }

    // A button sending 0 on release should not trigger twice.
    if (! message.isEmpty())
    {
        const auto& arg = message[0];
        if ((arg.isFloat32() && arg.getFloat32() < 0.5f) || (arg.isInt32() && arg.getInt32() == 0))
            return;
    }

    for (const auto& info : actionInfos())
        if (name == info.oscName && onAction)
            onAction (info.action);
}
