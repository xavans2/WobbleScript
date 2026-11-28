#include "InputManager.hpp"

#include <algorithm>
#include <cmath>
#include <deque>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>

#ifdef WOBBLE_HAS_SDL2
#include <SDL.h>
#endif

namespace wobble
{
struct InputManager::Impl
{
    std::unordered_set<std::int32_t> current;
    std::unordered_set<std::int32_t> previous;
    std::unordered_set<std::int32_t> injectedCurrent;
    std::unordered_map<std::int32_t,std::pair<float,float>> sticks;
    std::unordered_map<std::int32_t,std::pair<float,float>> injectedSticks;
    std::deque<std::int32_t> events;
    std::vector<InputManager::ScrollEvent> scrollEvents;
    bool backendEnabled=true;
    bool quitEventPending=false;
#ifdef WOBBLE_HAS_SDL2
    struct Controller { SDL_GameController* handle=nullptr; std::int32_t slot=-1; };
    std::vector<Controller> controllers;
    SDL_Window* window=nullptr;
    bool windowOpened=false;
    bool initialized=false;
#endif

    void inject(const std::int32_t code,const bool pressed)
    {
        if(pressed){if(injectedCurrent.insert(code).second)events.push_back(code);}
        else injectedCurrent.erase(code);
    }

#ifdef WOBBLE_HAS_SDL2
    bool initialize()
    {
        if(initialized)return window!=nullptr;
        initialized=true;
        if(SDL_InitSubSystem(SDL_INIT_VIDEO|SDL_INIT_GAMECONTROLLER|SDL_INIT_EVENTS)!=0)return false;
        window=SDL_CreateWindow("WobbleScript Input",SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,
                                800,600,SDL_WINDOW_SHOWN|SDL_WINDOW_RESIZABLE);
        if(!window)return false;
        SDL_GameControllerEventState(SDL_ENABLE);
        for(int device=0;device<SDL_NumJoysticks();++device)openController(device);
        return true;
    }
    std::int32_t findSlot(const SDL_JoystickID instance) const
    {
        for(const auto& item:controllers)if(item.handle&&SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(item.handle))==instance)return item.slot;
        return -1;
    }
    void openController(const int device)
    {
        if(!SDL_IsGameController(device))return;
        SDL_GameController* handle=SDL_GameControllerOpen(device);if(!handle)return;
        const auto instance=SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(handle));
        if(findSlot(instance)>=0){SDL_GameControllerClose(handle);return;}
        std::int32_t slot=0;while(slot<16&&std::any_of(controllers.begin(),controllers.end(),[slot](const Controller& c){return c.handle&&c.slot==slot;}))++slot;
        if(slot==16){SDL_GameControllerClose(handle);return;}
        controllers.push_back({handle,slot});
    }
    std::int32_t mouseCode(const std::uint8_t button) const
    { return 0x10000|static_cast<std::int32_t>(button); }
    std::int32_t gamepadCode(const std::uint8_t button,const std::int32_t slot) const
    { return KeyCode::gamepadButton(button,slot); }
    void consume(const SDL_Event& event)
    {
        if(event.type==SDL_QUIT)
        {if(windowOpened){windowOpened=false;quitEventPending=true;}}
        else if(event.type==SDL_WINDOWEVENT&&event.window.event==SDL_WINDOWEVENT_CLOSE)
        {if(windowOpened&&window&&event.window.windowID==SDL_GetWindowID(window)){windowOpened=false;quitEventPending=true;}}
        else if(event.type==SDL_KEYDOWN&&!event.key.repeat)events.push_back(static_cast<std::int32_t>(event.key.keysym.scancode));
        else if(event.type==SDL_MOUSEBUTTONDOWN)events.push_back(mouseCode(event.button.button));
        else if(event.type==SDL_MOUSEWHEEL)
        {
            int x=0,y=0;
            if(windowOpened)SDL_GetMouseState(&x,&y);else SDL_GetGlobalMouseState(&x,&y);
            scrollEvents.push_back({x,y,static_cast<float>(event.wheel.y)});
        }
        else if(event.type==SDL_CONTROLLERBUTTONDOWN)
        {
            events.push_back(0x20000|event.cbutton.button);
        }
        else if(event.type==SDL_CONTROLLERDEVICEADDED)openController(event.cdevice.which);
        else if(event.type==SDL_CONTROLLERDEVICEREMOVED)
        {
            const auto slot=findSlot(event.cdevice.which);
            for(auto& c:controllers)if(c.handle&&c.slot==slot){SDL_GameControllerClose(c.handle);c.handle=nullptr;break;}
        }
    }
    void pollEvents()
    {
        SDL_Event event;while(SDL_PollEvent(&event))consume(event);
    }
    void pollStates()
    {
        for(auto it=current.begin();it!=current.end();)
        {if(*it>=0x20000&&*it<0x28000)it=current.erase(it);else ++it;}
        const Uint8* keyboard=SDL_GetKeyboardState(nullptr);
        for(int code=1;code<SDL_NUM_SCANCODES;++code)
        {if(keyboard[code])current.insert(code);else current.erase(code);}
        int mouseX=0,mouseY=0;const Uint32 mouse=SDL_GetMouseState(&mouseX,&mouseY);static_cast<void>(mouseX);static_cast<void>(mouseY);
        for(int button=1;button<=5;++button){const auto code=mouseCode(static_cast<std::uint8_t>(button));if(mouse&SDL_BUTTON(button))current.insert(code);else current.erase(code);}
        sticks=injectedSticks;
        for(const auto& controller:controllers)
        {
            if(!controller.handle||!SDL_GameControllerGetAttached(controller.handle))continue;
            const auto stickBase=controller.slot*3;
            for(int button=0;button<SDL_CONTROLLER_BUTTON_MAX;++button)
            {
                const auto generic=0x20000|button;const auto indexed=gamepadCode(static_cast<std::uint8_t>(button),controller.slot);
                if(SDL_GameControllerGetButton(controller.handle,static_cast<SDL_GameControllerButton>(button)))
                {current.insert(generic);current.insert(indexed);}
            }
            const auto axis=[&](const SDL_GameControllerAxis a){return std::clamp(static_cast<float>(SDL_GameControllerGetAxis(controller.handle,a))/32767.0F,-1.0F,1.0F);};
            sticks[stickBase]={axis(SDL_CONTROLLER_AXIS_LEFTX),axis(SDL_CONTROLLER_AXIS_LEFTY)};
            sticks[stickBase+1]={axis(SDL_CONTROLLER_AXIS_RIGHTX),axis(SDL_CONTROLLER_AXIS_RIGHTY)};
        }
        for(const auto& code:injectedCurrent)current.insert(code);
        for(const auto& [id,_]:injectedSticks)sticks[id]=injectedSticks.at(id);
    }
