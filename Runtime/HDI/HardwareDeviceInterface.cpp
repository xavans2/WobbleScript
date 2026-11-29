#include "HardwareDeviceInterface.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <utility>
#include <limits>

#ifdef WOBBLE_HAS_SDL2
#include <SDL.h>
#include "../Input/KeyCodes.hpp"
#endif

namespace wobble::hdi
{
#ifdef WOBBLE_HAS_SDL2
namespace
{
class SDLHardwareDeviceInterface final : public HardwareDeviceInterface
{
public:
    explicit SDLHardwareDeviceInterface(const bool enabled) : enabled_(enabled) {}
    ~SDLHardwareDeviceInterface() override
    {
        for (auto& controller : controllers_)
            if (controller.handle) SDL_GameControllerClose(controller.handle);
        if (renderer_) SDL_DestroyRenderer(renderer_);
        if (window_) SDL_DestroyWindow(window_);
        if (initialized_) SDL_QuitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS);
    }

    bool available() override { return enabled_ && initialize(); }

    bool hasWindow() const noexcept override { return windowOpen_; }

    bool openWindow(const std::int32_t width, const std::int32_t height) override
    {
        if (width <= 0 || height <= 0 || !initialize()) return false;
        if (!window_)
            window_ = SDL_CreateWindow("WobbleScript", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                       width, height, SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE);
        if (!window_) return false;
        if (!renderer_)
        {
            renderer_ = SDL_CreateRenderer(window_, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
            if (!renderer_) renderer_ = SDL_CreateRenderer(window_, -1, SDL_RENDERER_SOFTWARE);
            if (!renderer_) return false;
        }
        if (windowMode_ != Windowed)
        {
            if (SDL_SetWindowFullscreen(window_, 0) != 0) return false;
            SDL_SetWindowBordered(window_, SDL_TRUE);
            windowMode_ = Windowed;
        }
        SDL_SetWindowSize(window_, width, height);
        SDL_SetWindowTitle(window_, "WobbleScript");
        SDL_ShowWindow(window_);
        logicalWidth_ = width;
        logicalHeight_ = height;
        windowOpen_ = true;
        rememberWindowedBounds();
        return updateRendererScale();
    }

    bool setWindowMode(const std::int32_t mode) override
    {
        if (!windowOpen_ || !window_ || mode < 0 || mode > 2) return false;
        if (mode == Windowed)
        {
            if (windowMode_ != Windowed && SDL_SetWindowFullscreen(window_, 0) != 0) return false;
            SDL_SetWindowBordered(window_, SDL_TRUE);
            windowMode_ = Windowed;
            SDL_SetWindowSize(window_, windowedWidth_, windowedHeight_);
            SDL_SetWindowPosition(window_, windowedX_, windowedY_);
            return updateRendererScale();
        }

        if (windowMode_ == Windowed) rememberWindowedBounds();
        if (mode == Fullscreen)
        {
            if (SDL_SetWindowFullscreen(window_, SDL_WINDOW_FULLSCREEN_DESKTOP) != 0) return false;
            windowMode_ = Fullscreen;
            return updateRendererScale();
        }

        const int displayIndex = SDL_GetWindowDisplayIndex(window_);
        if (displayIndex < 0) return false;
        SDL_Rect displayBounds{};
        if (SDL_GetDisplayBounds(displayIndex, &displayBounds) != 0)
        {
            SDL_DisplayMode displayMode{};
            if (SDL_GetCurrentDisplayMode(displayIndex, &displayMode) != 0) return false;
            displayBounds = {0, 0, displayMode.w, displayMode.h};
        }
        if (SDL_SetWindowFullscreen(window_, 0) != 0) return false;
        windowMode_ = Borderless;
        SDL_SetWindowBordered(window_, SDL_FALSE);
        SDL_SetWindowPosition(window_, displayBounds.x, displayBounds.y);
        SDL_SetWindowSize(window_, displayBounds.w, displayBounds.h);
        return updateRendererScale();
    }

    bool clearWindow(const std::int32_t red, const std::int32_t green, const std::int32_t blue) override
    {
        if (!renderer_ || !validColor(red) || !validColor(green) || !validColor(blue)) return false;
        return SDL_SetRenderDrawColor(renderer_, static_cast<Uint8>(red), static_cast<Uint8>(green),
                                      static_cast<Uint8>(blue), 255) == 0 && SDL_RenderClear(renderer_) == 0;
    }

    bool fillRect(const std::int32_t x, const std::int32_t y, const std::int32_t width,
                  const std::int32_t height, const std::int32_t red, const std::int32_t green,
                  const std::int32_t blue) override
    {
        if (!renderer_ || width <= 0 || height <= 0 || !validColor(red) || !validColor(green) || !validColor(blue)) return false;
        if (SDL_SetRenderDrawColor(renderer_, static_cast<Uint8>(red), static_cast<Uint8>(green),
                                   static_cast<Uint8>(blue), 255) != 0) return false;
        const SDL_Rect rect{x, y, width, height};
        return SDL_RenderFillRect(renderer_, &rect) == 0;
    }

    void presentWindow() override
    {
        if (!renderer_) return;
        updateRendererScale();
        SDL_RenderPresent(renderer_);
    }
    void delay(const std::int32_t milliseconds) override
    { if (milliseconds > 0) SDL_Delay(static_cast<Uint32>(milliseconds)); }

    InputSnapshot poll() override
    {
        InputSnapshot snapshot = std::move(pending_);
        pending_ = {};
        if (!initialize()) return snapshot;
        SDL_Event event;
        while (SDL_PollEvent(&event)) consume(event, snapshot);
        readDeviceState(snapshot);
        return snapshot;
    }

    std::int32_t waitForInput() override
    {
        if (!initialize()) throw std::runtime_error("The platform HDI is unavailable.");
        for (;;)
        {
            SDL_Event event;
            if (SDL_WaitEvent(&event) == 0)
                throw std::runtime_error(std::string("HDI event wait failed: ") + SDL_GetError());
            consume(event, pending_);
            readDeviceState(pending_);
            if (!pending_.inputEvents.empty())
            {
                const auto code = pending_.inputEvents.front();
                pending_.inputEvents.erase(pending_.inputEvents.begin());
                return code;
            }
        }
    }

private:
    static bool validColor(const std::int32_t value) { return value >= 0 && value <= 255; }
    static constexpr std::int32_t Fullscreen = 0;
    static constexpr std::int32_t Borderless = 1;
    static constexpr std::int32_t Windowed = 2;

    void rememberWindowedBounds()
    {
        if (!window_ || windowMode_ != Windowed) return;
        SDL_GetWindowPosition(window_, &windowedX_, &windowedY_);
        SDL_GetWindowSize(window_, &windowedWidth_, &windowedHeight_);
        if (windowedWidth_ <= 0) windowedWidth_ = logicalWidth_;
        if (windowedHeight_ <= 0) windowedHeight_ = logicalHeight_;
    }

    bool updateRendererScale()
    {
        if (!renderer_ || logicalWidth_ <= 0 || logicalHeight_ <= 0) return false;
        int outputWidth = 0;
        int outputHeight = 0;
        if (SDL_GetRendererOutputSize(renderer_, &outputWidth, &outputHeight) != 0) return false;
        if (outputWidth <= 0 || outputHeight <= 0) return true;
        // Scale axes independently so resizes fill the output without letterboxing.
        const float scaleX = static_cast<float>(outputWidth) / static_cast<float>(logicalWidth_);
        const float scaleY = static_cast<float>(outputHeight) / static_cast<float>(logicalHeight_);
        if (scaleX == rendererScaleX_ && scaleY == rendererScaleY_) return true;
        if (SDL_RenderSetScale(renderer_, scaleX, scaleY) != 0) return false;
        rendererScaleX_ = scaleX;
        rendererScaleY_ = scaleY;
        return true;
    }

    struct Controller
    {
        SDL_GameController* handle = nullptr;
        std::int32_t slot = -1;
    };

    bool initialize()
    {
        if (!enabled_) return false;
        if (initialized_) return initSucceeded_;
        initialized_ = true;
        initSucceeded_ = SDL_InitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS) == 0;
        if (!initSucceeded_)
        {
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Could not initialize the SDL HDI: %s", SDL_GetError());
            return false;
        }
        SDL_GameControllerEventState(SDL_ENABLE);
        for (int device = 0; device < SDL_NumJoysticks(); ++device) openController(device);
        return true;
    }

