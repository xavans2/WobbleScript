#include "StandardLibrary.hpp"

#include <array>

namespace wobble
{
const std::vector<StandardLibraryFunction>& StandardLibrary::functions()
{
    static const std::vector<StandardLibraryFunction> catalog={
        {"Core","","print","void",{},true}, {"Core","","warn","void",{},true},
        {"Core","","err","void",{},true}, {"Core","","input","string",{"string"}},
        {"Core","","toInt","int",{"string"}}, {"Core","","toFloat","float",{"string"}},
        {"Core","","toString","string",{"any"}},
        {"Core","","int8","int8",{"any"}}, {"Core","","int16","int16",{"any"}},
        {"Core","","int32","int32",{"any"}}, {"Core","","int64","int64",{"any"}},
        {"Core","","bin","bin",{"any"}},
        {"Core","","Vector2","Vector2",{"double","double"}},
        {"Core","","Vector3","Vector3",{"double","double","double"}},
        {"Core","","Vector4","Vector4",{"double","double","double","double"}},
        {"Core","","Color","Color",{"double","double","double","double"}},

        {"Math","Math","Sin","double",{"double"}}, {"Math","Math","Cos","double",{"double"}},
        {"Math","Math","Tan","double",{"double"}}, {"Math","Math","Sqrt","double",{"double"}},
        {"Math","Math","sqrt","double",{"double"}}, {"Math","Math","Abs","double",{"double"}},
        {"Math","Math","Floor","double",{"double"}}, {"Math","Math","Ceil","double",{"double"}},
        {"Math","Math","Round","double",{"double"}}, {"Math","Math","Log","double",{"double"}},
        {"Math","Math","Exp","double",{"double"}}, {"Math","Math","Random","double",{}},
        {"Math","Math","Pow","double",{"double","double"}},
        {"Math","Math","Min","double",{"double","double"}},
        {"Math","Math","Max","double",{"double","double"}},
        {"Math","Math","RandomRange","double",{"double","double"}},

        {"InputManager","InputManager","key","InputKeyState",{"int"}},
        {"InputManager","InputManager","WaitForInput","int",{}},
        {"InputManager","InputManager","Update","void",{}},
        {"InputManager","InputManager","isPressed","bool",{"int"}},
        {"InputManager","InputManager","wasPressedThisFrame","bool",{"int"}},
        {"InputManager","InputManager","isReleased","bool",{"int"}},
        {"InputManager","Input","Stick","InputStick",{"int"}},
        {"InputManager","Input","ReadX","float",{"int"}},
        {"InputManager","Input","ReadY","float",{"int"}},

        {"Mm","Mm","collect","void",{}}, {"Mm","Mm","getAllocatedBytes","int",{}},
        {"Mm","Mm","getObjectCount","int",{}}, {"Mm","Mm","getCollectionCount","int",{}},

        {"Wm","Wm","Open","WmWindow",{"int","int"}},
        {"Wm","Wm","SetMode","WmWindow",{"WmWindow","int"}},
        {"Wm","Wm","Clear","void",{"int","int","int"}},
        {"Wm","Wm","FillRect","void",{"int","int","int","int","int","int","int"}},
        {"Wm","Wm","Present","void",{}},
        {"Wm","Wm","Delay","void",{"int"}},
        {"Wm","Wm","isAvailable","bool",{}},
        {"Wm","Wm","isOpen","bool",{}},
        {"Wm","Wm","OnQuit","void",{"int"}},
        {"Wm","UI","OnScroll","void",{"any"}}
    };
    return catalog;
}

bool StandardLibrary::isBuiltinType(const std::string_view type,const bool allowVoid) noexcept
{
    static constexpr std::array<std::string_view,22> types={
        "var","any","int","int8","int16","int32","int64","bin","float","double",
        "bool","string","char","Vector2","Vector3","Vector4","Color","WmWindow",
        "InputKeyState","InputStick","InputStickRead","void"};
    for(const auto candidate:types)
        if(type==candidate&&(candidate!="void"||allowVoid))return true;
    return false;
}
} // namespace wobble
