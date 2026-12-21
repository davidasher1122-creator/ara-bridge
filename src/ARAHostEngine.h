#pragma once

#include <JuceHeader.h>
#include <ARA_API/ARAInterface.h>
#include <ARA_Library/Dispatch/ARAHostDispatch.h>

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

namespace arabridge
{

struct ARABundleCandidate
{
    juce::String displayName;
    juce::File bundleFile;
};

struct SharedTrackInfo
{
    int trackNumber = 1;
    juce::String clipName;
    bool hasAudio = false;
};

struct AudioClipData
{
    juce::AudioBuffer<float> buffer;
    double sampleRate = 44100.0;
    double startInPlaybackTime = 0.0; // seconds on DAW timeline
    juce::String name;
    juce::String sourceFilePath;      // empty if captured directly from Logic
    juce::String audioSourcePersistentID;
    juce::String audioModificationPersistentID;
    int64_t trimStartSample = 0;      // non-zero if leading silence was trimmed on load
    int64_t trimLengthSamples = 0;    // non-zero if trimmed; ensures exact bit-for-bit .logicx reload!

    bool isValid() const noexcept
    {
        return buffer.getNumChannels() > 0 && buffer.getNumSamples() > 0 && sampleRate > 0.0;
    }

    double getDurationSeconds() const noexcept
    {
        return isValid() ? static_cast<double> (buffer.getNumSamples()) / sampleRate : 0.0;
    }
};

//==============================================================================
/** Thread-safe AudioPlayHead that mirrors Logic Pro's real-time PositionInfo
    down to the hosted ARA2 VST3 plugin.
*/
class BridgePlayHead final : public juce::AudioPlayHead
{
public:
    void updatePosition (const juce::Optional<PositionInfo>& info) noexcept
    {
        const juce::SpinLock::ScopedLockType lock (posLock);
        if (info.hasValue())
        {
            currentPos = *info;
            hasPos = true;
        }
        else
        {
            hasPos = false;
        }
    }

    void setFallbackSampleRate (double sr) noexcept { fallbackSampleRate.store (sr); }

    juce::Optional<PositionInfo> getPosition() const override
    {
        const juce::SpinLock::ScopedLockType lock (posLock);
        if (hasPos)
            return currentPos;

        PositionInfo fallback;
        fallback.setIsPlaying (false);
        fallback.setTimeInSamples (0);
        fallback.setTimeInSeconds (0.0);
        fallback.setBpm (120.0);
        fallback.setTimeSignature (TimeSignature { 4, 4 });
        return fallback;
    }

private:
    mutable juce::SpinLock posLock;
    PositionInfo currentPos;
    bool hasPos = false;
    std::atomic<double> fallbackSampleRate { 44100.0 };
};

//==============================================================================
/** Self-contained ARA2 Host Engine that loads an ARA2-capable VST3 plugin
    in-process, manages its ARAHostDocumentController, feeds audio buffers,
    persists/restores ARA archives, and processes audio in sync with a host DAW.
*/
class ARAHostEngine
{
public:
    ARAHostEngine();
    ~ARAHostEngine();

    // Non-copyable / non-movable (callbacks hold raw pointers)
    ARAHostEngine (const ARAHostEngine&) = delete;
    ARAHostEngine& operator= (const ARAHostEngine&) = delete;

    //==========================================================================
    // Plugin Discovery
    // Zero-dlopen filesystem discovery (prevents ObjC class collisions between RePitch & VocAlign6Pro!)
    static juce::Array<ARABundleCandidate> discoverKnownARABundles();
    static void addCustomARABundle (const juce::File& vst3Bundle);
    static juce::Array<juce::PluginDescription> scanKnownARAPlugins();
    static juce::Array<juce::PluginDescription> scanVST3Bundle (const juce::File& vst3Bundle);

    //==========================================================================
    // Audio File Loading (supports WAV, AIFF, CAF, FLAC, M4A via macOS CoreAudio)
    static std::shared_ptr<AudioClipData> loadAudioFile (const juce::File& file,
                                                         double startInPlaybackTime = 0.0,
                                                         juce::String& errorOut = getDummyErrorString(),
                                                         bool trimSilence = false,
                                                         int64_t exactTrimStart = -1,
                                                         int64_t exactTrimLength = -1);

    //==========================================================================
    // Hosted Plugin Management (call from Message Thread)
    bool loadPluginFromBundle (const juce::File& vst3Bundle,
                               double sampleRate,
                               int blockSize,
                               int numInputChannels,
                               int numOutputChannels,
                               juce::String& errorMessage);

    bool loadPlugin (const juce::PluginDescription& description,
                     double sampleRate,
                     int blockSize,
                     int numInputChannels,
                     int numOutputChannels,
                     juce::String& errorMessage);

    void unloadPlugin();

