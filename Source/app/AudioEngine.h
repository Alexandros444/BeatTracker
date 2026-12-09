#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

#include <atomic>
#include <vector>

// Audio device I/O. The input is summed to mono, gained, low-passed and resampled
// to 22050 Hz into a lock-free FIFO for the analysis thread. Each block records
// which host time its last sample was captured at, so stream time maps to host time.
// The output plays the metronome click.
class AudioEngine : public juce::AudioIODeviceCallback
{
public:
    static constexpr double analysisRate = 22050.0;

    AudioEngine();
    ~AudioEngine() override;

    juce::AudioDeviceManager deviceManager;

    juce::String start (const juce::XmlElement* savedState);
    void stop();

    // --- analysis side (one reader thread) ---
    int readAnalysisSamples (float* dest, int maxSamples);
    int pendingAnalysisSamples() const;
    // Host time at which stream time `seconds` (samples / 22050 since start) was captured.
    double streamTimeToHost (double seconds) const;
    // Changes whenever the stream was interrupted (device restart, FIFO overflow).
    int streamGeneration() const noexcept { return generation.load(); }

    // --- control ---
    void setInputGainDb (float db) noexcept { gain.store (juce::Decibels::decibelsToGain (db)); }
    void setMetronome (bool enabled, float level) noexcept;
    void triggerClick (bool accent) noexcept { clickRequest.store (accent ? 2 : 1); }

    // --- metering ---
    float takePeakLevel() noexcept { return peak.exchange (0.0f); } // linear, since last call
    float inputLevelDb() const noexcept { return levelDb.load(); }  // smoothed RMS

    // juce::AudioIODeviceCallback
    void audioDeviceIOCallbackWithContext (const float* const* inputChannelData, int numInputChannels,
                                           float* const* outputChannelData, int numOutputChannels,
                                           int numSamples, const juce::AudioIODeviceCallbackContext& context) override;
    void audioDeviceAboutToStart (juce::AudioIODevice* device) override;
    void audioDeviceStopped() override;

private:
    bool pushToFifo (const float* data, int count);
    void writeAnchor (int64_t samples, double hostTime);

    // FIFO of 22050 Hz mono samples
    juce::AbstractFifo fifo { 1 << 17 };
    std::vector<float> fifoData;

    // resampler state (audio thread only)
    double deviceRate = 48000.0;
    double inputLatency = 0.0;
    juce::IIRFilter lowPass1, lowPass2;
    std::vector<float> mono, resampleBuffer, resampled;
    double resamplePos = 1.0;

    // stream-to-host-time anchor (seqlock: odd sequence = being written)
    std::atomic<uint32_t> anchorSeq { 0 };
    std::atomic<int64_t> anchorSamples { 0 };
    std::atomic<double> anchorHost { 0.0 };
    int64_t streamSamples = 0;
    std::atomic<int> generation { 0 };

    std::atomic<float> gain { 1.0f };
    std::atomic<float> peak { 0.0f };
    std::atomic<float> levelDb { -100.0f };

    // metronome
    std::atomic<bool> metronomeOn { false };
    std::atomic<float> metronomeLevel { 0.5f };
    std::atomic<int> clickRequest { 0 };
    int clickPos = -1;
    double clickFreq = 1000.0;
};
