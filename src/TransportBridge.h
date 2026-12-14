#pragma once

#include <JuceHeader.h>
#include <atomic>
#include <cmath>
#include <cstring>

namespace arabridge
{

namespace ipc
{
    static constexpr int kHelperUdpPort = 47391;

    inline juce::File getAppSupportDir()
    {
        static const juce::File dir = []
        {
            auto d = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                         .getChildFile ("Application Support")
                         .getChildFile ("ARABridge");
            d.createDirectory();
            return d;
        }();
        return dir;
    }

    inline juce::File getInboxFile()
    {
        static const juce::File f = getAppSupportDir().getChildFile ("inbox.xml");
        return f;
    }

    inline juce::File getHelperHeartbeatFile()
    {
        static const juce::File f = getAppSupportDir().getChildFile ("helper_heartbeat.txt");
        return f;
    }

    inline juce::File getEditorActiveFile()
    {
        static const juce::File f = getAppSupportDir().getChildFile ("editor_active.txt");
        return f;
    }

    inline juce::File getHelperSettingsFile()
    {
        static const juce::File f = getAppSupportDir().getChildFile ("helper_settings.xml");
        return f;
    }

    inline juce::File getCustomPluginsFile()
    {
        static const juce::File f = getAppSupportDir().getChildFile ("custom_plugins.xml");
        return f;
    }

    inline juce::File getLogFile()
    {
        auto dir = juce::File::getSpecialLocation (juce::File::userHomeDirectory)
                       .getChildFile ("Library/Logs");
        return dir.getChildFile ("ARABridge.log");
    }

    inline void appendLog (const juce::String& line)
    {
        const auto ts = juce::Time::getCurrentTime().formatted ("%H:%M:%S");
        getLogFile().appendText ("[" + ts + "] " + line + "\n");
    }

    inline bool isHelperAlive()
    {
        const auto hb = getHelperHeartbeatFile();
        if (! hb.existsAsFile())
            return false;

        const auto ageMs = juce::Time::currentTimeMillis() - hb.getLastModificationTime().toMilliseconds();
        return ageMs >= -2000 && ageMs < 6000;
    }

    inline void touchEditorActiveHeartbeat (bool force = false)
    {
        static std::atomic<juce::int64> lastTouchMs { 0 };
        const auto now = juce::Time::currentTimeMillis();
        auto prev = lastTouchMs.load();
        if (! force && (now - prev) < 800)
            return;

        if (force || lastTouchMs.compare_exchange_strong (prev, now))
        {
            lastTouchMs.store (now);
            getEditorActiveFile().replaceWithText (juce::String (now));
        }
    }

    inline void clearEditorActiveHeartbeat()
    {
        getEditorActiveFile().deleteFile();
    }

    inline bool isAnyARABridgeEditorActive()
    {
        const auto f = getEditorActiveFile();
        if (! f.existsAsFile())
            return false;

        const auto ageMs = juce::Time::currentTimeMillis() - f.getLastModificationTime().toMilliseconds();
        return ageMs >= -2000 && ageMs < 2500;
    }

    // Reusable non-blocking localhost UDP sender (zero per-call socket creation or disk I/O)
    class HelperUdpSender
    {
    public:
        HelperUdpSender() = default;

        bool send (const juce::String& cmd)
        {
            const auto utf8 = cmd.toStdString();
            const int written = sock.write ("127.0.0.1", kHelperUdpPort, utf8.data(), static_cast<int> (utf8.size()));
            return written == static_cast<int> (utf8.size());
        }

        bool sendPlay()  { return send ("PLAY"); }
        bool sendStop()  { return send ("STOP"); }

        bool sendLocate (double seconds)
        {
            return send ("LOCATE " + juce::String (seconds, 6));
        }

        bool sendLoopWrap (double startSeconds)
        {
            return send ("LOOP " + juce::String (startSeconds, 6));
        }

    private:
        juce::DatagramSocket sock { false };
    };

    inline bool sendHelperCommand (const juce::String& cmd)
    {
        juce::DatagramSocket sock (false);
        const auto utf8 = cmd.toStdString();
        const int written = sock.write ("127.0.0.1", kHelperUdpPort, utf8.data(), static_cast<int> (utf8.size()));
        return written == static_cast<int> (utf8.size());
    }

