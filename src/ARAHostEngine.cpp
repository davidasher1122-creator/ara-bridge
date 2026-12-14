#include "ARAHostEngine.h"
#include "TransportBridge.h"

#include <algorithm>
#include <cstring>
#include <set>

namespace arabridge
{

namespace
{
    juce::String makeUniquePersistentID (const juce::String& prefix)
    {
        return prefix + "_" + juce::Uuid().toString();
    }
}

//==============================================================================
// ARA Host Model Wrappers
//==============================================================================

class ARAHostEngine::BufferAudioSource
{
    auto buildProperties() const
    {
        auto props = juce::ARAHostModel::AudioSource::getEmptyProperties();
        props.name = nameUtf8.c_str();
        props.persistentID = persistentIdUtf8.c_str();
        props.sampleCount = static_cast<ARA::ARASampleCount> (clip->buffer.getNumSamples());
        props.sampleRate = clip->sampleRate;
        props.channelCount = static_cast<ARA::ARAChannelCount> (clip->buffer.getNumChannels());
        props.merits64BitSamples = ARA::kARAFalse;
        return props;
    }

public:
    using Converter = juce::ARAHostModel::ConversionFunctions<BufferAudioSource*, ARA::ARAAudioSourceHostRef>;

    BufferAudioSource (ARA::Host::DocumentController& dc, std::shared_ptr<AudioClipData> clipIn, bool enableAccessImmediately = true)
        : clip (std::move (clipIn)),
          nameUtf8 (clip->name.isNotEmpty() ? clip->name.toStdString() : "AudioSource"),
          persistentIdUtf8 (clip->audioSourcePersistentID.isNotEmpty()
                                ? clip->audioSourcePersistentID.toStdString()
                                : makeUniquePersistentID ("src").toStdString()),
          audioSource (Converter::toHostRef (this), dc, buildProperties())
    {
        if (enableAccessImmediately)
            audioSource.enableAudioSourceSamplesAccess (true);
    }

    ~BufferAudioSource()
    {
        audioSource.enableAudioSourceSamplesAccess (false);
    }

    void enableSamplesAccess (bool enable)
    {
        audioSource.enableAudioSourceSamplesAccess (enable);
    }

    bool readAudioSamples (float* const* buffers, int64_t startSample, int64_t numSamples) const noexcept
    {
        if (clip == nullptr || ! clip->isValid() || numSamples < 0)
            return false;
        if (numSamples == 0)
            return true;

        const int numChannels = clip->buffer.getNumChannels();
        const int64_t totalSamples = clip->buffer.getNumSamples();

        for (int ch = 0; ch < numChannels; ++ch)
        {
            float* dst = buffers[ch];
            if (dst == nullptr)
                continue;

            const float* src = clip->buffer.getReadPointer (ch);

            // Fast path: completely inside bounds
            if (startSample >= 0 && (startSample + numSamples) <= totalSamples)
            {
                std::memcpy (dst, src + startSample, static_cast<size_t> (numSamples) * sizeof (float));
                continue;
            }

            // Boundary-safe path: zero out-of-range samples
            std::memset (dst, 0, static_cast<size_t> (numSamples) * sizeof (float));

            const int64_t validStart = std::max<int64_t> (0, startSample);
            const int64_t validEnd = std::min<int64_t> (totalSamples, startSample + numSamples);

            if (validEnd > validStart)
            {
                const int64_t dstOffset = validStart - startSample;
                const int64_t copyCount = validEnd - validStart;
                std::memcpy (dst + dstOffset, src + validStart, static_cast<size_t> (copyCount) * sizeof (float));
            }
        }

        return true;
    }

    bool readAudioSamples (double* const* buffers, int64_t startSample, int64_t numSamples) const noexcept
    {
        if (clip == nullptr || ! clip->isValid() || numSamples < 0)
            return false;
        if (numSamples == 0)
            return true;

        const int numChannels = clip->buffer.getNumChannels();
        const int64_t totalSamples = clip->buffer.getNumSamples();

        for (int ch = 0; ch < numChannels; ++ch)
        {
            double* dst = buffers[ch];
            if (dst == nullptr)
                continue;

            const float* src = clip->buffer.getReadPointer (ch);

            for (int64_t i = 0; i < numSamples; ++i)
            {
                const int64_t pos = startSample + i;
                dst[i] = (pos >= 0 && pos < totalSamples) ? static_cast<double> (src[pos]) : 0.0;
            }
        }

        return true;
    }

    const AudioClipData& getClip() const noexcept { return *clip; }
    auto getPluginRef() const noexcept { return audioSource.getPluginRef(); }
    auto& getSource() noexcept { return audioSource; }

private:
    std::shared_ptr<AudioClipData> clip;
    std::string nameUtf8;
    std::string persistentIdUtf8;
    juce::ARAHostModel::AudioSource audioSource;
};

//==============================================================================
class ARAHostEngine::MusicalContextObj
{
    auto buildProperties() const
    {
        auto props = juce::ARAHostModel::MusicalContext::getEmptyProperties();
        props.name = "MusicalContext";
        props.orderIndex = 0;
        props.color = nullptr;
        return props;
    }

public:
    using Converter = juce::ARAHostModel::ConversionFunctions<MusicalContextObj*, ARA::ARAMusicalContextHostRef>;

    explicit MusicalContextObj (ARA::Host::DocumentController& dc)
        : context (Converter::toHostRef (this), dc, buildProperties())
    {
    }

    auto getPluginRef() const noexcept { return context.getPluginRef(); }

private:
    juce::ARAHostModel::MusicalContext context;
};

//==============================================================================
class ARAHostEngine::RegionSequenceObj
{
    auto buildProperties() const
    {
        auto props = juce::ARAHostModel::RegionSequence::getEmptyProperties();
        props.name = nameUtf8.c_str();
        props.orderIndex = orderIndex;
        props.musicalContextRef = musicalContext.getPluginRef();
        props.color = &color;
        return props;
    }

public:
    using Converter = juce::ARAHostModel::ConversionFunctions<RegionSequenceObj*, ARA::ARARegionSequenceHostRef>;

    RegionSequenceObj (ARA::Host::DocumentController& dc,
                       MusicalContextObj& ctx,
                       juce::String nameIn,
                       ARA::ARAInt32 orderIdx,
                       ARA::ARAColor trackColor)
        : musicalContext (ctx),
          nameUtf8 (nameIn.isNotEmpty() ? nameIn.toStdString() : "Track 1"),
          orderIndex (orderIdx),
          color (trackColor),
          sequence (Converter::toHostRef (this), dc, buildProperties())
    {
    }

    auto& getMusicalContext() const noexcept { return musicalContext; }
    auto getPluginRef() const noexcept { return sequence.getPluginRef(); }

private:
    MusicalContextObj& musicalContext;
    std::string nameUtf8;
    ARA::ARAInt32 orderIndex = 0;
    ARA::ARAColor color { 0.22f, 0.55f, 0.95f };
    juce::ARAHostModel::RegionSequence sequence;
};

//==============================================================================
class ARAHostEngine::AudioModificationObj
{
    auto buildProperties() const
    {
        auto props = juce::ARAHostModel::AudioModification::getEmptyProperties();
        props.name = nameUtf8.c_str();
        props.persistentID = persistentIdUtf8.c_str();
        return props;
    }

public:
    using Converter = juce::ARAHostModel::ConversionFunctions<AudioModificationObj*, ARA::ARAAudioModificationHostRef>;

    AudioModificationObj (ARA::Host::DocumentController& dc, BufferAudioSource& src)
        : nameUtf8 ((src.getClip().name + " Mod").toStdString()),
          persistentIdUtf8 (src.getClip().audioModificationPersistentID.isNotEmpty()
                                ? src.getClip().audioModificationPersistentID.toStdString()
                                : makeUniquePersistentID ("mod").toStdString()),
          modification (Converter::toHostRef (this), dc, src.getSource(), buildProperties())
    {
    }

    auto& getModification() noexcept { return modification; }

private:
    std::string nameUtf8;
    std::string persistentIdUtf8;
    juce::ARAHostModel::AudioModification modification;
};

//==============================================================================
class ARAHostEngine::PlaybackRegionObj
{
    auto buildProperties() const
    {
        auto props = juce::ARAHostModel::PlaybackRegion::getEmptyProperties();
        props.transformationFlags = ARA::kARAPlaybackTransformationNoChanges;
        props.startInModificationTime = 0.0;
        props.durationInModificationTime = source.getClip().getDurationSeconds();
        props.startInPlaybackTime = source.getClip().startInPlaybackTime;
        props.durationInPlaybackTime = props.durationInModificationTime;
        props.musicalContextRef = sequence.getMusicalContext().getPluginRef();
        props.regionSequenceRef = sequence.getPluginRef();
        props.name = nameUtf8.c_str();
        props.color = nullptr;
        return props;
    }

public:
    using Converter = juce::ARAHostModel::ConversionFunctions<PlaybackRegionObj*, ARA::ARAPlaybackRegionHostRef>;

    PlaybackRegionObj (ARA::Host::DocumentController& dc,
                       RegionSequenceObj& seq,
                       AudioModificationObj& mod,
                       BufferAudioSource& src)
        : sequence (seq),
          source (src),
          nameUtf8 (src.getClip().name.isNotEmpty() ? src.getClip().name.toStdString() : "Region"),
          region (Converter::toHostRef (this), dc, mod.getModification(), buildProperties())
    {
    }

    auto& getPlaybackRegion() noexcept { return region; }

    void updateStartInPlaybackTime (ARA::Host::DocumentController& dc, double newStartSec)
    {
        auto props = buildProperties();
        props.startInPlaybackTime = std::max (0.0, newStartSec);
        dc.updatePlaybackRegionProperties (region.getPluginRef(), &props);
    }

private:
    RegionSequenceObj& sequence;
    BufferAudioSource& source;
    std::string nameUtf8;
    juce::ARAHostModel::PlaybackRegion region;
};

//==============================================================================
// ARA Host Controller Interfaces
//==============================================================================

class ARAHostEngine::AudioAccessController final : public ARA::Host::AudioAccessControllerInterface
{
public:
    ARA::ARAAudioReaderHostRef createAudioReaderForSource (ARA::ARAAudioSourceHostRef audioSourceHostRef,
                                                           bool use64BitSamples) noexcept override
    {
        auto reader = std::make_unique<AudioReader> (audioSourceHostRef, use64BitSamples);
        auto* rawPtr = reader.get();
        auto hostRef = Converter::toHostRef (rawPtr);

        const std::lock_guard<std::mutex> lock (readersMutex);
        audioReaders.emplace (rawPtr, std::move (reader));
        return hostRef;
    }

    bool readAudioSamples (ARA::ARAAudioReaderHostRef readerRef,
                           ARA::ARASamplePosition samplePosition,
                           ARA::ARASampleCount samplesPerChannel,
                           void* const* buffers) noexcept override
    {
        auto* reader = Converter::fromHostRef (readerRef);
        if (reader == nullptr)
            return false;

        auto* audioSource = BufferAudioSource::Converter::fromHostRef (reader->sourceHostRef);
        if (audioSource == nullptr)
            return false;

        if (reader->use64Bit)
            return audioSource->readAudioSamples (reinterpret_cast<double* const*> (buffers),
                                                  samplePosition,
                                                  samplesPerChannel);

        return audioSource->readAudioSamples (reinterpret_cast<float* const*> (buffers),
                                              samplePosition,
                                              samplesPerChannel);
    }

    void destroyAudioReader (ARA::ARAAudioReaderHostRef readerRef) noexcept override
    {
        auto* reader = Converter::fromHostRef (readerRef);
        const std::lock_guard<std::mutex> lock (readersMutex);
        audioReaders.erase (reader);
    }

private:
    struct AudioReader
    {
        AudioReader (ARA::ARAAudioSourceHostRef src, bool is64)
            : sourceHostRef (src), use64Bit (is64)
        {
        }

        ARA::ARAAudioSourceHostRef sourceHostRef;
        bool use64Bit;
    };

    using Converter = juce::ARAHostModel::ConversionFunctions<AudioReader*, ARA::ARAAudioReaderHostRef>;

    std::mutex readersMutex;
    std::map<AudioReader*, std::unique_ptr<AudioReader>> audioReaders;
};

//==============================================================================
class ARAHostEngine::ArchivingController final : public ARA::Host::ArchivingControllerInterface
{
public:
    struct ReaderContext
    {
        const juce::MemoryBlock* data = nullptr;
        std::string documentArchiveID;
    };

    using ReaderConverter = juce::ARAHostModel::ConversionFunctions<ReaderContext*, ARA::ARAArchiveReaderHostRef>;
    using WriterConverter = juce::ARAHostModel::ConversionFunctions<juce::MemoryBlock*, ARA::ARAArchiveWriterHostRef>;

    ARA::ARASize getArchiveSize (ARA::ARAArchiveReaderHostRef archiveReaderHostRef) noexcept override
    {
        auto* ctx = ReaderConverter::fromHostRef (archiveReaderHostRef);
        return (ctx != nullptr && ctx->data != nullptr) ? static_cast<ARA::ARASize> (ctx->data->getSize()) : 0;
    }

    bool readBytesFromArchive (ARA::ARAArchiveReaderHostRef archiveReaderHostRef,
                               ARA::ARASize position,
                               ARA::ARASize length,
                               ARA::ARAByte* buffer) noexcept override
    {
        auto* ctx = ReaderConverter::fromHostRef (archiveReaderHostRef);
        if (ctx == nullptr || ctx->data == nullptr)
            return false;

        if (position + length <= ctx->data->getSize())
        {
            std::memcpy (buffer, juce::addBytesToPointer (ctx->data->getData(), position), length);
            return true;
        }

        return false;
    }

    bool writeBytesToArchive (ARA::ARAArchiveWriterHostRef archiveWriterHostRef,
                              ARA::ARASize position,
                              ARA::ARASize length,
                              const ARA::ARAByte* buffer) noexcept override
    {
        auto* block = WriterConverter::fromHostRef (archiveWriterHostRef);
        if (block == nullptr)
            return false;

        if (length == 0)
            return true;

        const size_t requiredSize = static_cast<size_t> (position) + static_cast<size_t> (length);
        if (requiredSize > block->getSize())
            block->setSize (requiredSize, true); // zero-fills any skipped gap per ARA2 spec

        block->copyFrom (buffer, static_cast<int> (position), static_cast<size_t> (length));
        return true;
    }

