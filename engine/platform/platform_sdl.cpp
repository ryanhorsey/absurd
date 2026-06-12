// Absurd Engine — SDL3 platform backend (optional).
//
// This file exists for one reason: portability. The Cocoa backend proves the
// platform seam can be implemented from scratch; this one proves the seam is
// a *seam* — the same three calls, implemented against a library that already
// runs on Windows, Linux, macOS, and more. Nothing above the seam changes.
//
// It is OPTIONAL by design. The Makefile compiles this file (and defines
// ABSURD_HAS_SDL) only when pkg-config can find SDL3; without SDL installed
// the build is exactly the zero-dependency build the README describes. The
// backend is opted into at runtime with --sdl; Cocoa remains the macOS
// default because the from-scratch backend is the one this repo teaches.
//
// Strategy (mirrors the Cocoa backend one-for-one):
//  * present(): stream the framebuffer into a GPU texture
//    (SDL_UpdateTexture) and draw it stretched to the window. The texture is
//    created with SDL_PIXELFORMAT_RGBA32 — SDL's *byte-order* format, R,G,B,A
//    in memory regardless of endianness — which is exactly the engine's Color
//    layout, so the upload is one memcpy-shaped call with no swizzling.
//    SDL_UpdateTexture copies synchronously, giving the same safety the Cocoa
//    backend buys with CFDataCreate: the engine may redraw the framebuffer
//    immediately. Nearest-neighbor scale mode keeps integer-scaled pixels
//    sharp, same as the Cocoa layer's magnificationFilter.
//  * pump(): drain SDL_PollEvent. SDL was built for exactly our loop shape
//    (the game owns the loop), so there is no equivalent of the Cocoa
//    "don't let AppKit run the loop" dance.
//  * Keyboard via SCANCODES, not keycodes. A scancode is the physical key
//    position (layout-independent); a keycode is what the key types. WASD
//    must stay under the same fingers on an AZERTY keyboard, so movement
//    keys want scancodes — the same reasoning that picked kVK_ANSI_* virtual
//    key codes (also positional) in the Cocoa backend.
//  * Vsync is left OFF: the engine already paces frames with a sleep
//    (engine.cpp), and the Cocoa present doesn't block either. One pacing
//    mechanism, owned by the loop, identical across backends.
#ifdef ABSURD_HAS_SDL

#include "platform.h"
#include "../core/log.h"

#include <SDL3/SDL.h>