    bool hasLoadedPlugin() const;
    bool isARABound() const;
    juce::PluginDescription getLoadedPluginDescription() const;
    juce::String getStatusText() const;
    float getAnalysisProgress() const;

    // Create the hosted VST3 plugin's native UI editor (must be destroyed before unloadPlugin!)
    std::unique_ptr<juce::AudioProcessorEditor> createHostedEditor();
    // Call AFTER hosted editor is added to a parent Component/NSView
    void notifyHostedEditorAttached();

    // Local ARA preview playback controls (also triggered by ARA PlaybackController Spacebar/ruler!)
    void setPreviewPlaying (bool shouldPlay);
    void setPreviewPositionSeconds (double timeSeconds);
    bool isPreviewPlaying() const noexcept { return previewPlaying.load(); }
    bool isHostPlaying() const noexcept { return hostCurrentlyPlaying.load(); }
    double getPreviewPositionSeconds() const noexcept;

    void setMmcSyncEnabled (bool enabled) noexcept { mmcSyncEnabled.store (enabled); }
    bool isMmcSyncEnabled() const noexcept { return mmcSyncEnabled.load(); }

    // Stage 3: Multi-track Shared ARA Document Mode (e.g. VocAlign 6 Pro Guide+Dub, Melodyne multi-track)
    // When enabled (default), all ARA Bridge instances hosting the same ARA plugin inside the same
    // AUHostingServiceXPC process share one ARAHostDocumentController with distinct RegionSequences!
    void setSharedDocumentMode (bool enabled) noexcept { sharedDocumentMode.store (enabled); }
    bool isSharedDocumentMode() const noexcept { return sharedDocumentMode.load(); }
    int getSharedMemberCount() const;
    int getTrackNumber() const noexcept { return trackNumber.load(); }
    juce::String getSharedDocumentKey() const;
    std::vector<SharedTrackInfo> getSharedTrackList() const;
    int getSelectedTrackNumber() const;
    void selectTrackInSharedDocument (int targetTrackNumber);
    bool hasPendingArchiveRestore() const;
    bool flushPendingArchiveRestore();
    juce::String getDebugRoleSummary() const;

    // Call periodically on the message thread (e.g. 60Hz) to execute loop wrap MMC locates
    void pumpPendingTransportCommands();

    //==========================================================================
    // Audio Source & Timeline Management (call from Message Thread)
    bool setAudioClip (std::shared_ptr<AudioClipData> clip,
                       const juce::MemoryBlock* araArchiveToRestore = nullptr,
                       const juce::String& archiveDocumentID = {});
    bool setAudioClipStartTime (double newStartSeconds);
    void clearAudioClip();
    std::shared_ptr<AudioClipData> getAudioClip() const;
    bool hasAudioClip() const;

    void updateMusicalContextIfNeeded (double bpm, int timeSigNum, int timeSigDen);

    //==========================================================================
    // Audio Processing (Audio Thread / Prepare / Release)
    void prepareToPlay (double sampleRate, int samplesPerBlock, int numInputChannels, int numOutputChannels);
    void releaseResources();
    void setNonRealtime (bool isNonRealtime);

    // Processes audio through the hosted ARA plugin.
    // Returns true if hosted ARA plugin processed the buffer (output replaced),
    // or false if no plugin/audio is active (caller should pass dry input through).
    bool processBlock (juce::AudioBuffer<float>& buffer,
                       juce::MidiBuffer& midiMessages,
                       const juce::Optional<juce::AudioPlayHead::PositionInfo>& hostPosition);

    //==========================================================================
    // State Serialization (Full ARA2 Archive + Audio + Inner VST3 State)
    void saveStateToXml (juce::XmlElement& parentXml);
    bool restoreStateFromXml (const juce::XmlElement& parentXml,
                              double sampleRate,
                              int blockSize,
                              int numInputChannels,
                              int numOutputChannels,
                              juce::String& errorMessage);

private:
    class BufferAudioSource;
    class MusicalContextObj;
    class RegionSequenceObj;
    class AudioModificationObj;
    class PlaybackRegionObj;
    class AudioAccessController;
    class ArchivingController;
    class ContentAccessController;
    class ModelUpdateController;
    class PlaybackController;
    struct SharedARADocument;
    struct ARATrackContext;

    class ScopedPluginDeactivator;
    class BackgroundKeepAliveThread;

    static juce::String& getDummyErrorString()
    {
        static thread_local juce::String s;
        return s;
    }

    void detachAndDestroyContextLocked();
    bool rebuildContextLocked (std::shared_ptr<AudioClipData> clip,
                               const juce::MemoryBlock* araArchiveToRestore,
                               const juce::String& archiveDocumentID);
    void configureInnerBusLayoutLocked (int numIn, int numOut);
    void notifyEditorViewSelectionLocked();
    juce::AudioPlayHead::PositionInfo makeStoppedPositionInfo (double bpmOverride = 0.0) const noexcept;
    void syncStoppedPlayHeadImmediate() noexcept;

