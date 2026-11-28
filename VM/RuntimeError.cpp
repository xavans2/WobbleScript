#include "RuntimeError.hpp"
#include <utility>
namespace wobble
{
namespace
{
std::string format(const std::string& message,const SourceLocation& location)
{
    if(location.filename.empty())return message;
    return message+"\nFile: "+location.filename+"\nLine: "+std::to_string(location.line)+
        "\nColumn: "+std::to_string(location.column);
}
}
RuntimeError::RuntimeError(std::string message,SourceLocation location)
    :std::runtime_error(format(message,location)),location_(std::move(location)),description_(message){}
}