    void notifyDocumentArchivingProgress (float) noexcept override {}
    void notifyDocumentUnarchivingProgress (float) noexcept override {}

    ARA::ARAPersistentID getDocumentArchiveID (ARA::ARAArchiveReaderHostRef archiveReaderHostRef) noexcept override
    {
        auto* ctx = ReaderConverter::fromHostRef (archiveReaderHostRef);
        if (ctx != nullptr && ! ctx->documentArchiveID.empty())
            return ctx->documentArchiveID.c_str();

        return nullptr;
    }
};

//==============================================================================
class ARAHostEngine::ContentAccessController final : public ARA::Host::ContentAccessControllerInterface
{
public:
    using Converter = juce::ARAHostModel::ConversionFunctions<ARA::ARAContentType, ARA::ARAContentReaderHostRef>;

    void setTempoAndSignature (double newBpm, int newNum, int newDen) noexcept
    {
        bpm.store (newBpm > 1.0 ? newBpm : 120.0);
        timeSigNum.store (newNum > 0 ? newNum : 4);
        timeSigDen.store (newDen > 0 ? newDen : 4);
    }

    bool isMusicalContextContentAvailable (ARA::ARAMusicalContextHostRef, ARA::ARAContentType type) noexcept override
    {
        return type == ARA::kARAContentTypeTempoEntries || type == ARA::kARAContentTypeBarSignatures;
    }

    ARA::ARAContentGrade getMusicalContextContentGrade (ARA::ARAMusicalContextHostRef, ARA::ARAContentType) noexcept override
    {
        return ARA::kARAContentGradeAdjusted;
    }

    ARA::ARAContentReaderHostRef createMusicalContextContentReader (ARA::ARAMusicalContextHostRef,
                                                                    ARA::ARAContentType type,
                                                                    const ARA::ARAContentTimeRange*) noexcept override
    {
        return Converter::toHostRef (type);
    }

    bool isAudioSourceContentAvailable (ARA::ARAAudioSourceHostRef, ARA::ARAContentType) noexcept override
    {
        return false;
    }

    ARA::ARAContentGrade getAudioSourceContentGrade (ARA::ARAAudioSourceHostRef, ARA::ARAContentType) noexcept override
    {
        return ARA::kARAContentGradeInitial;
    }

    ARA::ARAContentReaderHostRef createAudioSourceContentReader (ARA::ARAAudioSourceHostRef,
                                                                 ARA::ARAContentType,
                                                                 const ARA::ARAContentTimeRange*) noexcept override
    {
        return nullptr;
    }

    ARA::ARAInt32 getContentReaderEventCount (ARA::ARAContentReaderHostRef contentReaderHostRef) noexcept override
    {
        const auto type = Converter::fromHostRef (contentReaderHostRef);
        if (type == ARA::kARAContentTypeTempoEntries || type == ARA::kARAContentTypeBarSignatures)
            return 2;

        return 0;
    }

    const void* getContentReaderDataForEvent (ARA::ARAContentReaderHostRef contentReaderHostRef,
                                              ARA::ARAInt32 eventIndex) noexcept override
    {
        static thread_local ARA::ARAContentTempoEntry tempoEntry {};
        static thread_local ARA::ARAContentBarSignature barSignature {};

        const auto type = Converter::fromHostRef (contentReaderHostRef);
        const double curBpm = bpm.load();

        if (type == ARA::kARAContentTypeTempoEntries)
        {
            if (eventIndex == 0)
            {
                tempoEntry.timePosition = 0.0;
                tempoEntry.quarterPosition = 0.0;
            }
            else
            {
                // 4 quarter notes at curBpm
                tempoEntry.timePosition = (60.0 / curBpm) * 4.0;
                tempoEntry.quarterPosition = 4.0;
            }
            return &tempoEntry;
        }

        if (type == ARA::kARAContentTypeBarSignatures)
        {
            barSignature.numerator = timeSigNum.load();
            barSignature.denominator = timeSigDen.load();
            barSignature.position = (eventIndex == 0) ? 0.0 : 4.0 * (static_cast<double> (barSignature.numerator) / static_cast<double> (barSignature.denominator));
            return &barSignature;
        }

        return nullptr;
    }

    void destroyContentReader (ARA::ARAContentReaderHostRef) noexcept override {}

private:
    std::atomic<double> bpm { 120.0 };
    std::atomic<int> timeSigNum { 4 };
    std::atomic<int> timeSigDen { 4 };
};

//==============================================================================
class ARAHostEngine::ModelUpdateController final : public ARA::Host::ModelUpdateControllerInterface
{
public:
    explicit ModelUpdateController (std::atomic<float>& progressRef)
        : progress (progressRef)
    {
    }

    void notifyAudioSourceAnalysisProgress (ARA::ARAAudioSourceHostRef,
                                            ARA::ARAAnalysisProgressState state,
                                            float value) noexcept override
    {
        if (state == ARA::kARAAnalysisProgressCompleted)
            progress.store (1.0f);
        else
            progress.store (juce::jlimit (0.0f, 1.0f, value));
    }

    void notifyAudioSourceContentChanged (ARA::ARAAudioSourceHostRef,
                                          const ARA::ARAContentTimeRange*,
                                          ARA::ContentUpdateScopes) noexcept override {}

    void notifyAudioModificationContentChanged (ARA::ARAAudioModificationHostRef,
                                                const ARA::ARAContentTimeRange*,
                                                ARA::ContentUpdateScopes) noexcept override {}

    void notifyPlaybackRegionContentChanged (ARA::ARAPlaybackRegionHostRef,
                                             const ARA::ARAContentTimeRange*,
                                             ARA::ContentUpdateScopes) noexcept override {}

private:
    std::atomic<float>& progress;
};

//==============================================================================
// Stage 3: Shared Multi-Track ARA Document (one DocumentController shared across
// multiple ARA Bridge tracks inside the same AUHostingServiceXPC process!)
//==============================================================================
struct ARAHostEngine::SharedARADocument
{
    explicit SharedARADocument (juce::String keyIn)
        : registryKey (std::move (keyIn))
    {
    }

    ~SharedARADocument()
    {
        const std::lock_guard<std::mutex> lock (docMutex);
        if (documentController != nullptr && musicalContext != nullptr)
        {
            const juce::ARAEditGuard editGuard (documentController->getDocumentController());
            musicalContext.reset();
        }
        musicalContext.reset();
        documentController.reset();
    }

    int registerMember (ARAHostEngine* eng, int preferredTrackNum)
    {
        const std::lock_guard<std::mutex> lock (membersMutex);
        if (std::find (members.begin(), members.end(), eng) == members.end())
            members.push_back (eng);

        int assigned = preferredTrackNum;
        if (assigned <= 0 || usedTrackSlots.count (assigned) > 0)
        {
            assigned = 1;
            while (usedTrackSlots.count (assigned) > 0)
                ++assigned;
        }
        usedTrackSlots.insert (assigned);
        return assigned;
    }

    void unregisterMember (ARAHostEngine* eng, int assignedSlot)
    {
        const std::lock_guard<std::mutex> lock (membersMutex);
        members.erase (std::remove (members.begin(), members.end(), eng), members.end());
        usedTrackSlots.erase (assignedSlot);
    }

    int getMemberCount() const
    {
        const std::lock_guard<std::mutex> lock (membersMutex);
        return static_cast<int> (members.size());
    }

    template <typename Fn>
    void forEachMember (Fn&& fn) const
    {
        const std::lock_guard<std::mutex> lock (membersMutex);
        for (auto* m : members)
            if (m != nullptr)
                fn (*m);
    }

    bool tryClaimLoopJump (juce::int64 nowMs) noexcept
    {
        auto prev = lastSharedLoopJumpMs.load();
        if (nowMs - prev <= 500)
            return false;
        return lastSharedLoopJumpMs.compare_exchange_strong (prev, nowMs);
    }

    static ARA::ARAColor colorForTrack (int trackNum) noexcept
    {
        static constexpr ARA::ARAColor kPalette[] = {
            { 0.22f, 0.55f, 0.95f }, // Track 1 (Guide): Blue
            { 0.20f, 0.78f, 0.45f }, // Track 2 (Dub 1): Green
            { 0.95f, 0.65f, 0.15f }, // Track 3 (Dub 2): Amber
            { 0.68f, 0.38f, 0.95f }, // Track 4: Purple
            { 0.15f, 0.78f, 0.85f }, // Track 5: Cyan
            { 0.95f, 0.35f, 0.42f }  // Track 6: Coral
        };
        const int idx = std::max (0, trackNum - 1) % 6;
        return kPalette[idx];
    }

    juce::String registryKey;
    juce::String documentArchiveID;

    // Serializes all ARA::Host::DocumentController edits & archiving across tracks
    mutable std::mutex docMutex;

    // Order matters: musicalContext destroyed before documentController in ~SharedARADocument()
    std::unique_ptr<juce::ARAHostDocumentController> documentController;
    std::unique_ptr<MusicalContextObj> musicalContext;

    // Non-owning pointers to controllers owned by documentController
    ContentAccessController* contentAccessController = nullptr;
    ModelUpdateController* modelUpdateController = nullptr;

    std::atomic<float> analysisProgress { 1.0f };
    double currentBpm = 120.0;
    int currentTimeSigNum = 4;
    int currentTimeSigDen = 4;

    // Shared MMC anti-feedback debounce state across all tracks in this document
    std::atomic<int64_t> lastSharedPlayStartMs { 0 };
    std::atomic<int64_t> lastSharedStopMs { 0 };
    std::atomic<int64_t> lastSharedLoopJumpMs { 0 };
    juce::int64 lastLocateSentMs = 0;
    double lastLocateSentSec = -1.0;

    struct TrackRefs
    {
        int trackNumber = 1;
        juce::String clipName;
        std::string sourcePersistentIdUtf8;
        std::string modPersistentIdUtf8;
        ARA::ARAAudioSourceRef sourceRef = nullptr;
        ARA::ARAAudioModificationRef modRef = nullptr;
        ARA::ARAPlaybackRegionRef playbackRegionRef = nullptr;
        ARA::ARARegionSequenceRef regionSequenceRef = nullptr;
        double startSec = 0.0;
        double durationSec = 0.0;
    };

    // Guarded by docMutex — broadcasts ARA DAW selection (for VocAlign Capture Guide/Dub & Melodyne multi-track!)
    void broadcastSelectionLocked (int targetTrackNum)
    {
        if (activeTrackRefs.empty())
            return;

        const TrackRefs* chosen = nullptr;
        for (const auto& [engPtr, refs] : activeTrackRefs)
        {
            if (refs.trackNumber == targetTrackNum && refs.playbackRegionRef != nullptr)
            {
                chosen = &refs;
                break;
            }
        }
        if (chosen == nullptr)
        {
            for (const auto& [engPtr, refs] : activeTrackRefs)
            {
                if (refs.playbackRegionRef != nullptr)
                {
                    chosen = &refs;
                    break;
                }
            }
        }
        if (chosen == nullptr)
            return;

        selectedTrackNumber.store (chosen->trackNumber);

        const ARA::ARAPlaybackRegionRef regionRef = chosen->playbackRegionRef;
        const ARA::ARARegionSequenceRef seqRef = chosen->regionSequenceRef;
        const ARA::ARAContentTimeRange timeRange { chosen->startSec, chosen->durationSec };

        ARA::ARAViewSelection selection {};
        selection.structSize = ARA::kARAViewSelectionMinSize;
        selection.playbackRegionRefsCount = 1;
        selection.playbackRegionRefs = &regionRef;
        selection.regionSequenceRefsCount = 1;
        selection.regionSequenceRefs = &seqRef;
        selection.timeRange = &timeRange;

        for (const auto& [engPtr, ext] : memberExtensions)
        {
            if (ext == nullptr || ext->editorViewRef == nullptr || ext->editorViewInterface == nullptr)
                continue;

            auto* viewIface = ext->editorViewInterface;
            auto viewRef = ext->editorViewRef;

            if (viewIface->structSize >= ARA_IMPLEMENTED_STRUCT_SIZE (ARAEditorViewInterface, notifyHideRegionSequences)
                && viewIface->notifyHideRegionSequences != nullptr)
            {
                viewIface->notifyHideRegionSequences (viewRef, 0, nullptr);
            }

            if (viewIface->structSize >= ARA_IMPLEMENTED_STRUCT_SIZE (ARAEditorViewInterface, notifySelection)
                && viewIface->notifySelection != nullptr)
            {
                viewIface->notifySelection (viewRef, &selection);
            }
        }
    }

    // Guarded by docMutex
    std::map<ARAHostEngine*, TrackRefs> activeTrackRefs;
    std::map<ARAHostEngine*, const ARA::ARAPlugInExtensionInstance*> memberExtensions;
    std::atomic<int> selectedTrackNumber { 0 };

    // Coalesced multi-track ARA2 archive restore (waits ~150ms so T1, T2, ... TN all join before restoring documentData!)
    juce::MemoryBlock pendingRestoreArchive;
    juce::String pendingRestoreDocID;
    std::atomic<uint64_t> pendingRestoreToken { 0 };