    juce::VST3PluginFormat vst3Format;

    // Audio thread / config thread synchronization
    juce::SpinLock audioProcessLock;
    mutable std::mutex configMutex;

    BridgePlayHead playHead;

    // Hosted plugin + ARA objects (ORDER MATTERS FOR TEARDOWN!)
    // Destroyed in reverse declaration order:
    // 1. araContext (PlaybackRegion -> AudioModification -> AudioSource -> RegionSequence)
    // 2. playbackRenderer / editorRenderer
    // 3. innerPlugin (unbinds from sharedDoc->documentController)
    // 4. sharedDoc (ref-counted: MusicalContext -> documentController destroyed when last member leaves!)
    std::shared_ptr<SharedARADocument> sharedDoc;
    std::unique_ptr<juce::AudioPluginInstance> innerPlugin;
    juce::ARAHostModel::PlaybackRendererInterface playbackRenderer;
    juce::ARAHostModel::EditorRendererInterface editorRenderer;
    const ARA::ARAPlugInExtensionInstance* rawExtensionInstance = nullptr;
    std::unique_ptr<ARATrackContext> araContext;

    juce::PluginDescription loadedDescription;
    juce::String documentArchiveID;
    juce::String statusText { "No ARA plugin loaded" };
    std::shared_ptr<AudioClipData> currentClip;

    // Preserved archive safety net: RePitch defers hydrating its restored AudioModification until
    // its VST3 editor view attaches ("Ara mode has been set"). If Logic saves BEFORE the user opens
    // the RePitch window, keep the restored archive intact so Cmd+S can never overwrite it with a 21 KB stub.
    juce::MemoryBlock preservedRestoredArchive;
    juce::String preservedRestoredDocID;
    std::atomic<bool> editorOpenedSinceRestore { true };

    // Multi-track shared document identity
    std::atomic<bool> sharedDocumentMode { true };
    std::atomic<int> trackNumber { 1 };
    juce::String soloInstanceId { juce::Uuid().toString() };

    struct PrepareParams
    {
        double sampleRate = 44100.0;
        int blockSize = 512;
        int numInputs = 2;
        int numOutputs = 2;
        bool prepared = false;
    } prepareParams;

    std::atomic<bool> araBound { false };
    std::atomic<bool> hasActiveAudio { false };
    std::atomic<float> analysisProgress { 1.0f };
    double currentBpm = 120.0;
    int currentTimeSigNum = 4;
    int currentTimeSigDen = 4;

    // Pre-allocated scratch buffers (zero audio-thread allocations!)
    juce::AudioBuffer<float> channelAdaptBuffer;
    juce::AudioBuffer<float> idlePumpBuffer;
    juce::MidiBuffer idlePumpMidi;
    std::unique_ptr<BackgroundKeepAliveThread> keepAliveThread;

    // Local ARA preview & Logic MMC loop transport state
    std::atomic<bool> previewPlaying { false };
    std::atomic<bool> usePreviewCursorWhenStopped { false };
    std::atomic<bool> hostCurrentlyPlaying { false };
    std::atomic<double> lastHostSeconds { 0.0 };
    std::atomic<int64_t> lastRealAudioBlockMs { 0 };
    std::atomic<int64_t> previewTimeInSamples { 0 };
    std::atomic<int64_t> lastHostTimeInSamples { -1 };
    std::atomic<bool> previewCycleEnabled { false };
    std::atomic<double> previewCycleStartSec { 0.0 };
    std::atomic<double> previewCycleDurationSec { 0.0 };
    std::atomic<double> pendingLoopLocateSec { -1.0 };
    std::atomic<bool> idleContextDirty { false };

    // MMC debouncing, guardrails & cached helper availability
    std::atomic<bool> mmcSyncEnabled { true };
    std::atomic<bool> helperAliveCached { false };
    std::atomic<bool> allowIdleMessageThreadPump { false };
    std::atomic<bool> preserveLiveInputForARA { false };
    std::atomic<int64_t> lastPlayStartMs { 0 };
    std::atomic<int64_t> lastStopMs { 0 };
    juce::int64 lastHeartbeatCheckMs = 0;
    juce::int64 lastLocateSentMs = 0;
    double lastLocateSentSec = -1.0;
    juce::int64 lastLoopJumpMs = 0;

    // Lock-free audio-thread perf diagnostics (flushed 1x/sec on message thread)
    std::atomic<int64_t> diagMaxBlockUs { 0 };
    std::atomic<int> diagOver2MsCount { 0 };
    std::atomic<int> diagTryLockMissCount { 0 };
    std::atomic<int> diagBlockCount { 0 };
    std::atomic<int> diagLastBlockSize { 0 };
};

} // namespace arabridge
