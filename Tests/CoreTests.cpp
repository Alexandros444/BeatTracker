// Tests for the analysis core against reference data from tools/export_model.py
// (PyTorch beat_this preprocessing and model outputs for a 128 BPM drum loop).

#include "Analyzer.h"
#include "BeatClock.h"
#include "BeatCounter.h"
#include "BeatThisModel.h"
#include "Fft.h"
#include "GridEstimator.h"
#include "MelSpectrogram.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <random>
#include <string>
#include <vector>

namespace
{
int failures = 0;

#define CHECK(cond, ...)                                                      \
    do                                                                        \
    {                                                                         \
        if (! (cond))                                                         \
        {                                                                     \
            ++failures;                                                       \
            std::printf ("  FAIL %s:%d  %s  ", __FILE__, __LINE__, #cond);    \
            std::printf (__VA_ARGS__);                                        \
            std::printf ("\n");                                               \
        }                                                                     \
    } while (false)

std::vector<float> readFloats (const std::string& name)
{
    std::ifstream in (std::string (BT_REFERENCE_DIR) + "/" + name, std::ios::binary | std::ios::ate);
    if (! in)
    {
        std::printf ("  missing reference file %s\n", name.c_str());
        ++failures;
        return {};
    }
    const auto bytes = (size_t) in.tellg();
    std::vector<float> data (bytes / sizeof (float));
    in.seekg (0);
    in.read (reinterpret_cast<char*> (data.data()), (std::streamsize) bytes);
    return data;
}

double maxAbsDiff (const float* a, const float* b, size_t n)
{
    double m = 0.0;
    for (size_t i = 0; i < n; ++i)
        m = std::max (m, (double) std::abs (a[i] - b[i]));
    return m;
}

constexpr double refBpm = 128.0;
constexpr int mels = 128;

void testFft()
{
    std::printf ("FFT vs direct DFT\n");
    const int n = 64;
    std::mt19937 rng (3);
    std::uniform_real_distribution<double> dist (-1.0, 1.0);
    std::vector<std::complex<double>> x ((size_t) n);
    for (auto& v : x)
        v = { dist (rng), dist (rng) };
    auto y = x;
    bt::Fft (n).forward (y);
    double err = 0.0;
    for (int k = 0; k < n; ++k)
    {
        std::complex<double> sum;
        for (int t = 0; t < n; ++t)
            sum += x[(size_t) t] * std::polar (1.0, -2.0 * M_PI * k * t / n);
        err = std::max (err, std::abs (sum - y[(size_t) k]));
    }
    CHECK (err < 1e-9, "max error %g", err);
}

void testMel (const std::vector<float>& audio, const std::vector<float>& refMel)
{
    std::printf ("Log-mel spectrogram vs beat_this preprocessing\n");
    bt::MelSpectrogram mel;
    const auto offline = mel.compute (audio);
    CHECK (offline.size() == refMel.size(), "frames %zu vs %zu", offline.size() / mels, refMel.size() / mels);
    if (offline.size() == refMel.size())
    {
        const double diff = maxAbsDiff (offline.data(), refMel.data(), refMel.size());
        std::printf ("  offline max abs diff %.2e\n", diff);
        CHECK (diff < 1e-3, "offline diff %g", diff);
    }

    // Streaming in uneven blocks gives the same frames (apart from the start, which is zero-padded).
    bt::MelSpectrogram streaming;
    std::vector<float> frames;
    for (size_t at = 0; at < audio.size();)
    {
        const int count = (int) std::min<size_t> (audio.size() - at, 300 + (at % 7) * 50);
        streaming.push (audio.data() + at, count, frames);
        at += (size_t) count;
    }
    const size_t skip = 2 * mels; // the first frames see padding instead of reflection
    const size_t common = std::min (frames.size(), refMel.size());
    CHECK (common > skip, "streaming produced %zu frames", frames.size() / mels);
    if (common > skip)
    {
        const double diff = maxAbsDiff (frames.data() + skip, refMel.data() + skip, common - skip);
        std::printf ("  streaming max abs diff %.2e over %zu frames\n", diff, common / mels);
        CHECK (diff < 1e-3, "streaming diff %g", diff);
    }
}

std::unique_ptr<bt::BeatThisModel> loadModel (const char* file = "models/beat_this.onnx")
{
    std::string error;
    auto model = bt::BeatThisModel::load (file, 4, error);
    CHECK (model != nullptr, "load %s: %s", file, error.c_str());
    return model;
}

void testModel (const std::vector<float>& refMel, const std::vector<float>& refBeat, const std::vector<float>& refDown)
{
    std::printf ("ONNX model vs PyTorch logits\n");
    auto model = loadModel();
    if (! model)
        return;
    std::vector<float> beat, down;
    std::string error;
    const int frames = (int) (refMel.size() / mels);
    const bool ok = model->run (refMel.data(), frames, mels, beat, down, error);
    CHECK (ok, "run: %s", error.c_str());
    CHECK (beat.size() == refBeat.size() && down.size() == refDown.size(), "output sizes %zu %zu", beat.size(), down.size());
    if (ok && beat.size() == refBeat.size())
    {
        const double diff = std::max (maxAbsDiff (beat.data(), refBeat.data(), beat.size()),
                                      maxAbsDiff (down.data(), refDown.data(), down.size()));
        std::printf ("  max abs logit diff %.2e\n", diff);
        CHECK (diff < 1e-2, "logit diff %g", diff);
    }
}

void checkGrid (const bt::GridEstimate& g, const char* what)
{
    CHECK (g.valid, "%s: no estimate", what);
    if (! g.valid)
        return;
    const double period = 60.0 / refBpm;
    // Downbeats of the drum loop are at multiples of 4 beats from t = 0.
    const double downbeatTime = g.anchorTime + g.downbeatIndex * g.period;
    double barError = std::fmod (downbeatTime, 4.0 * period);
    if (barError > 2.0 * period)
        barError -= 4.0 * period;
    std::printf ("  %s: %.2f BPM, confidence %.2f, downbeat confidence %.2f, bar error %+.1f ms, %d beats\n",
                 what, g.bpm(), g.confidence, g.downbeatConfidence, barError * 1000.0, g.beatsUsed);
    CHECK (std::abs (g.bpm() - refBpm) < 0.5, "%s bpm %.3f", what, g.bpm());
    CHECK (std::abs (barError) < 0.025, "%s bar error %.4f s", what, barError);
    CHECK (g.confidence > 0.5, "%s confidence %.2f", what, g.confidence);
}

void testGrid (const std::vector<float>& refBeat, const std::vector<float>& refDown)
{
    std::printf ("Beat grid from reference logits\n");
    checkGrid (bt::estimateGrid (refBeat, refDown, 50.0, 0.0, {}), "full clip");

    // Folding: a 40-75 BPM range must report half tempo, still on the right bars.
    bt::GridSettings slow;
    slow.minBpm = 40.0;
    slow.maxBpm = 75.0;
    const auto half = bt::estimateGrid (refBeat, refDown, 50.0, 0.0, slow);
    CHECK (half.valid && std::abs (half.bpm() - refBpm / 2.0) < 0.5, "folded bpm %.2f", half.bpm());

    CHECK (! bt::estimateGrid (std::vector<float> (300, -5.0f), std::vector<float> (300, -5.0f), 50.0, 0.0, {}).valid,
           "silence must not produce a grid");
}

void testAnalyzerStreaming (const std::vector<float>& audio)
{
    std::printf ("Streaming analyser on the reference audio\n");
    auto model = loadModel();
    if (! model)
        return;
    bt::Analyzer analyzer (std::move (model), {});
    bt::GridEstimate last;
    int runs = 0;
    double totalMs = 0.0, worstMs = 0.0;
    for (size_t at = 0; at < audio.size(); at += 512)
    {
        analyzer.push (audio.data() + at, (int) std::min<size_t> (512, audio.size() - at));
        if (analyzer.due())
        {
            std::string error;
            last = analyzer.analyze (error);
            CHECK (error.empty(), "analyze: %s", error.c_str());
            ++runs;
            totalMs += analyzer.lastInferenceMs();
            worstMs = std::max (worstMs, analyzer.lastInferenceMs());
        }
    }
    std::printf ("  %d analyses, inference mean %.1f ms, worst %.1f ms (window %.1f s, hop %.2f s)\n",
                 runs, totalMs / std::max (1, runs), worstMs, analyzer.config().windowSeconds, analyzer.config().hopSeconds);
    checkGrid (last, "last window");
}

void testClock()
{
    std::printf ("Beat clock\n");
    bt::BeatClock clock;
    clock.setTuning (bt::BeatClock::withStability ({}, bt::BeatClock::Stability::Responsive));
    const double period = 60.0 / refBpm;
    // Detected grid: beat at t = 10.0, downbeats at detected index 1 (t = 10.0 + period).
    std::vector<bt::BeatClock::Event> events;
    int ticks = 0, totalTicks = 0;
    clock.applyEstimate (10.2, period, 10.0, 1, 0.9, 0.5);
    for (double t = 10.2; t < 14.0; t += 0.001)
    {
        if (std::abs (std::fmod (t - 10.2, 0.5)) < 0.0005)
            clock.applyEstimate (t, period, 10.0, 1, 0.9, 0.5);
        clock.poll (t, events, ticks);
        totalTicks += ticks;
    }
    CHECK (! events.empty(), "no beats");
    double worst = 0.0;
    bool barsOk = true;
    for (const auto& e : events)
    {
        const double k = (e.time - 10.0) / period;
        worst = std::max (worst, std::abs (k - std::round (k)) * period);
        const long idx = std::lround (k);
        barsOk = barsOk && (e.beatInBar == (int) (((idx - 1) % 4 + 4) % 4));
    }
    std::printf ("  %zu beats, worst timing error %.3f ms, %d clock ticks\n", events.size(), worst * 1000.0, totalTicks);
    CHECK (worst < 0.002, "timing error %.4f s", worst);
    CHECK (barsOk, "beats not labelled from detected downbeat");
    CHECK (std::abs (totalTicks - (int) events.size() * 24) <= 24, "ticks %d for %zu beats", totalTicks, events.size());

    // Small drift is corrected smoothly; a half-beat shift is taken at once.
    clock.applyEstimate (14.0, period, 10.0 + period / 2.0, 1, 0.9, 0.5);
    const double frac = clock.phaseAt (14.0) - std::floor (clock.phaseAt (14.0));
    const double expectedFrac = std::fmod ((14.0 - 10.0 - period / 2.0) / period, 1.0);
    CHECK (std::abs (frac - expectedFrac) < 0.01 || std::abs (std::abs (frac - expectedFrac) - 1.0) < 0.01,
           "jump to new phase: %.3f vs %.3f", frac, expectedFrac);

    // Double and half.
    clock.setMultiplier (14.0, 2.0);
    CHECK (std::abs (clock.state (14.0).bpm - 2 * refBpm) < 0.01, "double bpm %.2f", clock.state (14.0).bpm);
    clock.setMultiplier (14.0, 0.5);
    CHECK (std::abs (clock.state (14.0).bpm - refBpm / 2) < 0.01, "half bpm %.2f", clock.state (14.0).bpm);
    clock.setMultiplier (14.0, 1.0);

    // Low-confidence estimates are ignored.
    const double before = clock.state (14.0).bpm;
    clock.applyEstimate (14.1, 0.3, 14.0, 0, 0.05, 0.0);
    CHECK (std::abs (clock.state (14.1).bpm - before) < 1e-9, "low confidence changed tempo");

    // Tap tempo at 100 BPM overrides detection for a while.
    bt::BeatClock tapped;
    for (int i = 0; i < 5; ++i)
        tapped.tap (1.0 + i * 0.6);
    CHECK (std::abs (tapped.state (3.5).bpm - 100.0) < 0.01, "tap bpm %.2f", tapped.state (3.5).bpm);
    tapped.applyEstimate (3.6, period, 3.5, 0, 0.9, 0.5);
    CHECK (std::abs (tapped.state (3.6).bpm - 100.0) < 0.01, "estimate overrode a fresh tap");

    // Resync puts the nearest beat on the downbeat.
    tapped.resync (5.8);
    CHECK (tapped.state (5.8).beatInBar == 0 || tapped.state (5.81).beatInBar == 0, "resync bar position %d", tapped.state (5.8).beatInBar);
}

// Drum loop with a tempo change on a bar boundary and an optional drop (no drums, only
// off-beat hi-hats and a sustained pad); returns the true beat times.
std::vector<float> makeDrums (double bpm1, double bpm2, double switchAfter, double seconds,
                              double dropStart, double dropEnd, std::vector<double>& beats)
{
    const double sr = bt::Analyzer::sampleRate;
    std::vector<float> out ((size_t) (seconds * sr), 0.0f);
    std::mt19937 rng (7);
    std::normal_distribution<float> noise (0.0f, 1.0f);

    auto add = [&] (double at, int length, auto&& sample) {
        const auto start = (size_t) std::llround (at * sr);
        for (int i = 0; i < length && start + (size_t) i < out.size(); ++i)
            out[start + (size_t) i] += sample (i / sr);
    };

    double t = 0.0;
    int beat = 0;
    bool switched = false;
    while (t < seconds)
    {
        // Change tempo only on a downbeat, so the bar structure continues.
        if (! switched && beat % 4 == 0 && t >= switchAfter)
            switched = true;
        const double period = 60.0 / (switched ? bpm2 : bpm1);
        beats.push_back (t);
        const int inBar = beat % 4;
        if (t >= dropStart && t < dropEnd)
        {
            add (t + 0.5 * period, (int) (0.05 * sr), [&] (double x) { return noise (rng) * 0.3f * (float) std::exp (-x * 90); });
            const double start = t;
            add (t, (int) (period * sr), [start] (double x) {
                const double abs = start + x; // continuous phase: no onset at the beat
                return (float) (0.12 * (std::sin (2 * M_PI * 220.0 * abs) + std::sin (2 * M_PI * 277.2 * abs) + std::sin (2 * M_PI * 329.6 * abs)));
            });
            ++beat;
            t += period;
            continue;
        }
        if (inBar == 0 || inBar == 2)
            add (t, (int) (0.4 * sr), [] (double x) { return (float) (std::sin (2 * M_PI * (50 + 100 * std::exp (-x * 30)) * x) * std::exp (-x * 12)); });
        else
            add (t, (int) (0.3 * sr), [&] (double x) { return (float) ((noise (rng) * 0.5 + std::sin (2 * M_PI * 190 * x)) * std::exp (-x * 20)) * 0.8f; });
        if (inBar == 0)
            add (t, (int) (0.8 * sr), [&] (double x) { return noise (rng) * 0.25f * (float) std::exp (-x * 5); });
        for (double h : { 0.0, 0.5 })
            add (t + h * period, (int) (0.05 * sr), [&] (double x) { return noise (rng) * 0.3f * (float) std::exp (-x * 90); });
        add (t, (int) (period * sr), [&] (double x) { return (float) (0.3 * std::sin (2 * M_PI * 55.0 * x) * std::exp (-x * 3)); });

        ++beat;
        t += period;
    }
    float peak = 0.0f;
    for (float v : out)
        peak = std::max (peak, std::abs (v));
    for (float& v : out)
        v = v / peak * 0.8f;
    return out;
}

struct TimedEstimate
{
    double at;
    bt::GridEstimate estimate;
};

// Syncopated groove: kicks on 1, the "and" of 2 and the last sixteenth of the bar, snares
// on 2 and 4, sixteenth hats accented off the beat. Returns the true beat times.
std::vector<float> makeSyncopated (double bpm, double seconds, std::vector<double>& beats)
{
    const double sr = bt::Analyzer::sampleRate;
    std::vector<float> out ((size_t) (seconds * sr), 0.0f);
    std::mt19937 rng (11);
    std::normal_distribution<float> noise (0.0f, 1.0f);
    auto add = [&] (double at, int length, auto&& sample) {
        const auto start = (size_t) std::llround (at * sr);
        for (int i = 0; i < length && start + (size_t) i < out.size(); ++i)
            out[start + (size_t) i] += sample (i / sr);
    };
    auto kick = [] (double x) { return (float) (std::sin (2 * M_PI * (50 + 100 * std::exp (-x * 30)) * x) * std::exp (-x * 12)); };
    const double period = 60.0 / bpm;
    for (double bar = 0.0; bar < seconds; bar += 4 * period)
    {
        for (int b = 0; b < 4; ++b)
            beats.push_back (bar + b * period);
        for (double k : { 0.0, 1.5, 3.75 })
            add (bar + k * period, (int) (0.4 * sr), kick);
        for (double sn : { 1.0, 3.0 })
            add (bar + sn * period, (int) (0.3 * sr), [&] (double x) { return (float) ((noise (rng) * 0.5 + std::sin (2 * M_PI * 190 * x)) * std::exp (-x * 20)) * 0.8f; });
        for (int h = 0; h < 16; ++h)
        {
            const float level = h % 4 == 2 ? 0.4f : 0.15f;
            add (bar + h * period / 4, (int) (0.04 * sr), [&] (double x) { return noise (rng) * level * (float) std::exp (-x * 110); });
        }
    }
    float peak = 0.0f;
    for (float v : out)
        peak = std::max (peak, std::abs (v));
    for (float& v : out)
        v = v / peak * 0.8f;
    return out;
}

// Streams audio through the analyser as in the app; each result arrives after its inference time.
// `fast` adds the short-window pass (fast re-lock) with the small model, as in the app.
std::vector<TimedEstimate> collectEstimates (const std::vector<float>& audio, bool fast, int* shortHops = nullptr)
{
    std::vector<TimedEstimate> out;
    auto model = loadModel();
    if (! model)
        return out;
    bt::Analyzer analyzer (std::move (model), {});
    if (fast)
        analyzer.setShortModel (loadModel ("models/beat_this_small.onnx"));
    if (shortHops != nullptr)
        *shortHops = 0;
    const int block = 512;
    for (size_t at = 0; at < audio.size(); at += block)
    {
        const int n = (int) std::min<size_t> (block, audio.size() - at);
        analyzer.push (audio.data() + at, n);
        if (analyzer.due())
        {
            std::string error;
            const auto est = analyzer.analyze (error);
            const double now = (double) (at + (size_t) n) / bt::Analyzer::sampleRate; // stream time == host time here
            out.push_back ({ now + analyzer.lastInferenceMs() / 1000.0, est });
            if (shortHops != nullptr && analyzer.usingShortWindow())
                ++*shortHops;
        }
    }
    return out;
}

struct Replay
{
    std::vector<bt::BeatClock::Event> events;
    std::vector<std::pair<double, double>> bpm; // (time, clock bpm) every 0.1 s
};

Replay replay (const std::vector<TimedEstimate>& estimates, bt::BeatClock::Stability stability, double seconds)
{
    bt::BeatClock clock;
    clock.setTuning (bt::BeatClock::withStability ({}, stability));
    Replay r;
    size_t next = 0;
    for (int ms = 0; ms < (int) (seconds * 1000.0); ++ms)
    {
        const double t = ms / 1000.0;
        while (next < estimates.size() && estimates[next].at <= t)
        {
            const auto& e = estimates[next++].estimate;
            if (e.valid)
                clock.applyEstimate (t, e.period, e.anchorTime, e.downbeatIndex, e.confidence, e.downbeatConfidence);
            else
                clock.applyEstimate (t, 0.5, 0.0, 0, 0.0, 0.0);
        }
        int ticks = 0;
        clock.poll (t, r.events, ticks);
        if (ms % 100 == 0)
            r.bpm.emplace_back (t, clock.state (t).bpm);
    }
    return r;
}

struct BeatScore
{
    double median = 1.0, p95 = 1.0, barRate = 0.0, onBeat = 0.0; // onBeat: share within 30 ms
    int count = 0;
};

// Timing and bar-label accuracy of emitted beats inside [from, to).
BeatScore score (const std::vector<bt::BeatClock::Event>& events, const std::vector<double>& truth, double from, double to)
{
    std::vector<double> errors;
    int barCorrect = 0, near = 0;
    for (const auto& e : events)
    {
        if (e.time < from || e.time >= to)
            continue;
        const auto it = std::lower_bound (truth.begin(), truth.end(), e.time);
        size_t best = (size_t) (it - truth.begin());
        if (best == truth.size() || (best > 0 && e.time - truth[best - 1] < truth[best] - e.time))
            best = best == 0 ? 0 : best - 1;
        errors.push_back (std::abs (e.time - truth[best]));
        near += errors.back() < 0.03 ? 1 : 0;
        barCorrect += (e.beatInBar == 0) == (best % 4 == 0) ? 1 : 0;
    }
    BeatScore s;
    s.count = (int) errors.size();
    if (errors.empty())
        return s;
    std::sort (errors.begin(), errors.end());
    s.median = errors[errors.size() / 2];
    s.p95 = errors[(size_t) ((double) errors.size() * 0.95)];
    s.barRate = (double) barCorrect / (double) errors.size();
    s.onBeat = (double) near / (double) errors.size();
    return s;
}

// First time after `from` that starts four consecutive good beats (within 20 ms, right bar position).
double relockTime (const std::vector<bt::BeatClock::Event>& events, const std::vector<double>& truth, double from)
{
    int streak = 0;
    double start = 0.0;
    for (const auto& e : events)
    {
        if (e.time <= from)
            continue;
        const auto s = score ({ e }, truth, e.time, e.time + 1e-9);
        const bool good = s.median < 0.02 && s.barRate > 0.5;
        if (good && streak == 0)
            start = e.time;
        streak = good ? streak + 1 : 0;
        if (streak == 4)
            return start - from;
    }
    return -1.0;
}

const char* stabilityName (bt::BeatClock::Stability s)
{
    return s == bt::BeatClock::Stability::Responsive ? "Responsive" : s == bt::BeatClock::Stability::Balanced ? "Balanced  " : "Stable    ";
}

constexpr bt::BeatClock::Stability allStabilities[] = { bt::BeatClock::Stability::Responsive,
                                                        bt::BeatClock::Stability::Balanced,
                                                        bt::BeatClock::Stability::Stable };

void testTempoChange()
{
    std::printf ("Real-time simulation: 128 BPM, then 100 BPM\n");
    std::vector<double> truth;
    const auto audio = makeDrums (128.0, 100.0, 30.0, 60.0, -1.0, -1.0, truth);
    double change = 30.0;
    for (size_t i = 1; i < truth.size(); ++i)
        if (truth[i] - truth[i - 1] > 60.0 / 128.0 + 0.01) { change = truth[i - 1]; break; }

    for (const bool fast : { false, true })
    {
        std::printf (fast ? "  with fast re-lock (short window):\n" : "  long window only:\n");
        const auto estimates = collectEstimates (audio, fast);
        for (const auto stability : allStabilities)
        {
            const auto r = replay (estimates, stability, 60.0);
            const auto before = score (r.events, truth, 8.0, change);
            const auto after = score (r.events, truth, change + 12.0, 60.0);
            const double relock = relockTime (r.events, truth, change);
            std::printf ("    %s timing median %.1f ms, 95%% %.1f ms; bars right %.0f%%; relocked %.1f s after the change\n",
                         stabilityName (stability), std::max (before.median, after.median) * 1000.0,
                         std::max (before.p95, after.p95) * 1000.0, std::min (before.barRate, after.barRate) * 100.0, relock);
            CHECK (before.median < 0.015 && after.median < 0.015, "%s median error", stabilityName (stability));
            CHECK (before.p95 < 0.03 && after.p95 < 0.03, "%s 95th percentile error", stabilityName (stability));
            CHECK (before.barRate > 0.95 && after.barRate > 0.95, "%s bar accuracy", stabilityName (stability));
            const double limit = stability == bt::BeatClock::Stability::Responsive ? (fast ? 4.6 : 5.0)
                               : stability == bt::BeatClock::Stability::Balanced   ? (fast ? 5.5 : 7.0)
                                                                                   : (fast ? 8.0 : 10.0);
            CHECK (relock >= 0.0 && relock < limit, "%s relock %.2f s", stabilityName (stability), relock);
        }
    }
}

void testSyncopation()
{
    std::printf ("Real-time simulation: syncopated groove at 110 BPM\n");
    std::vector<double> truth;
    const auto audio = makeSyncopated (110.0, 40.0, truth);
    for (const bool fast : { false, true })
    {
        int shortHops = 0;
        const auto estimates = collectEstimates (audio, fast, &shortHops);
        const auto r = replay (estimates, bt::BeatClock::Stability::Balanced, 40.0);
        const auto s = score (r.events, truth, 10.0, 40.0);
        std::printf ("  %s: %.0f%% of beats on time, bars %.0f%%, short window used in %d of %zu updates\n",
                     fast ? "with fast re-lock" : "long window only", s.onBeat * 100.0, s.barRate * 100.0, shortHops, estimates.size());
        CHECK (s.onBeat > 0.95 && s.barRate > 0.95, "syncopation %s", fast ? "fast" : "long");
    }
}

void testDrop()
{
    std::printf ("Real-time simulation: 128 BPM with a 10 s drop (no drums, off-beat hats and a pad)\n");
    std::vector<double> truth;
    const double dropStart = 24.0, dropEnd = 34.0;
    const auto audio = makeDrums (128.0, 128.0, 1e9, 60.0, dropStart, dropEnd, truth);
    const auto estimates = collectEstimates (audio, true); // as in the app
    for (const auto stability : allStabilities)
    {
        const auto r = replay (estimates, stability, 60.0);
        double worstBpm = 0.0;
        for (const auto& [t, bpm] : r.bpm)
            if (t >= dropStart && t < dropEnd + 6.0)
                worstBpm = std::max (worstBpm, std::abs (bpm - 128.0));
        // "Through" covers the drop and the drums coming back, while the window still holds the drop.
        const auto through = score (r.events, truth, dropStart, dropEnd + 6.0);
        const auto after = score (r.events, truth, dropEnd + 6.0, 60.0);
        std::printf ("  %s BPM moved at most %.2f; through the drop %.0f%% of beats on time (within 30 ms), bars %.0f%%; afterwards %.0f%% on time, bars %.0f%%\n",
                     stabilityName (stability), worstBpm, through.onBeat * 100.0, through.barRate * 100.0,
                     after.onBeat * 100.0, after.barRate * 100.0);
        if (stability != bt::BeatClock::Stability::Responsive)
        {
            CHECK (worstBpm < 1.0, "%s BPM moved %.2f during the drop", stabilityName (stability), worstBpm);
            CHECK (through.onBeat > 0.95 && through.barRate > 0.95, "%s lost the grid in the drop", stabilityName (stability));
        }
        CHECK (after.onBeat > 0.95 && after.barRate > 0.95, "%s after the drop", stabilityName (stability));
    }
}

void testStabilityRules()
{
    std::printf ("Tempo stability rules\n");
    const double period = 60.0 / refBpm;
    auto locked = [&] {
        auto c = std::make_unique<bt::BeatClock>();
        c->setTuning (bt::BeatClock::withStability ({}, bt::BeatClock::Stability::Stable));
        for (double t = 0.0; t < 10.0; t += 0.5)
            c->applyEstimate (t, period, 0.0, 0, 0.9, 0.8);
        return c;
    };

    // Half tempo (as in a breakdown) keeps the tempo.
    auto c = locked();
    for (double t = 10.0; t < 20.0; t += 0.5)
        c->applyEstimate (t, period * 2.0, 0.0, 0, 0.9, 0.8);
    CHECK (std::abs (c->state (20.0).bpm - refBpm) < 0.1, "half-tempo estimates changed bpm to %.2f", c->state (20.0).bpm);

    // A brief off-beat lock (half a beat off) for 3 s is ignored.
    c = locked();
    const double before = c->phaseAt (10.0);
    for (double t = 10.0; t < 13.0; t += 0.5)
        c->applyEstimate (t, period, period / 2.0, 0, 0.9, 0.8);
    const double drift = std::abs (std::remainder (c->phaseAt (13.0) - before - 3.0 / period, 1.0));
    CHECK (drift < 0.02, "off-beat estimates moved the phase by %.3f beats", drift);

    // A real tempo change is taken once it persists past the confirmation time.
    c = locked();
    for (double t = 10.0; t < 13.0; t += 0.5)
        c->applyEstimate (t, 60.0 / 140.0, 10.0, 0, 0.9, 0.8);
    CHECK (std::abs (c->state (13.0).bpm - refBpm) < 0.1, "140 BPM taken before confirmation");
    for (double t = 13.0; t < 15.0; t += 0.5)
        c->applyEstimate (t, 60.0 / 140.0, 10.0, 0, 0.9, 0.8);
    CHECK (std::abs (c->state (15.0).bpm - 140.0) < 0.5, "140 BPM not taken after confirmation: %.2f", c->state (15.0).bpm);
}

void testCounter()
{
    std::printf ("Beat counter file\n");
    const auto dir = std::filesystem::temp_directory_path() / "beattracker-test";
    std::filesystem::remove_all (dir);
    const auto file = dir / "counter.txt";
    std::string error;
    {
        bt::BeatCounter counter (file);
        CHECK (counter.load (error), "load missing: %s", error.c_str());
        for (int i = 0; i < 10; ++i)
            counter.countBeat();
        counter.setPinned (true);
        counter.countBeat();
        CHECK (counter.values().total == 10 && counter.values().sinceReset == 11, "pinned counting %llu %llu",
               (unsigned long long) counter.values().total, (unsigned long long) counter.values().sinceReset);
        counter.setTotal (12345);
        CHECK (counter.save (error), "save: %s", error.c_str());
    }
    {
        bt::BeatCounter counter (file);
        CHECK (counter.load (error), "reload: %s", error.c_str());
        const auto v = counter.values();
        CHECK (v.total == 12345 && v.sinceReset == 11 && v.pinned, "round trip %llu %llu %d",
               (unsigned long long) v.total, (unsigned long long) v.sinceReset, (int) v.pinned);
        counter.resetSinceReset();
        CHECK (counter.values().sinceReset == 0, "reset");
    }
    std::filesystem::remove_all (dir);
}
} // namespace

int main()
{
    const auto audio = readFloats ("audio.f32");
    const auto mel = readFloats ("mel.f32");
    const auto beat = readFloats ("beat.f32");
    const auto down = readFloats ("downbeat.f32");

    testFft();
    testCounter();
    testClock();
    if (! audio.empty() && ! mel.empty() && ! beat.empty() && ! down.empty())
    {
        testMel (audio, mel);
        testModel (mel, beat, down);
        testGrid (beat, down);
        testAnalyzerStreaming (audio);
    }
    testStabilityRules();
    testTempoChange();
    testDrop();
    testSyncopation();

    std::printf (failures == 0 ? "\nAll core tests passed\n" : "\n%d check(s) failed\n", failures);
    return failures == 0 ? 0 : 1;
}