    bool applyPendingArchiveRestoreLocked()
    {
        if (pendingRestoreArchive.getSize() == 0 || documentController == nullptr)
            return true;

        auto& dc = documentController->getDocumentController();
        if (! dc.supportsPartialPersistency())
        {
            pendingRestoreArchive.reset();
            return true;
        }

        ArchivingController::ReaderContext readerCtx;
        readerCtx.data = &pendingRestoreArchive;
        readerCtx.documentArchiveID = (pendingRestoreDocID.isNotEmpty() ? pendingRestoreDocID : documentArchiveID).toStdString();
        auto readerRef = ArchivingController::ReaderConverter::toHostRef (&readerCtx);

        std::vector<ARA::ARAPersistentID> srcIDs;
        std::vector<ARA::ARAPersistentID> modIDs;
        for (const auto& [engPtr, tr] : activeTrackRefs)
        {
            if (! tr.sourcePersistentIdUtf8.empty())
                srcIDs.push_back (tr.sourcePersistentIdUtf8.c_str());
            if (! tr.modPersistentIdUtf8.empty())
                modIDs.push_back (tr.modPersistentIdUtf8.c_str());
        }

        ARA::ARARestoreObjectsFilter restoreFilter {};
        restoreFilter.structSize = ARA::kARARestoreObjectsFilterMinSize;
        restoreFilter.documentData = ARA::kARATrue;
        restoreFilter.audioSourceIDsCount = srcIDs.size();
        restoreFilter.audioSourceArchiveIDs = srcIDs.empty() ? nullptr : srcIDs.data();
        restoreFilter.audioSourceCurrentIDs = nullptr;
        restoreFilter.audioModificationIDsCount = modIDs.size();
        restoreFilter.audioModificationArchiveIDs = modIDs.empty() ? nullptr : modIDs.data();
        restoreFilter.audioModificationCurrentIDs = nullptr;

        bool ok = false;
        {
            const juce::ARAEditGuard editGuard (dc);
            ok = dc.restoreObjectsFromArchive (readerRef, &restoreFilter);
            if (! ok)
                ok = dc.restoreObjectsFromArchive (readerRef, nullptr);
        }

        pendingRestoreArchive.reset();
        pendingRestoreDocID.clear();

        if (! activeTrackRefs.empty())
        {
            const int pref = selectedTrackNumber.load() > 0 ? selectedTrackNumber.load() : 1;
            broadcastSelectionLocked (pref);
        }
        return ok;
    }

    mutable std::mutex membersMutex;
    std::vector<ARAHostEngine*> members;
    std::set<int> usedTrackSlots;

    struct Registry
    {
        static Registry& instance()
        {
            static Registry reg;
            return reg;
        }

        std::mutex mutex;
        std::map<juce::String, std::weak_ptr<SharedARADocument>> docs;
    };
};

//==============================================================================
class ARAHostEngine::PlaybackController final : public ARA::Host::PlaybackControllerInterface
{
public:
    explicit PlaybackController (SharedARADocument& docIn) : sharedDoc (docIn) {}

    void requestStartPlayback() noexcept override
    {
        const auto now = juce::Time::currentTimeMillis();

        bool anyHostPlaying = false;
        bool mmcOn = false;
        bool helperAlive = false;
        bool cycleEnabled = false;
        double cycleStart = 0.0;
        double cycleDur = 0.0;
        double curPos = 0.0;

        sharedDoc.forEachMember ([&] (ARAHostEngine& m)
        {
            if (m.hostCurrentlyPlaying.load() && (now - m.lastRealAudioBlockMs.load()) <= 250)
                anyHostPlaying = true;
            if (m.mmcSyncEnabled.load())
                mmcOn = true;
            if (m.helperAliveCached.load())
                helperAlive = true;
            if (m.previewCycleEnabled.load() && m.previewCycleDurationSec.load() > 0.1)
            {
                cycleEnabled = true;
                cycleStart = m.previewCycleStartSec.load();
                cycleDur = m.previewCycleDurationSec.load();
            }
            curPos = m.getPreviewPositionSeconds();
        });

        if (mmcOn && helperAlive)
        {
            if (anyHostPlaying || (now - sharedDoc.lastSharedPlayStartMs.load()) < 250)
                return;

            sharedDoc.lastSharedPlayStartMs.store (now);

            if (cycleEnabled)
            {
                const double cEnd = cycleStart + cycleDur;
                if (curPos < cycleStart - 0.05 || curPos >= cEnd - 0.05)
                    sendDebouncedLocate (cycleStart, true);
            }
            udpSender.sendPlay();
        }
        else if (! anyHostPlaying)
        {
            sharedDoc.forEachMember ([] (ARAHostEngine& m) { m.previewPlaying.store (true); });
        }
    }

    void requestStopPlayback() noexcept override
    {
        sharedDoc.forEachMember ([] (ARAHostEngine& m) { m.previewPlaying.store (false); });

        bool anyHostPlaying = false;
        bool mmcOn = false;
        bool helperAlive = false;
        int64_t latestHostStartMs = sharedDoc.lastSharedPlayStartMs.load();

        const auto nowStop = juce::Time::currentTimeMillis();
        sharedDoc.forEachMember ([&] (ARAHostEngine& m)
        {
            if (m.hostCurrentlyPlaying.load() && (nowStop - m.lastRealAudioBlockMs.load()) <= 250)
                anyHostPlaying = true;
            if (m.mmcSyncEnabled.load())
                mmcOn = true;
            if (m.helperAliveCached.load())
                helperAlive = true;
            latestHostStartMs = std::max (latestHostStartMs, m.lastPlayStartMs.load());
        });

        if (mmcOn && helperAlive)
        {
            const auto now = juce::Time::currentTimeMillis();
            if (! anyHostPlaying)
                return;
            if ((now - latestHostStartMs) < 250 || (now - sharedDoc.lastSharedStopMs.load()) < 200)
                return;

            sharedDoc.lastSharedStopMs.store (now);
            udpSender.sendStop();
        }
    }

    void requestSetPlaybackPosition (ARA::ARATimePosition timePosition) noexcept override
    {
        const double sec = std::max (0.0, timePosition);

        bool anyHostPlaying = false;
        bool mmcOn = false;
        bool helperAlive = false;
        const auto nowSeek = juce::Time::currentTimeMillis();
        sharedDoc.forEachMember ([&] (ARAHostEngine& m)
        {
            if (m.hostCurrentlyPlaying.load() && (nowSeek - m.lastRealAudioBlockMs.load()) <= 250)
                anyHostPlaying = true;
            if (m.mmcSyncEnabled.load())
                mmcOn = true;
            if (m.helperAliveCached.load())
                helperAlive = true;
        });

        // Ignore stray seek requests while Logic is actively playing (RePitch guardrail)
        if (anyHostPlaying)
            return;

        sharedDoc.forEachMember ([sec] (ARAHostEngine& m)
        {
            m.setPreviewPositionSeconds (sec);
            m.syncStoppedPlayHeadImmediate();
        });

        if (mmcOn && helperAlive)
            sendDebouncedLocate (sec, false);
    }

    void requestSetCycleRange (ARA::ARATimePosition startTime, ARA::ARATimeDuration duration) noexcept override
    {
        const double s = std::max (0.0, startTime);
        const double d = std::max (0.0, duration);
        sharedDoc.forEachMember ([s, d] (ARAHostEngine& m)
        {
            m.previewCycleStartSec.store (s);
            m.previewCycleDurationSec.store (d);
            m.syncStoppedPlayHeadImmediate();
        });
    }

    void requestEnableCycle (bool enable) noexcept override
    {
        sharedDoc.forEachMember ([enable] (ARAHostEngine& m)
        {
            m.previewCycleEnabled.store (enable);
            m.syncStoppedPlayHeadImmediate();
        });
    }

private:
    void sendDebouncedLocate (double sec, bool force) noexcept
    {
        const auto now = juce::Time::currentTimeMillis();
        if (! force && std::abs (sec - sharedDoc.lastLocateSentSec) < 0.005 && (now - sharedDoc.lastLocateSentMs) < 120)
            return;

        sharedDoc.lastLocateSentSec = sec;
        sharedDoc.lastLocateSentMs = now;
        udpSender.sendLocate (sec);
    }

    SharedARADocument& sharedDoc;
    ipc::HelperUdpSender udpSender;
};

//==============================================================================
// Per-track ARA objects inside a SharedARADocument (each ARA Bridge track owns one)
struct ARAHostEngine::ARATrackContext
{
    ARATrackContext (ARA::Host::DocumentController& dc,
                     MusicalContextObj& sharedMusicalContext,
                     std::shared_ptr<AudioClipData> clipIn,
                     int trackNum,
                     bool enableAccessImmediately = true)
        : clip (std::move (clipIn)),
          regionSequence (dc,
                          sharedMusicalContext,
                          "T" + juce::String (trackNum) + ": " + (clip->name.isNotEmpty() ? clip->name : "Vocal"),
                          static_cast<ARA::ARAInt32> (std::max (0, trackNum - 1)),
                          SharedARADocument::colorForTrack (trackNum)),
          audioSource (dc, clip, enableAccessImmediately),
          audioModification (dc, audioSource),
          playbackRegion (dc, regionSequence, audioModification, audioSource)
    {
    }

    std::shared_ptr<AudioClipData> clip;

    // Order is critical: destroyed in reverse (playbackRegion -> audioModification -> audioSource -> regionSequence)
    RegionSequenceObj regionSequence;
    BufferAudioSource audioSource;
    AudioModificationObj audioModification;
    PlaybackRegionObj playbackRegion;
};

//==============================================================================
class ARAHostEngine::ScopedPluginDeactivator
{
public:
    explicit ScopedPluginDeactivator (ARAHostEngine& eng) : engine (eng)
    {
        if (engine.innerPlugin != nullptr && engine.prepareParams.prepared)
            engine.innerPlugin->releaseResources();
    }

    ~ScopedPluginDeactivator()
    {
        if (engine.innerPlugin != nullptr && engine.prepareParams.prepared)
        {
            engine.innerPlugin->setRateAndBufferSizeDetails (engine.prepareParams.sampleRate,
                                                             engine.prepareParams.blockSize);
            engine.innerPlugin->prepareToPlay (engine.prepareParams.sampleRate,
                                               engine.prepareParams.blockSize);
        }
    }

private:
    ARAHostEngine& engine;
};

//==============================================================================
// Background keep-alive pump for Synchro Arts (RePitch):
// When Logic puts an un-monitored ('I' OFF) track to sleep while stopped, RePitch defers
// its internal ~225ms CJoinRenderProcess::Join() sync until the next processBlock() — which
// trips Logic's System Overload if it fires on the first block of playback!
// Pumping one silent block every ~120ms on a background thread ONLY while Logic's track is
// asleep (>350ms) lets RePitch finish syncing off the UI & real-time threads with ~0% CPU.
class ARAHostEngine::BackgroundKeepAliveThread final : public juce::Thread
{
public:
    explicit BackgroundKeepAliveThread (ARAHostEngine& eng)
        : juce::Thread ("ARABridgeKeepAlive"), engine (eng)
    {
        startThread (juce::Thread::Priority::low);
    }

    ~BackgroundKeepAliveThread() override
    {
        signalThreadShouldExit();
        stopThread (1500);
    }

    void run() override
    {
        juce::AudioBuffer<float> silentBuf (2, 512);
        juce::MidiBuffer silentMidi;

        while (! threadShouldExit())
        {
            wait (120);
            if (threadShouldExit())
                break;

            if (! engine.araBound.load() || ! engine.hasActiveAudio.load())
                continue;
            if (! engine.editorOpenedSinceRestore.load())
                continue;
            if (engine.hostCurrentlyPlaying.load() || engine.previewPlaying.load())
                continue;

            const auto now = juce::Time::currentTimeMillis();
            if ((now - engine.lastRealAudioBlockMs.load()) <= 350)
                continue;

            const juce::SpinLock::ScopedTryLockType audioScope (engine.audioProcessLock);
            if (! audioScope.isLocked() || engine.innerPlugin == nullptr || ! engine.prepareParams.prepared)
                continue;

            const int innerCh = std::max (engine.innerPlugin->getTotalNumInputChannels(),
                                          engine.innerPlugin->getTotalNumOutputChannels());
            const int blockSz = juce::jlimit (64, 512, engine.prepareParams.blockSize);
            if (innerCh <= 0)
                continue;

            if (silentBuf.getNumChannels() < innerCh || silentBuf.getNumSamples() < blockSz)
                silentBuf.setSize (innerCh, blockSz, false, true, false);

            engine.playHead.updatePosition (engine.makeStoppedPositionInfo());
            juce::AudioBuffer<float> view (silentBuf.getArrayOfWritePointers(), innerCh, blockSz);
            view.clear();
            silentMidi.clear();
            engine.innerPlugin->processBlock (view, silentMidi);
        }
    }

private:
    ARAHostEngine& engine;
};

//==============================================================================
// ARAHostEngine Implementation
//==============================================================================

ARAHostEngine::ARAHostEngine() = default;

ARAHostEngine::~ARAHostEngine()
{
    unloadPlugin();
}

juce::Array<ARABundleCandidate> ARAHostEngine::discoverKnownARABundles()
{
    juce::Array<ARABundleCandidate> results;
    std::set<juce::String> seenPaths;

    const juce::StringArray searchDirs {
        "/Library/Audio/Plug-Ins/VST3",
        juce::File::getSpecialLocation (juce::File::userHomeDirectory)
            .getChildFile ("Library/Audio/Plug-Ins/VST3")
            .getFullPathName()
    };

    const juce::StringArray knownKeywords {
        "melodyne", "repitch", "vocalign", "synchro", "auto-tune", "autotune",
        "spectralayers", "synthesizer v", "dreamtonics", "ripx", "acoustica", "waves tune",
        "vocaloid", "voiceai", " ara", "_ara", "-ara"
    };

    auto tryAddBundle = [&] (const juce::File& bundle, bool requireKeyword)
    {
        if (! bundle.exists() || ! bundle.hasFileExtension (".vst3"))
            return;

        const auto canonPath = bundle.getFullPathName();
        if (seenPaths.count (canonPath) > 0)
            return;

        if (requireKeyword)
        {
            const auto lowerName = bundle.getFileName().toLowerCase();
            // Skip known non-ARA editions purely by filename (never dlopen them!)
            if (lowerName.contains ("access"))
                return;

            bool matches = false;
            for (const auto& kw : knownKeywords)
            {
                if (lowerName.contains (kw))
                {
                    matches = true;
                    break;
                }
            }
            if (! matches)
                return;
        }

        seenPaths.insert (canonPath);
        ARABundleCandidate c;
        c.bundleFile = bundle;
        c.displayName = bundle.getFileNameWithoutExtension();
        results.add (c);
    };

    for (const auto& dirPath : searchDirs)
    {
        juce::File dir (dirPath);
        if (! dir.isDirectory())
            continue;

        for (const auto& entry : juce::RangedDirectoryIterator (dir, false, "*", juce::File::findDirectories))
        {
            const auto child = entry.getFile();
            if (child.hasFileExtension (".vst3"))
            {
                tryAddBundle (child, true);
            }
            else
            {
                // Also scan 1 level of vendor subfolders (e.g. VST3/Steinberg/SpectraLayers.vst3)
                for (const auto& sub : juce::RangedDirectoryIterator (child, false, "*.vst3", juce::File::findDirectories))
                    tryAddBundle (sub.getFile(), true);
            }
        }
    }

    // Append any user-added custom ARA2 VST3 bundles (still zero-dlopen until clicked!)
    const auto customFile = ipc::getCustomPluginsFile();
    if (customFile.existsAsFile())
    {
        if (auto xml = juce::XmlDocument::parse (customFile))
        {
            if (xml->hasTagName ("ARABridgeCustomPlugins"))
            {
                for (auto* child : xml->getChildWithTagNameIterator ("Plugin"))
                {
                    const auto path = child->getStringAttribute ("path");
                    if (path.isNotEmpty())
                        tryAddBundle (juce::File (path), false);
                }
            }
        }
    }

    return results;
}

void ARAHostEngine::addCustomARABundle (const juce::File& vst3Bundle)
{
    if (! vst3Bundle.exists() || ! vst3Bundle.hasFileExtension (".vst3"))
        return;

    const auto targetPath = vst3Bundle.getFullPathName();
    const auto customFile = ipc::getCustomPluginsFile();

    std::unique_ptr<juce::XmlElement> xml;
    if (customFile.existsAsFile())
        xml = juce::XmlDocument::parse (customFile);

    if (xml == nullptr || ! xml->hasTagName ("ARABridgeCustomPlugins"))
        xml = std::make_unique<juce::XmlElement> ("ARABridgeCustomPlugins");

    for (auto* child : xml->getChildWithTagNameIterator ("Plugin"))
    {
        if (child->getStringAttribute ("path") == targetPath)
            return;
    }

    auto* entry = xml->createNewChildElement ("Plugin");
    entry->setAttribute ("path", targetPath);
    xml->writeTo (customFile);
}

juce::Array<juce::PluginDescription> ARAHostEngine::scanVST3Bundle (const juce::File& vst3Bundle)
{
    juce::Array<juce::PluginDescription> results;
    if (! vst3Bundle.exists())
        return results;

    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> found;
    format.findAllTypesForFile (found, vst3Bundle.getFullPathName());

    for (auto* desc : found)
    {
        if (desc != nullptr)
            results.add (*desc);
    }

    return results;
}

juce::Array<juce::PluginDescription> ARAHostEngine::scanKnownARAPlugins()
{
    juce::Array<juce::PluginDescription> results;

    for (const auto& candidate : discoverKnownARABundles())
    {
        auto found = scanVST3Bundle (candidate.bundleFile);
        for (const auto& d : found)
            results.add (d);
    }

    return results;
}

bool ARAHostEngine::loadPluginFromBundle (const juce::File& vst3Bundle,
                                          double sampleRate,
                                          int blockSize,
                                          int numInputChannels,
                                          int numOutputChannels,
                                          juce::String& errorMessage)
{
    auto found = scanVST3Bundle (vst3Bundle);
    if (found.isEmpty())
    {
        errorMessage = "No VST3 plugin found in " + vst3Bundle.getFileName();
        return false;
    }

    // Prefer an entry explicitly marked hasARAExtension, else use the first entry
    const juce::PluginDescription* chosen = &found.getReference (0);
    for (const auto& d : found)
    {
        if (d.hasARAExtension)
        {
            chosen = &d;
            break;
        }
    }

    return loadPlugin (*chosen, sampleRate, blockSize, numInputChannels, numOutputChannels, errorMessage);
}

std::shared_ptr<AudioClipData> ARAHostEngine::loadAudioFile (const juce::File& file,
                                                             double startInPlaybackTime,
                                                             juce::String& errorOut,
                                                             bool trimSilence,
                                                             int64_t exactTrimStart,
                                                             int64_t exactTrimLength)
{
    if (! file.existsAsFile())
    {
        errorOut = "Audio file does not exist: " + file.getFullPathName();
        return nullptr;
    }

    juce::AudioFormatManager formatManager;
    formatManager.registerBasicFormats();

    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (file));
    if (reader == nullptr)
    {
        errorOut = "Unsupported audio format: " + file.getFileName();
        return nullptr;
    }

