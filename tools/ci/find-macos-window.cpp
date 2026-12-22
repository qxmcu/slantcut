// Waits up to 20 seconds for a process to show a normal window.
#include <CoreGraphics/CoreGraphics.h>

#include <cstdio>
#include <cstdlib>
#include <unistd.h>

static long numberIn(CFDictionaryRef window, CFStringRef key)
{
    long value = -1;
    if (const void* number = CFDictionaryGetValue(window, key))
        CFNumberGetValue(static_cast<CFNumberRef>(number), kCFNumberLongType, &value);
    return value;
}

int main(int argc, char* argv[])
{
    if (argc != 2)
        return 2;
    const long pid = std::strtol(argv[1], nullptr, 10);
    for (int attempt = 0; attempt < 100; ++attempt) {
        const CFArrayRef windows =
            CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly, kCGNullWindowID);
        const CFIndex count = windows ? CFArrayGetCount(windows) : 0;
        for (CFIndex i = 0; i < count; ++i) {
            const auto window = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(windows, i));
            if (numberIn(window, kCGWindowOwnerPID) != pid || numberIn(window, kCGWindowLayer) != 0)
                continue;
            CGRect bounds = CGRectZero;
            CGRectMakeWithDictionaryRepresentation(
                static_cast<CFDictionaryRef>(CFDictionaryGetValue(window, kCGWindowBounds)),
                &bounds);
            std::printf("Window open, %.0f x %.0f\n", bounds.size.width, bounds.size.height);
            return 0;
        }
        if (windows)
            CFRelease(windows);
        usleep(200'000);
    }
    std::fputs("The window did not open\n", stderr);
    return 1;
}
