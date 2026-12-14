#include "TransportBridge.h"
#include "HelperMenuBar.h"
#include <JuceHeader.h>

#if JUCE_MAC
 #include <objc/objc-runtime.h>
#endif

namespace
{

class UdpMmcServer final : public juce::Thread
{
public:
    explicit UdpMmcServer (std::function<void (const juce::String&)> onLogIn)
        : juce::Thread ("ARABridgeHelperUDP"),
          onLog (std::move (onLogIn))
    {
        midiOut = juce::MidiOutput::createNewDevice ("ARA Bridge Transport");
        if (midiOut != nullptr)
            log ("Created virtual CoreMIDI port: 'ARA Bridge Transport'");
        else
            log ("WARNING: Could not create virtual CoreMIDI port");

        if (socket.bindToPort (arabridge::ipc::kHelperUdpPort, "127.0.0.1"))
        {
            log ("Listening on UDP 127.0.0.1:" + juce::String (arabridge::ipc::kHelperUdpPort));
            startThread();
        }
        else
        {
            log ("ERROR: Could not bind UDP port " + juce::String (arabridge::ipc::kHelperUdpPort));
        }
    }

    ~UdpMmcServer() override
    {
        signalThreadShouldExit();
        socket.shutdown();
        stopThread (1500);
        midiOut.reset();
    }

    bool isMidiReady() const noexcept { return midiOut != nullptr; }

    void setFrameRateFps (int fps) noexcept { configuredFps.store (fps); }
    int getFrameRateFps() const noexcept    { return configuredFps.load(); }

    void sendPlay()
    {
        if (midiOut != nullptr)
        {
            midiOut->sendMessageNow (arabridge::ipc::makeMMCPlayMessage());
            log ("MMC -> PLAY");
        }
    }

    void sendStop()
    {
        if (midiOut != nullptr)
        {
            midiOut->sendMessageNow (arabridge::ipc::makeMMCStopMessage());
            log ("MMC -> STOP");
        }
    }

    void sendLocate (double seconds)
    {
        if (midiOut != nullptr)
        {
            const int fps = configuredFps.load();
            midiOut->sendMessageNow (arabridge::ipc::makeMMCLocateMessage (seconds, fps));
            log ("MMC -> LOCATE " + juce::String (seconds, 3) + "s (" + juce::String (fps) + " fps)");
        }
    }

    // Clean atomic loop re-cue: STOP -> Locate while stopped -> PLAY so Logic doesn't roll past loop start while re-buffering!
    void sendLoopWrap (double startSeconds)
    {
        if (midiOut == nullptr)
            return;

        const int fps = configuredFps.load();
        midiOut->sendMessageNow (arabridge::ipc::makeMMCStopMessage());
        juce::Thread::sleep (18);
        midiOut->sendMessageNow (arabridge::ipc::makeMMCLocateMessage (startSeconds, fps));
        juce::Thread::sleep (28);
        midiOut->sendMessageNow (arabridge::ipc::makeMMCPlayMessage());
        log ("MMC -> LOOP WRAP to " + juce::String (startSeconds, 3) + "s (" + juce::String (fps) + " fps)");
    }

private:
    void run() override
    {
        char buf[512];
        while (! threadShouldExit())
        {
            if (socket.waitUntilReady (true, 200) <= 0)
                continue;

            juce::String senderIP;
            int senderPort = 0;
            const int bytesRead = socket.read (buf, static_cast<int> (sizeof (buf) - 1), false, senderIP, senderPort);
            if (bytesRead <= 0)
                continue;

            buf[bytesRead] = '\0';
            const juce::String cmd = juce::String::fromUTF8 (buf, bytesRead).trim();

            if (cmd == "PLAY")
            {
                sendPlay();
            }
            else if (cmd == "STOP")
            {
                sendStop();
            }
            else if (cmd.startsWith ("LOCATE "))
            {
                auto tokens = juce::StringArray::fromTokens (cmd, " ", "");
                const double sec = tokens.size() >= 2 ? tokens[1].getDoubleValue() : 0.0;
                sendLocate (sec);
            }
            else if (cmd.startsWith ("LOOP "))
            {
                auto tokens = juce::StringArray::fromTokens (cmd, " ", "");
                const double sec = tokens.size() >= 2 ? tokens[1].getDoubleValue() : 0.0;
                sendLoopWrap (sec);
            }
        }
    }