    if (reader->lengthInSamples <= 0 || reader->numChannels == 0)
    {
        errorOut = "Audio file is empty: " + file.getFileName();
        return nullptr;
    }

    // Cap at 30 minutes at 96kHz to prevent accidental runaway allocations
    const int64_t maxSamples = 96000LL * 60LL * 30LL;
    const int64_t totalFileSamples = std::min<int64_t> (reader->lengthInSamples, maxSamples);
    const int numChannels = static_cast<int> (reader->numChannels);

    auto clip = std::make_shared<AudioClipData>();
    clip->sampleRate = reader->sampleRate;
    clip->startInPlaybackTime = startInPlaybackTime;
    clip->name = file.getFileNameWithoutExtension();
    clip->sourceFilePath = file.getFullPathName();
    clip->audioSourcePersistentID = makeUniquePersistentID ("src");
    clip->audioModificationPersistentID = makeUniquePersistentID ("mod");

    // Exact saved trim range (from .logicx restore) -> read that exact slice directly!
    if (exactTrimStart >= 0 && exactTrimLength > 0
        && exactTrimStart < totalFileSamples)
    {
        const int64_t clampedLen = std::min<int64_t> (exactTrimLength, totalFileSamples - exactTrimStart);
        clip->buffer.setSize (numChannels, static_cast<int> (clampedLen));
        if (! reader->read (&clip->buffer, 0, static_cast<int> (clampedLen), exactTrimStart, true, true))
        {
            errorOut = "Failed reading trimmed samples from: " + file.getFileName();
            return nullptr;
        }
        clip->trimStartSample = exactTrimStart;
        clip->trimLengthSamples = clampedLen;
        return clip;
    }

    const int numSamples = static_cast<int> (totalFileSamples);
    clip->buffer.setSize (numChannels, numSamples);
    if (! reader->read (&clip->buffer, 0, numSamples, 0, true, true))
    {
        errorOut = "Failed reading samples from: " + file.getFileName();
        return nullptr;
    }

    // Check if BWF TimeReference metadata is present (Logic writes this on recorded WAV/CAF files)
    if (startInPlaybackTime == 0.0 && reader->metadataValues.containsKey ("timeReference"))
    {
        const auto timeRefSamples = reader->metadataValues.getValue ("timeReference", "0").getLargeIntValue();
        if (timeRefSamples > 0 && clip->sampleRate > 0.0)
        {
            double seconds = static_cast<double> (timeRefSamples) / clip->sampleRate;
            // Logic Pro's default Bar 1 SMPTE origin is 01:00:00:00 (3600 seconds)
            if (seconds >= 3600.0 && seconds < 7200.0)
                seconds -= 3600.0;
            if (seconds >= 0.0 && seconds < 3600.0)
                clip->startInPlaybackTime = seconds;
        }
    }

    // Optional smart silence trim (0.5s safety pad) while preserving exact DAW timeline alignment!
    if (trimSilence && clip->sampleRate > 0.0 && numSamples > static_cast<int> (clip->sampleRate * 3.0))
    {
        constexpr float kSilenceThreshold = 1.0e-4f; // -80 dBFS
        int firstNonSilent = -1;
        int lastNonSilent = -1;

        for (int i = 0; i < numSamples; ++i)
        {
            bool active = false;
            for (int ch = 0; ch < numChannels; ++ch)
            {
                if (std::abs (clip->buffer.getSample (ch, i)) > kSilenceThreshold)
                {
                    active = true;
                    break;
                }
            }
            if (active)
            {
                firstNonSilent = i;
                break;
            }
        }

        if (firstNonSilent >= 0)
        {
            for (int i = numSamples - 1; i >= firstNonSilent; --i)
            {
                bool active = false;
                for (int ch = 0; ch < numChannels; ++ch)
                {
                    if (std::abs (clip->buffer.getSample (ch, i)) > kSilenceThreshold)
                    {
                        active = true;
                        break;
                    }
                }
                if (active)
                {
                    lastNonSilent = i;
                    break;
                }
            }
        }

        if (firstNonSilent >= 0 && lastNonSilent >= firstNonSilent)
        {
            const int padSamples = static_cast<int> (std::llround (clip->sampleRate * 0.5));
            const int sliceStart = std::max (0, firstNonSilent - padSamples);
            const int sliceEnd = std::min (numSamples, lastNonSilent + 1 + padSamples);
            const int sliceLen = sliceEnd - sliceStart;
            const int savedSamples = numSamples - sliceLen;

            // Only trim if it actually removes at least 2.0 seconds of dead silence
            if (sliceLen > 0 && savedSamples >= static_cast<int> (clip->sampleRate * 2.0))
            {
                juce::AudioBuffer<float> trimmed (numChannels, sliceLen);
                for (int ch = 0; ch < numChannels; ++ch)
                    trimmed.copyFrom (ch, 0, clip->buffer, ch, sliceStart, sliceLen);

                clip->buffer = std::move (trimmed);
                clip->startInPlaybackTime += static_cast<double> (sliceStart) / clip->sampleRate;
                clip->trimStartSample = sliceStart;
                clip->trimLengthSamples = sliceLen;
            }
        }
    }

    return clip;
}

void ARAHostEngine::configureInnerBusLayoutLocked (int numIn, int numOut)
{
    if (innerPlugin == nullptr)
        return;

    auto layout = innerPlugin->getBusesLayout();
    const auto inSet = (numIn == 1) ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
    const auto outSet = (numOut == 1) ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();

    if (layout.inputBuses.size() > 0)
        layout.inputBuses.getReference (0) = inSet;
    if (layout.outputBuses.size() > 0)
        layout.outputBuses.getReference (0) = outSet;

    if (innerPlugin->checkBusesLayoutSupported (layout))
    {
        innerPlugin->setBusesLayout (layout);
    }
    else
    {
        // Fallback: stereo in / stereo out
        if (layout.inputBuses.size() > 0)
            layout.inputBuses.getReference (0) = juce::AudioChannelSet::stereo();
        if (layout.outputBuses.size() > 0)
            layout.outputBuses.getReference (0) = juce::AudioChannelSet::stereo();

        if (innerPlugin->checkBusesLayoutSupported (layout))
            innerPlugin->setBusesLayout (layout);
    }
}

bool ARAHostEngine::loadPlugin (const juce::PluginDescription& description,
                                double sampleRate,
                                int blockSize,
                                int numInputChannels,
                                int numOutputChannels,
                                juce::String& errorMessage)
{
    unloadPlugin();

    // Instantiate VST3 plugin OUTSIDE audioProcessLock so Logic's audio thread never stalls ("Disk Too Slow")!
    auto instance = vst3Format.createInstanceFromDescription (description, sampleRate, blockSize, errorMessage);
    if (instance == nullptr)
    {
        const std::lock_guard<std::mutex> lock (configMutex);
        if (errorMessage.isEmpty())
            errorMessage = "Failed to instantiate VST3: " + description.name;
        statusText = errorMessage;
        return false;
    }

    const juce::SpinLock::ScopedLockType audioScope (audioProcessLock);
    const std::lock_guard<std::mutex> lock (configMutex);

    playHead.setFallbackSampleRate (sampleRate);
    instance->setPlayHead (&playHead);

    prepareParams.sampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
    prepareParams.blockSize = blockSize > 0 ? blockSize : 512;
    prepareParams.numInputs = std::max (1, numInputChannels);
    prepareParams.numOutputs = std::max (1, numOutputChannels);

    innerPlugin = std::move (instance);

    const juce::String docKey = description.fileOrIdentifier
                                + (sharedDocumentMode.load() ? "::shared" : ("::solo::" + soloInstanceId));

    // Acquire existing SharedARADocument for this plugin (multi-track!), or create a new one
    std::shared_ptr<SharedARADocument> targetDoc;
    {
        auto& reg = SharedARADocument::Registry::instance();
        const std::lock_guard<std::mutex> regLock (reg.mutex);

        if (auto it = reg.docs.find (docKey); it != reg.docs.end())
            targetDoc = it->second.lock();

        if (targetDoc == nullptr)
        {
            // Acquire ARAFactory BEFORE any setBusArrangements / setActive / GUI calls (per ARAVST3.h)
            juce::ARAFactoryWrapper acquiredFactory;
            bool callbackInvoked = false;
            juce::createARAFactoryAsync (*innerPlugin, [&] (juce::ARAFactoryWrapper factory)
            {
                acquiredFactory = std::move (factory);
                callbackInvoked = true;
            });

            if (! callbackInvoked || acquiredFactory.get() == nullptr)
            {
                errorMessage = "Could not obtain ARA2 factory from " + description.name;
                innerPlugin.reset();
                statusText = errorMessage;
                return false;
            }

            auto newDoc = std::make_shared<SharedARADocument> (docKey);
            if (acquiredFactory.get()->documentArchiveID != nullptr)
                newDoc->documentArchiveID = juce::String::fromUTF8 (acquiredFactory.get()->documentArchiveID);

            auto audioAccess = std::make_unique<AudioAccessController>();
            auto archiving = std::make_unique<ArchivingController>();
            auto contentAccess = std::make_unique<ContentAccessController>();
            auto modelUpdate = std::make_unique<ModelUpdateController> (newDoc->analysisProgress);
            auto playbackCtrl = std::make_unique<PlaybackController> (*newDoc);

            contentAccess->setTempoAndSignature (currentBpm, currentTimeSigNum, currentTimeSigDen);
            newDoc->currentBpm = currentBpm;
            newDoc->currentTimeSigNum = currentTimeSigNum;
            newDoc->currentTimeSigDen = currentTimeSigDen;
            newDoc->contentAccessController = contentAccess.get();
            newDoc->modelUpdateController = modelUpdate.get();

            newDoc->documentController = juce::ARAHostDocumentController::create (
                std::move (acquiredFactory),
                "ARABridgeDocument",
                std::move (audioAccess),
                std::move (archiving),
                std::move (contentAccess),
                std::move (modelUpdate),
                std::move (playbackCtrl));

            if (newDoc->documentController == nullptr)
            {
                errorMessage = "Failed to create ARAHostDocumentController for " + description.name;
                innerPlugin.reset();
                statusText = errorMessage;
                return false;
            }

            // Create the ONE shared MusicalContext for all tracks in this document
            {
                const juce::ARAEditGuard editGuard (newDoc->documentController->getDocumentController());
                newDoc->musicalContext = std::make_unique<MusicalContextObj> (newDoc->documentController->getDocumentController());
            }

            reg.docs[docKey] = newDoc;
            targetDoc = std::move (newDoc);
        }
    }

    sharedDoc = std::move (targetDoc);
    documentArchiveID = sharedDoc->documentArchiveID;
    const int assignedTrack = sharedDoc->registerMember (this, trackNumber.load());
    trackNumber.store (assignedTrack);

    const ARA::ARAPlugInInstanceRoleFlags allRoles =
        ARA::kARAPlaybackRendererRole | ARA::kARAEditorRendererRole | ARA::kARAEditorViewRole;

    const auto extInstance = [&]
    {
        const std::lock_guard<std::mutex> docLock (sharedDoc->docMutex);
        return sharedDoc->documentController->bindDocumentToPluginInstance (*innerPlugin, allRoles, allRoles);
    }();
    if (! extInstance.isValid())
    {
        errorMessage = "Failed to bind ARA document to " + description.name;
        innerPlugin.reset();
        sharedDoc->unregisterMember (this, assignedTrack);
        sharedDoc.reset();
        statusText = errorMessage;
        return false;
    }

    rawExtensionInstance = extInstance.getRawInstance();
    playbackRenderer = extInstance.getPlaybackRendererInterface();
    editorRenderer = extInstance.getEditorRendererInterface();

    {
        const std::lock_guard<std::mutex> docLock (sharedDoc->docMutex);
        sharedDoc->memberExtensions[this] = rawExtensionInstance;
    }

    // Configure buses and prepare AFTER ARA binding is complete!
    configureInnerBusLayoutLocked (prepareParams.numInputs, prepareParams.numOutputs);
    innerPlugin->setRateAndBufferSizeDetails (prepareParams.sampleRate, prepareParams.blockSize);
    innerPlugin->prepareToPlay (prepareParams.sampleRate, prepareParams.blockSize);
    prepareParams.prepared = true;

    const int scratchCh = std::max (2, std::max (innerPlugin->getTotalNumInputChannels(),
                                                 innerPlugin->getTotalNumOutputChannels()));
    const int scratchSamples = std::max (4096, prepareParams.blockSize * 2);
    channelAdaptBuffer.setSize (scratchCh, scratchSamples, false, true, false);
    idlePumpBuffer.setSize (scratchCh, scratchSamples, false, true, false);
    helperAliveCached.store (ipc::isHelperAlive());

    loadedDescription = description;
    // Only Celemony Melodyne needs a 1-shot stopped ProcessContext push on the message thread.
    // RePitch uses a low-priority background keep-alive thread while Logic's track is asleep (>350ms)
    // so RePitch finishes its ~225ms post-edit sync off the UI & real-time audio threads!
    allowIdleMessageThreadPump.store (description.name.containsIgnoreCase ("Melodyne"));
    araBound.store (true);
    statusText = "ARA2 Active: " + description.name;

    if (description.name.containsIgnoreCase ("RePitch"))
        keepAliveThread = std::make_unique<BackgroundKeepAliveThread> (*this);

    // If a clip was already loaded before switching plugins, attach it now
    if (currentClip != nullptr && currentClip->isValid())
        rebuildContextLocked (currentClip, nullptr, {});

    return true;
}

