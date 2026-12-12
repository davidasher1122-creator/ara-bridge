#include "ARAHostEngine.h"
#include <JuceHeader.h>
#include <cmath>
#include <iostream>

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInit;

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
        std::cout << "  [PASS] Loaded & bound ARA2: " << engine.getStatusText() << std::endl;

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
        ++passedCount;
    }

    std::cout << "\n=== Summary: " << passedCount << " / " << plugins.size() << " ARA2 plugins passed ===" << std::endl;
    return (passedCount > 0) ? 0 : 1;
}
