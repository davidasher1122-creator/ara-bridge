# ARA Bridge — Project Status (`v0.4.0`)

All 4 roadmap stages are complete and verified natively on **Apple Silicon (`arm64`)** with **Logic Pro 13.0.1** (no Rosetta).

## Completed Milestones

- **Stage 1 — Native Apple Silicon AUv2 → ARA2 VST3 Host:**
  - `ARA Bridge.component` (`aufx` / `ARBg` / `ARBr`), validated via `auval -v aufx ARBg ARBr` (`AU VALIDATION SUCCEEDED`).
  - Full ARA2 document controller, playback renderer, editor renderer, and editor view hosting in-process inside `AUHostingServiceXPC`.
  - Zero-`dlopen` filesystem plugin discovery (prevents Synchro Arts ObjC collisions on scan).
- **Stage 2 — Instant `Shift + W` Loading & Logic MMC Transport Sync:**
  - `/Applications/ARA Bridge Helper.app` handles Logic's External Sample Editor (`Shift + W`) and auto-hides so Logic stays frontmost.
  - Virtual CoreMIDI port (`ARA Bridge Transport`) + localhost UDP IPC (`127.0.0.1:47391`) forwards Spacebar Play/Stop and timeline ruler clicks to Logic Pro via MMC (25/24/29.97/30 fps, Logic `01:00:00:00` SMPTE origin).
- **Stage 3 — Multi-Track Shared ARA & Full `.logicx` Persistence:**
  - `SharedARADocument` registry shares one `ARAHostDocumentController` across linked ARA Bridge tracks (`T1`, `T2`, …) with an `ARA Select` bar (`ARAEditorView::notifySelection()`).
  - Verified live in Logic Pro across **Melodyne**, **VocAlign 6 Pro (Guide + Dub)**, and **RePitch**:
    - Explicit `ARAStoreObjectsFilter` / `ARARestoreObjectsFilter` + 150ms coalesced multi-track restore for VocAlign 6 Pro.
    - 2-pass `restoreObjectsFromArchive()` (`documentData=true`, then `documentData=false + src/mod IDs`) + pre-UI save safety net + pre-UI restore refresh for RePitch.
    - Low-priority `BackgroundKeepAliveThread` (paused pre-UI) eliminates RePitch's ~225 ms post-edit sync stall on asleep Logic tracks (`I` OFF).
    - 250 ms audio-sleep watchdog prevents stuck `hostCurrentlyPlaying` transport lockouts.
- **Stage 4 — Community Release Polish (`v0.4.0`):**
  - **4.1 Smart `Shift + W` Pass-Through Router:** Routes `Shift + W` to ARA Bridge when any ARA Bridge window is open, or automatically forwards to a user-chosen Fallback Editor (auto-detects **iZotope RX Audio Editor**).
  - **4.2 Universal ARA2 VST3 Support:** 1-level vendor subfolder scanning + `+ VST3` picker saved to `custom_plugins.xml`.
  - **4.3 Optional Smart Silence Trim (`Trim`):** Trims leading/trailing silence (`0.5s` pad) while preserving exact timeline offset and saving exact `trimStartSample`/`trimLengthSamples` for bit-exact `.logicx` reloads.
  - **4.4 Scoped Undo/Redo Key Forwarding (`Ctrl + Z` / `Ctrl + Shift + Z`):** Synthesizes `Cmd + Z` / `Cmd + Shift + Z` straight into the hosted ARA plugin `NSView` without triggering Logic's menu bar undo.
  - **4.5 Release Packaging & Docs:** Cleaned debug logs, community `README.md`, and `scripts/package_dmg.sh` one-click installer DMG builder.
