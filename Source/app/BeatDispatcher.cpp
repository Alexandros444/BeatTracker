#include "BeatDispatcher.h"

#include "HostTime.h"

BeatDispatcher::BeatDispatcher (bt::BeatClock& c, AudioEngine& a, AnalysisThread& an, MidiIo& m, OscIo& o, LinkSync& l, bt::BeatCounter& b)
    : clock (c), audio (a), analysis (an), midi (m), osc (o), link (l), counter (b)
{
    events.reserve (8);
}

BeatDispatcher::~BeatDispatcher()
{
    stop();
}

void BeatDispatcher::start()
{
    startTimer (1);
}

void BeatDispatcher::stop()
{
    stopTimer();
}

void BeatDispatcher::hiResTimerCallback()
{
    const double now = bt::hostNow();
    const double when = now + latencySeconds.load();

    int ticks = 0;
    events.clear();
    clock.poll (when, events, ticks);

    if (! events.empty())
    {
        const auto state = clock.state (when);
        const bool counting = ! countOnlyWhenLocked.load()
                              || (state.locked && (analysis.inputActive() || state.tapping || state.hold));
        const int bpb = beatsPerBar.load();
        for (const auto& e : events)
        {
            midi.beat (e, now, state.locked);
            osc.beat (e, state, bpb);
            if (metronome.load())
                audio.triggerClick (e.beatInBar == 0);
            if (counting)
                counter.countBeat();
            lastBeatInBar.store (e.beatInBar);
            lastBeat.store (e.beat);
        }
    }

    if (ticks > 0)
        midi.clockTicks (ticks);
    midi.service (now);

    if (now - lastLinkUpdate >= 0.02)
    {
        lastLinkUpdate = now;
        link.update (clock.state (now), now, beatsPerBar.load());
    }

    if (osc.wantsPhase() && now - lastPhaseSend >= 1.0 / 30.0)
    {
        lastPhaseSend = now;
        osc.phase (clock.state (when), beatsPerBar.load());
    }
}