    inline bool sendMMCPlay()                    { return sendHelperCommand ("PLAY"); }
    inline bool sendMMCStop()                    { return sendHelperCommand ("STOP"); }
    inline bool sendMMCLocate (double seconds)   { return sendHelperCommand ("LOCATE " + juce::String (seconds, 6)); }
    inline bool sendMMCLoopWrap (double seconds) { return sendHelperCommand ("LOOP " + juce::String (seconds, 6)); }

    // Write file path from External Audio File Editor (Shift+W) into shared inbox
    inline void writeInboxAudioFile (const juce::File& audioFile)
    {
        juce::XmlElement root ("ARABridgeInbox");
        root.setAttribute ("seq", juce::String (juce::Time::currentTimeMillis()));
        root.setAttribute ("filePath", audioFile.getFullPathName());
        root.writeTo (getInboxFile());
        appendLog ("Inbox <- Shift+W file: " + audioFile.getFullPathName());
    }

    struct InboxEntry
    {
        juce::int64 seq = 0;
        juce::File file;
    };

    inline InboxEntry readInboxAudioFile (juce::int64& lastModTimeMsInOut)
    {
        InboxEntry entry;
        const auto f = getInboxFile();
        if (! f.existsAsFile())
            return entry;

        const auto modMs = f.getLastModificationTime().toMilliseconds();
        if (modMs == lastModTimeMsInOut)
            return entry;
        lastModTimeMsInOut = modMs;

        if (auto xml = juce::XmlDocument::parse (f))
        {
            if (xml->hasTagName ("ARABridgeInbox"))
            {
                entry.seq = xml->getStringAttribute ("seq").getLargeIntValue();
                const auto path = xml->getStringAttribute ("filePath");
                if (path.isNotEmpty())
                    entry.file = juce::File (path);
            }
        }
        return entry;
    }

    inline InboxEntry readInboxAudioFile()
    {
        juce::int64 dummy = -1;
        return readInboxAudioFile (dummy);
    }

    // Build standard MIDI Machine Control (MMC) SysEx messages
    inline juce::MidiMessage makeMMCPlayMessage()
    {
        const uint8_t data[] = { 0x7F, 0x7F, 0x06, 0x02 };
        return juce::MidiMessage::createSysExMessage (data, sizeof (data));
    }

    inline juce::MidiMessage makeMMCStopMessage()
    {
        const uint8_t data[] = { 0x7F, 0x7F, 0x06, 0x01 };
        return juce::MidiMessage::createSysExMessage (data, sizeof (data));
    }

    // Logic Pro Bar 1 defaults to SMPTE 01:00:00:00 (smpteOriginSeconds = 3600.0)
    inline juce::MidiMessage makeMMCLocateMessage (double projectSeconds, int fps = 25, double smpteOriginSeconds = 3600.0)
    {
        const double totalSec = std::max (0.0, projectSeconds + smpteOriginSeconds);
        const int hours = static_cast<int> (totalSec / 3600.0) % 24;
        const int mins  = static_cast<int> (std::fmod (totalSec, 3600.0) / 60.0);
        const int secs  = static_cast<int> (std::fmod (totalSec, 60.0));
        const double fracSec = totalSec - std::floor (totalSec);

        int effectiveFps = 25;
        uint8_t fpsBits = 0x20; // 25 fps (Logic default)
        if (fps == 24)
        {
            effectiveFps = 24;
            fpsBits = 0x00;
        }
        else if (fps == 29)
        {
            effectiveFps = 30;
            fpsBits = 0x40; // 30 drop-frame
        }
        else if (fps == 30)
        {
            effectiveFps = 30;
            fpsBits = 0x60; // 30 non-drop
        }

        const double totalFrames = fracSec * static_cast<double> (effectiveFps);
        const int frames = juce::jlimit (0, effectiveFps - 1, static_cast<int> (totalFrames));
        const int subframes = juce::jlimit (0, 99, static_cast<int> ((totalFrames - frames) * 100.0));

        const uint8_t hrByte = static_cast<uint8_t> (fpsBits | (hours & 0x1F));
        const uint8_t data[] = {
            0x7F, 0x7F, 0x06, 0x44, 0x06, 0x01,
            hrByte,
            static_cast<uint8_t> (mins & 0x7F),
            static_cast<uint8_t> (secs & 0x7F),
            static_cast<uint8_t> (frames & 0x7F),
            static_cast<uint8_t> (subframes & 0x7F)
        };
        return juce::MidiMessage::createSysExMessage (data, sizeof (data));
    }
} // namespace ipc

} // namespace arabridge
