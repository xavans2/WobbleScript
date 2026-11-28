#include "InputManager.hpp"

#include "../HDI/HardwareDeviceInterface.hpp"

#include <algorithm>
#include <deque>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace wobble
{
struct InputManager::Impl
{
    explicit Impl(const bool enabled) : hdi(hdi::createHardwareDeviceInterface(enabled)) {}

    std::unique_ptr<hdi::HardwareDeviceInterface> hdi;
    std::unordered_set<std::int32_t> current;
    std::unordered_set<std::int32_t> previous;
    std::unordered_set<std::int32_t> injectedCurrent;
    std::unordered_map<std::int32_t, std::pair<float, float>> sticks;
    std::unordered_map<std::int32_t, std::pair<float, float>> injectedSticks;
    std::unordered_set<std::int32_t> pendingCurrent;
    std::unordered_map<std::int32_t, std::pair<float, float>> pendingSticks;
    bool pendingSnapshot = false;
    std::deque<std::int32_t> events;
    std::vector<InputManager::ScrollEvent> scrollEvents;
    bool quitEventPending = false;

    void inject(const std::int32_t code, const bool pressed)
    {
        if (pressed)
        {
            if (injectedCurrent.insert(code).second) events.push_back(code);
        }
        else injectedCurrent.erase(code);
    }
};

InputManager::InputManager(const bool enablePlatformBackend)
    : impl_(std::make_unique<Impl>(enablePlatformBackend)) {}
InputManager::~InputManager() = default;

void InputManager::pump()
{
    hdi::InputSnapshot snapshot;
    if (impl_->hdi)
    {
        snapshot = impl_->hdi->poll();
        impl_->events.insert(impl_->events.end(), snapshot.inputEvents.begin(), snapshot.inputEvents.end());
        impl_->scrollEvents.reserve(impl_->scrollEvents.size() + snapshot.scrollEvents.size());
        for (const auto& event : snapshot.scrollEvents)
            impl_->scrollEvents.push_back({event.mouseX, event.mouseY, event.scrollSpeed});
        impl_->quitEventPending = impl_->quitEventPending || snapshot.quitRequested;
    }

    impl_->pendingCurrent = std::move(snapshot.pressedKeys);
    impl_->pendingCurrent.insert(impl_->injectedCurrent.begin(), impl_->injectedCurrent.end());
    impl_->pendingSticks = std::move(snapshot.sticks);
    for (const auto& [id, value] : impl_->injectedSticks) impl_->pendingSticks[id] = value;
    impl_->pendingSnapshot = true;
}

void InputManager::update()
{
    if (!impl_->pendingSnapshot) pump();
    impl_->previous = std::move(impl_->current);
    impl_->current = std::move(impl_->pendingCurrent);
    impl_->sticks = std::move(impl_->pendingSticks);
    impl_->pendingSnapshot = false;
}

bool InputManager::isPressed(const std::int32_t code) const
{ return impl_->current.contains(code); }

bool InputManager::wasPressedThisFrame(const std::int32_t code) const
{ return impl_->current.contains(code) && !impl_->previous.contains(code); }

bool InputManager::isReleased(const std::int32_t code) const
{ return !impl_->current.contains(code) && impl_->previous.contains(code); }

float InputManager::stickX(const std::int32_t id) const
{ const auto it = impl_->sticks.find(id); return it == impl_->sticks.end() ? 0.0F : it->second.first; }

float InputManager::stickY(const std::int32_t id) const
{ const auto it = impl_->sticks.find(id); return it == impl_->sticks.end() ? 0.0F : it->second.second; }

std::int32_t InputManager::waitForInput()
{
    if (!impl_->events.empty())
    {
        const auto code = impl_->events.front();
        impl_->events.pop_front();
        return code;
    }
    if (!impl_->hdi)
        throw std::runtime_error("Input is unavailable because no platform HDI backend is compiled.");
    try
    {
        const auto code = impl_->hdi->waitForInput();
        pump();
        update();
        return code;
    }
    catch (const std::exception& error)
    {
        throw std::runtime_error(error.what());
    }
}

bool InputManager::available() const noexcept
{ return impl_->hdi && impl_->hdi->available(); }

bool InputManager::windowBackendAvailable() noexcept
{ return hdi::hardwareDeviceInterfaceCompiled(); }

bool InputManager::isWindowOpen() const noexcept
{ return impl_->hdi && impl_->hdi->hasWindow(); }

bool InputManager::takeQuitEvent() noexcept
{
    const bool pending = impl_->quitEventPending;
    impl_->quitEventPending = false;
    return pending;
}

bool InputManager::openWindow(const std::int32_t width, const std::int32_t height)
{ return impl_->hdi && impl_->hdi->openWindow(width, height); }

bool InputManager::setWindowMode(const std::int32_t mode)
{ return impl_->hdi && impl_->hdi->setWindowMode(mode); }

bool InputManager::clearWindow(const std::int32_t red, const std::int32_t green, const std::int32_t blue)
{ return impl_->hdi && impl_->hdi->clearWindow(red, green, blue); }

bool InputManager::fillRect(const std::int32_t x, const std::int32_t y, const std::int32_t width,
                            const std::int32_t height, const std::int32_t red,
                            const std::int32_t green, const std::int32_t blue)
{ return impl_->hdi && impl_->hdi->fillRect(x, y, width, height, red, green, blue); }

void InputManager::presentWindow() { if (impl_->hdi) impl_->hdi->presentWindow(); }

void InputManager::delay(const std::int32_t milliseconds)
{ if (impl_->hdi) impl_->hdi->delay(milliseconds); }

std::vector<InputManager::ScrollEvent> InputManager::takeScrollEvents()
{
    auto events = std::move(impl_->scrollEvents);
    impl_->scrollEvents.clear();
    return events;
}

void InputManager::injectKeyEvent(const std::int32_t code, const bool pressed)
{ impl_->inject(code, pressed); }

void InputManager::injectStick(const std::int32_t id, const float x, const float y)
{ impl_->injectedSticks[id] = {std::clamp(x, -1.0F, 1.0F), std::clamp(y, -1.0F, 1.0F)}; }
} // namespace wobble
