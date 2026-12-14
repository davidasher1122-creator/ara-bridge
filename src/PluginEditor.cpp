#include "PluginEditor.h"

namespace arabridge
{

namespace
{
    // Process-wide Shift+W multi-window target coordination (so only the active ARA Bridge window consumes Shift+W!)
    std::atomic<uint64_t> gNextEditorId { 1 };
    std::atomic<uint64_t> gActiveShiftWEditorId { 0 };
    std::atomic<juce::int64> gGlobalConsumedInboxSeq { 0 };
    std::atomic<int> gOpenEditorCount { 0 };

    juce::String formatTimeSeconds (double seconds)
    {
        if (seconds < 0.0)
            seconds = 0.0;
        const int mins = static_cast<int> (seconds / 60.0);
        const double rem = seconds - mins * 60.0;
        return juce::String::formatted ("%d:%05.2f", mins, rem);
    }

    juce::String shortPluginLabel (const juce::String& name)
    {
        if (name.containsIgnoreCase ("Melodyne"))   return "Melodyne";
        if (name.containsIgnoreCase ("RePitch"))    return "RePitch";
        if (name.containsIgnoreCase ("VocAlign"))   return "VocAlign 6";
        if (name.containsIgnoreCase ("ACE Bridge")) return "ACE ARA";
        return name.substring (0, 14);
    }
}

ARABridgeEditor::ARABridgeEditor (ARABridgeProcessor& p)
    : AudioProcessorEditor (&p),
      bridgeProcessor (p),
      editorInstanceId (gNextEditorId.fetch_add (1))
{
    setResizable (true, true);
    setResizeLimits (920, 500, 3840, 2160);

    // Ignore any stale inbox file written before this editor opened
    const auto initialSeq = ipc::readInboxAudioFile (lastInboxModTimeMs).seq;
    lastConsumedInboxSeq = initialSeq;
    juce::int64 prevGlobal = gGlobalConsumedInboxSeq.load();
    while (initialSeq > prevGlobal && ! gGlobalConsumedInboxSeq.compare_exchange_weak (prevGlobal, initialSeq)) {}

    claimShiftWTarget();
    gOpenEditorCount.fetch_add (1);
    ipc::touchEditorActiveHeartbeat (true);

    // Local preview / MMC Play-Stop toggle button
    playPreviewButton.onClick = [this]
    {
        auto& eng = bridgeProcessor.getEngine();
        if (eng.isMmcSyncEnabled() && ipc::isHelperAlive())
        {
            if (eng.isHostPlaying())
                ipc::sendMMCStop();
            else
                ipc::sendMMCPlay();
        }
        else
        {
            eng.setPreviewPlaying (! eng.isPreviewPlaying());
        }
        updateToolbarState();
    };
    addAndMakeVisible (playPreviewButton);

    // Load Audio File button
    loadFileButton.setTooltip ("Load vocal file (.wav/.aif/.caf) — or press Shift+W in Logic with Helper running!");
    loadFileButton.onClick = [this] { openAudioFileChooser(); };
    addAndMakeVisible (loadFileButton);

    // Align ARA clip start time to Logic Pro's current playhead
    alignPlayheadButton.setTooltip ("Move loaded ARA audio start to Logic Pro's current playhead position");
    alignPlayheadButton.onClick = [this]
    {
        bridgeProcessor.alignClipToPlayhead();
        updateToolbarState();
    };
    addAndMakeVisible (alignPlayheadButton);

    // Capture button (for offline Bounce-in-Place or real-time capture)
    captureButton.setTooltip ("Arm Capture -> run Logic 'Bounce in Place' for ~1s offline capture");
    captureButton.onClick = [this]
    {
        if (bridgeProcessor.isCaptureArmed() || bridgeProcessor.isActivelyCapturing())
            bridgeProcessor.setCaptureArmed (false);
        else
            bridgeProcessor.setCaptureArmed (true);
        updateToolbarState();
    };
    addAndMakeVisible (captureButton);

    // Add custom ARA2 VST3 plugin picker button (zero-dlopen until selected!)
    browseVST3Button.setTooltip ("Add & load any ARA2-compatible .vst3 plugin (SpectraLayers, Synthesizer V, Auto-Tune, etc.)");
    browseVST3Button.onClick = [this] { openVST3FileChooser(); };
    addAndMakeVisible (browseVST3Button);

    // Optional silence trim toggle (0.5s safety pad, preserves exact DAW timeline sync!)
    trimSilenceButton.setTooltip ("Trim leading/trailing silence (0.5s pad) on file load for faster RePitch/VocAlign analysis while keeping exact beat alignment");
    trimSilenceButton.setToggleState (bridgeProcessor.isTrimSilenceOnLoad(), juce::dontSendNotification);
    trimSilenceButton.onClick = [this]
    {
        bridgeProcessor.setTrimSilenceOnLoad (trimSilenceButton.getToggleState());
        updateToolbarState();
    };
    addAndMakeVisible (trimSilenceButton);

    // Dry monitor bypass toggle
    trimSilenceButton.setToggleState (bridgeProcessor.isTrimSilenceOnLoad(), juce::dontSendNotification);
    dryMonitorButton.setToggleState (bridgeProcessor.isMonitoringDry(), juce::dontSendNotification);
    dryMonitorButton.onClick = [this]
    {
        bridgeProcessor.setMonitorDry (dryMonitorButton.getToggleState());
        updateToolbarState();
    };
    addAndMakeVisible (dryMonitorButton);

    // MMC Logic transport sync toggle (disable anytime to give Logic 100% manual transport control)
    mmcSyncButton.setTooltip ("Forward Melodyne/RePitch cursor & Spacebar to Logic Pro via MMC");
    mmcSyncButton.setToggleState (bridgeProcessor.getEngine().isMmcSyncEnabled(), juce::dontSendNotification);
    mmcSyncButton.onClick = [this]
    {
        bridgeProcessor.getEngine().setMmcSyncEnabled (mmcSyncButton.getToggleState());
        updateToolbarState();
    };
    addAndMakeVisible (mmcSyncButton);

    // Multi-track Shared ARA Document Link toggle (VocAlign 6 Pro Guide+Dub / Melodyne Multi-track)
    sharedLinkButton.setTooltip ("Link tracks into ONE shared ARA document (for VocAlign 6 Pro Guide+Dub & Melodyne multi-track). Click to switch to Solo.");
    sharedLinkButton.onClick = [this]
    {
        const bool nextShared = ! bridgeProcessor.getEngine().isSharedDocumentMode();
        juce::String err;
        if (! bridgeProcessor.setSharedDocumentMode (nextShared, err))
            lastErrorText = err;
        else
            lastErrorText.clear();
        updateToolbarState();
        repaint();
    };
    addAndMakeVisible (sharedLinkButton);

    // Clear audio button
    clearButton.onClick = [this]
    {
        bridgeProcessor.clearAudio();
        updateToolbarState();
    };
    addAndMakeVisible (clearButton);

    // Helper status / launcher button (for Shift+W + CoreMIDI MMC playhead/Spacebar sync!)
    helperButton.setTooltip ("ARA Bridge Helper enables Shift+W instant loading & Logic MMC playhead/Spacebar sync");
    helperButton.onClick = [this] { launchHelperApp(); };
    addAndMakeVisible (helperButton);

    // Status label
    statusLabel.setJustificationType (juce::Justification::centredRight);
    statusLabel.setFont (juce::FontOptions (12.0f));
    statusLabel.setColour (juce::Label::textColourId, juce::Colour (0xffc8d1dc));
    addAndMakeVisible (statusLabel);

    // Stage 3: Shared Track Selection Bar (shown when VocAlign is loaded or >=2 tracks are linked)
    trackBarLabel.setText ("ARA Select:", juce::dontSendNotification);
    trackBarLabel.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    trackBarLabel.setColour (juce::Label::textColourId, juce::Colour (0xff9db1c7));
    addChildComponent (trackBarLabel);

    shiftWTargetButton.setTooltip ("Which ARA Bridge window receives Shift+W from Logic Pro");
    shiftWTargetButton.onClick = [this]
    {
        claimShiftWTarget();
        updateToolbarState();
    };
    addChildComponent (shiftWTargetButton);

    // Synchronous teardown BEFORE mutating ARA context; DEFERRED rebuild AFTER (gives Melodyne's Cocoa view 60ms to drain!)
    bridgeProcessor.onBeforeHostedMutation = [this]
    {
        jassert (juce::MessageManager::getInstance()->isThisTheMessageThread());
        hostedEditor.reset();
    };

    bridgeProcessor.onAfterHostedMutation = [this]
    {
        jassert (juce::MessageManager::getInstance()->isThisTheMessageThread());
        scheduleRebuildHostedEditor (60);
        updateToolbarState();
        repaint();
    };

    bridgeProcessor.onStateChanged = [this]
    {
        juce::Component::SafePointer<ARABridgeEditor> safeThis (this);
        juce::MessageManager::callAsync ([safeThis]
        {
            if (safeThis == nullptr)
                return;
            safeThis->updateToolbarState();
        });
    };

    buildPluginButtons();
    if (bridgeProcessor.getEngine().hasLoadedPlugin())
        scheduleRebuildHostedEditor (80);

    updateToolbarState();

    setSize (1180, 760);
    undoKeyForwarder = std::make_unique<ScopedUndoKeyForwarder> (*this);
    startTimerHz (5);
}

ARABridgeEditor::~ARABridgeEditor()
{
    stopTimer();
    undoKeyForwarder.reset();
    uint64_t expected = editorInstanceId;
    gActiveShiftWEditorId.compare_exchange_strong (expected, 0);
    if (gOpenEditorCount.fetch_sub (1) <= 1)
        ipc::clearEditorActiveHeartbeat();
    bridgeProcessor.onBeforeHostedMutation = nullptr;
    bridgeProcessor.onAfterHostedMutation = nullptr;
    bridgeProcessor.onStateChanged = nullptr;
    hostedEditor.reset();
}

void ARABridgeEditor::claimShiftWTarget() noexcept
{
    gActiveShiftWEditorId.store (editorInstanceId);
}

void ARABridgeEditor::mouseDown (const juce::MouseEvent&)
{
    claimShiftWTarget();
    updateToolbarState();
}

bool ARABridgeEditor::shouldShowTrackBar() const
{
    const auto& eng = bridgeProcessor.getEngine();
    if (! eng.isARABound())
        return false;

    if (eng.getSharedMemberCount() > 1)
        return true;

    return eng.getLoadedPluginDescription().name.containsIgnoreCase ("VocAlign");
}

int ARABridgeEditor::getHeaderHeight() const
{
    return kToolbarHeight + (shouldShowTrackBar() ? kTrackBarHeight : 0);
}

void ARABridgeEditor::rebuildTrackSelectButtons()
{
    auto tracks = bridgeProcessor.getEngine().getSharedTrackList();
    bool listChanged = (tracks.size() != cachedTrackList.size());
    if (! listChanged)
    {
        for (size_t i = 0; i < tracks.size(); ++i)
        {
            if (tracks[i].trackNumber != cachedTrackList[i].trackNumber
                || tracks[i].clipName != cachedTrackList[i].clipName
                || tracks[i].hasAudio != cachedTrackList[i].hasAudio)
            {
                listChanged = true;
                break;
            }
        }
    }

    const bool showBar = shouldShowTrackBar();
    const bool barVisChanged = (showBar != lastTrackBarVisible);

    if (listChanged)
    {
        cachedTrackList = std::move (tracks);
        trackSelectButtons.clear();

        for (const auto& t : cachedTrackList)
        {
            const juce::String shortClip = t.clipName.length() > 16
                ? (t.clipName.substring (0, 15) + "...")
                : t.clipName;
            auto* btn = new juce::TextButton ("T" + juce::String (t.trackNumber) + ": " + shortClip);
            btn->setTooltip ("Select T" + juce::String (t.trackNumber) + " (" + t.clipName
                             + ") as the active ARA region (then click Capture Guide or Capture Dub in VocAlign!)");
            btn->getProperties().set ("trackNum", t.trackNumber);
            const int tNum = t.trackNumber;
            btn->onClick = [this, tNum]
            {
                claimShiftWTarget();
                bridgeProcessor.getEngine().selectTrackInSharedDocument (tNum);
                updateToolbarState();
            };
            addChildComponent (btn);
            trackSelectButtons.add (btn);
        }
    }

    if (listChanged || barVisChanged)
    {
        lastTrackBarVisible = showBar;
        trackBarLabel.setVisible (showBar);
        shiftWTargetButton.setVisible (showBar);
        for (auto* btn : trackSelectButtons)
            btn->setVisible (showBar);
        resized();
        repaint();
    }

    const int selectedTrack = bridgeProcessor.getEngine().getSelectedTrackNumber();
    for (auto* btn : trackSelectButtons)
    {
        const int tNum = static_cast<int> (btn->getProperties()["trackNum"]);
        if (tNum == selectedTrack)
            btn->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff1f6feb));
        else
            btn->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff30363d));
    }

    const bool isTarget = (gActiveShiftWEditorId.load() == editorInstanceId);
    shiftWTargetButton.setButtonText (isTarget ? "Shift+W: THIS" : "Use for Shift+W");
    shiftWTargetButton.setColour (juce::TextButton::buttonColourId,
                                  isTarget ? juce::Colour (0xff238636) : juce::Colour (0xff484f58));
}

