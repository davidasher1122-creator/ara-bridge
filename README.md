# ARA Bridge (Native Apple Silicon ARA2 for Logic Pro)

Run native Apple Silicon (`arm64`) **ARA2** plugins — **Melodyne**, **RePitch**, **VocAlign 6 Pro**, **iZotope Nectar 5 Moments**, and any other ARA2 `.vst3` plugin — directly inside **Logic Pro** without Rosetta, without exporting stems to another DAW, and with full `.logicx` project save/reopen persistence.

---

## Key Features

- **Native Apple Silicon (`arm64`) AUv2 Wrapper (`ARA Bridge.component`):** Hosts ARA2 `.vst3` plugins in-process inside Logic Pro's `AUHostingServiceXPC` with full ARA2 document controller, playback renderer, editor renderer, and editor view interfaces.
- **Instant Zero-Playback Loading (`Shift + W`):** Uses Logic Pro's External Sample Editor hook via **`ARA Bridge Helper.app`** to load any selected audio region straight into Melodyne, RePitch, or VocAlign with one keystroke.
- **Smart `Shift + W` Pass-Through for iZotope RX (or any External Editor):**
  - When an **ARA Bridge** plugin window is **open**, `Shift + W` loads directly into ARA Bridge.
  - When no **ARA Bridge** window is open, **`ARA Bridge Helper.app`** automatically forwards the file to your configured **Fallback Editor** (auto-detects **iZotope RX Audio Editor** if installed).
- **Transport, Cursor & Spacebar Sync:** Virtual CoreMIDI port (`ARA Bridge Transport`) forwards Spacebar Play/Stop and timeline ruler clicks from inside Melodyne / RePitch directly to Logic Pro via MMC.
- **Multi-Track Shared ARA Document (`Link` Mode):** Put ARA Bridge on multiple tracks (e.g., **VocAlign 6 Pro Guide + Dub** or **Melodyne multi-track vocal stacks**) — tracks hosting the same plugin automatically share one ARA2 Document Controller, with an **`ARA Select`** bar (`T1`, `T2`, …) to switch Guide/Dub targets cleanly.
- **Full `.logicx` Persistence:** All pitch edits, timing curves, scales, and multi-track VocAlign alignments save directly inside your `.logicx` project file and restore automatically on reopen.
- **Universal ARA2 `.vst3` Support:** Auto-discovers installed ARA2 VST3 bundles (zero-`dlopen` until clicked) plus a **`+ VST3`** picker to add any other ARA2-capable `.vst3` (SpectraLayers, Synthesizer V, Auto-Tune Pro, Waves Tune, RipX, etc.).
- **Optional Smart Silence Trim (`Trim`):** Trims leading/trailing silence (`0.5s` safety pad, `-58 dBFS` threshold) on file load while preserving exact DAW timeline alignment — speeds up analysis on long full-song stems and restores bit-for-bit on `.logicx` reopen.

---

## Requirements

- **Apple Silicon Mac (`arm64`)**, macOS 13+
- **Logic Pro** running natively on Apple Silicon (no Rosetta required)
- The **VST3** version of your ARA2 plugin installed in `/Library/Audio/Plug-Ins/VST3/` (e.g., `Melodyne.vst3`, `RePitch.vst3`, `VocAlign6Pro.vst3`, `Nectar 5 Moments.vst3`)

---

## One-Time Setup (2 Minutes)

### 1. Install
- Copy `ARA Bridge.component` → `~/Library/Audio/Plug-Ins/Components/`
- Copy `ARA Bridge Helper.app` → `/Applications/`
- (Or double-click **`Install ARA Bridge.command`** inside the release `.dmg`.)

### 2. Configure Logic Pro
1. **Instant `Shift + W` Loading:**
   - Open **Logic Pro → Settings → Audio → Audio File Editor → External Sample Editor**
   - Click **Select…** and choose **`/Applications/ARA Bridge Helper.app`**
   - *(If you use iZotope RX, open `ARA Bridge Helper.app` once to confirm it auto-detected RX as your Fallback Editor, or pick any app via **Choose App…**.)*
2. **Playhead & Spacebar Sync (MMC):**
   - Open **Logic Pro → File → Project Settings → Synchronization → MIDI**
   - Enable **`Listen to MMC Input`**
   - *(Tip: Save this in your Logic Project Template so every new session has MMC enabled automatically.)*

---

## Daily Workflow

### Single-Track Vocal Tuning & Word FX (Melodyne / RePitch / Nectar 5 Moments)
1. Insert **Audio Units → ARABridge → ARA Bridge** on your vocal track. *(Tip: for **Nectar 5 Moments** on a mono vocal track, use **Mono → Stereo** if you want stereo Reverb, Delay, or Doubler throws!)*
2. Click **Melodyne**, **RePitch**, or **Moments** in the ARA Bridge toolbar.
3. Click the vocal region in Logic Pro and press **`Shift + W`** — it loads instantly.
4. Click anywhere on the plugin's timeline or press **Spacebar** to audition in sync with your full Logic mix.
5. Press **`Cmd + S`** in Logic Pro as usual — all ARA edits and transcriptions are stored inside your `.logicx` project.

