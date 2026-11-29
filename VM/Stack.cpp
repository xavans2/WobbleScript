#include "Stack.hpp"
namespace wobble
{
Stack::Stack(const std::size_t maximumSize):maximumSize_(maximumSize){values_.reserve(maximumSize<65536?maximumSize:65536);}
void Stack::discardTo(const std::size_t size,const SourceLocation& location)
{if(size>values_.size())throw RuntimeError("Invalid operand stack frame base.",location);values_.resize(size);}
}
