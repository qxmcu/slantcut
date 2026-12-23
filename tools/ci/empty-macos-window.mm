// Opens an empty window with one line of text, without Qt, and ends when it is drawn. Its time is
// what macOS itself needs on this machine, which no app can go below.
#import <Cocoa/Cocoa.h>
#include <chrono>
#include <cstdio>

@interface EmptyView : NSView
@end

@implementation EmptyView
- (void)drawRect:(NSRect)area
{
    [[NSColor whiteColor] set];
    NSRectFill(area);
    [@"Hello" drawAtPoint:NSMakePoint(20, 20) withAttributes:nil];
    dispatch_async(dispatch_get_main_queue(), ^{
      const auto now = std::chrono::system_clock::now().time_since_epoch();
      std::printf("%lld\n",
                  static_cast<long long>(
                      std::chrono::duration_cast<std::chrono::milliseconds>(now).count()));
      std::fflush(stdout);
      std::_Exit(0);
    });
}
@end

int main()
{
    @autoreleasepool {
        NSApplication* app = [NSApplication sharedApplication];
        [app setActivationPolicy:NSApplicationActivationPolicyRegular];
        const auto style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                           NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable;
        NSWindow* window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 1440, 960)
                                                       styleMask:style
                                                         backing:NSBackingStoreBuffered
                                                           defer:NO];
        window.contentView = [EmptyView new];
        [window makeKeyAndOrderFront:nil];
        [app run];
    }
}