    void log (const juce::String& msg)
    {
        if (onLog)
            juce::MessageManager::callAsync ([cb = onLog, msg] { cb (msg); });
    }

    std::atomic<int> configuredFps { 25 }; // Logic Pro factory default SMPTE rate = 25 fps
    std::unique_ptr<juce::MidiOutput> midiOut;
    juce::DatagramSocket socket { false };
    std::function<void (const juce::String&)> onLog;
};

//==============================================================================
class HelperMainComponent final : public juce::Component,
                                  private juce::Timer
{
public:
    HelperMainComponent()
    {
        titleLabel.setText ("ARA Bridge Helper", juce::dontSendNotification);
        titleLabel.setFont (juce::FontOptions (18.0f, juce::Font::bold));
        titleLabel.setColour (juce::Label::textColourId, juce::Colours::white);
        addAndMakeVisible (titleLabel);

        infoLabel.setText (
            "1. Logic Pro -> Settings -> Audio -> Audio File Editor -> External Sample Editor: select 'ARA Bridge Helper.app'\n"
            "   (Shift+W routes to ARA Bridge when its window is open, or automatically forwards to your Fallback Editor below!)\n"
            "2. Logic Pro -> File -> Project Settings -> Synchronization -> MIDI -> enable 'Listen to MMC Input'\n"
            "   (Runs quietly in the macOS top Menu Bar. Closing this window hides it; use the 'ARA' Menu Bar icon to reopen or Quit.)",
            juce::dontSendNotification);
        infoLabel.setFont (juce::FontOptions (12.0f));
        infoLabel.setColour (juce::Label::textColourId, juce::Colour (0xffb6c2cf));
        addAndMakeVisible (infoLabel);

        fallbackTitleLabel.setText ("Fallback Editor:", juce::dontSendNotification);
        fallbackTitleLabel.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        fallbackTitleLabel.setColour (juce::Label::textColourId, juce::Colour (0xffc9d1d9));
        addAndMakeVisible (fallbackTitleLabel);

        fallbackValueLabel.setFont (juce::FontOptions (12.0f));
        fallbackValueLabel.setColour (juce::Label::textColourId, juce::Colour (0xff79c0ff));
        fallbackValueLabel.setColour (juce::Label::backgroundColourId, juce::Colour (0xff0e1116));
        fallbackValueLabel.setColour (juce::Label::outlineColourId, juce::Colour (0xff30363d));
        fallbackValueLabel.setJustificationType (juce::Justification::centredLeft);
        addAndMakeVisible (fallbackValueLabel);

        chooseFallbackBtn.onClick = [this] { chooseFallbackEditorApp(); };
        clearFallbackBtn.onClick = [this]
        {
            fallbackEditorApp = juce::File();
            fallbackExplicitlyCleared = true;
            saveSettings();
            updateFallbackUI();
            appendLogLine ("Cleared Fallback Editor (Shift+W will always route to ARA Bridge)");
        };
        addAndMakeVisible (chooseFallbackBtn);
        addAndMakeVisible (clearFallbackBtn);

        routeStatusLabel.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        routeStatusLabel.setJustificationType (juce::Justification::centredLeft);
        addAndMakeVisible (routeStatusLabel);

        testPlayBtn.onClick = [this] { if (server) server->sendPlay(); };
        testStopBtn.onClick = [this] { if (server) server->sendStop(); };
        testLocBtn.onClick  = [this] { if (server) server->sendLocate (0.0); };
        exportDebugBtn.onClick = [this] { exportDebugReport(); };
        addAndMakeVisible (testPlayBtn);
        addAndMakeVisible (testStopBtn);
        addAndMakeVisible (testLocBtn);
        addAndMakeVisible (exportDebugBtn);

        fpsSelector.addItem ("25 fps (Logic Default)", 25);
        fpsSelector.addItem ("24 fps", 24);
        fpsSelector.addItem ("29.97 fps (Drop)", 29);
        fpsSelector.addItem ("30 fps", 30);
        fpsSelector.setSelectedId (25, juce::dontSendNotification);
        fpsSelector.onChange = [this]
        {
            if (server != nullptr)
            {
                const int fps = fpsSelector.getSelectedId();
                server->setFrameRateFps (fps > 0 ? fps : 25);
                saveSettings();
                appendLogLine ("Set MMC frame rate to " + juce::String (fps) + " fps");
            }
        };
        addAndMakeVisible (fpsSelector);

        logBox.setMultiLine (true);
        logBox.setReadOnly (true);
        logBox.setScrollbarsShown (true);
        logBox.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff0e1116));
        logBox.setColour (juce::TextEditor::textColourId, juce::Colour (0xff7ee787));
        logBox.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 11.5f, juce::Font::plain));
        addAndMakeVisible (logBox);

        server = std::make_unique<UdpMmcServer> ([this] (const juce::String& line) { appendLogLine (line); });

        loadSettings();
        updateFallbackUI();

        writeHeartbeat();
        startTimer (1000);
        setSize (680, 390);
    }

    ~HelperMainComponent() override
    {
        stopTimer();
        server.reset();
        arabridge::ipc::getHelperHeartbeatFile().deleteFile();
    }

    void handleIncomingAudioFile (const juce::File& file)
    {
        if (! file.existsAsFile())
            return;

        const bool araWindowOpen = arabridge::ipc::isAnyARABridgeEditorActive();
        const bool hasFallback = fallbackEditorApp.exists();

        if (araWindowOpen || ! hasFallback)
        {
            arabridge::ipc::writeInboxAudioFile (file);
            appendLogLine ("Shift+W -> ARA Bridge: " + file.getFileName());
            return;
        }

        // Smart pass-through: no ARA Bridge window is open -> forward straight to Fallback Editor (e.g. iZotope RX)!
        juce::ChildProcess launcher;
        const juce::StringArray cmd {
            "/usr/bin/open",
            "-a",
            fallbackEditorApp.getFullPathName(),
            file.getFullPathName()
        };
        const bool launched = launcher.start (cmd);
        const auto appName = fallbackEditorApp.getFileNameWithoutExtension();

        if (launched)
        {
            appendLogLine ("Shift+W -> Fallback (" + appName + "): " + file.getFileName());
            arabridge::ipc::appendLog ("Shift+W -> Fallback (" + appName + "): " + file.getFullPathName());
        }
        else
        {
            appendLogLine ("WARNING: Failed launching " + appName + " — falling back to ARA Bridge inbox");
            arabridge::ipc::writeInboxAudioFile (file);
        }
    }

    juce::String getRouteSummaryText() const
    {
        if (arabridge::ipc::isAnyARABridgeEditorActive())
            return "Shift+W -> ARA Bridge (Window Open)";
        if (fallbackEditorApp.exists())
            return "Shift+W -> " + fallbackEditorApp.getFileNameWithoutExtension();
        return "Shift+W -> ARA Bridge";
    }

    void sendTestPlay() { if (server != nullptr) server->sendPlay(); }
    void sendTestStop() { if (server != nullptr) server->sendStop(); }

    void exportDebugReport()
    {
        const auto homeDir = juce::File::getSpecialLocation (juce::File::userHomeDirectory);
        const auto homePath = homeDir.getFullPathName();
        auto scrub = [&] (const juce::String& s)
        {
            return s.replace (homePath, "~");
        };

        juce::StringArray lines;
        lines.add ("========================================");
        lines.add ("  ARA Bridge Debug Report (v0.4.0)");
        lines.add ("========================================");
        lines.add ("Generated: " + juce::Time::getCurrentTime().toISO8601 (true));
        lines.add ("OS: " + juce::SystemStats::getOperatingSystemName());
        lines.add ("CPU: " + juce::SystemStats::getCpuModel()
                   + " (" + juce::String (juce::SystemStats::getNumCpus()) + " cores)");
        lines.add ("RAM: " + juce::String (juce::SystemStats::getMemorySizeInMegabytes()) + " MB");

        // Logic Pro version from Info.plist
        juce::File logicPlist ("/Applications/Logic Pro.app/Contents/Info.plist");
        if (logicPlist.existsAsFile())
        {
            juce::ChildProcess p;
            if (p.start (juce::StringArray { "/usr/bin/defaults", "read", logicPlist.getFullPathName(), "CFBundleShortVersionString" }))
            {
                const auto ver = p.readAllProcessOutput().trim();
                lines.add ("Logic Pro: " + (ver.isNotEmpty() ? ver : "(unknown)"));
            }
        }
        else
        {
            lines.add ("Logic Pro: (not found at /Applications/Logic Pro.app)");
        }

        // Installed component check
        const auto auComp = homeDir.getChildFile ("Library/Audio/Plug-Ins/Components/ARA Bridge.component");
        lines.add ("AU Component: " + juce::String (auComp.exists() ? "INSTALLED" : "MISSING")
                   + (auComp.exists() ? (" (" + auComp.getLastModificationTime().toISO8601 (true) + ")") : ""));
        lines.add ("Helper MIDI Ready: " + juce::String (server != nullptr && server->isMidiReady() ? "YES" : "NO"));
        lines.add ("MMC FPS: " + juce::String (server != nullptr ? server->getFrameRateFps() : 25));
        lines.add ("Fallback Editor: " + (fallbackEditorApp.exists() ? fallbackEditorApp.getFileName() : "(none)"));
        lines.add ("Current Route: " + getRouteSummaryText());

        // Installed ARA-like VST3 bundles (filenames only, zero dlopen)
        lines.add ("");
        lines.add ("--- Discovered ARA VST3 Bundles ---");
        const juce::StringArray vstDirs {
            "/Library/Audio/Plug-Ins/VST3",
            homeDir.getChildFile ("Library/Audio/Plug-Ins/VST3").getFullPathName()
        };
        const juce::StringArray kws {
            "melodyne", "repitch", "vocalign", "synchro", "auto-tune", "autotune",
            "spectralayers", "synthesizer v", "dreamtonics", "ripx", "acoustica", "waves tune",
            "vocaloid", "voiceai", " ara", "_ara", "-ara"
        };
        for (const auto& dp : vstDirs)
        {
            juce::File d (dp);
            if (! d.isDirectory())
                continue;
            for (const auto& entry : juce::RangedDirectoryIterator (d, false, "*", juce::File::findDirectories))
            {
                auto checkBundle = [&] (const juce::File& b)
                {
                    if (! b.hasFileExtension (".vst3"))
                        return;
                    const auto lower = b.getFileName().toLowerCase();
                    for (const auto& kw : kws)
                    {
                        if (lower.contains (kw))
                        {
                            lines.add ("  - " + b.getFileName());
                            break;
                        }
                    }
                };
                if (entry.getFile().hasFileExtension (".vst3"))
                    checkBundle (entry.getFile());
                else
                    for (const auto& sub : juce::RangedDirectoryIterator (entry.getFile(), false, "*.vst3", juce::File::findDirectories))
                        checkBundle (sub.getFile());
            }
        }

        // Recent DiagnosticReports matching AUHostingService / ARABridge (filenames + timestamps only)
        lines.add ("");
        lines.add ("--- Recent Related Crash Reports (~/Library/Logs/DiagnosticReports) ---");
        const auto diagDir = homeDir.getChildFile ("Library/Logs/DiagnosticReports");
        int crashCount = 0;
        if (diagDir.isDirectory())
        {
            for (const auto& entry : juce::RangedDirectoryIterator (diagDir, false, "*", juce::File::findFiles))
            {
                const auto name = entry.getFile().getFileName();
                if (name.containsIgnoreCase ("AUHostingService") || name.containsIgnoreCase ("ARABridge"))
                {
                    lines.add ("  - " + name + " (" + entry.getFile().getLastModificationTime().toISO8601 (true) + ")");
                    if (++crashCount >= 10)
                        break;
                }
            }
        }
        if (crashCount == 0)
            lines.add ("  (none)");

        // Last 150 lines of ~/Library/Logs/ARABridge.log (privacy-scrubbed!)
        lines.add ("");
        lines.add ("--- ARABridge.log (last 150 lines) ---");
        const auto logFile = arabridge::ipc::getLogFile();
        if (logFile.existsAsFile())
        {
            juce::StringArray logLines;
            logFile.readLines (logLines);
            const int startIdx = std::max (0, logLines.size() - 150);
            for (int i = startIdx; i < logLines.size(); ++i)
                lines.add (scrub (logLines[i]));
        }
        else
        {
            lines.add ("  (no log file yet)");
        }

        // Helper in-memory session log
        lines.add ("");
        lines.add ("--- Helper Session Log ---");
        lines.add (scrub (logBox.getText().trim()));

        const auto stamp = juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S");
        const auto desktop = juce::File::getSpecialLocation (juce::File::userDesktopDirectory);
        const auto outFile = desktop.getChildFile ("ARABridge-Debug-Report-" + stamp + ".txt");

        if (outFile.replaceWithText (lines.joinIntoString ("\n") + "\n"))
        {
            appendLogLine ("Exported Debug Report -> ~/Desktop/" + outFile.getFileName());
            outFile.revealToUser();
        }
        else
        {
            appendLogLine ("ERROR: Could not write Debug Report to Desktop");
        }
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff161b22));
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (14);
        titleLabel.setBounds (area.removeFromTop (28));
        area.removeFromTop (4);
        infoLabel.setBounds (area.removeFromTop (72));
        area.removeFromTop (8);

        auto fbRow = area.removeFromTop (28);
        fallbackTitleLabel.setBounds (fbRow.removeFromLeft (106));
        fbRow.removeFromLeft (4);
        clearFallbackBtn.setBounds (fbRow.removeFromRight (56));
        fbRow.removeFromRight (6);
        chooseFallbackBtn.setBounds (fbRow.removeFromRight (102));
        fbRow.removeFromRight (6);
        fallbackValueLabel.setBounds (fbRow);

        area.removeFromTop (6);
        routeStatusLabel.setBounds (area.removeFromTop (22));
        area.removeFromTop (8);

        auto btnRow = area.removeFromTop (30);
        testPlayBtn.setBounds (btnRow.removeFromLeft (96));
        btnRow.removeFromLeft (5);
        testStopBtn.setBounds (btnRow.removeFromLeft (96));
        btnRow.removeFromLeft (5);
        testLocBtn.setBounds (btnRow.removeFromLeft (112));
        btnRow.removeFromLeft (5);
        exportDebugBtn.setBounds (btnRow.removeFromRight (142));
        btnRow.removeFromRight (6);
        fpsSelector.setBounds (btnRow);

        area.removeFromTop (8);
        logBox.setBounds (area);
    }

