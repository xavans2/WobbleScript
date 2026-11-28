#pragma once

#include "RuntimeValue.hpp"
#include "RuntimeError.hpp"
#include <cstddef>
#include <vector>

namespace wobble
{
class Stack final
{
public:
    explicit Stack(std::size_t maximumSize);
    void push(RuntimeValue value,const SourceLocation& location = {});
    [[nodiscard]] RuntimeValue pop(const SourceLocation& location = {});
    [[nodiscard]] const RuntimeValue& peek(const SourceLocation& location = {}) const;
    [[nodiscard]] RuntimeValue& peek(const SourceLocation& location = {});
    [[nodiscard]] std::size_t size()const noexcept{return values_.size();}
    [[nodiscard]] bool empty()const noexcept{return values_.empty();}
    [[nodiscard]] const std::vector<RuntimeValue>& values() const noexcept { return values_; }
    void discardTo(std::size_t size,const SourceLocation& location = {});
private:
    std::size_t maximumSize_;
    std::vector<RuntimeValue> values_;
};
}
