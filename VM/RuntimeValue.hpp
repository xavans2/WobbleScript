#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <variant>

namespace wobble
{
enum class HeapKind : std::uint8_t { Array, Object, Pointer };
struct HeapReference
{
    std::uint64_t id = 0;
    HeapKind kind = HeapKind::Array;
    friend bool operator==(const HeapReference&,const HeapReference&) = default;
};

class RuntimeValue final
{
public:
    using Storage = std::variant<std::monostate,std::int64_t,float,double,bool,std::string,HeapReference>;
    RuntimeValue() = default;
    RuntimeValue(std::int64_t value):value_(value){}
    RuntimeValue(float value):value_(value){}
    RuntimeValue(double value):value_(value){}
    RuntimeValue(bool value):value_(value){}
    RuntimeValue(std::string value):value_(std::move(value)){}
    RuntimeValue(const char* value):value_(std::string(value)){}
    RuntimeValue(HeapReference value):value_(value){}

    [[nodiscard]] bool isNull() const noexcept;
    [[nodiscard]] bool isNumber() const noexcept;
    [[nodiscard]] bool isString() const noexcept;
    [[nodiscard]] bool isBoolean() const noexcept;
    [[nodiscard]] bool isHeapReference() const noexcept;
    [[nodiscard]] const Storage& storage() const noexcept { return value_; }
    [[nodiscard]] std::string typeName() const;
private:
    Storage value_;
};
}
