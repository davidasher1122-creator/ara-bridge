#if defined(__APPLE__)
 #define Point CarbonDummyPointName
 #define Component CarbonDummyComponentName
 #define MemoryBlock CarbonDummyMemoryBlockName
 #import <Cocoa/Cocoa.h>
 #undef Point
 #undef Component
 #undef MemoryBlock
#endif

#include "MacKeyForwarder.h"

#if JUCE_MAC

namespace arabridge
{

namespace
{
    // Depth-first search for a hosted non-JUCE child NSView (the embedded VST3 IPlugView)
    NSView* findDeepestHostedView (NSView* root)
    {
        if (root == nil)
            return nil;

        for (NSView* sub in [root subviews])
        {
            NSString* cls = NSStringFromClass ([sub class]);
            if (cls != nil && ! [cls hasPrefix:@"JuceNSView"])
                return sub;

            if (NSView* deeper = findDeepestHostedView (sub))
                return deeper;
        }
        return nil;
    }
}

struct ScopedUndoKeyForwarder::Impl
{
    juce::Component::SafePointer<juce::Component> owner;
    id monitorToken = nil;

    explicit Impl (juce::Component& ownerComp)
        : owner (&ownerComp)
    {
        auto safeOwner = owner;
        monitorToken = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown
                                                             handler:^NSEvent* (NSEvent* event)
        {
            if (event == nil || safeOwner == nullptr || ! safeOwner->isShowing())
                return event;

            // KeyCode 6 = 'Z' on ANSI/ISO macOS keyboards
            if ([event keyCode] != 6)
                return event;

            const NSEventModifierFlags mods = [event modifierFlags] & NSEventModifierFlagDeviceIndependentFlagsMask;
            const bool ctrlDown  = (mods & NSEventModifierFlagControl) != 0;
            const bool cmdDown   = (mods & NSEventModifierFlagCommand) != 0;
            const bool optDown   = (mods & NSEventModifierFlagOption) != 0;
            const bool shiftDown = (mods & NSEventModifierFlagShift) != 0;

            if (! ctrlDown || cmdDown || optDown)
                return event;

            auto* peer = safeOwner->getPeer();
            if (peer == nullptr)
                return event;

            NSView* ownerView = (__bridge NSView*) peer->getNativeHandle();
            NSWindow* ownerWindow = (ownerView != nil) ? [ownerView window] : nil;
            if (ownerWindow == nil || [event window] != ownerWindow)
                return event;

            const NSEventModifierFlags synthMods = NSEventModifierFlagCommand
                                                   | (shiftDown ? NSEventModifierFlagShift : 0);
            NSString* chars = shiftDown ? @"Z" : @"z";

            NSEvent* cmdZ = [NSEvent keyEventWithType:NSEventTypeKeyDown
                                             location:[event locationInWindow]
                                        modifierFlags:synthMods
                                            timestamp:[event timestamp]
                                         windowNumber:[ownerWindow windowNumber]
                                              context:nil
                                           characters:chars
                          charactersIgnoringModifiers:@"z"
                                            isARepeat:[event isARepeat]
                                              keyCode:6];

            if (cmdZ == nil)
                return event;

            // 1. Try current firstResponder first (covers Melodyne / RePitch when focused)
            NSResponder* responder = [ownerWindow firstResponder];
            if (responder != nil)
            {
                if ([responder isKindOfClass:[NSView class]]
                    && [(NSView*) responder performKeyEquivalent:cmdZ])
                {
                    return nil;
                }
            }

            // 2. Try hosted VST3 NSView directly (in case toolbar had focus)
            if (NSView* hostedView = findDeepestHostedView (ownerView))
            {
                if ([hostedView performKeyEquivalent:cmdZ])
                    return nil;

                [hostedView keyDown:cmdZ];
                return nil;
            }

            if (responder != nil)
            {
                [responder keyDown:cmdZ];
                return nil;
            }

            return event;
        }];
    }

    ~Impl()
    {
        if (monitorToken != nil)
        {
            [NSEvent removeMonitor:monitorToken];
            monitorToken = nil;
        }
    }
};

ScopedUndoKeyForwarder::ScopedUndoKeyForwarder (juce::Component& ownerComponent)
    : impl (std::make_unique<Impl> (ownerComponent))
{
}

ScopedUndoKeyForwarder::~ScopedUndoKeyForwarder() = default;

} // namespace arabridge

#else

namespace arabridge
{
struct ScopedUndoKeyForwarder::Impl {};
ScopedUndoKeyForwarder::ScopedUndoKeyForwarder (juce::Component&) {}
ScopedUndoKeyForwarder::~ScopedUndoKeyForwarder() = default;
} // namespace arabridge

#endif