void ARABridgeEditor::buildPluginButtons()
{
    pluginButtons.clear();

    const auto& bundles = bridgeProcessor.getAvailableBundles();

    // Sort priority: Melodyne, RePitch, VocAlign first!
    juce::Array<int> orderedIndices;
    auto addMatching = [&] (const char* keyword)
    {
        for (int i = 0; i < bundles.size(); ++i)
            if (! orderedIndices.contains (i) && bundles.getReference (i).displayName.containsIgnoreCase (keyword))
                orderedIndices.add (i);
    };
    addMatching ("Melodyne");
    addMatching ("RePitch");
    addMatching ("VocAlign");
    for (int i = 0; i < bundles.size(); ++i)
        if (! orderedIndices.contains (i))
            orderedIndices.add (i);

    for (const int idx : orderedIndices)
    {
        const auto& c = bundles.getReference (idx);
        auto* btn = pluginButtons.add (new juce::TextButton (shortPluginLabel (c.displayName)));
        btn->setTooltip ("Load " + c.displayName + " in native ARA2 mode");
        btn->getProperties().set ("pluginIndex", idx);
        btn->onClick = [this, idx] { selectPluginByIndex (idx); };
        addAndMakeVisible (btn);
    }

    resized();
}

void ARABridgeEditor::selectPluginByIndex (int idx)
{
    claimShiftWTarget();
    const auto& bundles = bridgeProcessor.getAvailableBundles();
    if (idx < 0 || idx >= bundles.size())
        return;

    lastErrorText.clear();
    juce::String err;
    const bool ok = bridgeProcessor.loadARABundle (bundles.getReference (idx).bundleFile, err);
    if (! ok)
        lastErrorText = err;

    updateToolbarState();
    repaint();
}

