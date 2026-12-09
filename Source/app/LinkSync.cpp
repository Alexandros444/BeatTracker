#include "LinkSync.h"

#include <ableton/Link.hpp>

#include <atomic>
#include <cmath>

struct LinkSync::Impl
{
    ableton::Link link { 120.0 };
    std::atomic<bool> startStop { false };
    bool wasPlaying = false;
};

LinkSync::LinkSync() : impl (std::make_unique<Impl>()) {}

LinkSync::~LinkSync()
{
    impl->link.enable (false);
}

void LinkSync::setEnabled (bool enabled)
{
    if (impl->link.isEnabled() != enabled)
        impl->link.enable (enabled);
}

void LinkSync::setStartStopSync (bool enabled)
{
    impl->startStop.store (enabled);
    impl->link.enableStartStopSync (enabled);
}

bool LinkSync::isEnabled() const
{
    return impl->link.isEnabled();
}

int LinkSync::numPeers() const
{
    return (int) impl->link.numPeers();
}

void LinkSync::update (const bt::BeatClock::State& state, double /*now*/, int quantum)
{
    auto& link = impl->link;
    if (! link.isEnabled())
        return;

    // Our clock state was taken "now"; Link's clock reads the same performance counter.
    const auto linkNow = link.clock().micros();
    auto session = link.captureAppSessionState();
    bool changed = false;
    const double q = std::max (1, quantum);

    const bool shouldPlay = state.running && state.locked;
    if (shouldPlay)
    {
        if (std::abs (session.tempo() - state.bpm) > 0.005)
        {
            session.setTempo (state.bpm, linkNow);
            changed = true;
        }
        // Align beat and bar phase (Link's quantum = our beats per bar).
        const double diff = std::remainder (state.phase - session.beatAtTime (linkNow, q), q);
        if (std::abs (diff) > 0.005)
        {
            session.forceBeatAtTime (state.phase, linkNow, q);
            changed = true;
        }
    }

    if (impl->startStop.load() && shouldPlay != session.isPlaying())
    {
        session.setIsPlaying (shouldPlay, linkNow);
        changed = true;
    }

    if (changed)
        link.commitAppSessionState (session);
}
