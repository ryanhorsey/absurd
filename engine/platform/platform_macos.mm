// Absurd Engine — macOS platform backend (Objective-C++).
//
// This is the only file in the engine that touches an OS API. Strategy:
//  * Create an NSWindow whose content view is layer-backed.
//  * present(): wrap the framebuffer in a CGImage and assign it as the
//    layer's contents. Core Animation handles the upload/composite. With
//    nearest-neighbor magnification this gives crisp integer-scaled pixels.
//  * pump(): drain the NSApplication event queue manually with
//    nextEventMatchingMask instead of [NSApp run]. Games own their main
//    loop; we never hand control to AppKit's.
//  * Keyboard: translate hardware-independent virtual key codes (the
//    kVK_ANSI_* values, stable since Carbon) into engine Key values.
//    keyDown/keyUp are consumed here rather than forwarded, which also
//    suppresses the system "unhandled key" beep.
#ifdef __APPLE__

#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>

#include "platform.h"
#include "../core/log.h"

#include <vector>

// ─── Window delegate: catches the close button ──────────────────────────────
@interface AbsurdWindowDelegate : NSObject <NSWindowDelegate>
@property(nonatomic) BOOL quitRequested;
@end

@implementation AbsurdWindowDelegate
- (BOOL)windowShouldClose:(NSWindow*)sender {
    self.quitRequested = YES;
    return YES;
}
@end

namespace absurd {

namespace {

// macOS virtual key code -> engine Key. ~0 means unmapped.
Key translate_keycode(unsigned short code) {
    switch (code) {
        case 0x00: return Key::A;     case 0x0B: return Key::B;
        case 0x08: return Key::C;     case 0x02: return Key::D;
        case 0x0E: return Key::E;     case 0x03: return Key::F;
        case 0x05: return Key::G;     case 0x04: return Key::H;
        case 0x22: return Key::I;     case 0x26: return Key::J;
        case 0x28: return Key::K;     case 0x25: return Key::L;
        case 0x2E: return Key::M;     case 0x2D: return Key::N;
        case 0x1F: return Key::O;     case 0x23: return Key::P;
        case 0x0C: return Key::Q;     case 0x0F: return Key::R;
        case 0x01: return Key::S;     case 0x11: return Key::T;
        case 0x20: return Key::U;     case 0x09: return Key::V;
        case 0x0D: return Key::W;     case 0x07: return Key::X;
        case 0x10: return Key::Y;     case 0x06: return Key::Z;
        case 0x1D: return Key::Num0;  case 0x12: return Key::Num1;
        case 0x13: return Key::Num2;  case 0x14: return Key::Num3;
        case 0x15: return Key::Num4;  case 0x17: return Key::Num5;
        case 0x16: return Key::Num6;  case 0x1A: return Key::Num7;
        case 0x1C: return Key::Num8;  case 0x19: return Key::Num9;
        case 0x7B: return Key::Left;  case 0x7C: return Key::Right;
        case 0x7D: return Key::Down;  case 0x7E: return Key::Up;
        case 0x31: return Key::Space; case 0x24: return Key::Enter;
        case 0x35: return Key::Escape;case 0x30: return Key::Tab;
        default:   return Key::COUNT; // unmapped
    }
}

class MacosPlatform final : public Platform {
public:
    explicit MacosPlatform(const PlatformConfig& config) {
        @autoreleasepool {
            [NSApplication sharedApplication];
            // Regular activation policy = real app with a Dock icon, can
            // become key window and receive keyboard focus.
            [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];

            NSRect rect = NSMakeRect(0, 0, config.width * config.window_scale,
                                     config.height * config.window_scale);
            NSUInteger style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                               NSWindowStyleMaskMiniaturizable;
            window_ = [[NSWindow alloc] initWithContentRect:rect
                                                  styleMask:style
                                                    backing:NSBackingStoreBuffered
                                                      defer:NO];
            [window_ setTitle:[NSString stringWithUTF8String:config.title]];
            [window_ center];

            delegate_ = [[AbsurdWindowDelegate alloc] init];
            [window_ setDelegate:delegate_];

            NSView* view = [window_ contentView];
            [view setWantsLayer:YES];
            // Nearest-neighbor scaling: framebuffer pixels stay sharp squares
            // instead of being bilinearly smeared when window_scale > 1.
            view.layer.magnificationFilter = kCAFilterNearest;
            view.layer.backgroundColor = CGColorGetConstantColor(kCGColorBlack);

            [window_ makeKeyAndOrderFront:nil];
            [NSApp activateIgnoringOtherApps:YES];
            [NSApp finishLaunching];

            start_time_ = CACurrentMediaTime();
        }
    }

