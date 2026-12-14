#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <unistd.h>

namespace arabridge
{

namespace
{
    constexpr int kMaxCaptureSeconds = 300; // 5 minutes pre-allocated on arm
}

ARABridgeProcessor::ARABridgeProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    startTimerHz (60);
}

ARABridgeProcessor::~ARABridgeProcessor()
{
    aliveFlag->store (false);
    stopTimer();
    engine.unloadPlugin();
}

int ARABridgeProcessor::getCurrentProcessId() const noexcept
{
    return static_cast<int> (::getpid());
}

void ARABridgeProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
    currentBlockSize = samplesPerBlock > 0 ? samplesPerBlock : 512;

    engine.setNonRealtime (isNonRealtime());
    engine.prepareToPlay (currentSampleRate,
                          currentBlockSize,
                          getTotalNumInputChannels(),
                          getTotalNumOutputChannels());
}

void ARABridgeProcessor::releaseResources()
{
    // If Logic just finished an offline Bounce-in-Place while we were capturing, commit it!
    if (captureActive.load())
    {
        captureArmed.store (false);
        captureActive.store (false);
        capturePendingCommit.store (true);
    }

    engine.releaseResources();
}

bool ARABridgeProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto mainOut = layouts.getMainOutputChannelSet();
    const auto mainIn = layouts.getMainInputChannelSet();

    if (mainOut != juce::AudioChannelSet::mono() && mainOut != juce::AudioChannelSet::stereo())
        return false;

    if (mainIn != juce::AudioChannelSet::mono() && mainIn != juce::AudioChannelSet::stereo())
        return false;

    // Allow Mono->Mono, Stereo->Stereo, and Mono->Stereo
    if (mainIn == juce::AudioChannelSet::stereo() && mainOut == juce::AudioChannelSet::mono())
        return false;

    return true;
}

void ARABridgeProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;

    const auto totalNumInputChannels = getTotalNumInputChannels();
    const auto totalNumOutputChannels = getTotalNumOutputChannels();

    // Clear extra output channels (e.g. mono-to-stereo before copy)
    for (int i = totalNumInputChannels; i < totalNumOutputChannels; ++i)
        buffer.clear (i, 0, buffer.getNumSamples());

    // Read Logic Pro's real-time playhead / transport info
    juce::Optional<juce::AudioPlayHead::PositionInfo> posInfo;
    if (auto* ph = getPlayHead())
        posInfo = ph->getPosition();

    bool hostIsPlaying = false;
    double playheadSec = 0.0;

    if (posInfo.hasValue())
    {
        hostIsPlaying = posInfo->getIsPlaying();

        if (auto bpm = posInfo->getBpm(); bpm.hasValue() && *bpm > 1.0)
            lastHostBpm.store (*bpm);

        if (auto sig = posInfo->getTimeSignature(); sig.hasValue())
        {
            lastTimeSigNum.store (sig->numerator);
            lastTimeSigDen.store (sig->denominator);
        }

        if (auto sec = posInfo->getTimeInSeconds(); sec.hasValue())
        {
            playheadSec = *sec;
        }
        else if (auto samples = posInfo->getTimeInSamples(); samples.hasValue() && currentSampleRate > 0.0)
        {
            playheadSec = static_cast<double> (*samples) / currentSampleRate;
        }

        lastPlayheadSeconds.store (playheadSec);
    }

    const bool nonRealtime = isNonRealtime();
    if (nonRealtime != lastBlockWasNonRealtime.exchange (nonRealtime))
    {
        // Note: if offline render just ended while capturing, trigger commit
        if (! nonRealtime && captureActive.load())
        {
            captureArmed.store (false);
            captureActive.store (false);
            capturePendingCommit.store (true);
        }
    }

    //==========================================================================
    // Audio Capture Path (captures dry input during playback OR offline Bounce)
    //==========================================================================
    if (captureArmed.load())
    {
        if (hostIsPlaying || nonRealtime)
        {
            const juce::SpinLock::ScopedTryLockType lock (captureLock);
            if (lock.isLocked() && captureBuffer.getNumSamples() > 0)
            {
                if (! captureActive.exchange (true))
                {
                    captureStartSeconds = std::max (0.0, playheadSec);
                    captureWritePos = 0;
                    captureSampleRate = currentSampleRate;
                }

                const int numSamples = buffer.getNumSamples();
                const int remaining = captureBuffer.getNumSamples() - captureWritePos;
                const int toCopy = std::min (numSamples, remaining);

                if (toCopy > 0)
                {
                    const int copyCh = std::min (buffer.getNumChannels(), captureBuffer.getNumChannels());
                    for (int ch = 0; ch < copyCh; ++ch)
                        captureBuffer.copyFrom (ch, captureWritePos, buffer, ch, 0, toCopy);

                    captureWritePos += toCopy;
                }

                if (captureWritePos >= captureBuffer.getNumSamples())
                {
                    captureArmed.store (false);
                    captureActive.store (false);
                    capturePendingCommit.store (true);
                }
            }

            // Pass dry input through while capturing so user hears the vocal
            return;
        }
        else if (captureActive.load())
        {
            // Playback stopped after capturing -> commit into ARA!
            captureArmed.store (false);
            captureActive.store (false);
            capturePendingCommit.store (true);
            return;
        }
    }

    //==========================================================================
    // Dry Monitor / Bypass Path
    //==========================================================================
    if (monitorDry.load())
    {
        // Keep Mono->Stereo clean if needed
        if (totalNumInputChannels == 1 && totalNumOutputChannels == 2)
            buffer.copyFrom (1, 0, buffer, 0, 0, buffer.getNumSamples());
        return;
    }

    //==========================================================================
    // Hosted ARA2 Plugin Playback / Editor Rendering Path
    //==========================================================================
    const bool processedByARA = engine.processBlock (buffer, midiMessages, posInfo);

    if (! processedByARA)
    {
        // No ARA audio active yet -> pass dry track audio through cleanly
        if (totalNumInputChannels == 1 && totalNumOutputChannels == 2)
            buffer.copyFrom (1, 0, buffer, 0, 0, buffer.getNumSamples());
    }
}

void ARABridgeProcessor::timerCallback()
{
    // Execute pending MMC loop wraps & heartbeat checks cleanly on the message thread
    engine.pumpPendingTransportCommands();

    // Sync Logic Pro BPM / Time Signature into ARA MusicalContext (on message thread!)
    engine.updateMusicalContextIfNeeded (lastHostBpm.load(),
                                         lastTimeSigNum.load(),
                                         lastTimeSigDen.load());

    if (capturePendingCommit.exchange (false))
        finalizeCaptureOnMessageThread();
}

const juce::Array<ARABundleCandidate>& ARABridgeProcessor::getAvailableBundles()
{
    if (! pluginsScanned)
    {
        availableBundles = ARAHostEngine::discoverKnownARABundles();
        pluginsScanned = true;
    }
    return availableBundles;
}

void ARABridgeProcessor::rescanPlugins()
{
    availableBundles = ARAHostEngine::discoverKnownARABundles();
    pluginsScanned = true;
    if (onStateChanged)
        onStateChanged();
}

bool ARABridgeProcessor::loadARABundle (const juce::File& vst3Bundle, juce::String& errorOut)
{
    if (onBeforeHostedMutation)
        onBeforeHostedMutation();

    const bool ok = engine.loadPluginFromBundle (vst3Bundle,
                                                 currentSampleRate,
                                                 currentBlockSize,
                                                 std::max (1, getTotalNumInputChannels()),
                                                 std::max (1, getTotalNumOutputChannels()),
                                                 errorOut);

    if (onAfterHostedMutation)
        onAfterHostedMutation();
    if (onStateChanged)
        onStateChanged();
    return ok;
}

