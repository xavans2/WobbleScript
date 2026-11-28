#pragma once

#include "Debugger.hpp"
#include "../../Compiler/Bytecode/Bytecode.hpp"

#include <iosfwd>
#include <string>

namespace wobble
{
class DebuggerCLI final
{
public:
    [[nodiscard]] static int run(Bytecode bytecode,std::string defaultSource,
                                 std::istream& input,std::ostream& output);
};
} // namespace wobble