void ARABridgeEditor::scheduleRebuildHostedEditor (int delayMs)
{
    const uint64_t token = ++pendingRebuildToken;
    juce::Component::SafePointer<ARABridgeEditor> safeThis (this);
    juce::Timer::callAfterDelay (delayMs, [safeThis, token]
    {
        if (safeThis != nullptr && safeThis->pendingRebuildToken == token)
            safeThis->rebuildHostedEditorNow();
    });
}

void ARABridgeEditor::rebuildHostedEditorNow()
{
    hostedEditor.reset();

    if (! bridgeProcessor.getEngine().hasLoadedPlugin())
        return;

    // Never attach Melodyne/RePitch/VocAlign IPlugView to an unshown, zero-sized ViewBridge NSView,
    // or BEFORE a pending multi-track ARA2 archive restore has finished (otherwise RePitch opens with invisible notes!)
    auto contentArea = getLocalBounds().withTrimmedTop (getHeaderHeight());
    if (! isShowing() || contentArea.getWidth() < 100 || contentArea.getHeight() < 100
        || bridgeProcessor.getEngine().hasPendingArchiveRestore())
    {
        scheduleRebuildHostedEditor (60);
        return;
    }

    hostedEditor = bridgeProcessor.getEngine().createHostedEditor();
    if (hostedEditor != nullptr)
    {
        // Set non-zero bounds BEFORE addAndMakeVisible so componentVisibilityChanged() gets a valid NSView frame!
        hostedEditor->setBounds (contentArea);
        addAndMakeVisible (hostedEditor.get());
        resized();

        juce::Component::SafePointer<ARABridgeEditor> safeThis (this);
        juce::Timer::callAfterDelay (60, [safeThis]
        {
            if (safeThis != nullptr)
                safeThis->bridgeProcessor.getEngine().notifyHostedEditorAttached();
        });
        // Second selection notify once slow-initializing UIs (VocAlign 6 Pro) finish building their editor view
        juce::Timer::callAfterDelay (300, [safeThis]
        {
            if (safeThis != nullptr)
                safeThis->bridgeProcessor.getEngine().notifyHostedEditorAttached();
        });
    }
}