private:
    void timerCallback() override
    {
        writeHeartbeat();
        updateFallbackUI();
    }

    static juce::File autoDetectDefaultFallbackEditor()
    {
        juce::File appsDir ("/Applications");
        if (! appsDir.isDirectory())
            return {};

        // Prefer the newest iZotope RX Audio Editor (e.g. "iZotope RX 12 Audio Editor.app" > "iZotope RX 11..." > "iZotope RX Audio Editor.app")
        juce::Array<juce::File> rxApps;
        for (const auto& entry : juce::RangedDirectoryIterator (appsDir, false, "*.app", juce::File::findDirectories))
        {
            const auto f = entry.getFile();
            const auto lower = f.getFileName().toLowerCase();
            if (lower.contains ("izotope rx") && lower.contains ("audio editor"))
                rxApps.add (f);
        }

        if (rxApps.isEmpty())
            return {};

        // Extract numeric version if present so RX 12 beats RX 9 / unversioned
        auto versionScore = [] (const juce::File& f) -> int
        {
            const auto name = f.getFileName();
            int best = 0;
            juce::String digits;
            for (int i = 0; i < name.length(); ++i)
            {
                const auto ch = name[i];
                if (juce::CharacterFunctions::isDigit (ch))
                    digits += ch;
                else if (digits.isNotEmpty())
                {
                    best = std::max (best, digits.getIntValue());
                    digits.clear();
                }
            }
            if (digits.isNotEmpty())
                best = std::max (best, digits.getIntValue());
            return best;
        };

        juce::File best = rxApps.getReference (0);
        int bestVer = versionScore (best);
        for (const auto& f : rxApps)
        {
            const int v = versionScore (f);
            if (v > bestVer)
            {
                best = f;
                bestVer = v;
            }
        }
        return best;
    }

    void loadSettings()
    {
        const auto f = arabridge::ipc::getHelperSettingsFile();
        bool loadedXml = false;

        if (f.existsAsFile())
        {
            if (auto xml = juce::XmlDocument::parse (f))
            {
                if (xml->hasTagName ("ARABridgeHelperSettings"))
                {
                    loadedXml = true;
                    const int fps = xml->getIntAttribute ("fps", 25);
                    fpsSelector.setSelectedId (fps, juce::dontSendNotification);
                    if (server != nullptr)
                        server->setFrameRateFps (fps > 0 ? fps : 25);

                    fallbackExplicitlyCleared = xml->getBoolAttribute ("fallbackCleared", false);
                    const auto fbPath = xml->getStringAttribute ("fallbackEditorPath");
                    if (fbPath.isNotEmpty())
                        fallbackEditorApp = juce::File (fbPath);
                }
            }
        }

        if (! loadedXml || (! fallbackExplicitlyCleared && ! fallbackEditorApp.exists()))
        {
            const auto detected = autoDetectDefaultFallbackEditor();
            if (detected.exists())
            {
                fallbackEditorApp = detected;
                saveSettings();
                appendLogLine ("Auto-detected Fallback Editor: " + fallbackEditorApp.getFileName());
            }
        }
        else if (fallbackEditorApp.exists())
        {
            appendLogLine ("Fallback Editor ready: " + fallbackEditorApp.getFileName());
        }
    }

    void saveSettings()
    {
        juce::XmlElement xml ("ARABridgeHelperSettings");
        xml.setAttribute ("fps", server != nullptr ? server->getFrameRateFps() : 25);
        xml.setAttribute ("fallbackEditorPath", fallbackEditorApp.getFullPathName());
        xml.setAttribute ("fallbackCleared", fallbackExplicitlyCleared);
        xml.writeTo (arabridge::ipc::getHelperSettingsFile());
    }

    void chooseFallbackEditorApp()
    {
        appChooser = std::make_unique<juce::FileChooser> (
            "Choose Fallback External Audio Editor (.app)",
            juce::File ("/Applications"),
            "*.app");

        const auto flags = juce::FileBrowserComponent::openMode
                           | juce::FileBrowserComponent::canSelectFiles
                           | juce::FileBrowserComponent::canSelectDirectories;
        appChooser->launchAsync (flags, [this] (const juce::FileChooser& fc)
        {
            const auto chosen = fc.getResult();
            if (! chosen.exists())
                return;

            // Prevent routing back to ourselves in an infinite loop!
            if (chosen.getFileName().containsIgnoreCase ("ARA Bridge Helper"))
            {
                appendLogLine ("Ignored ARA Bridge Helper as its own fallback editor.");
                return;
            }

            fallbackEditorApp = chosen;
            fallbackExplicitlyCleared = false;
            saveSettings();
            updateFallbackUI();
            appendLogLine ("Set Fallback Editor -> " + fallbackEditorApp.getFileName());
        });
    }

    void updateFallbackUI()
    {
        const bool hasFallback = fallbackEditorApp.exists();
        fallbackValueLabel.setText (
            hasFallback ? ("  " + fallbackEditorApp.getFileNameWithoutExtension())
                        : "  (None — Shift+W always routes to ARA Bridge)",
            juce::dontSendNotification);

        const bool araOpen = arabridge::ipc::isAnyARABridgeEditorActive();
        if (araOpen)
        {
            routeStatusLabel.setText ("Shift+W Route: ARA Bridge (plugin window is OPEN)", juce::dontSendNotification);
            routeStatusLabel.setColour (juce::Label::textColourId, juce::Colour (0xff3fb950));
        }
        else if (hasFallback)
        {
            routeStatusLabel.setText (
                "Shift+W Route: " + fallbackEditorApp.getFileNameWithoutExtension() + " (no ARA Bridge window open)",
                juce::dontSendNotification);
            routeStatusLabel.setColour (juce::Label::textColourId, juce::Colour (0xff58a6ff));
        }
        else
        {
            routeStatusLabel.setText ("Shift+W Route: ARA Bridge (no fallback app set)", juce::dontSendNotification);
            routeStatusLabel.setColour (juce::Label::textColourId, juce::Colour (0xff8b949e));
        }
    }

    void writeHeartbeat()
    {
        arabridge::ipc::getHelperHeartbeatFile().replaceWithText (
            juce::String (juce::Time::currentTimeMillis()));
    }

    void appendLogLine (const juce::String& line)
    {
        if (logBox.getTotalNumChars() > 16000)
            logBox.clear();
        const auto ts = juce::Time::getCurrentTime().formatted ("%H:%M:%S");
        logBox.moveCaretToEnd();
        logBox.insertTextAtCaret ("[" + ts + "] " + line + "\n");
    }

    juce::Label titleLabel;
    juce::Label infoLabel;
    juce::Label fallbackTitleLabel;
    juce::Label fallbackValueLabel;
    juce::TextButton chooseFallbackBtn { "Choose App..." };
    juce::TextButton clearFallbackBtn  { "Clear" };
    juce::Label routeStatusLabel;
    juce::TextButton testPlayBtn { "Test MMC Play" };
    juce::TextButton testStopBtn { "Test MMC Stop" };
    juce::TextButton testLocBtn  { "Locate 0:00" };
    juce::TextButton exportDebugBtn { "Export Debug Report" };
    juce::ComboBox fpsSelector;
    juce::TextEditor logBox;

    juce::File fallbackEditorApp;
    bool fallbackExplicitlyCleared = false;
    std::unique_ptr<juce::FileChooser> appChooser;
    std::unique_ptr<UdpMmcServer> server;
};

