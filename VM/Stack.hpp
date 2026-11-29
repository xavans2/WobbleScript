#pragma once

#include "RuntimeValue.hpp"
#include "RuntimeError.hpp"
#include <cstddef>
#include <utility>
#include <vector>

namespace wobble
{
class Stack final
{
public:
    explicit Stack(std::size_t maximumSize);
    void push(RuntimeValue value,const SourceLocation& location = {})
    {
        if(values_.size()>=maximumSize_)throw RuntimeError("Operand stack overflow.",location);
        values_.push_back(std::move(value));
    }
    [[nodiscard]] RuntimeValue pop(const SourceLocation& location = {})
    {
        if(values_.empty())throw RuntimeError("Operand stack underflow.",location);
        RuntimeValue value=std::move(values_.back());values_.pop_back();return value;
    }
    [[nodiscard]] const RuntimeValue& peek(const SourceLocation& location = {}) const
    {
        if(values_.empty())throw RuntimeError("Operand stack underflow.",location);
        return values_.back();
    }
    [[nodiscard]] RuntimeValue& peek(const SourceLocation& location = {})
    {
        if(values_.empty())throw RuntimeError("Operand stack underflow.",location);
        return values_.back();
    }
    [[nodiscard]] std::size_t size()const noexcept{return values_.size();}
    [[nodiscard]] bool empty()const noexcept{return values_.empty();}
    [[nodiscard]] const std::vector<RuntimeValue>& values() const noexcept { return values_; }
    void discardTo(std::size_t size,const SourceLocation& location = {});
private:
    std::size_t maximumSize_;
    std::vector<RuntimeValue> values_;
};
}