void ARABridgeEditor::openAudioFileChooser()
{
    fileChooser = std::make_unique<juce::FileChooser> (
        "Select Vocal / Audio File for ARA",
        juce::File::getSpecialLocation (juce::File::userMusicDirectory),
        "*.wav;*.aif;*.aiff;*.caf;*.flac;*.mp3;*.m4a");

    const auto flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;
    fileChooser->launchAsync (flags, [this] (const juce::FileChooser& fc)
    {
        const auto file = fc.getResult();
        if (! file.existsAsFile())
            return;

        // Defer out of NSSavePanel's ViewBridge KVO stack before tearing down/rebuilding Melodyne's IPlugView!
        juce::Component::SafePointer<ARABridgeEditor> safeThis (this);
        juce::MessageManager::callAsync ([safeThis, file]
        {
            if (safeThis == nullptr)
                return;

            juce::String err;
            if (! safeThis->bridgeProcessor.loadAudioFile (file, err))
                safeThis->lastErrorText = err;
            else
                safeThis->lastErrorText.clear();

            safeThis->updateToolbarState();
            safeThis->repaint();
        });
    });
}

void ARABridgeEditor::openVST3FileChooser()
{
    fileChooser = std::make_unique<juce::FileChooser> (
        "Select ARA2 VST3 Plugin (.vst3)",
        juce::File ("/Library/Audio/Plug-Ins/VST3"),
        "*.vst3");

    const auto flags = juce::FileBrowserComponent::openMode
                       | juce::FileBrowserComponent::canSelectFiles
                       | juce::FileBrowserComponent::canSelectDirectories;
    fileChooser->launchAsync (flags, [this] (const juce::FileChooser& fc)
    {
        const auto bundle = fc.getResult();
        if (! bundle.exists() || ! bundle.hasFileExtension (".vst3"))
            return;

        juce::Component::SafePointer<ARABridgeEditor> safeThis (this);
        juce::MessageManager::callAsync ([safeThis, bundle]
        {
            if (safeThis == nullptr)
                return;

            juce::String err;
            if (! safeThis->bridgeProcessor.addAndLoadCustomARABundle (bundle, err))
                safeThis->lastErrorText = err;
            else
                safeThis->lastErrorText.clear();

            safeThis->buildPluginButtons();
            safeThis->resized();
            safeThis->updateToolbarState();
            safeThis->repaint();
        });
    });
}