#endif
};

InputManager::InputManager(const bool enablePlatformBackend):impl_(std::make_unique<Impl>())
{impl_->backendEnabled=enablePlatformBackend;}
InputManager::~InputManager()
{
#ifdef WOBBLE_HAS_SDL2
    if(impl_)
    {
        for(auto& controller:impl_->controllers)if(controller.handle)SDL_GameControllerClose(controller.handle);
        if(impl_->window)SDL_DestroyWindow(impl_->window);
        if(impl_->initialized)SDL_QuitSubSystem(SDL_INIT_VIDEO|SDL_INIT_GAMECONTROLLER|SDL_INIT_EVENTS);
    }
#endif
}
void InputManager::update()
{
    impl_->previous=impl_->current;
    impl_->current=impl_->injectedCurrent;
    impl_->sticks=impl_->injectedSticks;
#ifdef WOBBLE_HAS_SDL2
    if(impl_->backendEnabled&&impl_->initialize()){impl_->pollEvents();impl_->pollStates();}
#endif
}
bool InputManager::isPressed(const std::int32_t code)const{return impl_->current.contains(code);}
bool InputManager::wasPressedThisFrame(const std::int32_t code)const{return impl_->current.contains(code)&&!impl_->previous.contains(code);}
bool InputManager::isReleased(const std::int32_t code)const{return !impl_->current.contains(code)&&impl_->previous.contains(code);}
float InputManager::stickX(const std::int32_t id)const{const auto it=impl_->sticks.find(id);return it==impl_->sticks.end()?0.0F:it->second.first;}
float InputManager::stickY(const std::int32_t id)const{const auto it=impl_->sticks.find(id);return it==impl_->sticks.end()?0.0F:it->second.second;}
bool InputManager::available()const noexcept
{
#ifdef WOBBLE_HAS_SDL2
    return impl_->window!=nullptr;
#else
    return false;
#endif
}
bool InputManager::windowBackendAvailable()noexcept
{
#ifdef WOBBLE_HAS_SDL2
    return true;
#else
    return false;
#endif
}
bool InputManager::isWindowOpen()const noexcept
{
#ifdef WOBBLE_HAS_SDL2
    return impl_->windowOpened;
#else
    return false;
#endif
}
bool InputManager::takeQuitEvent()noexcept
{const bool pending=impl_->quitEventPending;impl_->quitEventPending=false;return pending;}
bool InputManager::openWindow(const std::int32_t width,const std::int32_t height)
{
    if(width<=0||height<=0)return false;
#ifdef WOBBLE_HAS_SDL2
    if(!impl_->backendEnabled||!impl_->initialize()||!impl_->window)return false;
    SDL_SetWindowSize(impl_->window,width,height);SDL_SetWindowTitle(impl_->window,"WobbleScript");
    SDL_ShowWindow(impl_->window);impl_->windowOpened=true;impl_->quitEventPending=false;return true;
#else
    static_cast<void>(width);static_cast<void>(height);return false;
#endif
}
bool InputManager::setWindowMode(const std::int32_t mode)
{
#ifdef WOBBLE_HAS_SDL2
    if(!impl_->windowOpened||!impl_->window)return false;
    if(mode==0)return SDL_SetWindowFullscreen(impl_->window,SDL_WINDOW_FULLSCREEN_DESKTOP)==0;
    const int fullscreen=SDL_SetWindowFullscreen(impl_->window,0);
    if(fullscreen!=0)return false;
    SDL_SetWindowBordered(impl_->window,mode==1?SDL_FALSE:SDL_TRUE);
    return mode>=1&&mode<=2;
#else
    static_cast<void>(mode);return false;
#endif
}
std::vector<InputManager::ScrollEvent> InputManager::takeScrollEvents()
{auto events=std::move(impl_->scrollEvents);impl_->scrollEvents.clear();return events;}
void InputManager::injectKeyEvent(const std::int32_t code,const bool pressed){impl_->inject(code,pressed);}
void InputManager::injectStick(const std::int32_t id,const float x,const float y)
{impl_->injectedSticks[id]={std::clamp(x,-1.0F,1.0F),std::clamp(y,-1.0F,1.0F)};}
std::int32_t InputManager::waitForInput()
{
    if(!impl_->events.empty()){const auto code=impl_->events.front();impl_->events.pop_front();return code;}
#ifdef WOBBLE_HAS_SDL2
    if(impl_->backendEnabled&&impl_->initialize())
    {
        for(;;){SDL_Event event;if(SDL_WaitEvent(&event)==0)throw std::runtime_error(std::string("SDL_WaitEvent failed: ")+SDL_GetError());
            impl_->consume(event);if(!impl_->events.empty()){const auto code=impl_->events.front();impl_->events.pop_front();update();return code;}}
    }
#endif
    throw std::runtime_error("Input is unavailable. Build with SDL2 and update the input frame first.");
}
}
