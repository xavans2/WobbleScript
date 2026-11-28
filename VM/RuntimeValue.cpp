#include "RuntimeValue.hpp"
namespace wobble
{
bool RuntimeValue::isNull()const noexcept{return std::holds_alternative<std::monostate>(value_);}
bool RuntimeValue::isNumber()const noexcept{return std::holds_alternative<std::int64_t>(value_)||std::holds_alternative<float>(value_)||std::holds_alternative<double>(value_);}
bool RuntimeValue::isString()const noexcept{return std::holds_alternative<std::string>(value_);}
bool RuntimeValue::isBoolean()const noexcept{return std::holds_alternative<bool>(value_);}
bool RuntimeValue::isHeapReference()const noexcept{return std::holds_alternative<HeapReference>(value_);}
std::string RuntimeValue::typeName()const
{
    if(std::holds_alternative<std::monostate>(value_))return "null";
    if(std::holds_alternative<std::int64_t>(value_))return "int";
    if(std::holds_alternative<float>(value_))return "float";
    if(std::holds_alternative<double>(value_))return "double";
    if(std::holds_alternative<bool>(value_))return "bool";
    if(std::holds_alternative<std::string>(value_))return "string";
    if(const auto* vector=std::get_if<VectorValue>(&value_))return vector->kind;
    if(std::holds_alternative<BinaryValue>(value_))return "bin";
    const auto kind=std::get<HeapReference>(value_).kind;
    switch(kind){case HeapKind::Array:return "array";case HeapKind::Object:return "object";case HeapKind::Pointer:return "pointer";}
    return "unknown";
}
}