void ARABridgeEditor::pollShiftWInbox()
{
    if (! isShowing())
        return;

    // If no active Shift+W target is claimed yet (e.g. previous window closed), claim it!
    uint64_t zero = 0;
    gActiveShiftWEditorId.compare_exchange_strong (zero, editorInstanceId);

    // Only the active/most-recently-focused ARA Bridge window consumes Shift+W!
    if (gActiveShiftWEditorId.load() != editorInstanceId)
        return;

    const auto entry = ipc::readInboxAudioFile (lastInboxModTimeMs);
    const auto globalSeq = gGlobalConsumedInboxSeq.load();
    if (entry.seq > lastConsumedInboxSeq && entry.seq > globalSeq && entry.file.existsAsFile())
    {
        lastConsumedInboxSeq = entry.seq;
        gGlobalConsumedInboxSeq.store (entry.seq);

        // If user hasn't picked a plugin yet, auto-load Melodyne (or first available plugin)
        if (! bridgeProcessor.getEngine().hasLoadedPlugin() && pluginButtons.size() > 0)
        {
            const int firstIdx = static_cast<int> (pluginButtons[0]->getProperties()["pluginIndex"]);
            selectPluginByIndex (firstIdx);
        }

        juce::String err;
        if (! bridgeProcessor.loadAudioFile (entry.file, err))
            lastErrorText = err;
        else
            lastErrorText.clear();

        updateToolbarState();
        repaint();
    }
}