void ARAHostEngine::notifyEditorViewSelectionLocked()
{
    // Never notify selection when no audio context exists in the shared doc (Melodyne crashes on empty-doc notifySelection!)
    if (sharedDoc == nullptr)
        return;

    const std::lock_guard<std::mutex> docLock (sharedDoc->docMutex);
    if (sharedDoc->activeTrackRefs.empty())
        return;

    const int preferred = sharedDoc->selectedTrackNumber.load() > 0
                              ? sharedDoc->selectedTrackNumber.load()
                              : trackNumber.load();
    sharedDoc->broadcastSelectionLocked (preferred);
}

void ARAHostEngine::detachAndDestroyContextLocked()
{
    hasActiveAudio.store (false);

    if (araContext == nullptr)
        return;

    ScopedPluginDeactivator deactivator (*this);

    auto& region = araContext->playbackRegion.getPlaybackRegion();
    playbackRenderer.remove (region);
    editorRenderer.remove (region);

    if (sharedDoc != nullptr && sharedDoc->documentController != nullptr)
    {
        const std::lock_guard<std::mutex> docLock (sharedDoc->docMutex);
        sharedDoc->activeTrackRefs.erase (this);
        const juce::ARAEditGuard editGuard (sharedDoc->documentController->getDocumentController());
        araContext.reset();
    }
    else
    {
        araContext.reset();
    }

    notifyEditorViewSelectionLocked();
}

void ARAHostEngine::unloadPlugin()
{
    // Stop background keep-alive thread BEFORE acquiring audioProcessLock (prevents deadlock!)
    keepAliveThread.reset();

    const juce::SpinLock::ScopedLockType audioScope (audioProcessLock);
    const std::lock_guard<std::mutex> lock (configMutex);

    araBound.store (false);
    hasActiveAudio.store (false);

    detachAndDestroyContextLocked();

    playbackRenderer = {};
    editorRenderer = {};
    rawExtensionInstance = nullptr;

    if (innerPlugin != nullptr)
    {
        if (prepareParams.prepared)
            innerPlugin->releaseResources();
        innerPlugin.reset();
    }

    prepareParams.prepared = false;

    if (sharedDoc != nullptr)
    {
        {
            const std::lock_guard<std::mutex> docLock (sharedDoc->docMutex);
            sharedDoc->memberExtensions.erase (this);
            sharedDoc->activeTrackRefs.erase (this);
        }
        sharedDoc->unregisterMember (this, trackNumber.load());
        sharedDoc.reset();
    }

    loadedDescription = {};
    documentArchiveID.clear();
    statusText = "No ARA plugin loaded";
}

int ARAHostEngine::getSharedMemberCount() const
{
    const std::lock_guard<std::mutex> lock (configMutex);
    return sharedDoc != nullptr ? sharedDoc->getMemberCount() : 0;
}

juce::String ARAHostEngine::getSharedDocumentKey() const
{
    const std::lock_guard<std::mutex> lock (configMutex);
    return sharedDoc != nullptr ? sharedDoc->registryKey : juce::String{};
}

std::vector<SharedTrackInfo> ARAHostEngine::getSharedTrackList() const
{
    std::vector<SharedTrackInfo> result;
    std::shared_ptr<SharedARADocument> doc;
    {
        const std::lock_guard<std::mutex> lock (configMutex);
        doc = sharedDoc;
    }
    if (doc == nullptr)
        return result;

    const std::lock_guard<std::mutex> docLock (doc->docMutex);
    for (const auto& [engPtr, refs] : doc->activeTrackRefs)
    {
        SharedTrackInfo info;
        info.trackNumber = refs.trackNumber;
        info.clipName = refs.clipName;
        info.hasAudio = (refs.playbackRegionRef != nullptr);
        result.push_back (std::move (info));
    }

    std::sort (result.begin(), result.end(), [] (const SharedTrackInfo& a, const SharedTrackInfo& b)
    {
        return a.trackNumber < b.trackNumber;
    });
    return result;
}

int ARAHostEngine::getSelectedTrackNumber() const
{
    const std::lock_guard<std::mutex> lock (configMutex);
    return sharedDoc != nullptr ? sharedDoc->selectedTrackNumber.load() : 0;
}

void ARAHostEngine::selectTrackInSharedDocument (int targetTrackNumber)
{
    std::shared_ptr<SharedARADocument> doc;
    {
        const std::lock_guard<std::mutex> lock (configMutex);
        doc = sharedDoc;
    }
    if (doc == nullptr)
        return;

    const std::lock_guard<std::mutex> docLock (doc->docMutex);
    doc->broadcastSelectionLocked (targetTrackNumber);
}

bool ARAHostEngine::hasPendingArchiveRestore() const
{
    std::shared_ptr<SharedARADocument> doc;
    {
        const std::lock_guard<std::mutex> lock (configMutex);
        doc = sharedDoc;
    }
    if (doc == nullptr)
        return false;

    const std::lock_guard<std::mutex> docLock (doc->docMutex);
    return doc->pendingRestoreArchive.getSize() > 0;
}

bool ARAHostEngine::flushPendingArchiveRestore()
{
    std::shared_ptr<SharedARADocument> doc;
    {
        const std::lock_guard<std::mutex> lock (configMutex);
        doc = sharedDoc;
    }
    if (doc == nullptr)
        return true;

    const std::lock_guard<std::mutex> docLock (doc->docMutex);
    ++doc->pendingRestoreToken; // cancel any scheduled timer
    return doc->applyPendingArchiveRestoreLocked();
}

juce::String ARAHostEngine::getDebugRoleSummary() const
{
    const std::lock_guard<std::mutex> lock (configMutex);
    if (rawExtensionInstance == nullptr)
        return "ext=NULL";
    const bool hasPB = rawExtensionInstance->playbackRendererRef != nullptr;
    const bool hasER = rawExtensionInstance->editorRendererRef != nullptr;
    const bool hasEV = rawExtensionInstance->editorViewRef != nullptr && rawExtensionInstance->editorViewInterface != nullptr;
    const bool hasNS = hasEV && rawExtensionInstance->editorViewInterface->notifySelection != nullptr;
    return juce::String ("pb=") + (hasPB ? "1" : "0")
         + " er=" + (hasER ? "1" : "0")
         + " ev=" + (hasEV ? "1" : "0")
         + " notifySel=" + (hasNS ? "1" : "0");
}

float ARAHostEngine::getAnalysisProgress() const
{
    const std::lock_guard<std::mutex> lock (configMutex);
    return sharedDoc != nullptr ? sharedDoc->analysisProgress.load() : analysisProgress.load();
}

bool ARAHostEngine::hasLoadedPlugin() const
{
    const std::lock_guard<std::mutex> lock (configMutex);
    return innerPlugin != nullptr;
}

bool ARAHostEngine::isARABound() const
{
    return araBound.load();
}

juce::PluginDescription ARAHostEngine::getLoadedPluginDescription() const
{
    const std::lock_guard<std::mutex> lock (configMutex);
    return loadedDescription;
}

juce::String ARAHostEngine::getStatusText() const
{
    const std::lock_guard<std::mutex> lock (configMutex);
    return statusText;
}

std::unique_ptr<juce::AudioProcessorEditor> ARAHostEngine::createHostedEditor()
{
    const std::lock_guard<std::mutex> lock (configMutex);
    if (innerPlugin == nullptr || ! innerPlugin->hasEditor())
        return nullptr;

    // RePitch drops its pending restored AudioModification if >2-3s elapse between
    // restoreObjectsFromArchive() and the editor view attaching ("Ara mode has been set").
    // Re-applying the 2-pass restore fresh right before creating the editor guarantees 100%
    // hydration even if the user opens the RePitch window minutes after opening Logic!
    if (loadedDescription.name.containsIgnoreCase ("RePitch")
        && ! editorOpenedSinceRestore.load()
        && preservedRestoredArchive.getSize() > 0
        && sharedDoc != nullptr && sharedDoc->documentController != nullptr
        && araContext != nullptr && currentClip != nullptr)
    {
        const std::lock_guard<std::mutex> docLock (sharedDoc->docMutex);
        auto& dc = sharedDoc->documentController->getDocumentController();
        if (dc.supportsPartialPersistency())
        {
            ArchivingController::ReaderContext readerCtx;
            readerCtx.data = &preservedRestoredArchive;
            readerCtx.documentArchiveID = (preservedRestoredDocID.isNotEmpty()
                                               ? preservedRestoredDocID
                                               : documentArchiveID).toStdString();
            auto readerRef = ArchivingController::ReaderConverter::toHostRef (&readerCtx);

            const std::string sId = currentClip->audioSourcePersistentID.toStdString();
            const std::string mId = currentClip->audioModificationPersistentID.toStdString();
            const ARA::ARAPersistentID sArr[1] = { sId.c_str() };
            const ARA::ARAPersistentID mArr[1] = { mId.c_str() };

            const juce::ARAEditGuard editGuard (dc);
            ARA::ARARestoreObjectsFilter fDoc {};
            fDoc.structSize = ARA::kARARestoreObjectsFilterMinSize;
            fDoc.documentData = ARA::kARATrue;
            const bool okDoc = dc.restoreObjectsFromArchive (readerRef, &fDoc);

            ARA::ARARestoreObjectsFilter fMod {};
            fMod.structSize = ARA::kARARestoreObjectsFilterMinSize;
            fMod.documentData = ARA::kARAFalse;
            fMod.audioSourceIDsCount = 1;
            fMod.audioSourceArchiveIDs = sArr;
            fMod.audioModificationIDsCount = 1;
            fMod.audioModificationArchiveIDs = mArr;
            const bool okMod = dc.restoreObjectsFromArchive (readerRef, &fMod);

            ipc::appendLog ("[Restore] RePitch pre-UI refresh: size=" + juce::String (preservedRestoredArchive.getSize())
                            + " okDoc=" + juce::String (okDoc ? 1 : 0)
                            + " okMod=" + juce::String (okMod ? 1 : 0));
        }
    }

    return std::unique_ptr<juce::AudioProcessorEditor> (innerPlugin->createEditorAndMakeActive());
}

void ARAHostEngine::notifyHostedEditorAttached()
{
    const std::lock_guard<std::mutex> lock (configMutex);
    const bool firstAttach = ! editorOpenedSinceRestore.exchange (true);
    if (firstAttach && loadedDescription.name.containsIgnoreCase ("RePitch"))
        ipc::appendLog ("[Restore] RePitch editorAttached (preserved=" + juce::String (preservedRestoredArchive.getSize()) + ")");
    notifyEditorViewSelectionLocked();
}

void ARAHostEngine::setPreviewPlaying (bool shouldPlay)
{
    if (shouldPlay && ! previewPlaying.load())
    {
        // If preview cursor is beyond clip end, jump to clip start
        const std::lock_guard<std::mutex> lock (configMutex);
        if (currentClip != nullptr && currentClip->isValid() && prepareParams.sampleRate > 0.0)
        {
            const double curSec = static_cast<double> (previewTimeInSamples.load()) / prepareParams.sampleRate;
            const double clipEnd = currentClip->startInPlaybackTime + currentClip->getDurationSeconds();
            if (curSec < currentClip->startInPlaybackTime || curSec >= clipEnd)
            {
                previewTimeInSamples.store (static_cast<int64_t> (std::llround (currentClip->startInPlaybackTime * prepareParams.sampleRate)));
            }
        }
    }
    previewPlaying.store (shouldPlay);
}

