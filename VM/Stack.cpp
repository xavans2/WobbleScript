#include "Stack.hpp"
#include <utility>
namespace wobble
{
Stack::Stack(const std::size_t maximumSize):maximumSize_(maximumSize){values_.reserve(maximumSize<65536?maximumSize:65536);}
void Stack::push(RuntimeValue value,const SourceLocation& location)
{
    if(values_.size()>=maximumSize_)throw RuntimeError("Operand stack overflow.",location);
    values_.push_back(std::move(value));
}
RuntimeValue Stack::pop(const SourceLocation& location)
{
    if(values_.empty())throw RuntimeError("Operand stack underflow.",location);
    RuntimeValue value=std::move(values_.back());values_.pop_back();return value;
}
const RuntimeValue& Stack::peek(const SourceLocation& location)const
{if(values_.empty())throw RuntimeError("Operand stack underflow.",location);return values_.back();}
RuntimeValue& Stack::peek(const SourceLocation& location)
{if(values_.empty())throw RuntimeError("Operand stack underflow.",location);return values_.back();}
void Stack::discardTo(const std::size_t size,const SourceLocation& location)
{if(size>values_.size())throw RuntimeError("Invalid operand stack frame base.",location);values_.resize(size);}
}