void ARABridgeEditor::launchHelperApp()
{
    juce::File helperApp ("/Applications/ARA Bridge Helper.app");
    if (! helperApp.exists())
        helperApp = juce::File::getSpecialLocation (juce::File::userHomeDirectory)
                        .getChildFile ("Applications/ARA Bridge Helper.app");
    if (helperApp.exists())
        helperApp.startAsProcess();
}

void ARABridgeEditor::updateToolbarState()
{
    // Highlight whichever ARA plugin is currently loaded
    const auto loadedDesc = bridgeProcessor.getEngine().getLoadedPluginDescription();
    const bool hasLoaded = bridgeProcessor.getEngine().hasLoadedPlugin();
    const auto& bundles = bridgeProcessor.getAvailableBundles();

    for (auto* btn : pluginButtons)
    {
        const int idx = static_cast<int> (btn->getProperties()["pluginIndex"]);
        bool isCurrent = false;
        if (hasLoaded && idx >= 0 && idx < bundles.size())
        {
            isCurrent = (bundles.getReference (idx).bundleFile.getFullPathName() == loadedDesc.fileOrIdentifier);
        }

        if (isCurrent)
            btn->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff1f6feb));
        else
            btn->removeColour (juce::TextButton::buttonColourId);
    }

    const bool helperLive = ipc::isHelperAlive();
    helperButton.setButtonText (helperLive ? "Helper OK" : "Start Helper");
    if (helperLive)
        helperButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff238636));
    else
        helperButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff484f58));

    const bool playingNow = bridgeProcessor.getEngine().isPreviewPlaying() || bridgeProcessor.getEngine().isHostPlaying();
    playPreviewButton.setButtonText (playingNow ? "Stop" : "Play");
    if (playingNow)
        playPreviewButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff238636));
    else
        playPreviewButton.removeColour (juce::TextButton::buttonColourId);

    const bool armed = bridgeProcessor.isCaptureArmed();
    const bool capturing = bridgeProcessor.isActivelyCapturing();

    if (capturing)
    {
        captureButton.setButtonText (juce::String (bridgeProcessor.getCapturedSeconds(), 1) + "s Stop");
        captureButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xffd93838));
    }
    else if (armed)
    {
        captureButton.setButtonText ("Armed!");
        captureButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xffb85d19));
    }
    else
    {
        captureButton.setButtonText ("Capture");
        captureButton.removeColour (juce::TextButton::buttonColourId);
    }

    trimSilenceButton.setToggleState (bridgeProcessor.isTrimSilenceOnLoad(), juce::dontSendNotification);
    dryMonitorButton.setToggleState (bridgeProcessor.isMonitoringDry(), juce::dontSendNotification);

    const auto& engine = bridgeProcessor.getEngine();
    const bool isShared = engine.isSharedDocumentMode();
    const int memberCount = engine.getSharedMemberCount();

    if (isShared)
    {
        sharedLinkButton.setButtonText (memberCount > 0 ? ("Link (" + juce::String (memberCount) + ")") : "Link");
        if (memberCount > 1)
            sharedLinkButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff238636));
        else
            sharedLinkButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff1f6feb));
    }
    else
    {
        sharedLinkButton.setButtonText ("Solo");
        sharedLinkButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff484f58));
    }

    juce::String status;

    if (lastErrorText.isNotEmpty())
    {
        status = "Error: " + lastErrorText;
        statusLabel.setColour (juce::Label::textColourId, juce::Colour (0xffff7b7b));
    }
    else
    {
        statusLabel.setColour (juce::Label::textColourId,
                               engine.isARABound() ? juce::Colour (0xff7ee787) : juce::Colour (0xffc8d1dc));

        const juce::String trackPrefix = engine.isARABound()
            ? ("T" + juce::String (engine.getTrackNumber()) + " | ")
            : juce::String{};

        if (auto clip = engine.getAudioClip(); clip != nullptr && clip->isValid())
        {
            status = trackPrefix + clip->name + " (" + juce::String (clip->getDurationSeconds(), 1) + "s @ "
                     + formatTimeSeconds (clip->startInPlaybackTime) + ")";
        }
        else
        {
            status = trackPrefix + (engine.isARABound() ? "Press Shift+W in Logic or Load..." : "Pick a plugin");
        }

        const float progress = engine.getAnalysisProgress();
        if (engine.hasAudioClip() && progress < 0.99f)
            status += " | " + juce::String (static_cast<int> (progress * 100.0f)) + "%";

        status += " | " + juce::String (bridgeProcessor.getLastHostBpm(), 1) + " BPM";
    }

    statusLabel.setText (status, juce::dontSendNotification);
    rebuildTrackSelectButtons();
}

