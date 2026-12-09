#include "AudioEngine.h"

#include "HostTime.h"

namespace
{
// Cubic Hermite interpolation between y1 and y2.
float hermite (float y0, float y1, float y2, float y3, float t)
{
    const float c0 = y1;
    const float c1 = 0.5f * (y2 - y0);
    const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * t + c2) * t + c1) * t + c0;
}
} // namespace

AudioEngine::AudioEngine()
{
    fifoData.resize ((size_t) fifo.getTotalSize());
}

AudioEngine::~AudioEngine()
{
    stop();
}

juce::String AudioEngine::start (const juce::XmlElement* savedState)
{
    const auto error = deviceManager.initialise (2, 2, savedState, true);
    deviceManager.addAudioCallback (this);
    return error;
}

void AudioEngine::stop()
{
    deviceManager.removeAudioCallback (this);
    deviceManager.closeAudioDevice();
}

void AudioEngine::setMetronome (bool enabled, float level) noexcept
{
    metronomeOn.store (enabled);
    metronomeLevel.store (juce::jlimit (0.0f, 1.0f, level));
}

void AudioEngine::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    deviceRate = device->getCurrentSampleRate();
    const int block = device->getCurrentBufferSizeSamples();
    inputLatency = device->getInputLatencyInSamples() / deviceRate;

    const auto coeffs = juce::IIRCoefficients::makeLowPass (deviceRate, juce::jmin (10000.0, deviceRate * 0.45));
    lowPass1.setCoefficients (coeffs);
    lowPass2.setCoefficients (coeffs);
    lowPass1.reset();
    lowPass2.reset();

    mono.assign ((size_t) block * 2 + 64, 0.0f);
    resampleBuffer.clear();
    resampleBuffer.reserve ((size_t) block * 2 + 64);
    resampleBuffer.push_back (0.0f);
    resampled.assign ((size_t) block * 2 + 64, 0.0f);
    resamplePos = 1.0;
    clickPos = -1;
    generation.fetch_add (1); // the stream restarts: analysis must start over
}

void AudioEngine::audioDeviceStopped()
{
    generation.fetch_add (1);
}

void AudioEngine::audioDeviceIOCallbackWithContext (const float* const* inputChannelData, int numInputChannels,
                                                    float* const* outputChannelData, int numOutputChannels,
                                                    int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    const double now = bt::hostNow();

    // --- input: mono sum, gain, metering ---
    if ((size_t) numSamples > mono.size())
        mono.resize ((size_t) numSamples); // only if the driver exceeds its announced block size

    const float g = gain.load();
    int activeInputs = 0;
    std::fill (mono.begin(), mono.begin() + numSamples, 0.0f);
    for (int ch = 0; ch < numInputChannels; ++ch)
    {
        if (inputChannelData[ch] == nullptr)
            continue;
        ++activeInputs;
        for (int i = 0; i < numSamples; ++i)
            mono[(size_t) i] += inputChannelData[ch][i];
    }
    const float scale = activeInputs > 0 ? g / (float) activeInputs : 0.0f;
    float blockPeak = 0.0f;
    double sumSq = 0.0;
    for (int i = 0; i < numSamples; ++i)
    {
        const float v = mono[(size_t) i] * scale;
        mono[(size_t) i] = v;
        blockPeak = juce::jmax (blockPeak, std::abs (v));
        sumSq += (double) v * v;
    }
    if (blockPeak > peak.load())
        peak.store (blockPeak);
    const float rmsDb = juce::Decibels::gainToDecibels ((float) std::sqrt (sumSq / juce::jmax (1, numSamples)), -100.0f);
    const float previous = levelDb.load();
    levelDb.store (rmsDb > previous ? rmsDb : previous + 0.05f * (rmsDb - previous)); // fast attack, slow release

    // --- low-pass and resample to 22050 Hz ---
    lowPass1.processSamples (mono.data(), numSamples);
    lowPass2.processSamples (mono.data(), numSamples);

    resampleBuffer.insert (resampleBuffer.end(), mono.begin(), mono.begin() + numSamples);
    const double step = deviceRate / analysisRate;
    int produced = 0;
    while (resamplePos + 2.0 < (double) resampleBuffer.size())
    {
        const auto i = (size_t) resamplePos;
        const auto t = (float) (resamplePos - (double) i);
        if ((size_t) produced >= resampled.size())
            resampled.resize (resampled.size() * 2);
        resampled[(size_t) produced++] = hermite (resampleBuffer[i - 1], resampleBuffer[i], resampleBuffer[i + 1], resampleBuffer[i + 2], t);
        resamplePos += step;
    }
    const auto drop = (size_t) resamplePos - 1;
    if (drop > 0)
    {
        resampleBuffer.erase (resampleBuffer.begin(), resampleBuffer.begin() + (std::ptrdiff_t) drop);
        resamplePos -= (double) drop;
    }
    if (pushToFifo (resampled.data(), produced))
        streamSamples += produced;
    writeAnchor (streamSamples, now - inputLatency);

    // --- output: metronome ---
    for (int ch = 0; ch < numOutputChannels; ++ch)
        if (outputChannelData[ch] != nullptr)
            juce::FloatVectorOperations::clear (outputChannelData[ch], numSamples);

    if (const int request = clickRequest.exchange (0); request != 0 && metronomeOn.load())
    {
        clickPos = 0;
        clickFreq = request == 2 ? 1760.0 : 1100.0;
    }
    if (clickPos >= 0)
    {
        const int clickLength = (int) (0.04 * deviceRate);
        const float level = metronomeLevel.load();
        for (int i = 0; i < numSamples && clickPos < clickLength; ++i, ++clickPos)
        {
            const double t = clickPos / deviceRate;
            const auto v = (float) (std::sin (2.0 * juce::MathConstants<double>::pi * clickFreq * t) * std::exp (-t * 90.0)) * level;
            for (int ch = 0; ch < numOutputChannels; ++ch)
                if (outputChannelData[ch] != nullptr)
                    outputChannelData[ch][i] = v;
        }
        if (clickPos >= clickLength)
            clickPos = -1;
    }
}