bool ARABridgeProcessor::loadARAPlugin (const juce::PluginDescription& desc, juce::String& errorOut)
{
    if (onBeforeHostedMutation)
        onBeforeHostedMutation();

    const bool ok = engine.loadPlugin (desc,
                                       currentSampleRate,
                                       currentBlockSize,
                                       std::max (1, getTotalNumInputChannels()),
                                       std::max (1, getTotalNumOutputChannels()),
                                       errorOut);

    if (onAfterHostedMutation)
        onAfterHostedMutation();
    if (onStateChanged)
        onStateChanged();
    return ok;
}

bool ARABridgeProcessor::setSharedDocumentMode (bool enabled, juce::String& errorOut)
{
    if (engine.isSharedDocumentMode() == enabled)
        return true;

    engine.setSharedDocumentMode (enabled);

    if (! engine.hasLoadedPlugin())
    {
        if (onStateChanged)
            onStateChanged();
        return true;
    }

    const auto desc = engine.getLoadedPluginDescription();
    if (onBeforeHostedMutation)
        onBeforeHostedMutation();

    const bool ok = engine.loadPlugin (desc,
                                       currentSampleRate,
                                       currentBlockSize,
                                       std::max (1, getTotalNumInputChannels()),
                                       std::max (1, getTotalNumOutputChannels()),
                                       errorOut);

    if (onAfterHostedMutation)
        onAfterHostedMutation();
    if (onStateChanged)
        onStateChanged();
    return ok;
}

void ARABridgeProcessor::unloadARAPlugin()
{
    if (onBeforeHostedMutation)
        onBeforeHostedMutation();

    engine.unloadPlugin();

    if (onAfterHostedMutation)
        onAfterHostedMutation();
    if (onStateChanged)
        onStateChanged();
}

bool ARABridgeProcessor::addAndLoadCustomARABundle (const juce::File& vst3Bundle, juce::String& errorOut)
{
    ARAHostEngine::addCustomARABundle (vst3Bundle);
    rescanPlugins();
    return loadARABundle (vst3Bundle, errorOut);
}

bool ARABridgeProcessor::loadAudioFile (const juce::File& file, juce::String& errorOut)
{
    auto clip = ARAHostEngine::loadAudioFile (file, 0.0, errorOut, trimSilenceOnLoad.load());
    if (clip == nullptr)
        return false;

    if (onBeforeHostedMutation)
        onBeforeHostedMutation();

    const bool ok = engine.setAudioClip (std::move (clip));

    if (onAfterHostedMutation)
        onAfterHostedMutation();
    if (onStateChanged)
        onStateChanged();
    return ok;
}

bool ARABridgeProcessor::alignClipToPlayhead()
{
    const bool ok = engine.setAudioClipStartTime (lastPlayheadSeconds.load());
    if (onStateChanged)
        onStateChanged();
    return ok;
}

void ARABridgeProcessor::clearAudio()
{
    if (onBeforeHostedMutation)
        onBeforeHostedMutation();

    engine.clearAudioClip();

    if (onAfterHostedMutation)
        onAfterHostedMutation();
    if (onStateChanged)
        onStateChanged();
}

void ARABridgeProcessor::setCaptureArmed (bool shouldArm)
{
    if (shouldArm)
    {
        const int numCh = std::max (1, getTotalNumInputChannels());
        const double sr = currentSampleRate > 0.0 ? currentSampleRate : 44100.0;
        const int preallocSamples = static_cast<int> (sr * kMaxCaptureSeconds);

        {
            const juce::SpinLock::ScopedLockType lock (captureLock);
            captureBuffer.setSize (numCh, preallocSamples, false, true, false);
            captureNumChannels = numCh;
            captureSampleRate = sr;
            captureStartSeconds = 0.0;
            captureWritePos = 0;
        }

        captureActive.store (false);
        capturePendingCommit.store (false);
        captureArmed.store (true);
    }
    else
    {
        const bool hadAudio = captureActive.load();
        captureArmed.store (false);
        captureActive.store (false);

        if (hadAudio)
            finalizeCaptureOnMessageThread();
    }

    if (onStateChanged)
        onStateChanged();
}