void ARAHostEngine::setPreviewPositionSeconds (double timeSeconds)
{
    const double sr = prepareParams.sampleRate > 0.0 ? prepareParams.sampleRate : 44100.0;
    previewTimeInSamples.store (static_cast<int64_t> (std::llround (std::max (0.0, timeSeconds) * sr)));
    usePreviewCursorWhenStopped.store (true);
}

double ARAHostEngine::getPreviewPositionSeconds() const noexcept
{
    const double sr = prepareParams.sampleRate > 0.0 ? prepareParams.sampleRate : 44100.0;
    return static_cast<double> (previewTimeInSamples.load()) / sr;
}

juce::AudioPlayHead::PositionInfo ARAHostEngine::makeStoppedPositionInfo (double bpmOverride) const noexcept
{
    const double sr = prepareParams.sampleRate > 0.0 ? prepareParams.sampleRate : 44100.0;
    const double bpm = (bpmOverride > 1.0) ? bpmOverride : currentBpm;
    const int64_t posSamples = previewTimeInSamples.load();
    const double posSec = static_cast<double> (posSamples) / sr;

    juce::AudioPlayHead::PositionInfo info;
    info.setIsPlaying (false);
    info.setTimeInSamples (posSamples);
    info.setTimeInSeconds (posSec);
    info.setBpm (bpm);
    info.setPpqPosition (posSec * (bpm / 60.0));
    info.setTimeSignature (juce::AudioPlayHead::TimeSignature { currentTimeSigNum, currentTimeSigDen });

    if (previewCycleEnabled.load() && previewCycleDurationSec.load() > 0.05)
    {
        const double cStart = previewCycleStartSec.load();
        const double cEnd = cStart + previewCycleDurationSec.load();
        info.setIsLooping (true);
        info.setLoopPoints (juce::AudioPlayHead::LoopPoints {
            cStart * (bpm / 60.0),
            cEnd * (bpm / 60.0)
        });
    }

    return info;
}

void ARAHostEngine::syncStoppedPlayHeadImmediate() noexcept
{
    if (! hostCurrentlyPlaying.load() && ! previewPlaying.load())
    {
        playHead.updatePosition (makeStoppedPositionInfo());
        idleContextDirty.store (true);
    }
}

void ARAHostEngine::pumpPendingTransportCommands()
{
    const auto now = juce::Time::currentTimeMillis();

    // Watchdog: Logic Pro frequently puts audio tracks to sleep immediately on Stop / Overload
    // WITHOUT sending a trailing processBlock(isPlaying=false). Clear stuck hostCurrentlyPlaying
    // after 250ms of silence so Play / Stop / ruler clicks NEVER lock out!
    if (hostCurrentlyPlaying.load() && (now - lastRealAudioBlockMs.load()) > 250)
    {
        hostCurrentlyPlaying.store (false);
        lastStopMs.store (now);
    }

    if (now - lastHeartbeatCheckMs > 1000)
    {
        lastHeartbeatCheckMs = now;
        helperAliveCached.store (ipc::isHelperAlive());

        const auto maxUs = diagMaxBlockUs.exchange (0);
        const auto over2 = diagOver2MsCount.exchange (0);
        const auto misses = diagTryLockMissCount.exchange (0);
        const auto blks = diagBlockCount.exchange (0);
        const auto blkSz = diagLastBlockSize.load();
        if (over2 > 0 || misses > 0)
        {
            const std::lock_guard<std::mutex> lock (configMutex);
            ipc::appendLog ("[Perf] " + loadedDescription.name
                            + ": blks=" + juce::String (blks)
                            + " max=" + juce::String (static_cast<double> (maxUs) / 1000.0, 2) + "ms"
                            + " (>2ms=" + juce::String (over2)
                            + " lockMiss=" + juce::String (misses)
                            + " blkSz=" + juce::String (blkSz) + ")");
        }
    }

    const double loopJumpSec = pendingLoopLocateSec.exchange (-1.0);
    if (loopJumpSec >= 0.0 && mmcSyncEnabled.load() && helperAliveCached.load()
        && hostCurrentlyPlaying.load() && (now - lastLoopJumpMs) > 500)
    {
        bool claimed = true;
        {
            const std::lock_guard<std::mutex> lock (configMutex);
            if (sharedDoc != nullptr)
                claimed = sharedDoc->tryClaimLoopJump (now);
        }
        if (claimed)
        {
            lastLoopJumpMs = now;
            lastLocateSentMs = now;
            lastLocateSentSec = loopJumpSec;
            ipc::sendMMCLocate (loopJumpSec);
        }
    }

    // One-shot ProcessContext push ONLY for Melodyne when user clicked ruler / changed loop while Logic's track is asleep (>300ms).
    // Never runs for RePitch / VocAlign (prevents message-thread lockup during RePitch note tuning!).
    if (allowIdleMessageThreadPump.load() && araBound.load() && ! hostCurrentlyPlaying.load() && ! previewPlaying.load()
        && (now - lastRealAudioBlockMs.load()) > 300
        && idleContextDirty.exchange (false))
    {
        const juce::SpinLock::ScopedTryLockType audioScope (audioProcessLock);
        if (audioScope.isLocked() && innerPlugin != nullptr && prepareParams.prepared)
        {
            const int innerCh = std::max (innerPlugin->getTotalNumInputChannels(),
                                          innerPlugin->getTotalNumOutputChannels());
            const int blockSz = juce::jlimit (64, idlePumpBuffer.getNumSamples(), prepareParams.blockSize);
            if (innerCh > 0 && idlePumpBuffer.getNumChannels() >= innerCh)
            {
                playHead.updatePosition (makeStoppedPositionInfo());
                juce::AudioBuffer<float> silentView (idlePumpBuffer.getArrayOfWritePointers(), innerCh, blockSz);
                silentView.clear();
                idlePumpMidi.clear();
                innerPlugin->processBlock (silentView, idlePumpMidi);
            }
        }
    }
}

bool ARAHostEngine::rebuildContextLocked (std::shared_ptr<AudioClipData> clip,
                                          const juce::MemoryBlock* araArchiveToRestore,
                                          const juce::String& archiveDocID)
{
    detachAndDestroyContextLocked();

    currentClip = std::move (clip);

    if (currentClip == nullptr || ! currentClip->isValid())
        return true;

    if (sharedDoc == nullptr || sharedDoc->documentController == nullptr || sharedDoc->musicalContext == nullptr || innerPlugin == nullptr)
        return false;

    const std::lock_guard<std::mutex> docLock (sharedDoc->docMutex);
    auto& dc = sharedDoc->documentController->getDocumentController();

    const bool hasArchive = (araArchiveToRestore != nullptr && araArchiveToRestore->getSize() > 0);
    const bool useARA2Persistency = dc.supportsPartialPersistency();

    if (hasArchive)
    {
        preservedRestoredArchive = *araArchiveToRestore;
        preservedRestoredDocID = archiveDocID.isNotEmpty() ? archiveDocID : documentArchiveID;
        editorOpenedSinceRestore.store (false);
    }
    else
    {
        preservedRestoredArchive.reset();
        preservedRestoredDocID.clear();
        editorOpenedSinceRestore.store (true);
    }

    ArchivingController::ReaderContext readerCtx;
    readerCtx.data = araArchiveToRestore;
    readerCtx.documentArchiveID = (archiveDocID.isNotEmpty() ? archiveDocID : documentArchiveID).toStdString();
    auto readerRef = ArchivingController::ReaderConverter::toHostRef (&readerCtx);

    const int tNum = trackNumber.load();
    bool restoreOk = true;
    {
        ScopedPluginDeactivator deactivator (*this);

        if (hasArchive && ! useARA2Persistency)
        {
            // ARA 1 monolithic restore bracket
            restoreOk = dc.beginRestoringDocumentFromArchive (readerRef);
            araContext = std::make_unique<ARATrackContext> (dc, *sharedDoc->musicalContext, currentClip, tNum);
            auto& region = araContext->playbackRegion.getPlaybackRegion();
            playbackRenderer.add (region);
            editorRenderer.add (region);
            restoreOk = dc.endRestoringDocumentFromArchive (readerRef) && restoreOk;
        }
        else
        {
            const bool isVocAlignShared = sharedDocumentMode.load() && loadedDescription.name.containsIgnoreCase ("VocAlign");
            {
                // ARA 2 edit cycle: create objects, restore archive BEFORE enableAudioSourceSamplesAccess(true) & BEFORE endEditing()!
                const juce::ARAEditGuard editGuard (dc);
                araContext = std::make_unique<ARATrackContext> (dc, *sharedDoc->musicalContext, currentClip, tNum, false);

                // Register this track's persistent IDs & refs BEFORE restoring so ARARestoreObjectsFilter includes ALL tracks!
                SharedARADocument::TrackRefs refs;
                refs.trackNumber = tNum;
                refs.clipName = currentClip->name;
                refs.sourcePersistentIdUtf8 = currentClip->audioSourcePersistentID.toStdString();
                refs.modPersistentIdUtf8 = currentClip->audioModificationPersistentID.toStdString();
                refs.sourceRef = araContext->audioSource.getPluginRef();
                refs.modRef = araContext->audioModification.getModification().getPluginRef();
                refs.playbackRegionRef = araContext->playbackRegion.getPlaybackRegion().getPluginRef();
                refs.regionSequenceRef = araContext->regionSequence.getPluginRef();
                refs.startSec = currentClip->startInPlaybackTime;
                refs.durationSec = currentClip->getDurationSeconds();
                sharedDoc->activeTrackRefs[this] = std::move (refs);

                if (hasArchive && useARA2Persistency && ! isVocAlignShared)
                {
                    const std::string sId = currentClip->audioSourcePersistentID.toStdString();
                    const std::string mId = currentClip->audioModificationPersistentID.toStdString();
                    const ARA::ARAPersistentID sArr[1] = { sId.c_str() };
                    const ARA::ARAPersistentID mArr[1] = { mId.c_str() };

                    if (loadedDescription.name.containsIgnoreCase ("RePitch"))
                    {
                        // RePitch ARA2 quirk: calling restoreObjectsFromArchive() with BOTH documentData=true
                        // AND audioModificationIDs causes RePitch to return true immediately without reading
                        // a single byte! Splitting into 2 passes inside the same ARAEditGuard:
                        //   Pass 1: documentData=true (scales, tuning grid, session settings)
                        //   Pass 2: documentData=false + source/mod IDs (all pitch blobs & edits)
                        // restores 100% byte-for-byte!
                        ARA::ARARestoreObjectsFilter fDoc {};
                        fDoc.structSize = ARA::kARARestoreObjectsFilterMinSize;
                        fDoc.documentData = ARA::kARATrue;
                        const bool okDoc = dc.restoreObjectsFromArchive (readerRef, &fDoc);

                        ARA::ARARestoreObjectsFilter fMod {};
                        fMod.structSize = ARA::kARARestoreObjectsFilterMinSize;
                        fMod.documentData = ARA::kARAFalse;
                        fMod.audioSourceIDsCount = 1;
                        fMod.audioSourceArchiveIDs = sArr;
                        fMod.audioModificationIDsCount = 1;
                        fMod.audioModificationArchiveIDs = mArr;
                        const bool okMod = dc.restoreObjectsFromArchive (readerRef, &fMod);

                        restoreOk = okDoc && okMod;
                        ipc::appendLog ("[Restore] RePitch 2-pass: size=" + juce::String (araArchiveToRestore->getSize())
                                        + " okDoc=" + juce::String (okDoc ? 1 : 0)
                                        + " okMod=" + juce::String (okMod ? 1 : 0)
                                        + " src=" + currentClip->audioSourcePersistentID.substring (0, 12)
                                        + " mod=" + currentClip->audioModificationPersistentID.substring (0, 12));
                    }
                    else
                    {
                        std::vector<ARA::ARAPersistentID> srcIDs;
                        std::vector<ARA::ARAPersistentID> modIDs;
                        for (const auto& [engPtr, tr] : sharedDoc->activeTrackRefs)
                        {
                            if (! tr.sourcePersistentIdUtf8.empty())
                                srcIDs.push_back (tr.sourcePersistentIdUtf8.c_str());
                            if (! tr.modPersistentIdUtf8.empty())
                                modIDs.push_back (tr.modPersistentIdUtf8.c_str());
                        }

                        ARA::ARARestoreObjectsFilter restoreFilter {};
                        restoreFilter.structSize = ARA::kARARestoreObjectsFilterMinSize;
                        restoreFilter.documentData = ARA::kARATrue;
                        restoreFilter.audioSourceIDsCount = srcIDs.size();
                        restoreFilter.audioSourceArchiveIDs = srcIDs.empty() ? nullptr : srcIDs.data();
                        restoreFilter.audioModificationIDsCount = modIDs.size();
                        restoreFilter.audioModificationArchiveIDs = modIDs.empty() ? nullptr : modIDs.data();

                        restoreOk = dc.restoreObjectsFromArchive (readerRef, &restoreFilter);
                        if (! restoreOk)
                            restoreOk = dc.restoreObjectsFromArchive (readerRef, nullptr);
                    }
                }

                auto& region = araContext->playbackRegion.getPlaybackRegion();
                playbackRenderer.add (region);
                editorRenderer.add (region);
            }

            // Enable sample access AFTER editGuard exited (per ARA2 spec!)
            if (araContext != nullptr)
                araContext->audioSource.enableSamplesAccess (true);
        }
    }

    if (hasArchive && useARA2Persistency && araContext != nullptr
        && sharedDocumentMode.load() && loadedDescription.name.containsIgnoreCase ("VocAlign"))
    {
        // Coalesce multi-track VocAlign restore: wait 150ms so Guide (T1) & Dub (T2) both finish
        // creating their AudioSources & AudioModifications BEFORE restoring cross-track documentData!
        if (araArchiveToRestore->getSize() >= sharedDoc->pendingRestoreArchive.getSize())
        {
            sharedDoc->pendingRestoreArchive = *araArchiveToRestore;
            sharedDoc->pendingRestoreDocID = archiveDocID;
        }
        const uint64_t token = ++sharedDoc->pendingRestoreToken;
        std::weak_ptr<SharedARADocument> weakDoc (sharedDoc);
        juce::Timer::callAfterDelay (150, [weakDoc, token]
        {
            if (auto lockedDoc = weakDoc.lock())
            {
                const std::lock_guard<std::mutex> l (lockedDoc->docMutex);
                if (lockedDoc->pendingRestoreToken.load() == token)
                    lockedDoc->applyPendingArchiveRestoreLocked();
            }
        });
    }

    if (araContext != nullptr)
    {
        // Ensure ARA 1 path also populated activeTrackRefs
        if (sharedDoc->activeTrackRefs.find (this) == sharedDoc->activeTrackRefs.end())
        {
            SharedARADocument::TrackRefs refs;
            refs.trackNumber = tNum;
            refs.clipName = currentClip->name;
            refs.sourcePersistentIdUtf8 = currentClip->audioSourcePersistentID.toStdString();
            refs.modPersistentIdUtf8 = currentClip->audioModificationPersistentID.toStdString();
            refs.sourceRef = araContext->audioSource.getPluginRef();
            refs.modRef = araContext->audioModification.getModification().getPluginRef();
            refs.playbackRegionRef = araContext->playbackRegion.getPlaybackRegion().getPluginRef();
            refs.regionSequenceRef = araContext->regionSequence.getPluginRef();
            refs.startSec = currentClip->startInPlaybackTime;
            refs.durationSec = currentClip->getDurationSeconds();
            sharedDoc->activeTrackRefs[this] = std::move (refs);
        }
        sharedDoc->broadcastSelectionLocked (tNum);
    }

    hasActiveAudio.store (true);
    return restoreOk;
}

