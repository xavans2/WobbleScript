#pragma once

#include <cstdint>
#include <memory>
#include <utility>
#include <vector>
#include "KeyCodes.hpp"

namespace wobble
{
class InputManager final
{
public:
    struct ScrollEvent { std::int32_t mouseX=0, mouseY=0; float scrollSpeed=0.0F; };
    explicit InputManager(bool enablePlatformBackend = true);
    ~InputManager();
    InputManager(InputManager&&) = delete;
    InputManager& operator=(InputManager&&) = delete;
    InputManager(const InputManager&) = delete;
    InputManager& operator=(const InputManager&) = delete;

    // Call once at the beginning of each game frame to update edge states.
    void pump();
    void update();
    [[nodiscard]] bool isPressed(std::int32_t keyCode) const;
    [[nodiscard]] bool wasPressedThisFrame(std::int32_t keyCode) const;
    [[nodiscard]] bool isReleased(std::int32_t keyCode) const;
    [[nodiscard]] float stickX(std::int32_t stickId) const;
    [[nodiscard]] float stickY(std::int32_t stickId) const;
    [[nodiscard]] std::int32_t waitForInput();
    [[nodiscard]] bool available() const noexcept;
    [[nodiscard]] static bool windowBackendAvailable() noexcept;
    [[nodiscard]] bool isWindowOpen() const noexcept;
    [[nodiscard]] bool takeQuitEvent() noexcept;
    [[nodiscard]] bool openWindow(std::int32_t width, std::int32_t height);
    [[nodiscard]] bool setWindowMode(std::int32_t mode);
    [[nodiscard]] bool clearWindow(std::int32_t red, std::int32_t green, std::int32_t blue);
    [[nodiscard]] bool fillRect(std::int32_t x, std::int32_t y, std::int32_t width,
                                std::int32_t height, std::int32_t red,
                                std::int32_t green, std::int32_t blue);
    void presentWindow();
    void delay(std::int32_t milliseconds);
    [[nodiscard]] std::vector<ScrollEvent> takeScrollEvents();

    // Event injection is used by embedded hosts and deterministic tests.
    void injectKeyEvent(std::int32_t keyCode, bool pressed);
    void injectStick(std::int32_t stickId, float x, float y);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