bool AudioEngine::pushToFifo (const float* data, int count)
{
    if (fifo.getFreeSpace() < count)
    {
        // The analysis thread fell far behind: drop everything and start over.
        generation.fetch_add (1);
        return false;
    }
    const auto scope = fifo.write (count);
    if (scope.blockSize1 > 0)
        std::copy (data, data + scope.blockSize1, fifoData.begin() + scope.startIndex1);
    if (scope.blockSize2 > 0)
        std::copy (data + scope.blockSize1, data + count, fifoData.begin() + scope.startIndex2);
    return true;
}

int AudioEngine::readAnalysisSamples (float* dest, int maxSamples)
{
    const auto scope = fifo.read (juce::jmin (maxSamples, fifo.getNumReady()));
    if (scope.blockSize1 > 0)
        std::copy (fifoData.begin() + scope.startIndex1, fifoData.begin() + scope.startIndex1 + scope.blockSize1, dest);
    if (scope.blockSize2 > 0)
        std::copy (fifoData.begin() + scope.startIndex2, fifoData.begin() + scope.startIndex2 + scope.blockSize2, dest + scope.blockSize1);
    return scope.blockSize1 + scope.blockSize2;
}

int AudioEngine::pendingAnalysisSamples() const
{
    return fifo.getNumReady();
}

void AudioEngine::writeAnchor (int64_t samples, double hostTime)
{
    anchorSeq.fetch_add (1, std::memory_order_acq_rel); // odd: writing
    anchorSamples.store (samples, std::memory_order_relaxed);
    anchorHost.store (hostTime, std::memory_order_relaxed);
    anchorSeq.fetch_add (1, std::memory_order_release);  // even: stable
}

double AudioEngine::streamTimeToHost (double seconds) const
{
    for (;;)
    {
        const auto before = anchorSeq.load (std::memory_order_acquire);
        if ((before & 1u) != 0)
            continue;
        const auto samples = anchorSamples.load (std::memory_order_relaxed);
        const auto host = anchorHost.load (std::memory_order_relaxed);
        std::atomic_thread_fence (std::memory_order_acquire);
        if (anchorSeq.load (std::memory_order_relaxed) == before)
            return host - ((double) samples / analysisRate - seconds);
    }
}
