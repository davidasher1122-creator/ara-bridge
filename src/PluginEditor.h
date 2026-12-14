#pragma once

#include "PluginProcessor.h"
#include "TransportBridge.h"
#include "MacKeyForwarder.h"

#include <JuceHeader.h>
#include <memory>

namespace arabridge
{

class ARABridgeEditor final : public juce::AudioProcessorEditor,
                              public juce::FileDragAndDropTarget,
                              private juce::Timer
{
public:
    explicit ARABridgeEditor (ARABridgeProcessor& processor);
    ~ARABridgeEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;
    bool keyPressed (const juce::KeyPress& key) override;
    void mouseDown (const juce::MouseEvent& event) override;

private:
    void timerCallback() override;
    void claimShiftWTarget() noexcept;
    void rebuildTrackSelectButtons();
    bool shouldShowTrackBar() const;
    int getHeaderHeight() const;
    void buildPluginButtons();
    void selectPluginByIndex (int idx);
    void scheduleRebuildHostedEditor (int delayMs = 60);
    void rebuildHostedEditorNow();
    void updateToolbarState();
    void openAudioFileChooser();
    void openVST3FileChooser();
    void pollShiftWInbox();
    void launchHelperApp();

    ARABridgeProcessor& bridgeProcessor;

    // Direct one-click ARA plugin buttons (zero ViewBridge PopupMenu issues!)
    juce::OwnedArray<juce::TextButton> pluginButtons;
    juce::TextButton browseVST3Button { "+ VST3" };

    // Action buttons
    juce::TextButton playPreviewButton { "Play" };
    juce::TextButton loadFileButton { "Load..." };
    juce::TextButton alignPlayheadButton { "@ Playhead" };
    juce::TextButton captureButton { "Capture" };
    juce::ToggleButton trimSilenceButton { "Trim" };
    juce::ToggleButton dryMonitorButton { "Dry" };
    juce::ToggleButton mmcSyncButton { "MMC" };
    juce::TextButton sharedLinkButton { "Link" };
    juce::TextButton clearButton { "Clear" };
    juce::TextButton helperButton { "Start Helper" };
    juce::Label statusLabel;

    // Stage 3: Shared Track ARA Selection Bar (for VocAlign Capture Guide/Dub & Melodyne multi-track!)
    juce::Label trackBarLabel;
    juce::OwnedArray<juce::TextButton> trackSelectButtons;
    juce::TextButton shiftWTargetButton { "Shift+W Target" };
    std::vector<SharedTrackInfo> cachedTrackList;
    bool lastTrackBarVisible = false;

    // Embedded VST3 plugin editor (Melodyne / RePitch / VocAlign)
    std::unique_ptr<juce::AudioProcessorEditor> hostedEditor;
    juce::String lastErrorText;
    juce::int64 lastConsumedInboxSeq = 0;
    juce::int64 lastInboxModTimeMs = -1;
    uint64_t pendingRebuildToken = 0;
    uint64_t editorInstanceId = 0;

    // Async file chooser (must stay alive while open)
    std::unique_ptr<juce::FileChooser> fileChooser;

    // Forwards Ctrl+Z / Ctrl+Shift+Z -> Cmd+Z / Cmd+Shift+Z into hosted ARA plugin view
    std::unique_ptr<ScopedUndoKeyForwarder> undoKeyForwarder;

    static constexpr int kToolbarHeight = 52;
    static constexpr int kTrackBarHeight = 32;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ARABridgeEditor)
};

} // namespace arabridge
