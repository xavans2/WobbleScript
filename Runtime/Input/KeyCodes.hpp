#pragma once

#include <array>
#include <cstdint>
#include <string_view>
#include <utility>

namespace wobble::KeyCode
{
inline constexpr std::int32_t A=4, B=5, C=6, D=7, E=8, F=9, G=10, H=11, I=12, J=13,
    K=14, L=15, M=16, N=17, O=18, P=19, Q=20, R=21, S=22, T=23, U=24, V=25,
    W=26, X=27, Y=28, Z=29;
inline constexpr std::int32_t Num1=30, Num2=31, Num3=32, Num4=33, Num5=34,
    Num6=35, Num7=36, Num8=37, Num9=38, Num0=39;
inline constexpr std::int32_t Enter=40, Escape=41, Backspace=42, Tab=43, Space=44,
    Minus=45, Equals=46, LeftBracket=47, RightBracket=48, Backslash=49, Semicolon=51,
    Apostrophe=52, Grave=53, Comma=54, Period=55, Slash=56, CapsLock=57,
    F1=58, F2=59, F3=60, F4=61, F5=62, F6=63, F7=64, F8=65, F9=66, F10=67,
    F11=68, F12=69, PrintScreen=70, ScrollLock=71, Pause=72, Insert=73, Home=74,
    PageUp=75, Delete=76, End=77, PageDown=78, Right=79, Left=80, Down=81, Up=82,
    LeftControl=224, LeftShift=225, LeftAlt=226, LeftGui=227, RightControl=228,
    RightShift=229, RightAlt=230, RightGui=231;
inline constexpr std::int32_t MouseLeft=0x10001, MouseMiddle=0x10002,
    MouseRight=0x10003, MouseX1=0x10004, MouseX2=0x10005;
inline constexpr std::int32_t GamepadA=0x20000, GamepadB=0x20001,
    GamepadX=0x20002, GamepadY=0x20003, GamepadBack=0x20004, GamepadGuide=0x20005,
    GamepadStart=0x20006, GamepadLeftStick=0x20007, GamepadRightStick=0x20008,
    GamepadLeftShoulder=0x20009, GamepadRightShoulder=0x2000A,
    GamepadDpadUp=0x2000B, GamepadDpadDown=0x2000C, GamepadDpadLeft=0x2000D,
    GamepadDpadRight=0x2000E;
inline constexpr std::int32_t gamepadButton(const std::int32_t button,
                                            const std::int32_t gamepadIndex=0) noexcept
{ return 0x20000|((gamepadIndex&0x7F)<<8)|(button&0xFF); }

inline constexpr std::array<std::pair<std::string_view,std::int32_t>,106> Constants{{
    {"A",A},{"B",B},{"C",C},{"D",D},{"E",E},{"F",F},{"G",G},{"H",H},{"I",I},{"J",J},
    {"K",K},{"L",L},{"M",M},{"N",N},{"O",O},{"P",P},{"Q",Q},{"R",R},{"S",S},{"T",T},
    {"U",U},{"V",V},{"W",W},{"X",X},{"Y",Y},{"Z",Z},{"Num1",Num1},{"Num2",Num2},
    {"Num3",Num3},{"Num4",Num4},{"Num5",Num5},{"Num6",Num6},{"Num7",Num7},{"Num8",Num8},
    {"Num9",Num9},{"Num0",Num0},{"Enter",Enter},{"Escape",Escape},{"Backspace",Backspace},
    {"Tab",Tab},{"Space",Space},{"Minus",Minus},{"Equals",Equals},{"LeftBracket",LeftBracket},
    {"RightBracket",RightBracket},{"Backslash",Backslash},{"Semicolon",Semicolon},{"Apostrophe",Apostrophe},
    {"Grave",Grave},{"Comma",Comma},{"Period",Period},{"Slash",Slash},{"CapsLock",CapsLock},
    {"F1",F1},{"F2",F2},{"F3",F3},{"F4",F4},{"F5",F5},{"F6",F6},{"F7",F7},{"F8",F8},
    {"F9",F9},{"F10",F10},{"F11",F11},{"F12",F12},{"PrintScreen",PrintScreen},{"ScrollLock",ScrollLock},
    {"Pause",Pause},{"Insert",Insert},{"Home",Home},{"PageUp",PageUp},{"Delete",Delete},{"End",End},
    {"PageDown",PageDown},{"Right",Right},{"Left",Left},{"Down",Down},{"Up",Up},
    {"LeftControl",LeftControl},{"LeftShift",LeftShift},{"LeftAlt",LeftAlt},{"LeftGui",LeftGui},{"RightControl",RightControl},
    {"RightShift",RightShift},{"RightAlt",RightAlt},{"RightGui",RightGui},{"MouseLeft",MouseLeft},{"MouseMiddle",MouseMiddle},
    {"MouseRight",MouseRight},{"MouseX1",MouseX1},{"MouseX2",MouseX2},{"GamepadA",GamepadA},
    {"GamepadB",GamepadB},{"GamepadX",GamepadX},{"GamepadY",GamepadY},{"GamepadBack",GamepadBack},
    {"GamepadGuide",GamepadGuide},{"GamepadStart",GamepadStart},{"GamepadLeftStick",GamepadLeftStick},
    {"GamepadRightStick",GamepadRightStick},{"GamepadLeftShoulder",GamepadLeftShoulder},
    {"GamepadRightShoulder",GamepadRightShoulder},{"GamepadDpadUp",GamepadDpadUp},
    {"GamepadDpadDown",GamepadDpadDown},{"GamepadDpadLeft",GamepadDpadLeft},{"GamepadDpadRight",GamepadDpadRight}
}};
static_assert([]{for(const auto& item:Constants)if(item.first.empty())return false;return true;}(),
              "KeyCode::Constants must name every exported key code");
}
