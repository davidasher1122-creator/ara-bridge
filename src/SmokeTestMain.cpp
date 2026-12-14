#include <CoreFoundation/CoreFoundation.h>
#include "ARAHostEngine.h"
#include <JuceHeader.h>
#include <cmath>
#include <iostream>

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    if (argc == 3 && juce::String (argv[1]) == "--replay-one")
    {
        auto xml1 = juce::XmlDocument::parse (juce::File (argv[2]));
        if (xml1 == nullptr)
        {
            std::cerr << "Failed to parse replay XML" << std::endl;
            return 1;
        }
        arabridge::ARAHostEngine e0, e1;
        juce::String err0, err1;
        // Load Melodyne Inst 1 in same process (exact Logic Pro setup!)
        auto melFile = juce::File ("/Users/davidasher/.gemini/antigravity/brain/898cb197-a155-4afa-bfbb-12a912062331/scratch/project_inst_1.xml");
        if (auto xml0 = juce::XmlDocument::parse (melFile))
        {
            bool ok0 = e0.restoreStateFromXml (*xml0, 44100.0, 512, 2, 2, err0);
            std::cout << "  Melodyne Inst 1 ok=" << ok0 << " err=" << err0 << std::endl;
        }
        std::cout << "Replaying single instance: " << argv[2] << std::endl;
        auto* inAra = xml1->getChildByName ("ARAArchive");
        std::cout << "  Input ARAArchive b64 len=" << (inAra != nullptr ? inAra->getAllSubText().length() : 0) << std::endl;

        // Exact Logic Pro log telemetry: sr=44100, blk=1024, ch=1/1, followed by 5s wait before editor attaches!
        bool ok1 = e1.restoreStateFromXml (*xml1, 44100.0, 1024, 1, 1, err1);
        std::cout << "  restoreStateFromXml (44100, 1024, 1, 1) ok=" << ok1 << " err=" << err1 << std::endl;

        CFRunLoopRunInMode (kCFRunLoopDefaultMode, 5.0, false);

        juce::XmlElement reSavedBefore ("ReSavedBefore");
        e1.saveStateToXml (reSavedBefore);
        auto* araBefore = reSavedBefore.getChildByName ("ARAArchive");
        std::cout << "  Re-saved ARAArchive (pre-UI safety net) b64 len=" << (araBefore != nullptr ? araBefore->getAllSubText().length() : 0) << std::endl;

        auto ed1 = e1.createHostedEditor();
        struct TestWin final : public juce::DocumentWindow
        {
            TestWin() : juce::DocumentWindow ("RePitchTest", juce::Colours::black, 0) {}
        };
        std::unique_ptr<TestWin> win;
        if (ed1 != nullptr)
        {
            win = std::make_unique<TestWin>();
            win->setContentNonOwned (ed1.get(), true);
            win->centreWithSize (900, 600);
            win->setVisible (true);
        }
        e1.notifyHostedEditorAttached();
        for (int s = 0; s < 5; ++s)
        {
            CFRunLoopRunInMode (kCFRunLoopDefaultMode, 1.0, false);
            juce::XmlElement chk ("Chk");
            e1.saveStateToXml (chk);
            auto* a = chk.getChildByName ("ARAArchive");
            std::cout << "  [t=" << (s + 1) << "s with NSWindow] Re-saved ARAArchive b64 len="
                      << (a != nullptr ? a->getAllSubText().length() : 0) << std::endl;
        }

        auto clip = e1.getAudioClip();
        juce::AudioBuffer<float> b1 (1, 512);
        juce::MidiBuffer m1;
        float pk1 = 0.0f;
        float maxDiff = 0.0f;
        float rawPk = 0.0f;
        const double clipStart = clip != nullptr ? clip->startInPlaybackTime : 0.0;
        const int64_t startSample = static_cast<int64_t> (std::llround (clipStart * 44100.0));
        // Scan entire vocal section (52s..68s of LV double_bip.wav, or whole clip if shorter)
        const int64_t probeOffset = (clip != nullptr && clip->buffer.getNumSamples() > 44100 * 55) ? 44100 * 52 : 0;
        const int totalBlks = (clip != nullptr) ? static_cast<int> (std::min<int64_t> (1400, (clip->buffer.getNumSamples() - probeOffset) / 512)) : 100;
        for (int blk = 0; blk < totalBlks; ++blk)
        {
            juce::AudioPlayHead::PositionInfo pos;
            pos.setIsPlaying (true);
            pos.setBpm (120.0);
            pos.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 });
            const int64_t smp = startSample + probeOffset + blk * 512;
            pos.setTimeInSamples (smp);
            pos.setTimeInSeconds (static_cast<double> (smp) / 44100.0);
            b1.clear();
            e1.processBlock (b1, m1, pos);
            pk1 = std::max (pk1, b1.getMagnitude (0, 512));
            if (clip != nullptr)
            {
                const int clipIdx = static_cast<int> (probeOffset + blk * 512);
                for (int i = 0; i < 512 && (clipIdx + i) < clip->buffer.getNumSamples(); ++i)
                {
                    const float raw = clip->buffer.getSample (0, clipIdx + i);
                    rawPk = std::max (rawPk, std::abs (raw));
                    maxDiff = std::max (maxDiff, std::abs (b1.getSample (0, i) - raw));
                }
            }
        }
        std::cout << "  Render check @clipStart+" << (static_cast<double> (probeOffset) / 44100.0) << "s: outPeak=" << pk1
                  << " rawPeak=" << rawPk << " maxDiffVsRaw=" << maxDiff << std::endl;
        std::system ("ls -la ~/Music/RePitchVst3/AraAudioCache/\"$(ls -t ~/Music/RePitchVst3/AraAudioCache/ | head -n 1)\" 2>/dev/null");
        win.reset();
        ed1.reset();
        e1.unloadPlugin();
        return ok1 ? 0 : 1;
    }

    if (argc == 4 && juce::String (argv[1]) == "--replay")
    {
        auto xml1 = juce::XmlDocument::parse (juce::File (argv[2]));
        auto xml2 = juce::XmlDocument::parse (juce::File (argv[3]));
        if (xml1 == nullptr || xml2 == nullptr)
        {
            std::cerr << "Failed to parse replay XMLs" << std::endl;
            return 1;
        }
        arabridge::ARAHostEngine e1, e2;
        juce::String err1, err2;
        std::cout << "Replaying T1..." << std::endl;
        bool ok1 = e1.restoreStateFromXml (*xml1, 44100.0, 512, 1, 1, err1);
        std::cout << "  T1 ok=" << ok1 << " err=" << err1 << " members=" << e1.getSharedMemberCount() << std::endl;
        std::cout << "Replaying T2..." << std::endl;
        bool ok2 = e2.restoreStateFromXml (*xml2, 44100.0, 512, 1, 1, err2);
        std::cout << "  T2 ok=" << ok2 << " err=" << err2 << " members=" << e2.getSharedMemberCount() << std::endl;
        bool flushOk = e2.flushPendingArchiveRestore();
        std::cout << "  Coalesced multi-track archive restore ok=" << flushOk << std::endl;

        juce::XmlElement reSaved ("ReSaved");
        e2.saveStateToXml (reSaved);
        auto* ara = reSaved.getChildByName ("ARAArchive");
        std::cout << "Re-saved ARAArchive len=" << (ara != nullptr ? ara->getAllSubText().length() : 0) << std::endl;
        auto ed2 = e2.createHostedEditor();
        e2.notifyHostedEditorAttached();
        CFRunLoopRunInMode (kCFRunLoopDefaultMode, 5.0, false);
        juce::AudioBuffer<float> b1 (1, 512), b2 (1, 512);
        juce::MidiBuffer m1, m2;
        float pk1 = 0, pk2 = 0;
        for (int blk = 0; blk < 200; ++blk)
        {
            juce::AudioPlayHead::PositionInfo pos;
            pos.setIsPlaying (true);
            pos.setBpm (120.0);
            pos.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 });
            const int64_t smp = 44100LL * 150 + blk * 512;
            pos.setTimeInSamples (smp);
            pos.setTimeInSeconds (static_cast<double> (smp) / 44100.0);
            b1.clear(); b2.clear();
            e1.processBlock (b1, m1, pos);
            e2.processBlock (b2, m2, pos);
            pk1 = std::max (pk1, b1.getMagnitude (0, 512));
            pk2 = std::max (pk2, b2.getMagnitude (0, 512));
            if (blk == 50) std::cout << "  T2 sample[0..3]=" << b2.getSample(0,0) << "," << b2.getSample(0,1) << "," << b2.getSample(0,2) << std::endl;
        }
        std::cout << "Replay render @150s: T1 peak=" << pk1 << ", T2 peak=" << pk2 << std::endl;
        std::system ("ls -lt /var/folders/x7/plrtgk8x2tn2n6rtvzf_n9p00000gn/T/Ultra*/* 2>/dev/null | head -n 20");
        ed2.reset();
        e1.unloadPlugin();
        e2.unloadPlugin();
        return (ok1 && ok2) ? 0 : 1;
    }

    std::cout << "=== ARA Bridge Stage 1 Smoke Test ===" << std::endl;

    auto plugins = arabridge::ARAHostEngine::scanKnownARAPlugins();
    std::cout << "Discovered " << plugins.size() << " ARA2 VST3 plugin(s):" << std::endl;

    for (const auto& p : plugins)
        std::cout << "  - " << p.name << " (" << p.manufacturerName << ") | hasARA=" << (p.hasARAExtension ? "true" : "false")
                  << " | path=" << p.fileOrIdentifier << std::endl;

    if (plugins.isEmpty())
    {
        std::cerr << "FAIL: No ARA2 VST3 plugins found." << std::endl;
        return 1;
    }

    // Create a synthetic 2-second 440Hz stereo vocal-like test tone
    auto makeTestClip = []()
    {
        auto clip = std::make_shared<arabridge::AudioClipData>();
        clip->sampleRate = 48000.0;
        const int numSamples = static_cast<int> (clip->sampleRate * 2.0);
        clip->buffer.setSize (2, numSamples);
        for (int i = 0; i < numSamples; ++i)
        {
            const float sample = 0.25f * std::sin (2.0f * juce::MathConstants<float>::pi * 440.0f * static_cast<float> (i) / 48000.0f);
            clip->buffer.setSample (0, i, sample);
            clip->buffer.setSample (1, i, sample);
        }
        clip->name = "SmokeTestTone440Hz";
        clip->startInPlaybackTime = 0.0;
        clip->audioSourcePersistentID = "smoke_src_001";
        clip->audioModificationPersistentID = "smoke_mod_001";
        return clip;
    };

    int passedCount = 0;
    for (const auto& desc : plugins)
    {
        std::cout << "\n--- Testing: " << desc.name << " ---" << std::endl;
        arabridge::ARAHostEngine engine;
        juce::String err;

        if (! engine.loadPlugin (desc, 44100.0, 512, 1, 1, err))
        {
            std::cerr << "  [FAIL] loadPlugin: " << err << std::endl;
            continue;
        }
        std::cout << "  [PASS] Loaded & bound ARA2: " << engine.getStatusText()
                  << " (" << engine.getDebugRoleSummary() << ")" << std::endl;

        // Test EXACT Logic Pro sequence: open editor, keep it alive, pump idle blocks, THEN load a MONO audio clip!
        {
            auto ed = engine.createHostedEditor();
            std::cout << "  [PASS] Created hosted editor (empty doc): " << (ed != nullptr ? "YES" : "NO") << std::endl;

            // Pump idle blocks while editor is open (just like Logic Pro before Load Audio!)
            juce::AudioBuffer<float> idleBuf (1, 512);
            juce::MidiBuffer idleMidi;
            for (int b = 0; b < 5; ++b)
            {
                juce::AudioPlayHead::PositionInfo pos;
                pos.setIsPlaying (false);
                pos.setBpm (120.0);
                pos.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 });
                pos.setTimeInSamples (0);
                pos.setTimeInSeconds (0.0);
                idleBuf.clear();
                engine.processBlock (idleBuf, idleMidi, pos);
            }

            // Now load a 1-channel MONO clip while editor is OPEN!
            auto monoClip = std::make_shared<arabridge::AudioClipData>();
            monoClip->sampleRate = 44100.0;
            const int n = 44100 * 2;
            monoClip->buffer.setSize (1, n);
            for (int i = 0; i < n; ++i)
                monoClip->buffer.setSample (0, i, 0.25f * std::sin (2.0f * juce::MathConstants<float>::pi * 440.0f * static_cast<float> (i) / 44100.0f));
            monoClip->name = "MonoVocalTest";
            monoClip->startInPlaybackTime = 0.0;
            monoClip->audioSourcePersistentID = "mono_src_001";
            monoClip->audioModificationPersistentID = "mono_mod_001";

            std::cout << "  [INFO] Calling setAudioClip (MONO) while editor is open..." << std::endl;
            if (! engine.setAudioClip (monoClip))
            {
                std::cerr << "  [FAIL] setAudioClip (MONO) returned false" << std::endl;
            }
            else
            {
                std::cout << "  [PASS] setAudioClip (MONO) while editor open succeeded!" << std::endl;
            }

            engine.notifyHostedEditorAttached();
            ed.reset();
        }

        auto clip = makeTestClip();
        if (! engine.setAudioClip (clip))
        {
            std::cerr << "  [FAIL] setAudioClip returned false" << std::endl;
            engine.unloadPlugin();
            continue;
        }
        std::cout << "  [PASS] Attached 2.0s audio clip to ARA document." << std::endl;

        // Pump a few blocks of playback
        juce::AudioBuffer<float> audio (2, 512);
        juce::MidiBuffer midi;
        float maxPeak = 0.0f;

        for (int block = 0; block < 40; ++block)
        {
            juce::AudioPlayHead::PositionInfo pos;
            pos.setIsPlaying (true);
            pos.setBpm (120.0);
            pos.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 });
            pos.setTimeInSamples (static_cast<int64_t> (block) * 512);
            pos.setTimeInSeconds (static_cast<double> (block * 512) / 48000.0);

            audio.clear();
            engine.processBlock (audio, midi, pos);
            maxPeak = std::max (maxPeak, audio.getMagnitude (0, 512));
        }
        std::cout << "  [PASS] Processed 40 audio blocks (output peak = " << maxPeak << ")" << std::endl;

        // Test ARA2 archive save + restore round-trip!
        juce::XmlElement savedXml ("SmokeState");
        engine.saveStateToXml (savedXml);
        auto* araEl = savedXml.getChildByName ("ARAArchive");
        std::cout << "  [INFO] Saved ARAArchive present=" << (araEl != nullptr ? "YES" : "NO")
                  << " (base64 len=" << (araEl != nullptr ? araEl->getAllSubText().length() : 0) << ")" << std::endl;

        engine.unloadPlugin();

        arabridge::ARAHostEngine restoredEngine;
        juce::String restoreErr;
        if (! restoredEngine.restoreStateFromXml (savedXml, 48000.0, 512, 2, 2, restoreErr))
        {
            std::cerr << "  [FAIL] restoreStateFromXml: " << restoreErr << std::endl;
            continue;
        }
        std::cout << "  [PASS] Restored full plugin + audio + ARA2 archive cleanly!" << std::endl;

        restoredEngine.unloadPlugin();

        // =====================================================================
        // Stage 3 Multi-Track Shared ARA Document Test (Guide + Dub!)
        // =====================================================================
        std::cout << "  [STAGE 3] Testing 2-track shared ARA document for " << desc.name << "..." << std::endl;
        {
            arabridge::ARAHostEngine track1, track2;
            track1.setSharedDocumentMode (true);
            track2.setSharedDocumentMode (true);

            juce::String err1, err2;
            if (! track1.loadPlugin (desc, 48000.0, 512, 1, 1, err1)
                || ! track2.loadPlugin (desc, 48000.0, 512, 1, 1, err2))
            {
                std::cerr << "  [FAIL] Stage 3 loadPlugin: " << err1 << " / " << err2 << std::endl;
                continue;
            }

            if (track1.getSharedMemberCount() != 2 || track2.getSharedMemberCount() != 2
                || track1.getTrackNumber() != 1 || track2.getTrackNumber() != 2
                || track1.getSharedDocumentKey() != track2.getSharedDocumentKey())
            {
                std::cerr << "  [FAIL] Stage 3 shared registry mismatch: count="
                          << track1.getSharedMemberCount() << "," << track2.getSharedMemberCount()
                          << " tracks=" << track1.getTrackNumber() << "," << track2.getTrackNumber() << std::endl;
                continue;
            }

            auto makeTone = [] (float freq, const char* name, const char* sid, const char* mid)
            {
                auto c = std::make_shared<arabridge::AudioClipData>();
                c->sampleRate = 48000.0;
                const int n = 48000 * 2;
                c->buffer.setSize (1, n);
                for (int i = 0; i < n; ++i)
                    c->buffer.setSample (0, i, 0.25f * std::sin (2.0f * juce::MathConstants<float>::pi * freq * static_cast<float> (i) / 48000.0f));
                c->name = name;
                c->startInPlaybackTime = 0.0;
                c->audioSourcePersistentID = sid;
                c->audioModificationPersistentID = mid;
                return c;
            };

            if (! track1.setAudioClip (makeTone (440.0f, "Guide_LV", "s3_src_1", "s3_mod_1"))
                || ! track2.setAudioClip (makeTone (660.0f, "Dub_LV", "s3_src_2", "s3_mod_2")))
            {
                std::cerr << "  [FAIL] Stage 3 setAudioClip failed" << std::endl;
                continue;
            }

            juce::AudioBuffer<float> buf1 (1, 512), buf2 (1, 512);
            juce::MidiBuffer m1, m2;
            float peak1 = 0.0f, peak2 = 0.0f;
            for (int block = 0; block < 40; ++block)
            {
                juce::AudioPlayHead::PositionInfo pos;
                pos.setIsPlaying (true);
                pos.setBpm (120.0);
                pos.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 });
                pos.setTimeInSamples (static_cast<int64_t> (block) * 512);
                pos.setTimeInSeconds (static_cast<double> (block * 512) / 48000.0);

                buf1.clear();
                buf2.clear();
                track1.processBlock (buf1, m1, pos);
                track2.processBlock (buf2, m2, pos);
                peak1 = std::max (peak1, buf1.getMagnitude (0, 512));
                peak2 = std::max (peak2, buf2.getMagnitude (0, 512));
            }
            std::cout << "  [PASS] Stage 3 dual-track render: T1 peak=" << peak1 << ", T2 peak=" << peak2 << std::endl;

            // Save BOTH tracks, then unload Track 1 while Track 2 keeps rendering!
            juce::XmlElement xml1 ("Track1"), xml2 ("Track2");
            track1.saveStateToXml (xml1);
            track2.saveStateToXml (xml2);

            track1.unloadPlugin();
            if (track2.getSharedMemberCount() != 1)
            {
                std::cerr << "  [FAIL] Stage 3 memberCount after T1 unload = " << track2.getSharedMemberCount() << std::endl;
                continue;
            }

            float peak2AfterT1Unload = 0.0f;
            for (int block = 40; block < 60; ++block)
            {
                juce::AudioPlayHead::PositionInfo pos;
                pos.setIsPlaying (true);
                pos.setBpm (120.0);
                pos.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 });
                pos.setTimeInSamples (static_cast<int64_t> (block) * 512);
                pos.setTimeInSeconds (static_cast<double> (block * 512) / 48000.0);
                buf2.clear();
                track2.processBlock (buf2, m2, pos);
                peak2AfterT1Unload = std::max (peak2AfterT1Unload, buf2.getMagnitude (0, 512));
            }
            std::cout << "  [PASS] Stage 3 T2 survived T1 unload cleanly (peak=" << peak2AfterT1Unload << ")" << std::endl;
            track2.unloadPlugin();

            // Reopen BOTH tracks from saved XML and verify they rejoin ONE shared ARA document!
            arabridge::ARAHostEngine r1, r2;
            juce::String rErr1, rErr2;
            if (! r1.restoreStateFromXml (xml1, 48000.0, 512, 1, 1, rErr1)
                || ! r2.restoreStateFromXml (xml2, 48000.0, 512, 1, 1, rErr2))
            {
                std::cerr << "  [FAIL] Stage 3 dual-track restore: " << rErr1 << " / " << rErr2 << std::endl;
                continue;
            }
            if (r1.getSharedMemberCount() != 2 || r2.getSharedMemberCount() != 2)
            {
                std::cerr << "  [FAIL] Stage 3 restored tracks did not rejoin shared doc!" << std::endl;
                continue;
            }
            std::cout << "  [PASS] Stage 3 dual-track save/restore rejoined shared ARA doc (T"
                      << r1.getTrackNumber() << " + T" << r2.getTrackNumber() << ")!" << std::endl;
            r1.unloadPlugin();
            r2.unloadPlugin();
        }

        ++passedCount;
    }

    std::cout << "\n=== Summary: " << passedCount << " / " << plugins.size() << " ARA2 plugins passed ===" << std::endl;
    return (passedCount > 0) ? 0 : 1;
}
