#include "BeatClock.h"

#include <algorithm>
#include <cmath>

namespace bt
{
namespace
{
    int64_t floorBeat (double phase) { return (int64_t) std::floor (phase); }

    constexpr double strongDownbeat = 0.3;  // downbeat confidence that backs a phase jump
    constexpr double minBarDownbeat = 0.25; // downbeat confidence needed to move the bar position

    int wrapBar (int64_t beat, int bpb)
    {
        return (int) (((beat % bpb) + bpb) % bpb);
    }
} // namespace

BeatClock::Tuning BeatClock::withStability (Tuning t, Stability stability)
{
    switch (stability)
    {
        case Stability::Responsive:
            t.tempoGain = 0.6; t.phaseGain = 0.5; t.confirmSeconds = 0.0; t.foldOctaves = false;
            break;
        case Stability::Balanced:
            t.tempoGain = 0.3; t.phaseGain = 0.35; t.confirmSeconds = 1.5; t.foldOctaves = true;
            break;
        case Stability::Stable:
            t.tempoGain = 0.12; t.phaseGain = 0.25; t.confirmSeconds = 4.0; t.foldOctaves = true;
            break;
    }
    return t;
}

void BeatClock::setTuning (const Tuning& t)
{
    std::lock_guard g (lock);
    tune = t;
    tune.beatsPerBar = std::max (1, tune.beatsPerBar);
}

BeatClock::Tuning BeatClock::tuning() const
{
    std::lock_guard g (lock);
    return tune;
}

void BeatClock::reanchor (double now, double newPhase)
{
    t0 = now;
    phase0 = newPhase;
}

void BeatClock::shiftLabels (int64_t beats)
{
    // Relabel beats without moving them in time: events keep their timing.
    phase0 += (double) beats;
    lastBeat += beats;
    lastTick += beats * 24;
}

void BeatClock::applyEstimate (double now, double estPeriod, double anchorTime, int downbeatIndex,
                               double estConfidence, double estDownbeatConfidence)
{
    std::lock_guard g (lock);
    confidence = estConfidence;
    downbeatConfidence = estDownbeatConfidence;

    if (hold || estPeriod <= 0.0 || estConfidence < tune.minConfidence)
        return;
    if (now - lastTap < tune.tapOverride)
        return;

    lastConfidentEstimate = now;
    detectedPeriod = estPeriod;
    double targetPeriod = estPeriod / multiplier;
    double target = ((now - anchorTime) / estPeriod - downbeatIndex) * multiplier;

    if (! running)
    {
        running = true;
        period = targetPeriod;
        reanchor (now, target);
        lastBeat = floorBeat (target);
        lastTick = (int64_t) std::floor (target * 24.0);
        pendingShift = pendingShiftCount = 0;
        hasTempoCandidate = hasPhaseCandidate = false;
        return;
    }

    const double ours = phaseAtLocked (now);
    auto relativeDiff = [] (double a, double b) { return std::abs (a - b) / b; };

    // Half or double the current tempo is the same music heard at another metrical level
    // (common in breakdowns): keep our tempo, use the estimate only for the beat phase.
    bool folded = false;
    if (tune.foldOctaves && relativeDiff (targetPeriod, period) > tune.tempoTolerance)
    {
        for (const double factor : { 2.0, 0.5 })
        {
            if (relativeDiff (targetPeriod * factor, period) <= tune.tempoTolerance)
            {
                targetPeriod *= factor;
                target /= factor;
                folded = true;
                break;
            }
        }
    }

    double beatError = target - ours;
    beatError -= std::round (beatError);

    // A different tempo must persist for confirmSeconds before it is taken.
    bool jumpNow = false;
    if (relativeDiff (targetPeriod, period) > tune.tempoTolerance)
    {
        if (! hasTempoCandidate || relativeDiff (targetPeriod, tempoCandidate) > tune.tempoTolerance)
        {
            hasTempoCandidate = true;
            tempoCandidate = targetPeriod;
            tempoCandidateSince = now;
        }
        if (now - tempoCandidateSince < tune.confirmSeconds)
            return; // not confirmed yet: keep running at the current tempo
        period = targetPeriod;
        hasTempoCandidate = false;
        jumpNow = true;
    }
    else
    {
        hasTempoCandidate = false;
        period += tune.tempoGain * (targetPeriod - period);
    }

    // Phase: small errors are corrected gradually. A jump (unless the tempo just changed,
    // when the new grid is taken as a whole) must be backed by an unbroken run of estimates
    // that also see clear downbeats, lasting confirmSeconds. In breakdowns the model often
    // follows the off-beats with high beat confidence but almost no downbeat confidence.
    double correction = tune.phaseGain * beatError;
    bool unconfirmedPhase = false;
    if (std::abs (beatError) > tune.jumpBeats && ! jumpNow)
    {
        const bool strong = tune.confirmSeconds <= 0.0 || estDownbeatConfidence >= strongDownbeat;
        if (! hasPhaseCandidate || std::abs (std::remainder (beatError - phaseCandidate, 1.0)) > 0.1 || ! strong)
        {
            hasPhaseCandidate = strong;
            phaseCandidate = beatError;
            phaseCandidateSince = now;
        }
        if (! strong || now - phaseCandidateSince < tune.confirmSeconds)
        {
            correction = 0.0; // unconfirmed: ignore, keep the current grid
            unconfirmedPhase = true;
        }
        else
        {
            jumpNow = true;
            hasPhaseCandidate = false;
        }
    }
    else if (std::abs (beatError) <= tune.jumpBeats)
    {
        hasPhaseCandidate = false;
    }
    if (jumpNow)
        correction = beatError;

    // Bar position: whole-beat difference between our labels and the detected downbeats.
    // Folded estimates carry no usable bar information.
    const int bpb = tune.beatsPerBar;
    int shift = (folded || unconfirmedPhase) ? 0 : wrapBar ((int64_t) std::llround (target - (ours + beatError)), bpb);
    if (shift > bpb / 2)
        shift -= bpb;

    reanchor (now, ours + correction);

    if (shift != 0 && estDownbeatConfidence >= minBarDownbeat)
    {
        pendingShiftCount = (shift == pendingShift) ? pendingShiftCount + 1 : 1;
        pendingShift = shift;
        if (tune.strictDownbeat || pendingShiftCount >= 4)
        {
            shiftLabels (shift);
            pendingShift = pendingShiftCount = 0;
        }
    }
    else if (shift == 0)
    {
        pendingShift = pendingShiftCount = 0;
    }
}

void BeatClock::poll (double now, std::vector<Event>& beats, int& ticks)
{
    std::lock_guard g (lock);
    ticks = 0;
    if (! running)
        return;

    const double phase = phaseAtLocked (now);
    const int64_t beat = floorBeat (phase);
    if (beat > lastBeat)
    {
        // After a large forward jump only the latest beat is reported.
        for (int64_t b = std::max (lastBeat + 1, beat - 3); b <= beat; ++b)
            beats.push_back ({ b, wrapBar (b, tune.beatsPerBar), t0 + ((double) b - phase0) * period });
        lastBeat = beat;
    }

    const int64_t tick = (int64_t) std::floor (phase * 24.0);
    if (tick > lastTick)
    {
        ticks = (int) std::min<int64_t> (tick - lastTick, 24);
        lastTick = tick;
    }
}

double BeatClock::phaseAt (double now) const
{
    std::lock_guard g (lock);
    return running ? phaseAtLocked (now) : 0.0;
}

BeatClock::State BeatClock::state (double now) const
{
    std::lock_guard g (lock);
    State s;
    s.running = running;
    s.hold = hold;
    s.tapping = now - lastTap < tune.tapOverride;
    s.locked = running && (now - lastConfidentEstimate < tune.lockTimeout || s.tapping || hold);
    s.bpm = running ? 60.0 / period : 0.0;
    s.detectedBpm = 60.0 / detectedPeriod;
    s.phase = running ? phaseAtLocked (now) : 0.0;
    s.beatInBar = wrapBar (floorBeat (s.phase), tune.beatsPerBar);
    s.confidence = confidence;
    s.downbeatConfidence = downbeatConfidence;
    s.multiplier = multiplier;
    return s;
}

void BeatClock::tap (double now)
{
    std::lock_guard g (lock);
    if (now - lastTap > tune.tapTimeout)
        taps.clear();
    taps.push_back (now);
    lastTap = now;
    if (taps.size() > 9)
        taps.erase (taps.begin());

    if (! running)
    {
        running = true;
        reanchor (now, 0.0);
        lastBeat = 0;
        lastTick = 0;
        return;
    }

    if (taps.size() >= 2)
        period = (taps.back() - taps.front()) / (double) (taps.size() - 1);

    // The tap falls on the nearest beat.
    const double ours = phaseAtLocked (now);
    const double nearest = std::round (ours);
    reanchor (now, nearest);
    if (nearest < ours)
    {
        // Moving backwards: don't fire the same beat twice.
        lastBeat = std::max (lastBeat, floorBeat (nearest));
        lastTick = std::max (lastTick, (int64_t) std::floor (nearest * 24.0));
    }
}

void BeatClock::resync (double now)
{
    std::lock_guard g (lock);
    if (! running)
        return;
    const double ours = phaseAtLocked (now);
    const int64_t nearest = (int64_t) std::llround (ours);
    const int inBar = wrapBar (nearest, tune.beatsPerBar);
    int shift = inBar == 0 ? 0 : tune.beatsPerBar - inBar;
    if (shift > tune.beatsPerBar / 2)
        shift -= tune.beatsPerBar;
    reanchor (now, (double) nearest);
    shiftLabels (shift);
    lastBeat = std::max (lastBeat, nearest + shift);
    pendingShift = pendingShiftCount = 0;
}

void BeatClock::nudge (double now, double seconds)
{
    std::lock_guard g (lock);
    if (running)
        reanchor (now, phaseAtLocked (now) + seconds / period);
}

void BeatClock::setMultiplier (double now, double newMultiplier)
{
    std::lock_guard g (lock);
    newMultiplier = std::clamp (newMultiplier, 0.25, 4.0);
    if (running)
    {
        const double scaled = phaseAtLocked (now) * newMultiplier / multiplier;
        period = period * multiplier / newMultiplier;
        reanchor (now, scaled);
        lastBeat = floorBeat (scaled);
        lastTick = (int64_t) std::floor (scaled * 24.0);
    }
    multiplier = newMultiplier;
}

void BeatClock::setHold (bool shouldHold)
{
    std::lock_guard g (lock);
    hold = shouldHold;
}

void BeatClock::setManualTempo (double now, double bpm)
{
    std::lock_guard g (lock);
    if (bpm <= 0.0)
        return;
    if (! running)
    {
        running = true;
        reanchor (now, 0.0);
        lastBeat = lastTick = 0;
    }
    else
    {
        reanchor (now, phaseAtLocked (now));
    }
    period = 60.0 / bpm;
    lastTap = now; // treat like a tap: detection waits before taking over again
}
} // namespace bt