double ARABridgeProcessor::getCapturedSeconds() const noexcept
{
    const juce::SpinLock::ScopedTryLockType lock (const_cast<juce::SpinLock&> (captureLock));
    if (! lock.isLocked() || captureSampleRate <= 0.0)
        return 0.0;

    return static_cast<double> (captureWritePos) / captureSampleRate;
}

void ARABridgeProcessor::commitCaptureNow()
{
    captureArmed.store (false);
    captureActive.store (false);
    finalizeCaptureOnMessageThread();
}

void ARABridgeProcessor::finalizeCaptureOnMessageThread()
{
    std::shared_ptr<AudioClipData> clip;

    {
        const juce::SpinLock::ScopedLockType lock (captureLock);
        if (captureWritePos > 0 && captureBuffer.getNumChannels() > 0)
        {
            clip = std::make_shared<AudioClipData>();
            clip->buffer.setSize (captureBuffer.getNumChannels(), captureWritePos);

            for (int ch = 0; ch < captureBuffer.getNumChannels(); ++ch)
                clip->buffer.copyFrom (ch, 0, captureBuffer, ch, 0, captureWritePos);

            clip->sampleRate = captureSampleRate > 0.0 ? captureSampleRate : 44100.0;
            clip->startInPlaybackTime = captureStartSeconds;
            clip->name = "Captured Vocal";
            clip->audioSourcePersistentID = "cap_src_" + juce::Uuid().toString();
            clip->audioModificationPersistentID = "cap_mod_" + juce::Uuid().toString();
        }

        // Free pre-allocated capture memory once committed
        captureBuffer.setSize (0, 0);
        captureWritePos = 0;
    }

    if (clip != nullptr && clip->isValid())
    {
        if (onBeforeHostedMutation)
            onBeforeHostedMutation();

        engine.setAudioClip (std::move (clip));

        if (onAfterHostedMutation)
            onAfterHostedMutation();
    }

    if (onStateChanged)
        onStateChanged();
}

void ARABridgeProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::XmlElement root ("ARABridgeState");
    root.setAttribute ("version", 1);
    root.setAttribute ("monitorDry", monitorDry.load());
    root.setAttribute ("trimSilence", trimSilenceOnLoad.load());
    engine.saveStateToXml (root);
    copyXmlToBinary (root, destData);
}

void ARABridgeProcessor::restoreStateOnMessageThread (juce::MemoryBlock data)
{
    if (auto xml = getXmlFromBinary (data.getData(), static_cast<int> (data.getSize())))
    {
        if (xml->hasTagName ("ARABridgeState"))
        {
            monitorDry.store (xml->getBoolAttribute ("monitorDry", false));
            trimSilenceOnLoad.store (xml->getBoolAttribute ("trimSilence", false));

            if (onBeforeHostedMutation)
                onBeforeHostedMutation();

            juce::String err;
            engine.restoreStateFromXml (*xml,
                                        currentSampleRate,
                                        currentBlockSize,
                                        std::max (1, getTotalNumInputChannels()),
                                        std::max (1, getTotalNumOutputChannels()),
                                        err);

            if (onAfterHostedMutation)
                onAfterHostedMutation();
            if (onStateChanged)
                onStateChanged();
        }
    }
}

void ARABridgeProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (data == nullptr || sizeInBytes <= 0)
        return;

    juce::MemoryBlock copy (data, static_cast<size_t> (sizeInBytes));

    if (juce::MessageManager::getInstance()->isThisTheMessageThread())
    {
        restoreStateOnMessageThread (std::move (copy));
    }
    else
    {
        auto alive = aliveFlag;
        juce::MessageManager::callAsync ([this, alive, block = std::move (copy)]() mutable
        {
            if (alive->load())
                restoreStateOnMessageThread (std::move (block));
        });
    }
}

juce::AudioProcessorEditor* ARABridgeProcessor::createEditor()
{
    return new ARABridgeEditor (*this);
}

} // namespace arabridge

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new arabridge::ARABridgeProcessor();
}
