# ARA Bridge (Native Apple Silicon ARA2 for Logic Pro)

Run native Apple Silicon (`arm64`) **ARA2** plugins — **Melodyne**, **RePitch**, **VocAlign 6 Pro**, and any other ARA2 `.vst3` plugin — directly inside **Logic Pro** without Rosetta, without exporting stems to another DAW, and with full `.logicx` project save/reopen persistence.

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
- **Optional Smart Silence Trim (`Trim`):** Trims leading/trailing silence (`0.5s` safety pad) on file load while preserving exact DAW timeline alignment — speeds up analysis on long full-song stems and restores bit-for-bit on `.logicx` reopen.
- **In-Plugin Keyboard Undo / Redo (`Ctrl + Z` / `Ctrl + Shift + Z`):** Since Logic Pro's top menu bar intercepts `Cmd + Z`, press **`Ctrl + Z`** (Undo) or **`Ctrl + Shift + Z`** (Redo) inside an ARA Bridge window to undo/redo directly inside Melodyne or RePitch without touching Logic's undo history.

---

## Requirements

- **Apple Silicon Mac (`arm64`)**, macOS 13+
- **Logic Pro** running natively on Apple Silicon (no Rosetta required)
- The **VST3** version of your ARA2 plugin installed in `/Library/Audio/Plug-Ins/VST3/` (e.g., `Melodyne.vst3`, `RePitch.vst3`, `VocAlign6Pro.vst3`)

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

### Single-Track Vocal Tuning (Melodyne / RePitch)
1. Insert **Audio Units → ARABridge → ARA Bridge** on your vocal track.
2. Click **Melodyne** or **RePitch** in the ARA Bridge toolbar.
3. Click the vocal region in Logic Pro and press **`Shift + W`** — it loads instantly.
4. Click anywhere on the plugin's timeline or press **Spacebar** to audition in sync with your full Logic mix.
5. Press **`Cmd + S`** in Logic Pro as usual — all ARA edits are stored inside your `.logicx` project.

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
- **Undo / Redo inside ARA Plugins:** Use **`Ctrl + Z`** / **`Ctrl + Shift + Z`** (or each plugin's built-in Undo button). Raw `Cmd + Z` is always intercepted by Logic Pro's menu bar.
- **RePitch + VocAlign 6 Pro in the Same Session:** Both Synchro Arts `.vst3` binaries define 7 identical Objective-C class names (`ColorCell`, `TextFieldDelegate`, `GradientView`, `GradientEditor`, `LocatePanel`, `ProgressPanel`, `ColourMapWindowController`). macOS cannot safely load both Synchro Arts binaries into the same `AUHostingServiceXPC` process at once — bounce/commit one and restart Logic before loading the other. (Melodyne + RePitch or Melodyne + VocAlign work side-by-side without issue.)
- **Closing `ARA Bridge Helper` Window:** Clicking the red `×` hides Helper in the background so `Shift + W` and MMC transport stay active. Use **`Cmd + Q`** while Helper is focused to quit it completely.

---

## Building From Source

```bash
# Configure & build (requires Xcode Command Line Tools + CMake 3.22+)
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target ARABridge_AU ARABridgeHelper ARASmokeTest -j 8

# Refresh Audio Unit cache and validate
killall -9 AudioComponentRegistrar 2>/dev/null || true
auval -v aufx ARBg ARBr

# Run automated ARA2 smoke test across installed ARA2 VST3s
./build/ARASmokeTest_artefacts/Release/ARASmokeTest

# Build distributable macOS DMG
./scripts/package_dmg.sh
```

> Note: `third_party/JUCE` (JUCE 8.0.15) includes a small local patch exported in [patches/juce-8.0.15-ara-vst3.patch](patches/juce-8.0.15-ara-vst3.patch).
