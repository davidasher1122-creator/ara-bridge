#pragma once

#include "ARAHostEngine.h"

#include <JuceHeader.h>
#include <atomic>
#include <functional>
#include <mutex>

namespace arabridge
{

class ARABridgeProcessor final : public juce::AudioProcessor,
                                 private juce::Timer
{
public:
    ARABridgeProcessor();
    ~ARABridgeProcessor() override;

    //==========================================================================
    // AudioProcessor overrides
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "ARA Bridge"; }

    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    //==========================================================================
    // Bridge UI Controls (Message Thread)
    const juce::Array<ARABundleCandidate>& getAvailableBundles();
    void rescanPlugins();

    bool loadARABundle (const juce::File& vst3Bundle, juce::String& errorOut);
    bool addAndLoadCustomARABundle (const juce::File& vst3Bundle, juce::String& errorOut);
    bool loadARAPlugin (const juce::PluginDescription& desc, juce::String& errorOut);
    bool setSharedDocumentMode (bool enabled, juce::String& errorOut);
    void unloadARAPlugin();
    bool loadAudioFile (const juce::File& file, juce::String& errorOut);
    bool alignClipToPlayhead();
    void clearAudio();

    // Capture controls (Real-time playback OR Logic Bounce-in-Place offline capture!)
    void setCaptureArmed (bool shouldArm);
    bool isCaptureArmed() const noexcept { return captureArmed.load(); }
    bool isActivelyCapturing() const noexcept { return captureActive.load(); }
    double getCapturedSeconds() const noexcept;
    void commitCaptureNow();

    // Bypass ARA output to hear dry Logic track audio
    void setMonitorDry (bool shouldMonitorDry) noexcept { monitorDry.store (shouldMonitorDry); }
    bool isMonitoringDry() const noexcept { return monitorDry.load(); }

    // Optional smart silence trim (0.5s safety pad) on file load for faster RePitch/VocAlign analysis
    void setTrimSilenceOnLoad (bool shouldTrim) noexcept { trimSilenceOnLoad.store (shouldTrim); }
    bool isTrimSilenceOnLoad() const noexcept { return trimSilenceOnLoad.load(); }

    // Accessors for Editor
    ARAHostEngine& getEngine() noexcept { return engine; }
    const ARAHostEngine& getEngine() const noexcept { return engine; }
    double getLastHostBpm() const noexcept { return lastHostBpm.load(); }
    double getLastPlayheadSeconds() const noexcept { return lastPlayheadSeconds.load(); }
    int getCurrentProcessId() const noexcept;

    // Listener callbacks for Editor lifecycle safety (Melodyne requires closing IPlugView around ARA context swaps!)
    std::function<void()> onBeforeHostedMutation;
    std::function<void()> onAfterHostedMutation;
    std::function<void()> onStateChanged;

private:
    void timerCallback() override;
    void finalizeCaptureOnMessageThread();
    void restoreStateOnMessageThread (juce::MemoryBlock data);

    ARAHostEngine engine;

    juce::Array<ARABundleCandidate> availableBundles;
    bool pluginsScanned = false;

    // Host transport telemetry (written on audio thread, read on message thread)
    std::atomic<double> lastHostBpm { 120.0 };
    std::atomic<int> lastTimeSigNum { 4 };
    std::atomic<int> lastTimeSigDen { 4 };
    std::atomic<double> lastPlayheadSeconds { 0.0 };
    std::atomic<bool> monitorDry { false };
    std::atomic<bool> trimSilenceOnLoad { false };

    // Pre-allocated capture buffer (zero allocation on audio thread!)
    juce::SpinLock captureLock;
    juce::AudioBuffer<float> captureBuffer;
    double captureSampleRate = 44100.0;
    int captureNumChannels = 2;
    double captureStartSeconds = 0.0;
    int captureWritePos = 0;

    std::atomic<bool> captureArmed { false };
    std::atomic<bool> captureActive { false };
    std::atomic<bool> capturePendingCommit { false };
    std::atomic<bool> lastBlockWasNonRealtime { false };

    double currentSampleRate = 44100.0;
    int currentBlockSize = 512;

    std::shared_ptr<std::atomic<bool>> aliveFlag = std::make_shared<std::atomic<bool>> (true);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ARABridgeProcessor)
};

} // namespace arabridge