void ARABridgeEditor::timerCallback()
{
    if (isShowing())
        ipc::touchEditorActiveHeartbeat (false);
    pollShiftWInbox();
    updateToolbarState();
}

void ARABridgeEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff16191e));

    auto toolbarArea = getLocalBounds().removeFromTop (kToolbarHeight);
    g.setColour (juce::Colour (0xff21262e));
    g.fillRect (toolbarArea);

    g.setColour (juce::Colour (0xff343c47));
    g.drawLine (0.0f, static_cast<float> (kToolbarHeight - 1),
                static_cast<float> (getWidth()), static_cast<float> (kToolbarHeight - 1), 1.0f);

    const int headerH = getHeaderHeight();
    if (headerH > kToolbarHeight)
    {
        auto trackBarArea = juce::Rectangle<int> (0, kToolbarHeight, getWidth(), kTrackBarHeight);
        g.setColour (juce::Colour (0xff191e26));
        g.fillRect (trackBarArea);
        g.setColour (juce::Colour (0xff343c47));
        g.drawLine (0.0f, static_cast<float> (headerH - 1),
                    static_cast<float> (getWidth()), static_cast<float> (headerH - 1), 1.0f);
    }

    if (hostedEditor == nullptr)
    {
        auto contentArea = getLocalBounds().withTrimmedTop (headerH);
        g.setColour (juce::Colour (0xff8b949e));
        g.setFont (juce::FontOptions (15.5f));

        juce::String msg;
        if (lastErrorText.isNotEmpty())
        {
            msg = "Error:\n" + lastErrorText;
        }
        else if (bridgeProcessor.getEngine().hasLoadedPlugin())
        {
            msg = "Loading " + bridgeProcessor.getEngine().getLoadedPluginDescription().name + "...";
        }
        else
        {
            msg = "ARA Bridge (Native Apple Silicon ARA2 for Logic Pro)\n\n"
                  "1. Click Melodyne, RePitch, VocAlign 6, or '+ VST3' above.\n"
                  "2. Select a vocal region in Logic & press Shift+W to load it instantly.\n"
                  "3. Multi-track (VocAlign Guide+Dub / Melodyne stacks): put ARA Bridge on multiple tracks with 'Link' ON — they automatically share one ARA document!";
        }

        g.drawFittedText (msg, contentArea.reduced (40), juce::Justification::centred, 6);
    }
}

