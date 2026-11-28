#pragma once

#include <cstdint>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace wobble::hdi
{
struct ScrollEvent
{
    std::int32_t mouseX = 0;
    std::int32_t mouseY = 0;
    float scrollSpeed = 0.0F;
};

struct InputSnapshot
{
    std::unordered_set<std::int32_t> pressedKeys;
    std::unordered_map<std::int32_t, std::pair<float, float>> sticks;
    std::vector<std::int32_t> inputEvents;
    std::vector<ScrollEvent> scrollEvents;
    bool quitRequested = false;
};

// The native host boundary shared by Wm and InputManager.
class HardwareDeviceInterface
{
public:
    virtual ~HardwareDeviceInterface() = default;

    [[nodiscard]] virtual bool available() const noexcept = 0;
    [[nodiscard]] virtual bool hasWindow() const noexcept = 0;
    [[nodiscard]] virtual bool openWindow(std::int32_t width, std::int32_t height) = 0;
    [[nodiscard]] virtual bool setWindowMode(std::int32_t mode) = 0;
    [[nodiscard]] virtual bool clearWindow(std::int32_t red, std::int32_t green, std::int32_t blue) = 0;
    [[nodiscard]] virtual bool fillRect(std::int32_t x, std::int32_t y, std::int32_t width,
                                        std::int32_t height, std::int32_t red,
                                        std::int32_t green, std::int32_t blue) = 0;
    virtual void presentWindow() = 0;
    virtual void delay(std::int32_t milliseconds) = 0;
    [[nodiscard]] virtual InputSnapshot poll() = 0;
    [[nodiscard]] virtual std::int32_t waitForInput() = 0;
};

// Returns the native platform HDI when its backend is compiled, otherwise nullptr.
[[nodiscard]] std::unique_ptr<HardwareDeviceInterface> createHardwareDeviceInterface(
    bool enablePlatformBackend = true);
[[nodiscard]] bool hardwareDeviceInterfaceCompiled() noexcept;
} // namespace wobble::hdi