namespace absurd {

namespace {

// SDL scancode -> engine Key. Same role as translate_keycode in the Cocoa
// backend; Key::COUNT means unmapped.
Key translate_scancode(SDL_Scancode code) {
    switch (code) {
        case SDL_SCANCODE_A: return Key::A;     case SDL_SCANCODE_B: return Key::B;
        case SDL_SCANCODE_C: return Key::C;     case SDL_SCANCODE_D: return Key::D;
        case SDL_SCANCODE_E: return Key::E;     case SDL_SCANCODE_F: return Key::F;
        case SDL_SCANCODE_G: return Key::G;     case SDL_SCANCODE_H: return Key::H;
        case SDL_SCANCODE_I: return Key::I;     case SDL_SCANCODE_J: return Key::J;
        case SDL_SCANCODE_K: return Key::K;     case SDL_SCANCODE_L: return Key::L;
        case SDL_SCANCODE_M: return Key::M;     case SDL_SCANCODE_N: return Key::N;
        case SDL_SCANCODE_O: return Key::O;     case SDL_SCANCODE_P: return Key::P;
        case SDL_SCANCODE_Q: return Key::Q;     case SDL_SCANCODE_R: return Key::R;
        case SDL_SCANCODE_S: return Key::S;     case SDL_SCANCODE_T: return Key::T;
        case SDL_SCANCODE_U: return Key::U;     case SDL_SCANCODE_V: return Key::V;
        case SDL_SCANCODE_W: return Key::W;     case SDL_SCANCODE_X: return Key::X;
        case SDL_SCANCODE_Y: return Key::Y;     case SDL_SCANCODE_Z: return Key::Z;
        case SDL_SCANCODE_0: return Key::Num0;  case SDL_SCANCODE_1: return Key::Num1;
        case SDL_SCANCODE_2: return Key::Num2;  case SDL_SCANCODE_3: return Key::Num3;
        case SDL_SCANCODE_4: return Key::Num4;  case SDL_SCANCODE_5: return Key::Num5;
        case SDL_SCANCODE_6: return Key::Num6;  case SDL_SCANCODE_7: return Key::Num7;
        case SDL_SCANCODE_8: return Key::Num8;  case SDL_SCANCODE_9: return Key::Num9;
        case SDL_SCANCODE_LEFT:  return Key::Left;
        case SDL_SCANCODE_RIGHT: return Key::Right;
        case SDL_SCANCODE_UP:    return Key::Up;
        case SDL_SCANCODE_DOWN:  return Key::Down;
        case SDL_SCANCODE_SPACE:  return Key::Space;
        case SDL_SCANCODE_RETURN: return Key::Enter;
        case SDL_SCANCODE_ESCAPE: return Key::Escape;
        case SDL_SCANCODE_TAB:    return Key::Tab;
        case SDL_SCANCODE_LSHIFT: return Key::LShift;
        default: return Key::COUNT; // unmapped
    }
}

class SdlPlatform final : public Platform {
public:
    explicit SdlPlatform(const PlatformConfig& config) {
        // SDL3 returns bool (true = success) from these, unlike SDL2's
        // 0-on-success ints.
        if (!SDL_Init(SDL_INIT_VIDEO)) {
            ABSURD_ERROR("sdl: SDL_Init failed: %s", SDL_GetError());
            return; // ok_ stays false; factory returns nullptr
        }
        window_ = SDL_CreateWindow(config.title,
                                   config.width * config.window_scale,
                                   config.height * config.window_scale, 0);
        if (!window_) {
            ABSURD_ERROR("sdl: SDL_CreateWindow failed: %s", SDL_GetError());
            return;
        }
        // nullptr = let SDL pick the best renderer driver for this machine
        // (Metal on macOS, D3D on Windows, Vulkan/GL on Linux).
        renderer_ = SDL_CreateRenderer(window_, nullptr);
        if (!renderer_) {
            ABSURD_ERROR("sdl: SDL_CreateRenderer failed: %s", SDL_GetError());
            return;
        }
        // STREAMING = "CPU will rewrite this every frame", which is the whole
        // engine in one flag. Logical size = framebuffer size; the renderer
        // scales it to the window when drawn.
        texture_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32,
                                     SDL_TEXTUREACCESS_STREAMING,
                                     config.width, config.height);
        if (!texture_) {
            ABSURD_ERROR("sdl: SDL_CreateTexture failed: %s", SDL_GetError());
            return;
        }
        SDL_SetTextureScaleMode(texture_, SDL_SCALEMODE_NEAREST);
        start_ns_ = SDL_GetTicksNS();
        ok_ = true;
    }

    ~SdlPlatform() override {
        if (texture_) SDL_DestroyTexture(texture_);
        if (renderer_) SDL_DestroyRenderer(renderer_);
        if (window_) SDL_DestroyWindow(window_);
        SDL_Quit();
    }

    bool ok() const { return ok_; }

    void pump(Input& input) override {
        input.begin_frame();
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            switch (e.type) {
                case SDL_EVENT_QUIT: // last window closed, Cmd-Q, SIGINT
                    input.quit_requested = true;
                    break;
                case SDL_EVENT_KEY_DOWN:
                case SDL_EVENT_KEY_UP: {
                    // OS key-repeat arrives as down->down; Input::on_key
                    // already ignores that, so repeats need no special case.
                    Key k = translate_scancode(e.key.scancode);
                    if (k != Key::COUNT) input.on_key(k, e.key.down);
                    break;
                }
                default:
                    break;
            }
        }
    }

    void present(const Framebuffer& fb) override {
        // Copies the whole frame into the texture (the copy is what lets the
        // engine redraw the framebuffer immediately). Pitch = bytes per row.
        SDL_UpdateTexture(texture_, nullptr, fb.data(), fb.width() * 4);
        SDL_RenderClear(renderer_);
        SDL_RenderTexture(renderer_, texture_, nullptr, nullptr);
        SDL_RenderPresent(renderer_);
    }

    // Nanosecond tick counter, anchored at construction like the Cocoa
    // backend's CACurrentMediaTime() - start_time_.
    f64 now() override { return (f64)(SDL_GetTicksNS() - start_ns_) * 1e-9; }

private:
    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    SDL_Texture* texture_ = nullptr;
    u64 start_ns_ = 0;
    bool ok_ = false;
};

} // namespace

std::unique_ptr<Platform> create_sdl_platform(const PlatformConfig& config) {
    auto platform = std::make_unique<SdlPlatform>(config);
    if (!platform->ok()) return nullptr; // already logged the specific failure
    return platform;
}

} // namespace absurd

#endif // ABSURD_HAS_SDL
