#include "TransportBridge.h"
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
            "   (Click any vocal region in Logic and press Shift+W to load it straight into ARA Bridge!)\n"
            "2. Logic Pro -> File -> Project Settings -> Synchronization -> MIDI -> enable 'Listen to MMC Input'\n"
            "   (Closing this window keeps Helper running in the background for MMC & Shift+W. Press Cmd+Q to quit.)",
            juce::dontSendNotification);
        infoLabel.setFont (juce::FontOptions (12.0f));
        infoLabel.setColour (juce::Label::textColourId, juce::Colour (0xffb6c2cf));
        addAndMakeVisible (infoLabel);

        testPlayBtn.onClick = [this] { if (server) server->sendPlay(); };
        testStopBtn.onClick = [this] { if (server) server->sendStop(); };
        testLocBtn.onClick  = [this] { if (server) server->sendLocate (0.0); };
        addAndMakeVisible (testPlayBtn);
        addAndMakeVisible (testStopBtn);
        addAndMakeVisible (testLocBtn);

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

        writeHeartbeat();
        startTimer (2000);
        setSize (620, 320);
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

        arabridge::ipc::writeInboxAudioFile (file);
        appendLogLine ("Shift+W -> Sent to ARA Bridge: " + file.getFileName());

        // Immediately hide Helper so Logic Pro stays frontmost and ARA Bridge loads the audio seamlessly
        juce::Timer::callAfterDelay (30, [] { juce::Process::hide(); });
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
        infoLabel.setBounds (area.removeFromTop (76));
        area.removeFromTop (8);

        auto btnRow = area.removeFromTop (30);
        testPlayBtn.setBounds (btnRow.removeFromLeft (110));
        btnRow.removeFromLeft (6);
        testStopBtn.setBounds (btnRow.removeFromLeft (110));
        btnRow.removeFromLeft (6);
        testLocBtn.setBounds (btnRow.removeFromLeft (130));
        btnRow.removeFromLeft (8);
        fpsSelector.setBounds (btnRow);

        area.removeFromTop (8);
        logBox.setBounds (area);
    }

private:
    void timerCallback() override { writeHeartbeat(); }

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
    juce::TextButton testPlayBtn { "Test MMC Play" };
    juce::TextButton testStopBtn { "Test MMC Stop" };
    juce::TextButton testLocBtn  { "Test Locate 0:00" };
    juce::ComboBox fpsSelector;
    juce::TextEditor logBox;

    std::unique_ptr<UdpMmcServer> server;
};

//==============================================================================
class HelperWindow final : public juce::DocumentWindow
{
public:
    HelperWindow()
        : DocumentWindow ("ARA Bridge Helper",
                          juce::Colour (0xff161b22),
                          DocumentWindow::minimiseButton | DocumentWindow::closeButton)
    {
        setUsingNativeTitleBar (true);
        mainComp = new HelperMainComponent();
        setContentOwned (mainComp, true);
        centreWithSize (getWidth(), getHeight());
        setVisible (true);
    }

    void closeButtonPressed() override
    {
        // Hide instead of quitting so CoreMIDI MMC transport & Shift+W stay alive!
        // Use Cmd+Q to quit ARA Bridge Helper completely.
        juce::Process::hide();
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
    const juce::String getApplicationVersion() override    { return "0.2.0"; }
    bool moreThanOneInstanceAllowed() override             { return false; }

    void initialise (const juce::String& commandLine) override
    {
        mainWindow = std::make_unique<HelperWindow>();
        processCommandLineFiles (commandLine);
    }

    void shutdown() override
    {
        mainWindow.reset();
    }

    void systemRequestedQuit() override { quit(); }

    void anotherInstanceStarted (const juce::String& commandLine) override
    {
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
};

} // namespace

START_JUCE_APPLICATION (ARABridgeHelperApplication)
