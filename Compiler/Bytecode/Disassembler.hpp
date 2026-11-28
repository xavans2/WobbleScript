#pragma once
#include "Bytecode.hpp"
#include <iosfwd>
namespace wobble { class Disassembler final { public:
    static void write(const Bytecode&, std::ostream&);
    static void writeFunction(const Bytecode&, std::uint32_t functionId, std::ostream&);
}; }
