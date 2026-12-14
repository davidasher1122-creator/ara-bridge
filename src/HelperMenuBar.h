#pragma once

#include <functional>
#include <memory>
#include <string>

namespace arabridge
{

struct HelperMenuCallbacks
{
    std::function<std::string()> getRouteText;
    std::function<void()> onOpenSettings;
    std::function<void()> onExportDebugReport;
    std::function<void()> onTestPlay;
    std::function<void()> onTestStop;
    std::function<void()> onQuit;
};

/**
 * Native macOS NSStatusItem menu bar controller using modern statusItem.menu +
 * NSMenuDelegate (avoids JUCE's deprecated popUpStatusItemMenu: which is a no-op
 * on macOS 26/27).
 */
class HelperMenuBarController
{
public:
    explicit HelperMenuBarController (HelperMenuCallbacks callbacks);
    ~HelperMenuBarController();

    HelperMenuBarController (const HelperMenuBarController&) = delete;
    HelperMenuBarController& operator= (const HelperMenuBarController&) = delete;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace arabridge