void ARABridgeEditor::resized()
{
    auto area = getLocalBounds();
    auto toolbar = area.removeFromTop (kToolbarHeight).reduced (8, 9);

    const int pluginBtnW = (pluginButtons.size() > 4) ? 72 : 80;
    for (auto* btn : pluginButtons)
    {
        btn->setBounds (toolbar.removeFromLeft (pluginBtnW));
        toolbar.removeFromLeft (3);
    }

    browseVST3Button.setBounds (toolbar.removeFromLeft (54));
    toolbar.removeFromLeft (6);

    loadFileButton.setBounds (toolbar.removeFromLeft (62));
    toolbar.removeFromLeft (3);

    alignPlayheadButton.setBounds (toolbar.removeFromLeft (78));
    toolbar.removeFromLeft (3);

    playPreviewButton.setBounds (toolbar.removeFromLeft (46));
    toolbar.removeFromLeft (3);

    captureButton.setBounds (toolbar.removeFromLeft (64));
    toolbar.removeFromLeft (3);

    trimSilenceButton.setBounds (toolbar.removeFromLeft (50));
    toolbar.removeFromLeft (2);

    dryMonitorButton.setBounds (toolbar.removeFromLeft (44));
    toolbar.removeFromLeft (2);

    mmcSyncButton.setBounds (toolbar.removeFromLeft (50));
    toolbar.removeFromLeft (3);

    sharedLinkButton.setBounds (toolbar.removeFromLeft (60));
    toolbar.removeFromLeft (3);

    clearButton.setBounds (toolbar.removeFromLeft (44));
    toolbar.removeFromLeft (5);

    helperButton.setBounds (toolbar.removeFromLeft (78));
    toolbar.removeFromLeft (6);

    statusLabel.setBounds (toolbar);

    if (shouldShowTrackBar())
    {
        auto trackBar = area.removeFromTop (kTrackBarHeight).reduced (8, 4);
        trackBarLabel.setBounds (trackBar.removeFromLeft (80));
        trackBar.removeFromLeft (4);

        shiftWTargetButton.setBounds (trackBar.removeFromRight (118));
        trackBar.removeFromRight (8);

        for (auto* btn : trackSelectButtons)
        {
            const int w = std::min (150, std::max (86, trackBar.getWidth()));
            if (w >= 70)
            {
                btn->setBounds (trackBar.removeFromLeft (w));
                trackBar.removeFromLeft (4);
            }
        }
    }

    if (hostedEditor != nullptr)
        hostedEditor->setBounds (area);
}

bool ARABridgeEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    if (files.size() != 1)
        return false;

    const auto f = files[0].toLowerCase();
    return f.endsWith (".wav") || f.endsWith (".aif") || f.endsWith (".aiff")
           || f.endsWith (".caf") || f.endsWith (".flac") || f.endsWith (".mp3") || f.endsWith (".m4a");
}

void ARABridgeEditor::filesDropped (const juce::StringArray& files, int, int)
{
    if (files.isEmpty())
        return;

    const juce::File droppedFile (files[0]);
    juce::Component::SafePointer<ARABridgeEditor> safeThis (this);
    juce::MessageManager::callAsync ([safeThis, droppedFile]
    {
        if (safeThis == nullptr)
            return;

        juce::String err;
        if (! safeThis->bridgeProcessor.loadAudioFile (droppedFile, err))
            safeThis->lastErrorText = err;
        else
            safeThis->lastErrorText.clear();

        safeThis->updateToolbarState();
        safeThis->repaint();
    });
}

bool ARABridgeEditor::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::spaceKey && bridgeProcessor.getEngine().hasAudioClip())
    {
        auto& eng = bridgeProcessor.getEngine();
        if (eng.isMmcSyncEnabled() && ipc::isHelperAlive())
        {
            if (eng.isHostPlaying())
                ipc::sendMMCStop();
            else
                ipc::sendMMCPlay();
        }
        else
        {
            eng.setPreviewPlaying (! eng.isPreviewPlaying());
        }
        updateToolbarState();
        return true;
    }

    return false;
}

} // namespace arabridge
