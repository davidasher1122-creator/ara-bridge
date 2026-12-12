# ARA Bridge — Project Status & Checkpoint

**Last updated:** 2026-12-11
**Target:** Native Apple Silicon (`arm64`) ARA2 inside Logic Pro (tested on Logic Pro 13.0.1, macOS 27.0, **no Rosetta**)

---

## Installed Binaries (Ready to Use)
- **AUv2 Plugin:** `~/Library/Audio/Plug-Ins/Components/ARA Bridge.component` (`aufx` / `ARBg` / `ARBr`, `auval` PASS for 1-1, 1-2, 2-2)
- **Helper App:** `/Applications/ARA Bridge Helper.app` (CoreMIDI virtual port `ARA Bridge Transport` + Logic `Shift+W` External Audio File Editor)
- **CLI Smoke Test:** `build/ARASmokeTest_artefacts/Release/ARASmokeTest` (`4/4` PASS: Melodyne, RePitch VST, VocAlign 6 Pro VST, ACE Bridge ARA)

---

## Completed Milestones

### Stage 1 — Core Native ARA2 Hosting (PROVEN)
- Native `arm64` AUv2 wrapper hosting ARA2 VST3 plugins in-process inside `AUHostingServiceXPC`.
- Patched JUCE 8.0.15 VST3 ARA discovery ([patches/juce-8.0.15-ara-vst3.patch](patches/juce-8.0.15-ara-vst3.patch)):
  - Added single-factory fallback + `ARA::IPlugInEntryPoint` fallback on `IComponent` so **Synchro Arts RePitch** and **VocAlign 6 Pro** bind native ARA2 cleanly.
  - Exposed `PlugInExtensionInstance::getRawInstance()` for `ARAEditorViewInterface::notifySelection()`.
- Full ARA2 archive persistence (`storeObjectsToArchive` / `restoreObjectsFromArchive` + `documentArchiveID` + embedded captured WAV) — **Melodyne edits survive saving, closing, and reopening `.logicx` projects**.
- Fixed Melodyne `IPlugView` crash on file load (close view -> mutate ARA context -> 60ms deferred rebuild out of `NSSavePanel` callback).
- Fixed "Disk Too Slow" reopen stall (no `audioProcessLock` held during VST3 instantiation / disk I/O) and eliminated real-time audio-thread buffer allocations (`channelAdaptBuffer` pre-allocated in `prepareToPlay`).

### Stage 2 — True ARA Feel Inside Native Logic Pro (WORKING WELL)
- **One-click toolbar buttons** (`Melodyne` | `RePitch` | `VocAlign 6` | `ACE ARA`) replacing the ViewBridge-flaky dropdown.
- **One-keystroke `Shift + W` instant loading** via `/Applications/ARA Bridge Helper.app` (Logic External Audio File Editor -> inbox -> instant load).
- **Real Logic Pro Playhead, Spacebar & Loop control** via CoreMIDI **MIDI Machine Control (MMC)** (`ARA Bridge Transport`, locked to `25 fps` Logic default with FPS selector in Helper — zero frame-rate popups!).
- **Idle `ProcessContext` pump (~20Hz while Logic is stopped)** so Melodyne immediately renders clicked playhead cursor and highlighted loop bar before pressing Play.
- **`@ Playhead` alignment button** + automatic Logic `01:00:00:00` BWF offset adjustment.

---

## Next Up When We Resume

1. **Catch the Occasional Freeze-Up (1 remaining stability item):**
   - Next time a freeze happens in Melodyne or RePitch, leave the frozen plugin window open for a few seconds and run a live `sample` on `AUHostingServiceXPC` to see the exact blocked thread/frame and fix it permanently.
   - Verify **RePitch** tuning stability & archive save/restore across `.logicx` reopen.
2. **Stage 3 — Multi-Track ARA (`VocAlign 6 Pro` Guide + Dub & Melodyne Multi-Track):**
   - Put `ARA Bridge` on **two Logic tracks** and check whether the `PID` in the top-right status bar matches.
   - If same `AUHostingService` process: build a process-wide shared `ARADocumentController` manager so multiple tracks share one ARA document (unlocking **VocAlign 6 Pro Guide + Dub** and **Melodyne multi-track view** natively in Logic!).
   - If separate processes: design lightweight IPC audio/region sharing between instances.
3. **Stage 4 — Community Release Polish:**
   - **External Editor Pass-Through / Router (iZotope RX compatibility!):** Logic Pro only allows one External Sample Editor slot, and many engineers already use it for **iZotope RX**. Add a "Fallback External Editor" setting in `ARA Bridge Helper` (e.g., iZotope RX): when an `ARA Bridge` plugin window is open, `Shift + W` loads straight into ARA Bridge; when no `ARA Bridge` window is open (or when holding a modifier key), `ARA Bridge Helper` automatically forwards the file straight to **iZotope RX**!
   - Auto-scan / "Add VST3..." picker for any ARA2 VST3 on a user's Mac.
   - Auto-correlation sample-accurate timeline alignment on `Shift + W` loads.
   - Packaging, installer/DMG, README setup guide, and Apple Developer signing/notarization notes.

---

## Quick Rebuild Command
```bash
cd /Users/davidasher/.gemini/antigravity/scratch/ara-bridge
./tools/cmake-3.31.6-macos-universal/CMake.app/Contents/bin/cmake --build build \
  --target ARABridge_AU ARABridgeHelper ARASmokeTest -j $(sysctl -n hw.ncpu)
codesign --force --deep --sign - "/Applications/ARA Bridge Helper.app"
killall -9 AudioComponentRegistrar 2>/dev/null || true
```
