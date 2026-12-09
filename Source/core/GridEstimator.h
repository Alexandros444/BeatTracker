#pragma once

#include <vector>

namespace bt
{
struct GridSettings
{
    double minBpm = 70.0;            // detected tempo is folded into [minBpm, maxBpm]
    double maxBpm = 180.0;
    int beatsPerBar = 4;
    double ignoreRecentSeconds = 0.1; // the newest frames lack future context
    double recencySeconds = 4.0;      // weight decay for older beats
};

struct GridEstimate
{
    bool valid = false;
    double period = 0.5;            // seconds per beat
    double anchorTime = 0.0;        // stream time (s) of the most recent fitted beat (index 0)
    int downbeatIndex = 0;          // beats with (index - downbeatIndex) % beatsPerBar == 0 start a bar
    double confidence = 0.0;        // 0..1, how well a steady grid explains the detected beats
    double downbeatConfidence = 0.0;// 0..1, margin of the chosen bar position over the others
    int beatsUsed = 0;
    double maxResidual = 0.0;       // largest distance (s) of a fitted beat from the grid

    double bpm() const { return 60.0 / period; }
};

// Fits a steady beat grid (tempo + phase + bar position) to beat_this outputs.
// `windowStart` is the stream time of frame 0; `fps` frames per second.
GridEstimate estimateGrid (const std::vector<float>& beatLogits,
                           const std::vector<float>& downbeatLogits,
                           double fps,
                           double windowStart,
                           const GridSettings& settings);
} // namespace bt