    std::int32_t findSlot(const SDL_JoystickID instance) const
    {
        for (const auto& controller : controllers_)
            if (controller.handle && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(controller.handle)) == instance)
                return controller.slot;
        return -1;
    }

    void openController(const int device)
    {
        if (!SDL_IsGameController(device)) return;
        auto* handle = SDL_GameControllerOpen(device);
        if (!handle) return;
        const auto instance = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(handle));
        if (findSlot(instance) >= 0)
        {
            SDL_GameControllerClose(handle);
            return;
        }
        std::int32_t slot = 0;
        while (slot < 16 && std::any_of(controllers_.begin(), controllers_.end(),
               [slot](const Controller& c) { return c.handle && c.slot == slot; })) ++slot;
        if (slot == 16)
        {
            SDL_GameControllerClose(handle);
            return;
        }
        controllers_.push_back({handle, slot});
    }

    static std::int32_t mouseCode(const std::uint8_t button)
    { return 0x10000 | static_cast<std::int32_t>(button); }

    void consume(const SDL_Event& event, InputSnapshot& snapshot)
    {
        if (event.type == SDL_QUIT)
        {
            if (windowOpen_) { windowOpen_ = false; snapshot.quitRequested = true; }
        }
        else if (event.type == SDL_WINDOWEVENT && window_ &&
                 event.window.windowID == SDL_GetWindowID(window_))
        {
            if (event.window.event == SDL_WINDOWEVENT_CLOSE)
            { windowOpen_ = false; snapshot.quitRequested = true; }
            else if (event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED ||
                     event.window.event == SDL_WINDOWEVENT_RESIZED)
            {
                if (windowMode_ == Windowed) rememberWindowedBounds();
                updateRendererScale();
            }
            else if (event.window.event == SDL_WINDOWEVENT_MOVED && windowMode_ == Windowed)
                rememberWindowedBounds();
        }
        else if (event.type == SDL_KEYDOWN && !event.key.repeat)
            snapshot.inputEvents.push_back(static_cast<std::int32_t>(event.key.keysym.scancode));
        else if (event.type == SDL_MOUSEBUTTONDOWN)
            snapshot.inputEvents.push_back(mouseCode(event.button.button));
        else if (event.type == SDL_MOUSEWHEEL)
        {
            int x = 0, y = 0;
            if (windowOpen_) SDL_GetMouseState(&x, &y);
            else SDL_GetGlobalMouseState(&x, &y);
            snapshot.scrollEvents.push_back({x, y, static_cast<float>(event.wheel.y)});
        }
        else if (event.type == SDL_CONTROLLERBUTTONDOWN)
            snapshot.inputEvents.push_back(0x20000 | event.cbutton.button);
        else if (event.type == SDL_CONTROLLERDEVICEADDED)
            openController(event.cdevice.which);
        else if (event.type == SDL_CONTROLLERDEVICEREMOVED)
        {
            const auto slot = findSlot(event.cdevice.which);
            for (auto& controller : controllers_)
                if (controller.handle && controller.slot == slot)
                { SDL_GameControllerClose(controller.handle); controller.handle = nullptr; break; }
        }
    }

    void readDeviceState(InputSnapshot& snapshot)
    {
        const Uint8* keyboard = SDL_GetKeyboardState(nullptr);
        for (int code = 1; code < SDL_NUM_SCANCODES; ++code)
            if (keyboard[code]) snapshot.pressedKeys.insert(code);

        int mouseX = 0, mouseY = 0;
        const Uint32 mouse = SDL_GetMouseState(&mouseX, &mouseY);
        static_cast<void>(mouseX); static_cast<void>(mouseY);
        for (int button = 1; button <= 5; ++button)
            if ((mouse & SDL_BUTTON(button)) != 0) snapshot.pressedKeys.insert(mouseCode(static_cast<std::uint8_t>(button)));

        for (const auto& controller : controllers_)
        {
            if (!controller.handle || !SDL_GameControllerGetAttached(controller.handle)) continue;
            const auto stickBase = controller.slot * 3;
            for (int button = 0; button < SDL_CONTROLLER_BUTTON_MAX; ++button)
                if (SDL_GameControllerGetButton(controller.handle, static_cast<SDL_GameControllerButton>(button)))
                {
                    snapshot.pressedKeys.insert(0x20000 | button);
                    snapshot.pressedKeys.insert(KeyCode::gamepadButton(static_cast<std::uint8_t>(button), controller.slot));
                }
            const auto axis = [&](const SDL_GameControllerAxis value)
            { return std::clamp(static_cast<float>(SDL_GameControllerGetAxis(controller.handle, value)) / 32767.0F, -1.0F, 1.0F); };
            snapshot.sticks[stickBase] = {axis(SDL_CONTROLLER_AXIS_LEFTX), axis(SDL_CONTROLLER_AXIS_LEFTY)};
            snapshot.sticks[stickBase + 1] = {axis(SDL_CONTROLLER_AXIS_RIGHTX), axis(SDL_CONTROLLER_AXIS_RIGHTY)};
        }
    }

    bool enabled_ = true;
    bool initialized_ = false;
    bool initSucceeded_ = false;
    bool windowOpen_ = false;
    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    std::int32_t logicalWidth_ = 0;
    std::int32_t logicalHeight_ = 0;
    std::int32_t windowMode_ = Windowed;
    int windowedX_ = SDL_WINDOWPOS_CENTERED;
    int windowedY_ = SDL_WINDOWPOS_CENTERED;
    int windowedWidth_ = 640;
    int windowedHeight_ = 480;
    float rendererScaleX_ = 0.0F;
    float rendererScaleY_ = 0.0F;
    std::vector<Controller> controllers_;
    InputSnapshot pending_;
};
} // namespace
#endif

std::unique_ptr<HardwareDeviceInterface> createHardwareDeviceInterface(const bool enablePlatformBackend)
{
#ifdef WOBBLE_HAS_SDL2
    return std::make_unique<SDLHardwareDeviceInterface>(enablePlatformBackend);
#else
    static_cast<void>(enablePlatformBackend);
    return nullptr;
#endif
}

bool hardwareDeviceInterfaceCompiled() noexcept
{
#ifdef WOBBLE_HAS_SDL2
    return true;
#else
    return false;
#endif
}
} // namespace wobble::hdi