//==============================================================================
class HelperWindow final : public juce::DocumentWindow
{
public:
    explicit HelperWindow (bool startVisible)
        : DocumentWindow ("ARA Bridge Helper",
                          juce::Colour (0xff161b22),
                          DocumentWindow::minimiseButton | DocumentWindow::closeButton)
    {
        setUsingNativeTitleBar (true);
        mainComp = new HelperMainComponent();
        setContentOwned (mainComp, true);
        centreWithSize (getWidth(), getHeight());
        setVisible (startVisible);
    }

    void showAndActivate()
    {
        juce::Process::makeForegroundProcess();
        setVisible (true);
        setMinimised (false);
        toFront (true);
    }

    void closeButtonPressed() override
    {
        // Hide window back to the macOS Menu Bar so MMC transport & Shift+W stay alive!
        setVisible (false);
    }

    HelperMainComponent* getMainComponent() noexcept { return mainComp; }

private:
    HelperMainComponent* mainComp = nullptr;
};

//==============================================================================
class ARABridgeHelperApplication final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override       { return "ARA Bridge Helper"; }
    const juce::String getApplicationVersion() override    { return "0.4.0"; }
    bool moreThanOneInstanceAllowed() override             { return false; }

    void initialise (const juce::String& commandLine) override
    {
        // Only show the Settings window on very first launch (no settings file yet) when not triggered by Shift+W.
        // On normal launches / Shift+W triggers, run silently in the macOS top Menu Bar!
        const bool hasFileArg = commandLine.trim().unquoted().isNotEmpty();
        const bool firstRun = ! arabridge::ipc::getHelperSettingsFile().existsAsFile();
        mainWindow = std::make_unique<HelperWindow> (! hasFileArg && firstRun);

        arabridge::HelperMenuCallbacks cb;
        cb.getRouteText = [this]() -> std::string
        {
            if (mainWindow != nullptr && mainWindow->getMainComponent() != nullptr)
                return mainWindow->getMainComponent()->getRouteSummaryText().toStdString();
            return "ARA Bridge Helper Active";
        };
        cb.onOpenSettings = [this]
        {
            if (mainWindow != nullptr)
                mainWindow->showAndActivate();
        };
        cb.onExportDebugReport = [this]
        {
            if (mainWindow != nullptr && mainWindow->getMainComponent() != nullptr)
                mainWindow->getMainComponent()->exportDebugReport();
        };
        cb.onTestPlay = [this]
        {
            if (mainWindow != nullptr && mainWindow->getMainComponent() != nullptr)
                mainWindow->getMainComponent()->sendTestPlay();
        };
        cb.onTestStop = [this]
        {
            if (mainWindow != nullptr && mainWindow->getMainComponent() != nullptr)
                mainWindow->getMainComponent()->sendTestStop();
        };
        cb.onQuit = []
        {
            if (auto* app = juce::JUCEApplication::getInstance())
                app->systemRequestedQuit();
        };
        menuBarController = std::make_unique<arabridge::HelperMenuBarController> (std::move (cb));

        if (! hasFileArg && firstRun)
            mainWindow->showAndActivate();

        processCommandLineFiles (commandLine);
    }

    void shutdown() override
    {
        menuBarController.reset();
        mainWindow.reset();
    }

    void systemRequestedQuit() override { quit(); }

    void anotherInstanceStarted (const juce::String& commandLine) override
    {
        if (commandLine.trim().unquoted().isEmpty())
        {
            // User double-clicked ARA Bridge Helper.app in /Applications -> show Settings window!
            if (mainWindow != nullptr)
                mainWindow->showAndActivate();
            return;
        }
        processCommandLineFiles (commandLine);
    }

private:
    void processCommandLineFiles (const juce::String& commandLine)
    {
        const auto trimmed = commandLine.trim().unquoted();
        if (trimmed.isEmpty())
            return;

        // Handle either a single path (may contain spaces!) or multiple quoted paths
        juce::File direct (trimmed);
        if (direct.existsAsFile())
        {
            if (mainWindow != nullptr && mainWindow->getMainComponent() != nullptr)
                mainWindow->getMainComponent()->handleIncomingAudioFile (direct);
            return;
        }

        auto tokens = juce::StringArray::fromTokens (commandLine, true);
        for (const auto& t : tokens)
        {
            juce::File f (t.unquoted());
            if (f.existsAsFile() && mainWindow != nullptr && mainWindow->getMainComponent() != nullptr)
            {
                mainWindow->getMainComponent()->handleIncomingAudioFile (f);
                break;
            }
        }
    }

    std::unique_ptr<HelperWindow> mainWindow;
    std::unique_ptr<arabridge::HelperMenuBarController> menuBarController;
};

} // namespace

START_JUCE_APPLICATION (ARABridgeHelperApplication)