bool ARAHostEngine::setAudioClip (std::shared_ptr<AudioClipData> clip,
                                  const juce::MemoryBlock* araArchiveToRestore,
                                  const juce::String& archiveDocID)
{
    const juce::SpinLock::ScopedLockType audioScope (audioProcessLock);
    const std::lock_guard<std::mutex> lock (configMutex);
    return rebuildContextLocked (std::move (clip), araArchiveToRestore, archiveDocID);
}

bool ARAHostEngine::setAudioClipStartTime (double newStartSeconds)
{
    const juce::SpinLock::ScopedLockType audioScope (audioProcessLock);
    const std::lock_guard<std::mutex> lock (configMutex);

    if (currentClip == nullptr || ! currentClip->isValid())
        return false;

    currentClip->startInPlaybackTime = std::max (0.0, newStartSeconds);

    if (sharedDoc != nullptr && sharedDoc->documentController != nullptr && araContext != nullptr)
    {
        const std::lock_guard<std::mutex> docLock (sharedDoc->docMutex);
        auto& dc = sharedDoc->documentController->getDocumentController();
        const juce::ARAEditGuard editGuard (dc);
        araContext->playbackRegion.updateStartInPlaybackTime (dc, currentClip->startInPlaybackTime);
        if (auto it = sharedDoc->activeTrackRefs.find (this); it != sharedDoc->activeTrackRefs.end())
            it->second.startSec = currentClip->startInPlaybackTime;
    }

    return true;
}

void ARAHostEngine::clearAudioClip()
{
    const juce::SpinLock::ScopedLockType audioScope (audioProcessLock);
    const std::lock_guard<std::mutex> lock (configMutex);
    detachAndDestroyContextLocked();
    currentClip.reset();
    preservedRestoredArchive.reset();
    preservedRestoredDocID.clear();
    editorOpenedSinceRestore.store (true);
}

std::shared_ptr<AudioClipData> ARAHostEngine::getAudioClip() const
{
    const std::lock_guard<std::mutex> lock (configMutex);
    return currentClip;
}

bool ARAHostEngine::hasAudioClip() const
{
    return hasActiveAudio.load();
}

void ARAHostEngine::updateMusicalContextIfNeeded (double bpm, int timeSigNum, int timeSigDen)
{
    if (bpm <= 1.0)
        return;

    const bool changed = (std::abs (bpm - currentBpm) > 0.01)
                         || (timeSigNum > 0 && timeSigNum != currentTimeSigNum)
                         || (timeSigDen > 0 && timeSigDen != currentTimeSigDen);

    if (! changed)
        return;

    const juce::SpinLock::ScopedLockType audioScope (audioProcessLock);
    const std::lock_guard<std::mutex> lock (configMutex);

    currentBpm = bpm;
    if (timeSigNum > 0)
        currentTimeSigNum = timeSigNum;
    if (timeSigDen > 0)
        currentTimeSigDen = timeSigDen;

    if (sharedDoc != nullptr && sharedDoc->documentController != nullptr && sharedDoc->musicalContext != nullptr)
    {
        const std::lock_guard<std::mutex> docLock (sharedDoc->docMutex);
        const bool docChanged = (std::abs (currentBpm - sharedDoc->currentBpm) > 0.01)
                                || (currentTimeSigNum != sharedDoc->currentTimeSigNum)
                                || (currentTimeSigDen != sharedDoc->currentTimeSigDen);
        if (docChanged)
        {
            sharedDoc->currentBpm = currentBpm;
            sharedDoc->currentTimeSigNum = currentTimeSigNum;
            sharedDoc->currentTimeSigDen = currentTimeSigDen;

            if (sharedDoc->contentAccessController != nullptr)
                sharedDoc->contentAccessController->setTempoAndSignature (currentBpm, currentTimeSigNum, currentTimeSigDen);

            auto& dc = sharedDoc->documentController->getDocumentController();
            const juce::ARAEditGuard editGuard (dc);
            dc.updateMusicalContextContent (sharedDoc->musicalContext->getPluginRef(),
                                            nullptr,
                                            ARA::ContentUpdateScopes::everythingIsAffected());
        }
    }
}

void ARAHostEngine::prepareToPlay (double sampleRate, int samplesPerBlock, int numInputChannels, int numOutputChannels)
{
    const juce::SpinLock::ScopedLockType audioScope (audioProcessLock);
    const std::lock_guard<std::mutex> lock (configMutex);

    const double newSr = sampleRate > 0.0 ? sampleRate : 44100.0;
    const int newBlock = samplesPerBlock > 0 ? samplesPerBlock : 512;
    const int newIn = std::max (1, numInputChannels);
    const int newOut = std::max (1, numOutputChannels);

    const bool unchanged = prepareParams.prepared
                           && std::abs (prepareParams.sampleRate - newSr) < 0.1
                           && prepareParams.blockSize == newBlock
                           && prepareParams.numInputs == newIn
                           && prepareParams.numOutputs == newOut;

    const bool busChanged = (prepareParams.numInputs != newIn || prepareParams.numOutputs != newOut);

    prepareParams.sampleRate = newSr;
    prepareParams.blockSize = newBlock;
    prepareParams.numInputs = newIn;
    prepareParams.numOutputs = newOut;

    playHead.setFallbackSampleRate (prepareParams.sampleRate);

    if (innerPlugin != nullptr && ! unchanged)
    {
        if (prepareParams.prepared)
            innerPlugin->releaseResources();

        if (busChanged || ! prepareParams.prepared)
            configureInnerBusLayoutLocked (prepareParams.numInputs, prepareParams.numOutputs);

        innerPlugin->setRateAndBufferSizeDetails (prepareParams.sampleRate, prepareParams.blockSize);
        innerPlugin->prepareToPlay (prepareParams.sampleRate, prepareParams.blockSize);
        prepareParams.prepared = true;

        const int scratchCh = std::max (2, std::max (innerPlugin->getTotalNumInputChannels(),
                                                     innerPlugin->getTotalNumOutputChannels()));
        const int scratchSamples = std::max (4096, prepareParams.blockSize * 2);
        channelAdaptBuffer.setSize (scratchCh, scratchSamples, false, true, false);
        idlePumpBuffer.setSize (scratchCh, scratchSamples, false, true, false);
    }
}

void ARAHostEngine::releaseResources()
{
    const juce::SpinLock::ScopedLockType audioScope (audioProcessLock);
    const std::lock_guard<std::mutex> lock (configMutex);

    if (innerPlugin != nullptr && prepareParams.prepared)
    {
        innerPlugin->releaseResources();
        prepareParams.prepared = false;
    }
}

void ARAHostEngine::setNonRealtime (bool isNonRealtime)
{
    const juce::SpinLock::ScopedLockType audioScope (audioProcessLock);
    const std::lock_guard<std::mutex> lock (configMutex);

    if (innerPlugin != nullptr)
        innerPlugin->setNonRealtime (isNonRealtime);
}

bool ARAHostEngine::processBlock (juce::AudioBuffer<float>& buffer,
                                  juce::MidiBuffer& midiMessages,
                                  const juce::Optional<juce::AudioPlayHead::PositionInfo>& hostPosition)
{
    const juce::SpinLock::ScopedTryLockType audioScope (audioProcessLock);
    if (! audioScope.isLocked())
    {
        diagTryLockMissCount.fetch_add (1);
        return false;
    }
    if (innerPlugin == nullptr || ! araBound.load())
        return false;

    const auto nowMs = juce::Time::currentTimeMillis();
    lastRealAudioBlockMs.store (nowMs);

    const bool hostIsPlaying = hostPosition.hasValue() && hostPosition->getIsPlaying();
    const bool wasHostPlaying = hostCurrentlyPlaying.exchange (hostIsPlaying);
    if (hostIsPlaying && ! wasHostPlaying)
        lastPlayStartMs.store (nowMs);
    else if (! hostIsPlaying && wasHostPlaying)
        lastStopMs.store (nowMs);

    const int numSamples = buffer.getNumSamples();
    const double sr = prepareParams.sampleRate > 0.0 ? prepareParams.sampleRate : 44100.0;
    const double bpm = (hostPosition.hasValue() && hostPosition->getBpm().hasValue() && *hostPosition->getBpm() > 1.0)
                           ? *hostPosition->getBpm()
                           : currentBpm;

    // Detect if the user manually moved Logic Pro's playhead while stopped
    int64_t hostSamples = -1;
    if (hostPosition.hasValue())
    {
        if (auto s = hostPosition->getTimeInSamples(); s.hasValue())
            hostSamples = *s;
        else if (auto sec = hostPosition->getTimeInSeconds(); sec.hasValue())
            hostSamples = static_cast<int64_t> (std::llround (*sec * sr));
    }

    const int64_t prevHostSamples = lastHostTimeInSamples.exchange (hostSamples);
    if (! hostIsPlaying && hostSamples >= 0 && prevHostSamples >= 0 && hostSamples != prevHostSamples)
    {
        // Logic's playhead moved explicitly -> sync our cursor to Logic
        usePreviewCursorWhenStopped.store (false);
        previewTimeInSamples.store (hostSamples);
    }

    if (hostIsPlaying)
    {
        // Logic Pro is actively playing -> lock 100% to Logic's transport
        previewPlaying.store (false);
        usePreviewCursorWhenStopped.store (false);

        auto effectivePos = *hostPosition;
        const double hostSec = (hostSamples >= 0) ? (static_cast<double> (hostSamples) / sr) : 0.0;
        lastHostSeconds.store (hostSec);

        // If the user drew a Loop/Cycle inside Melodyne or RePitch (and Logic's own yellow Cycle is OFF),
        // reflect it & wrap Logic Pro cleanly via MMC Locate!
        if (previewCycleEnabled.load() && previewCycleDurationSec.load() > 0.1 && ! effectivePos.getIsLooping())
        {
            const double cStart = previewCycleStartSec.load();
            const double cEnd = cStart + previewCycleDurationSec.load();

            effectivePos.setIsLooping (true);
            effectivePos.setLoopPoints (juce::AudioPlayHead::LoopPoints {
                cStart * (bpm / 60.0),
                cEnd * (bpm / 60.0)
            });

            if (mmcSyncEnabled.load() && hostSec >= (cEnd - 0.025) && hostSec < (cEnd + 0.5))
                pendingLoopLocateSec.store (cStart);
        }

        playHead.updatePosition (effectivePos);

        if (hostSamples >= 0)
            previewTimeInSamples.store (hostSamples);
    }
    else if (previewPlaying.load())
    {
        // Local ARA preview playback (triggered by Spacebar / ruler click inside RePitch or Melodyne!)
        int64_t posSamples = previewTimeInSamples.load();
        double posSec = static_cast<double> (posSamples) / sr;

        juce::AudioPlayHead::PositionInfo previewPos;
        previewPos.setIsPlaying (true);
        previewPos.setTimeInSamples (posSamples);
        previewPos.setTimeInSeconds (posSec);
        previewPos.setBpm (bpm);
        previewPos.setPpqPosition (posSec * (bpm / 60.0));
        previewPos.setTimeSignature (juce::AudioPlayHead::TimeSignature { currentTimeSigNum, currentTimeSigDen });

        if (previewCycleEnabled.load() && previewCycleDurationSec.load() > 0.05)
        {
            const double startSec = previewCycleStartSec.load();
            const double endSec = startSec + previewCycleDurationSec.load();
            previewPos.setIsLooping (true);
            previewPos.setLoopPoints (juce::AudioPlayHead::LoopPoints {
                startSec * (bpm / 60.0),
                endSec * (bpm / 60.0)
            });
        }

        playHead.updatePosition (previewPos);

        // Advance local preview playhead for next block
        int64_t nextSamples = posSamples + numSamples;
        if (previewCycleEnabled.load() && previewCycleDurationSec.load() > 0.05)
        {
            const int64_t cycleStart = static_cast<int64_t> (std::llround (previewCycleStartSec.load() * sr));
            const int64_t cycleEnd = static_cast<int64_t> (std::llround ((previewCycleStartSec.load() + previewCycleDurationSec.load()) * sr));
            if (nextSamples >= cycleEnd && cycleEnd > cycleStart)
                nextSamples = cycleStart;
        }
        previewTimeInSamples.store (nextSamples);
    }
    else if (usePreviewCursorWhenStopped.load())
    {
        // User clicked a cursor position or loop inside RePitch / Melodyne while Logic is stopped
        playHead.updatePosition (makeStoppedPositionInfo (bpm));
    }
    else
    {
        // Both stopped -> pass hostPosition, enriching with ARA cycle range so Melodyne draws the loop bar live!
        if (hostPosition.hasValue())
        {
            auto stoppedPos = *hostPosition;
            if (previewCycleEnabled.load() && previewCycleDurationSec.load() > 0.05 && ! stoppedPos.getIsLooping())
            {
                const double cStart = previewCycleStartSec.load();
                const double cEnd = cStart + previewCycleDurationSec.load();
                stoppedPos.setIsLooping (true);
                stoppedPos.setLoopPoints (juce::AudioPlayHead::LoopPoints {
                    cStart * (bpm / 60.0),
                    cEnd * (bpm / 60.0)
                });
            }
            playHead.updatePosition (stoppedPos);
        }
        else
        {
            playHead.updatePosition (makeStoppedPositionInfo (bpm));
        }
    }

    // If no audio source is attached yet, pass Logic's dry input straight through
    if (! hasActiveAudio.load())
        return false;

    const int hostChannels = buffer.getNumChannels();
    const int innerChannels = std::max (innerPlugin->getTotalNumInputChannels(),
                                        innerPlugin->getTotalNumOutputChannels());

    if (innerChannels <= 0 || numSamples <= 0)
        return false;

    // Clear input before ARA playback rendering so we only hear the tuned ARA output (no dry double-bleed)
    const auto tStart = juce::Time::getHighResolutionTicks();
    if (hostChannels == innerChannels)
    {
        buffer.clear();
        innerPlugin->processBlock (buffer, midiMessages);
    }
    else
    {
        // Channel count adaptation (e.g. Logic Mono track <-> Stereo VST3 ARA plugin) using pre-allocated buffer (zero malloc!)
        if (channelAdaptBuffer.getNumChannels() < innerChannels || channelAdaptBuffer.getNumSamples() < numSamples)
            return false;

        juce::AudioBuffer<float> adaptedView (channelAdaptBuffer.getArrayOfWritePointers(), innerChannels, numSamples);
        adaptedView.clear();
        innerPlugin->processBlock (adaptedView, midiMessages);

        for (int ch = 0; ch < hostChannels; ++ch)
        {
            const int srcCh = std::min (ch, innerChannels - 1);
            buffer.copyFrom (ch, 0, adaptedView, srcCh, 0, numSamples);
        }
    }

    const int64_t elapsedUs = static_cast<int64_t> (
        juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - tStart) * 1000000.0);
    diagBlockCount.fetch_add (1);
    diagLastBlockSize.store (numSamples);
    auto prevMax = diagMaxBlockUs.load();
    while (elapsedUs > prevMax && ! diagMaxBlockUs.compare_exchange_weak (prevMax, elapsedUs)) {}
    if (elapsedUs > 2000)
        diagOver2MsCount.fetch_add (1);

    return true;
}

