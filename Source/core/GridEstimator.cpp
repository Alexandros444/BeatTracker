#include "GridEstimator.h"

#include "BeatThisModel.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace bt
{
namespace
{
    double sigmoid (double x) { return 1.0 / (1.0 + std::exp (-x)); }

    // Sub-frame peak position by parabolic interpolation.
    double refinePeak (const std::vector<float>& l, int p)
    {
        if (p <= 0 || p + 1 >= (int) l.size())
            return p;
        const double a = l[(size_t) p - 1], b = l[(size_t) p], c = l[(size_t) p + 1];
        const double denom = a - 2.0 * b + c;
        if (std::abs (denom) < 1e-9)
            return p;
        return p + std::clamp (0.5 * (a - c) / denom, -0.5, 0.5);
    }

    double median (std::vector<double> v)
    {
        std::nth_element (v.begin(), v.begin() + (std::ptrdiff_t) v.size() / 2, v.end());
        return v[v.size() / 2];
    }

    struct Beat
    {
        int frame;
        double time;
        double strength; // sigmoid of the beat logit
    };
} // namespace

GridEstimate estimateGrid (const std::vector<float>& beatLogits,
                           const std::vector<float>& downbeatLogits,
                           double fps,
                           double windowStart,
                           const GridSettings& settings)
{
    GridEstimate result;
    const int frames = (int) beatLogits.size();
    const int lastUsable = frames - 1 - (int) std::lround (settings.ignoreRecentSeconds * fps);

    std::vector<Beat> beats;
    for (int p : pickPeaks (beatLogits))
        if (p <= lastUsable)
            beats.push_back ({ p, windowStart + refinePeak (beatLogits, p) / fps, sigmoid (beatLogits[(size_t) p]) });

    if (beats.size() < 4)
        return result;

    // Initial period: median of the most recent inter-beat intervals, folded into the
    // tempo range. Starting from recent beats lets a tempo change win quickly: older
    // beats at the previous tempo then fall outside the fit and are rejected.
    std::vector<double> intervals;
    for (size_t i = beats.size() > 5 ? beats.size() - 4 : 1; i < beats.size(); ++i)
        intervals.push_back (beats[i].time - beats[i - 1].time);
    double period = median (intervals);
    if (period <= 0.0)
        return result;
    const double minPeriod = 60.0 / settings.maxBpm, maxPeriod = 60.0 / settings.minBpm;
    while (period > maxPeriod) period *= 0.5;
    while (period < minPeriod) period *= 2.0;

    // Weighted least squares t = anchor + period * n, with outlier rejection.
    const double refTime = beats.back().time;
    double anchor = refTime;
    std::vector<int> index (beats.size());
    std::vector<bool> inlier (beats.size(), true);

    for (int iteration = 0; iteration < 4; ++iteration)
    {
        double sw = 0, sn = 0, st = 0, snn = 0, snt = 0;
        for (size_t i = 0; i < beats.size(); ++i)
        {
            index[i] = (int) std::lround ((beats[i].time - anchor) / period);
            const double residual = beats[i].time - (anchor + period * index[i]);
            inlier[i] = std::abs (residual) < (iteration == 0 ? 0.3 : 0.15) * period;
            if (! inlier[i])
                continue;
            const double w = beats[i].strength * std::exp (-(refTime - beats[i].time) / settings.recencySeconds);
            const double n = index[i];
            sw += w; sn += w * n; st += w * beats[i].time; snn += w * n * n; snt += w * n * beats[i].time;
        }
        const double det = sw * snn - sn * sn;
        if (sw <= 0.0 || std::abs (det) < 1e-12)
            return result;
        const double newPeriod = (sw * snt - sn * st) / det;
        const double newAnchor = (st - newPeriod * sn) / sw;
        if (! (newPeriod > 0.5 * minPeriod && newPeriod < 2.0 * maxPeriod))
            return result;
        period = newPeriod;
        anchor = newAnchor;
    }

    // Quality: coverage of grid positions, timing regularity and detection strength.
    std::set<int> used;
    double sumSq = 0.0, sumStrength = 0.0, maxResidual = 0.0;
    int count = 0, minIndex = 0, maxIndex = 0;
    std::vector<int> usedIdx;
    for (size_t i = 0; i < beats.size(); ++i)
    {
        index[i] = (int) std::lround ((beats[i].time - anchor) / period);
        const double residual = beats[i].time - (anchor + period * index[i]);
        if (std::abs (residual) >= 0.15 * period || ! used.insert (index[i]).second)
            continue;
        sumSq += residual * residual;
        maxResidual = std::max (maxResidual, std::abs (residual));
        sumStrength += beats[i].strength;
        minIndex = count == 0 ? index[i] : std::min (minIndex, index[i]);
        maxIndex = count == 0 ? index[i] : std::max (maxIndex, index[i]);
        usedIdx.push_back (index[i]);
        ++count;
    }
    if (count < 4)
        return result;

    // Step between detected beats in grid units (2 when the tempo was doubled by folding).
    std::vector<double> steps;
    std::sort (usedIdx.begin(), usedIdx.end());
    for (size_t i = 1; i < usedIdx.size(); ++i)
        steps.push_back (usedIdx[i] - usedIdx[i - 1]);
    const double step = std::max (1.0, median (steps));

    const double expected = (maxIndex - minIndex) / step + 1.0;
    const double coverage = std::min (1.0, count / expected);
    const double rms = std::sqrt (sumSq / count);
    const double regularity = std::clamp (1.0 - rms / (0.08 * period), 0.0, 1.0);
    const double strength = sumStrength / count;
    const double span = std::min (1.0, (maxIndex - minIndex) * period / 4.0);

    result.valid = true;
    result.period = period;
    result.anchorTime = anchor;
    result.beatsUsed = count;
    result.maxResidual = maxResidual;
    result.confidence = std::clamp (coverage * regularity * strength * span, 0.0, 1.0);

    // Bar position: which beat index modulo beatsPerBar carries the downbeats.
    const int bpb = std::max (1, settings.beatsPerBar);
    std::vector<double> score ((size_t) bpb, 0.0);
    std::vector<int> hits ((size_t) bpb, 0);
    for (size_t i = 0; i < beats.size(); ++i)
    {
        if (! used.count (index[i]))
            continue;
        float best = -1e9f;
        for (int f = std::max (0, beats[i].frame - 2); f <= std::min ((int) downbeatLogits.size() - 1, beats[i].frame + 2); ++f)
            best = std::max (best, downbeatLogits[(size_t) f]);
        const int slot = ((index[i] % bpb) + bpb) % bpb;
        score[(size_t) slot] += sigmoid (best);
        ++hits[(size_t) slot];
    }
    int bestSlot = 0;
    double bestMean = -1.0, secondMean = 0.0;
    for (int s = 0; s < bpb; ++s)
    {
        const double mean = hits[(size_t) s] > 0 ? score[(size_t) s] / hits[(size_t) s] : 0.0;
        if (mean > bestMean)
        {
            secondMean = std::max (secondMean, bestMean);
            bestMean = mean;
            bestSlot = s;
        }
        else
        {
            secondMean = std::max (secondMean, mean);
        }
    }
    result.downbeatIndex = bestSlot;
    result.downbeatConfidence = bpb > 1 ? std::clamp (bestMean - secondMean, 0.0, 1.0) : 1.0;
    return result;
}
} // namespace bt