### Multi-Track Alignment (VocAlign 6 Pro Guide + Dub)
1. Insert **ARA Bridge** on your **Lead Vocal (Guide)** track and click **VocAlign 6** (leave **Link** ON).
2. Click the Guide region in Logic and press **`Shift + W`** → appears as **`T1`** in the `ARA Select` bar.
3. Insert **ARA Bridge** on your **Double / Harmony (Dub)** track and click **VocAlign 6** (leave **Link** ON).
4. Click **`Use for Shift+W`** on Track 2's ARA Bridge window, click the Dub region in Logic, and press **`Shift + W`** → appears as **`T2`**.
5. In Track 2's **`ARA Select`** bar:
   - Click **`T1`** → click **Capture Guide** inside VocAlign 6 Pro.
   - Click **`T2`** → click **Capture Dub** inside VocAlign 6 Pro.
6. Save your `.logicx` project normally — Guide, Dub, and aligned output all persist on reopen.

---

## Pro Tips & Known Quirks

- **Hearing Note Auditioning When Dragging Pitch Blobs (Stopped):** Logic Pro puts audio tracks to sleep when playback is stopped. Turn **Input Monitoring (`I`) ON** on the vocal track while tuning if you want to hear live pitch-blob auditioning in Melodyne / RePitch when stopped.
- **Looping:** Use Logic Pro's native yellow **Cycle Bar (`C`)** for sample-accurate zero-glitch looping across all plugins.
- **Undo / Redo inside ARA Plugins:** **Melodyne** supports standard **`Cmd + Z` / `Cmd + Shift + Z`** directly when its window is focused. **RePitch** does not bind `Cmd + Z` in its VST3 view — use RePitch's built-in Undo / Redo buttons in its top toolbar instead (pressing `Cmd + Z` in RePitch will trigger Logic's undo).
- **RePitch + VocAlign 6 Pro in the Same Session:** Both Synchro Arts `.vst3` binaries define 7 identical Objective-C class names (`ColorCell`, `TextFieldDelegate`, `GradientView`, `GradientEditor`, `LocatePanel`, `ProgressPanel`, `ColourMapWindowController`). macOS cannot safely load both Synchro Arts binaries into the same `AUHostingServiceXPC` process at once — bounce/commit one and restart Logic before loading the other. (Melodyne + RePitch or Melodyne + VocAlign work side-by-side without issue.)
- **iZotope Nectar 5 Moments (including Apple M5 Fix):** Auto-discovered as **`Moments`** in the toolbar. ARA Bridge automatically preserves Logic's live track audio buffer for Moments' Logic-mode passthrough renderer (including centered Mono → Stereo support) and works around Nectar 5 Moments' Apple M5 / Metal 4 `ggml-metal` tensor bug (`GGML_METAL_TENSOR_DISABLE=1`) so speech transcription runs cleanly on Apple Silicon GPUs in ~2–3 seconds.
- **Menu Bar Helper (`ARA Bridge Helper.app`):** Runs quietly in your macOS top-right Menu Bar (`ARA` icon, hidden from your Dock and `Cmd + Tab`). Click the `ARA` menu bar icon anytime to see the live `Shift + W` route, open Settings & Log, or Quit.

---

## Reporting Bugs & Sending Debug Logs

If you run into a crash, overload, or plugin quirk:
1. Click the **`ARA`** icon in your macOS top-right Menu Bar.
2. Click **`Export Debug Report...`** — ARA Bridge saves a privacy-scrubbed `ARABridge-Debug-Report-*.txt` file to your Desktop (with macOS/Logic versions, discovered ARA VST3s, recent crash filenames, and the last 150 log lines with your home folder path masked to `~/`) and reveals it in Finder.
3. Open a GitHub Issue using the **Bug Report** template and drag-and-drop that `.txt` file into the issue.

---

## Building From Source

```bash
# 1. Fetch JUCE 8.0.15 (with ARA patch) & Celemony ARA_SDK 2.1.0
./scripts/setup_deps.sh

# 2. Configure & build (requires Xcode Command Line Tools + CMake 3.22+)
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target ARABridge_AU ARABridgeHelper ARASmokeTest -j 8

# 3. Refresh Audio Unit cache and validate
killall -9 AudioComponentRegistrar 2>/dev/null || true
auval -v aufx ARBg ARBr

# 4. Run automated ARA2 smoke test across installed ARA2 VST3s
./build/ARASmokeTest_artefacts/Release/ARASmokeTest

# 5. Build distributable macOS DMG
./scripts/package_dmg.sh
```

---

## License

ARA Bridge is open-source under the **GNU Affero General Public License v3.0 (AGPLv3)** (matching JUCE 8's open-source license). Celemony's ARA SDK is licensed under Apache 2.0.