void ARAHostEngine::saveStateToXml (juce::XmlElement& parentXml)
{
    const std::lock_guard<std::mutex> lock (configMutex);

    parentXml.setAttribute ("bpm", currentBpm);
    parentXml.setAttribute ("timeSigNum", currentTimeSigNum);
    parentXml.setAttribute ("timeSigDen", currentTimeSigDen);
    parentXml.setAttribute ("sharedMode", sharedDocumentMode.load());
    parentXml.setAttribute ("trackNumber", trackNumber.load());

    if (innerPlugin != nullptr)
    {
        if (auto descXml = loadedDescription.createXml())
        {
            auto* descContainer = parentXml.createNewChildElement ("HostedPlugin");
            descContainer->addChildElement (descXml.release());
        }

        juce::MemoryBlock pluginChunk;
        innerPlugin->getStateInformation (pluginChunk);
        if (pluginChunk.getSize() > 0)
        {
            auto* chunkEl = parentXml.createNewChildElement ("InnerPluginState");
            chunkEl->addTextElement (pluginChunk.toBase64Encoding());
        }
    }

    if (currentClip != nullptr && currentClip->isValid())
    {
        auto* clipEl = parentXml.createNewChildElement ("AudioClip");
        clipEl->setAttribute ("name", currentClip->name);
        clipEl->setAttribute ("filePath", currentClip->sourceFilePath);
        clipEl->setAttribute ("sampleRate", currentClip->sampleRate);
        clipEl->setAttribute ("startInPlaybackTime", currentClip->startInPlaybackTime);
        clipEl->setAttribute ("sourcePersistentID", currentClip->audioSourcePersistentID);
        clipEl->setAttribute ("modPersistentID", currentClip->audioModificationPersistentID);
        if (currentClip->trimLengthSamples > 0)
        {
            clipEl->setAttribute ("trimStartSample", juce::String (currentClip->trimStartSample));
            clipEl->setAttribute ("trimLengthSamples", juce::String (currentClip->trimLengthSamples));
        }

        // If audio was captured directly from Logic (no file on disk), embed it as 24-bit WAV
        if (currentClip->sourceFilePath.isEmpty())
        {
            juce::MemoryBlock wavBytes;
            {
                std::unique_ptr<juce::OutputStream> memStream = std::make_unique<juce::MemoryOutputStream> (wavBytes, false);
                juce::WavAudioFormat wavFormat;
                auto options = juce::AudioFormatWriterOptions()
                                   .withSampleRate (currentClip->sampleRate)
                                   .withNumChannels (currentClip->buffer.getNumChannels())
                                   .withBitsPerSample (24);
                if (auto writer = wavFormat.createWriterFor (memStream, options))
                {
                    writer->writeFromAudioSampleBuffer (currentClip->buffer, 0, currentClip->buffer.getNumSamples());
                }
            }

            if (wavBytes.getSize() > 0)
            {
                auto* embeddedEl = clipEl->createNewChildElement ("EmbeddedWav");
                embeddedEl->addTextElement (wavBytes.toBase64Encoding());
            }
        }
    }

    // Store full ARA2 document archive (all Melodyne / RePitch / VocAlign edits & multi-track links!)
    if (sharedDoc != nullptr && sharedDoc->documentController != nullptr && araContext != nullptr)
    {
        const std::lock_guard<std::mutex> docLock (sharedDoc->docMutex);
        if (sharedDoc->pendingRestoreArchive.getSize() > 0)
            sharedDoc->applyPendingArchiveRestoreLocked();
        auto& dc = sharedDoc->documentController->getDocumentController();
        juce::MemoryBlock archiveData;
        auto writerRef = ArchivingController::WriterConverter::toHostRef (&archiveData);

        bool stored = false;
        if (dc.supportsPartialPersistency())
        {
            std::vector<ARA::ARAAudioSourceRef> sourceRefs;
            std::vector<ARA::ARAAudioModificationRef> modRefs;
            for (const auto& [engPtr, refs] : sharedDoc->activeTrackRefs)
            {
                if (refs.sourceRef != nullptr)
                    sourceRefs.push_back (refs.sourceRef);
                if (refs.modRef != nullptr)
                    modRefs.push_back (refs.modRef);
            }

            ARA::ARAStoreObjectsFilter filter {};
            filter.structSize = ARA::kARAStoreObjectsFilterMinSize;
            filter.documentData = ARA::kARATrue;
            filter.audioSourceRefsCount = sourceRefs.size();
            filter.audioSourceRefs = sourceRefs.empty() ? nullptr : sourceRefs.data();
            filter.audioModificationRefsCount = modRefs.size();
            filter.audioModificationRefs = modRefs.empty() ? nullptr : modRefs.data();

            stored = dc.storeObjectsToArchive (writerRef, &filter);
            if (! stored || archiveData.getSize() == 0)
            {
                archiveData.reset();
                stored = dc.storeObjectsToArchive (writerRef, nullptr);
            }
        }
        else
        {
            stored = dc.storeDocumentToArchive (writerRef);
        }

        if (loadedDescription.name.containsIgnoreCase ("RePitch"))
            ipc::appendLog ("[Save] RePitch archive=" + juce::String (archiveData.getSize())
                            + " preserved=" + juce::String (preservedRestoredArchive.getSize())
                            + " edOpen=" + juce::String (editorOpenedSinceRestore.load() ? 1 : 0));

        // Safety net for RePitch: RePitch defers hydrating its restored AudioModification until
        // its editor view attaches ("Ara mode has been set"). If Logic saves BEFORE the user ever
        // opens the RePitch window, preserve the restored archive rather than overwriting with a 21 KB stub!
        if (loadedDescription.name.containsIgnoreCase ("RePitch")
            && ! editorOpenedSinceRestore.load()
            && preservedRestoredArchive.getSize() > archiveData.getSize())
        {
            auto* araEl = parentXml.createNewChildElement ("ARAArchive");
            araEl->setAttribute ("documentArchiveID",
                                 preservedRestoredDocID.isNotEmpty() ? preservedRestoredDocID : documentArchiveID);
            araEl->addTextElement (preservedRestoredArchive.toBase64Encoding());
        }
        else if (stored && archiveData.getSize() > 0)
        {
            auto* araEl = parentXml.createNewChildElement ("ARAArchive");
            araEl->setAttribute ("documentArchiveID", documentArchiveID);
            araEl->addTextElement (archiveData.toBase64Encoding());
        }
    }
}

bool ARAHostEngine::restoreStateFromXml (const juce::XmlElement& parentXml,
                                         double sampleRate,
                                         int blockSize,
                                         int numInputChannels,
                                         int numOutputChannels,
                                         juce::String& errorMessage)
{
    currentBpm = parentXml.getDoubleAttribute ("bpm", 120.0);
    currentTimeSigNum = parentXml.getIntAttribute ("timeSigNum", 4);
    currentTimeSigDen = parentXml.getIntAttribute ("timeSigDen", 4);
    sharedDocumentMode.store (parentXml.getBoolAttribute ("sharedMode", true));
    trackNumber.store (std::max (1, parentXml.getIntAttribute ("trackNumber", 1)));

    // 1. Load hosted plugin description
    if (auto* hostedContainer = parentXml.getChildByName ("HostedPlugin"))
    {
        if (auto* descEl = hostedContainer->getFirstChildElement())
        {
            juce::PluginDescription desc;
            if (desc.loadFromXml (*descEl))
            {
                if (! loadPlugin (desc, sampleRate, blockSize, numInputChannels, numOutputChannels, errorMessage))
                    return false;
            }
        }
    }

    // 2. Restore inner VST3 non-ARA state chunk (UI zoom, settings, etc.)
    if (auto* chunkEl = parentXml.getChildByName ("InnerPluginState"))
    {
        juce::MemoryBlock pluginChunk;
        if (pluginChunk.fromBase64Encoding (chunkEl->getAllSubText()) && pluginChunk.getSize() > 0)
        {
            const std::lock_guard<std::mutex> lock (configMutex);
            if (innerPlugin != nullptr)
                innerPlugin->setStateInformation (pluginChunk.getData(), static_cast<int> (pluginChunk.getSize()));
        }
    }

    // 3. Reconstruct AudioClipData (from disk file or embedded captured WAV)
    std::shared_ptr<AudioClipData> restoredClip;
    if (auto* clipEl = parentXml.getChildByName ("AudioClip"))
    {
        const auto filePath = clipEl->getStringAttribute ("filePath");
        const double startTime = clipEl->getDoubleAttribute ("startInPlaybackTime", 0.0);
        const auto clipName = clipEl->getStringAttribute ("name");
        const auto srcID = clipEl->getStringAttribute ("sourcePersistentID");
        const auto modID = clipEl->getStringAttribute ("modPersistentID");
        const int64_t trimStart = clipEl->hasAttribute ("trimStartSample")
                                      ? clipEl->getStringAttribute ("trimStartSample").getLargeIntValue()
                                      : -1;
        const int64_t trimLen = clipEl->hasAttribute ("trimLengthSamples")
                                    ? clipEl->getStringAttribute ("trimLengthSamples").getLargeIntValue()
                                    : -1;

        if (filePath.isNotEmpty() && juce::File (filePath).existsAsFile())
        {
            restoredClip = loadAudioFile (juce::File (filePath), startTime, errorMessage, false, trimStart, trimLen);
        }
        else if (auto* embeddedEl = clipEl->getChildByName ("EmbeddedWav"))
        {
            juce::MemoryBlock wavBytes;
            if (wavBytes.fromBase64Encoding (embeddedEl->getAllSubText()) && wavBytes.getSize() > 0)
            {
                auto memIn = std::make_unique<juce::MemoryInputStream> (wavBytes, false);
                juce::WavAudioFormat wavFormat;
                if (auto reader = std::unique_ptr<juce::AudioFormatReader> (wavFormat.createReaderFor (memIn.release(), true)))
                {
                    restoredClip = std::make_shared<AudioClipData>();
                    restoredClip->buffer.setSize (static_cast<int> (reader->numChannels),
                                                  static_cast<int> (reader->lengthInSamples));
                    reader->read (&restoredClip->buffer, 0, static_cast<int> (reader->lengthInSamples), 0, true, true);
                    restoredClip->sampleRate = reader->sampleRate;
                    restoredClip->startInPlaybackTime = startTime;
                }
            }
        }

        if (restoredClip != nullptr)
        {
            restoredClip->name = clipName;
            if (srcID.isNotEmpty())
                restoredClip->audioSourcePersistentID = srcID;
            if (modID.isNotEmpty())
                restoredClip->audioModificationPersistentID = modID;
        }
    }

    // 4. Restore ARA archive together with the AudioClip!
    juce::MemoryBlock araArchive;
    juce::String archiveDocID;
    if (auto* araEl = parentXml.getChildByName ("ARAArchive"))
    {
        archiveDocID = araEl->getStringAttribute ("documentArchiveID");
        araArchive.fromBase64Encoding (araEl->getAllSubText());
    }

    if (loadedDescription.name.containsIgnoreCase ("RePitch"))
        ipc::appendLog ("[Restore] RePitch XML: clip=" + juce::String (restoredClip != nullptr ? restoredClip->name : "(null)")
                        + " araBytes=" + juce::String (araArchive.getSize())
                        + " sr=" + juce::String (sampleRate, 0)
                        + " blk=" + juce::String (blockSize)
                        + " ch=" + juce::String (numInputChannels) + "/" + juce::String (numOutputChannels));

    if (restoredClip != nullptr)
    {
        return setAudioClip (std::move (restoredClip),
                             araArchive.getSize() > 0 ? &araArchive : nullptr,
                             archiveDocID);
    }

    return true;
}

} // namespace arabridge
