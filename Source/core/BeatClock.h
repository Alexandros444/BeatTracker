#pragma once

#include <cstdint>
#include <mutex>
#include <vector>

namespace bt
{
// The running beat grid that all outputs follow. Times are seconds on one
// monotonic host clock. Phase counts output beats; phase 0, beatsPerBar, ...
// are downbeats. Estimates from the analyser steer it smoothly; tap, resync,
// nudge, half/double and hold act on it directly.
class BeatClock
{
public:
    struct Event
    {
        int64_t beat = 0;   // absolute beat number
        int beatInBar = 0;  // 0 = downbeat
        double time = 0.0;  // host time the beat fell on
    };

    struct State
    {
        bool running = false;
        bool locked = false;    // a confident estimate arrived recently
        bool hold = false;
        bool tapping = false;
        double bpm = 0.0;       // output tempo (after the multiplier)
        double detectedBpm = 0.0;
        double phase = 0.0;
        int beatInBar = 0;
        double confidence = 0.0;
        double downbeatConfidence = 0.0;
        double multiplier = 1.0;
    };

    struct Tuning
    {
        int beatsPerBar = 4;
        bool strictDownbeat = true;    // follow detected downbeats right away
        double phaseGain = 0.35;       // fraction of a small phase error corrected per estimate
        double tempoGain = 0.3;        // fraction of a small tempo difference taken per estimate
        double jumpBeats = 0.2;        // phase errors above this are a "jump" (see confirmSeconds)
        double tempoTolerance = 0.03;  // relative tempo difference that counts as a new tempo
        double confirmSeconds = 1.5;   // a new tempo or phase jump must persist this long to be taken
        bool foldOctaves = true;       // treat half/double the current tempo as the same tempo
        double minConfidence = 0.25;   // estimates below this are ignored
        double lockTimeout = 3.0;      // seconds without a confident estimate -> unlocked
        double tapTimeout = 2.0;       // a gap this long starts a new tap sequence
        double tapOverride = 6.0;      // estimates are ignored this long after a tap
    };

    enum class Stability { Responsive, Balanced, Stable };
    // Preset values for the stability-related tuning fields; other fields are kept.
    static Tuning withStability (Tuning t, Stability stability);

    void setTuning (const Tuning& t);
    Tuning tuning() const;

    // Detected grid in host time: a beat at anchorTime, `period` seconds per detected beat,
    // detected beat `downbeatIndex` (relative to the anchor) starts a bar.
    void applyEstimate (double now, double period, double anchorTime, int downbeatIndex,
                        double confidence, double downbeatConfidence);

    // Collects beats and 24-ppq clock ticks crossed up to `now` since the last poll.
    void poll (double now, std::vector<Event>& beats, int& ticks);

    State state (double now) const;
    double phaseAt (double now) const;

    void tap (double now);
    void resync (double now);              // the nearest beat becomes a downbeat
    void nudge (double now, double seconds);
    void setMultiplier (double now, double multiplier);
    void setHold (bool shouldHold);
    void setManualTempo (double now, double bpm);

private:
    double phaseAtLocked (double now) const { return phase0 + (now - t0) / period; }
    void reanchor (double now, double newPhase);
    void shiftLabels (int64_t beats);

    mutable std::mutex lock;
    Tuning tune;
    bool running = false, hold = false;
    double t0 = 0.0, phase0 = 0.0, period = 0.5;
    double multiplier = 1.0;
    double detectedPeriod = 0.5;
    double confidence = 0.0, downbeatConfidence = 0.0;
    double lastConfidentEstimate = -1e9;
    int64_t lastBeat = 0, lastTick = 0;
    int pendingShift = 0, pendingShiftCount = 0;
    // Unconfirmed tempo / phase changes: what was proposed and since when.
    double tempoCandidate = 0.0, tempoCandidateSince = 0.0;
    double phaseCandidate = 0.0, phaseCandidateSince = 0.0;
    bool hasTempoCandidate = false, hasPhaseCandidate = false;
    std::vector<double> taps;
    double lastTap = -1e9;
};
} // namespace bt
