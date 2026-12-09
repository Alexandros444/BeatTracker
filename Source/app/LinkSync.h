#pragma once

#include "BeatClock.h"

#include <memory>

// Publishes the tracked tempo and beat phase to an Ableton Link session.
// Kept free of JUCE: Link's asio headers and JUCE's Windows headers don't mix.
class LinkSync
{
public:
    LinkSync();
    ~LinkSync();

    void setEnabled (bool enabled);
    void setStartStopSync (bool enabled);

    // Call regularly (not from the audio thread). `state` is the clock at host time `now`.
    void update (const bt::BeatClock::State& state, double now, int quantum);

    bool isEnabled() const;
    int numPeers() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
