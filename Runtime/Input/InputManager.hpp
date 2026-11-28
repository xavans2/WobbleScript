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
    explicit InputManager(bool enablePlatformBackend = true);
    ~InputManager();
    InputManager(InputManager&&) = delete;
    InputManager& operator=(InputManager&&) = delete;
    InputManager(const InputManager&) = delete;
    InputManager& operator=(const InputManager&) = delete;

    // Call once at the beginning of each game frame to update edge states.
    void update();
    [[nodiscard]] bool isPressed(std::int32_t keyCode) const;
    [[nodiscard]] bool wasPressedThisFrame(std::int32_t keyCode) const;
    [[nodiscard]] bool isReleased(std::int32_t keyCode) const;
    [[nodiscard]] float stickX(std::int32_t stickId) const;
    [[nodiscard]] float stickY(std::int32_t stickId) const;
    [[nodiscard]] std::int32_t waitForInput();
    [[nodiscard]] bool available() const noexcept;

    // Event injection is used by embedded hosts and deterministic tests.
    void injectKeyEvent(std::int32_t keyCode, bool pressed);
    void injectStick(std::int32_t stickId, float x, float y);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
