#include "HelperMenuBar.h"

#if defined(__APPLE__)
 #import <Cocoa/Cocoa.h>

@interface ARABridgeMenuDelegate : NSObject <NSMenuDelegate>
@property (nonatomic, assign) arabridge::HelperMenuCallbacks* callbacks;
@property (nonatomic, strong) NSMenuItem* routeItem;
@end

@implementation ARABridgeMenuDelegate

- (void)menuNeedsUpdate:(NSMenu*)menu
{
    (void) menu;
    if (self.callbacks != nullptr && self.callbacks->getRouteText)
    {
        const std::string text = self.callbacks->getRouteText();
        NSString* title = [NSString stringWithUTF8String:text.c_str()];
        if (title != nil)
            self.routeItem.title = title;
    }
}

- (void)handleOpenSettings:(id)sender
{
    (void) sender;
    if (self.callbacks != nullptr && self.callbacks->onOpenSettings)
        self.callbacks->onOpenSettings();
}

- (void)handleExportDebugReport:(id)sender
{
    (void) sender;
    if (self.callbacks != nullptr && self.callbacks->onExportDebugReport)
        self.callbacks->onExportDebugReport();
}

- (void)handleTestPlay:(id)sender
{
    (void) sender;
    if (self.callbacks != nullptr && self.callbacks->onTestPlay)
        self.callbacks->onTestPlay();
}

- (void)handleTestStop:(id)sender
{
    (void) sender;
    if (self.callbacks != nullptr && self.callbacks->onTestStop)
        self.callbacks->onTestStop();
}

- (void)handleQuit:(id)sender
{
    (void) sender;
    if (self.callbacks != nullptr && self.callbacks->onQuit)
        self.callbacks->onQuit();
}

@end

namespace arabridge
{

struct HelperMenuBarController::Impl
{
    HelperMenuCallbacks callbacks;
    NSStatusItem* statusItem = nil;
    NSMenu* menu = nil;
    ARABridgeMenuDelegate* delegate = nil;

    explicit Impl (HelperMenuCallbacks cb)
        : callbacks (std::move (cb))
    {
        @autoreleasepool
        {
            statusItem = [[NSStatusBar systemStatusBar] statusItemWithLength:NSVariableStatusItemLength];
            if (statusItem == nil)
                return;

            // Crisp native rounded "ARA" template badge image
            NSSize imgSize = NSMakeSize (32.0, 18.0);
            NSImage* badge = [NSImage imageWithSize:imgSize flipped:NO drawingHandler:^BOOL (NSRect rect)
            {
                [[NSColor blackColor] setStroke];
                [[NSColor blackColor] setFill];
                NSBezierPath* path = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect (rect, 1.0, 1.5)
                                                                     xRadius:3.5
                                                                     yRadius:3.5];
                [path setLineWidth:1.4];
                [path stroke];

                NSDictionary* attrs = @{
                    NSFontAttributeName: [NSFont systemFontOfSize:10.0 weight:NSFontWeightBold],
                    NSForegroundColorAttributeName: [NSColor blackColor]
                };
                NSString* label = @"ARA";
                NSSize textSize = [label sizeWithAttributes:attrs];
                NSPoint pt = NSMakePoint ((rect.size.width - textSize.width) * 0.5,
                                          (rect.size.height - textSize.height) * 0.5 + 0.5);
                [label drawAtPoint:pt withAttributes:attrs];
                return YES;
            }];
            [badge setTemplate:YES];

            if (statusItem.button != nil)
            {
                statusItem.button.image = badge;
                statusItem.button.toolTip = @"ARA Bridge Helper (Shift+W & Logic MMC Sync)";
            }

            delegate = [[ARABridgeMenuDelegate alloc] init];
            delegate.callbacks = &callbacks;

            menu = [[NSMenu alloc] initWithTitle:@"ARA Bridge Helper"];
            menu.autoenablesItems = NO;
            menu.delegate = delegate;

            NSMenuItem* routeItem = [[NSMenuItem alloc] initWithTitle:@"Shift+W -> ARA Bridge"
                                                               action:nil
                                                        keyEquivalent:@""];
            routeItem.enabled = NO;
            delegate.routeItem = routeItem;
            [menu addItem:routeItem];

            [menu addItem:[NSMenuItem separatorItem]];

            NSMenuItem* openItem = [[NSMenuItem alloc] initWithTitle:@"Open Settings & Log..."
                                                              action:@selector(handleOpenSettings:)
                                                       keyEquivalent:@""];
            openItem.target = delegate;
            openItem.enabled = YES;
            [menu addItem:openItem];

            NSMenuItem* debugItem = [[NSMenuItem alloc] initWithTitle:@"Export Debug Report..."
                                                               action:@selector(handleExportDebugReport:)
                                                        keyEquivalent:@""];
            debugItem.target = delegate;
            debugItem.enabled = YES;
            [menu addItem:debugItem];

            NSMenuItem* playItem = [[NSMenuItem alloc] initWithTitle:@"Test MMC Play"
                                                              action:@selector(handleTestPlay:)
                                                       keyEquivalent:@""];
            playItem.target = delegate;
            playItem.enabled = YES;
            [menu addItem:playItem];

            NSMenuItem* stopItem = [[NSMenuItem alloc] initWithTitle:@"Test MMC Stop"
                                                              action:@selector(handleTestStop:)
                                                       keyEquivalent:@""];
            stopItem.target = delegate;
            stopItem.enabled = YES;
            [menu addItem:stopItem];

            [menu addItem:[NSMenuItem separatorItem]];

            NSMenuItem* quitItem = [[NSMenuItem alloc] initWithTitle:@"Quit ARA Bridge Helper"
                                                              action:@selector(handleQuit:)
                                                       keyEquivalent:@"q"];
            quitItem.target = delegate;
            quitItem.enabled = YES;
            [menu addItem:quitItem];

            statusItem.menu = menu;
        }
    }

    ~Impl()
    {
        @autoreleasepool
        {
            if (delegate != nil)
                delegate.callbacks = nullptr;
            if (menu != nil)
                menu.delegate = nil;
            if (statusItem != nil)
            {
                statusItem.menu = nil;
                [[NSStatusBar systemStatusBar] removeStatusItem:statusItem];
                statusItem = nil;
            }
            menu = nil;
            delegate = nil;
        }
    }
};

HelperMenuBarController::HelperMenuBarController (HelperMenuCallbacks callbacks)
    : impl (std::make_unique<Impl> (std::move (callbacks)))
{
}

HelperMenuBarController::~HelperMenuBarController() = default;

} // namespace arabridge

#endif