    void pump(Input& input) override {
        @autoreleasepool {
            input.begin_frame();
            NSEvent* event;
            while ((event = [NSApp nextEventMatchingMask:NSEventMaskAny
                                               untilDate:nil
                                                  inMode:NSDefaultRunLoopMode
                                                 dequeue:YES])) {
                switch ([event type]) {
                    case NSEventTypeKeyDown: {
                        // Cmd+Q etc. must still reach the menu system.
                        if ([event modifierFlags] & NSEventModifierFlagCommand) {
                            [NSApp sendEvent:event];
                            break;
                        }
                        Key k = translate_keycode([event keyCode]);
                        if (k != Key::COUNT) input.on_key(k, true);
                        break; // consumed: no forwarding, no system beep
                    }
                    case NSEventTypeKeyUp: {
                        Key k = translate_keycode([event keyCode]);
                        if (k != Key::COUNT) input.on_key(k, false);
                        break;
                    }
                    case NSEventTypeFlagsChanged:
                        input.on_key(Key::LShift,
                                     ([event modifierFlags] & NSEventModifierFlagShift) != 0);
                        [NSApp sendEvent:event];
                        break;
                    default:
                        [NSApp sendEvent:event];
                        break;
                }
            }
            if (delegate_.quitRequested) input.quit_requested = true;
        }
    }

    void present(const Framebuffer& fb) override {
        @autoreleasepool {
            // Copy the frame: the framebuffer will be redrawn next frame
            // while Core Animation may still be reading this image.
            usize bytes = (usize)fb.width() * fb.height() * 4;
            CFDataRef data =
                CFDataCreate(nullptr, (const UInt8*)fb.data(), (CFIndex)bytes);
            CGDataProviderRef provider = CGDataProviderCreateWithCFData(data);
            CGColorSpaceRef colorspace = CGColorSpaceCreateDeviceRGB();

            // kCGImageAlphaNoneSkipLast: memory is R,G,B,X — the final frame
            // is always opaque (alpha is an intra-frame blending concept),
            // so we tell CG to ignore the 4th byte rather than composite it.
            CGImageRef image = CGImageCreate(
                fb.width(), fb.height(), 8, 32, (usize)fb.width() * 4, colorspace,
                (CGBitmapInfo)kCGImageAlphaNoneSkipLast | kCGBitmapByteOrderDefault, provider,
                nullptr, false, kCGRenderingIntentDefault);

            [CATransaction begin];
            // Disable implicit animation; otherwise CA cross-fades frames.
            [CATransaction setDisableActions:YES];
            [window_ contentView].layer.contents = (__bridge id)image;
            [CATransaction commit];

            CGImageRelease(image);
            CGColorSpaceRelease(colorspace);
            CGDataProviderRelease(provider);
            CFRelease(data);
        }
    }

    f64 now() override { return CACurrentMediaTime() - start_time_; }

private:
    NSWindow* window_ = nil;
    AbsurdWindowDelegate* delegate_ = nil;
    f64 start_time_ = 0;
};

} // namespace

std::unique_ptr<Platform> create_macos_platform(const PlatformConfig& config) {
    return std::make_unique<MacosPlatform>(config);
}

} // namespace absurd

#endif // __APPLE__
