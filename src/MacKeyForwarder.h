#pragma once

#include <JuceHeader.h>
#include <memory>

namespace arabridge
{

/**
 * macOS AUv2 ViewBridge helper: Logic Pro's top menu bar intercepts Cmd+Z before
 * it can reach AUHostingServiceXPC. This scoped local NSEvent monitor catches
 * Ctrl+Z (Undo) and Ctrl+Shift+Z (Redo) while an ARA Bridge editor window is
 * active, synthesizes native Cmd+Z / Cmd+Shift+Z, and dispatches it straight to
 * the hosted Melodyne / RePitch / VocAlign NSView without touching Logic's undo stack.
 */
class ScopedUndoKeyForwarder
{
public:
    explicit ScopedUndoKeyForwarder (juce::Component& ownerComponent);
    ~ScopedUndoKeyForwarder();

    ScopedUndoKeyForwarder (const ScopedUndoKeyForwarder&) = delete;
    ScopedUndoKeyForwarder& operator= (const ScopedUndoKeyForwarder&) = delete;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace arabridge
